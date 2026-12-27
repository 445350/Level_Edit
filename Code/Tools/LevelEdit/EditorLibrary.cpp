// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "EditorLibrary.h"
#include "AssetLibrary.h"
#include "EditorLibraryUpdate.h"
#include "EditorLibraryShare.h"
#include "EditorLibrarySearch.h"
#include "AssistantAgent.h"
#include "editorbatch.h"
#include "preset.h"
#include "presetmgr.h"
#include "resource.h"
#include <bcrypt.h>
#include <shellapi.h>
#include <stdio.h>

extern bool Is_Hidden_Run (void);

using namespace AssistantNet;



static void
Shorten_List (AJson &value, const char *name, size_t most)
{
	AJson *list = value.Get (name);
	if (list != NULL && list->Is_Array () && list->Items.size () > most) {
		value.Set ((std::string (name) + "_in_all").c_str (), AJson::Make_Number ((double)list->Items.size ()));
		list = value.Get (name);
		list->Items.resize (most);
	}
	return ;
}


static AJson
Connect_Json (const AssetLibrary::ConnectStruct &connect)
{
	AJson result = AJson::Make_Object ();
	result.Set ("state", AJson::Make_String (connect.State));
	if (connect.State == "connected") {
		result.Set ("message", AJson::Make_String ("This editor is connected to the library. The key is in the Windows Credential Manager."));
	} else if (connect.State == "denied") {
		result.Set ("message", AJson::Make_String ("The person said no on the library's site."));
	} else if (connect.State == "expired") {
		result.Set ("message", AJson::Make_String ("The code is too old; call this again for a new one."));
	} else {
		result.Set ("code", AJson::Make_String (connect.UserCode));
		result.Set ("address", AJson::Make_String (connect.Url));
		result.Set ("ask_again_after_seconds", AJson::Make_Number (connect.Interval));
		result.Set ("message", AJson::Make_String ("Tell the person to open the address in their browser, sign in, check that the code is the same and allow it. Then call this again."));
	}
	return result;
}


static bool
Disconnect_Json (AJson &result, std::string &error, const volatile long *stop)
{
	std::string note;
	if (!AssetLibrary::Disconnect (note, error, stop)) {
		return false;
	}
	result = AJson::Make_Object ();
	result.Set ("message", AJson::Make_String (note));
	return true;
}


static std::string
Quote_Token (const std::string &text)
{
	return "\"" + text + "\"";
}


static bool	Not_Yet_Here (const AssetLibrary::PlanStruct &plan, std::string &error);

static bool
Import (const AssetLibrary::PlanStruct &plan, const AssetLibrary::FetchStruct &fetch, const std::vector<std::string> &names, AJson &result, std::string &error)
{
	std::string line;
	LibraryShareClass share;
	if (!share.Begin (plan.Address, plan.Id, error) || !Not_Yet_Here (plan, error)) {
		return false;
	}
	if (plan.IsPresetPackage) {
		line = "preset-package-import " + Quote_Token (fetch.Folder + "\\package.json");
	} else {
		std::vector<std::string> paths;
		if (!AssetLibrary::Pick_Files (fetch, names, paths, error)) {
			error += " The package is in " + Ansi_To_Utf8 (fetch.Folder) + ".";
			return false;
		}
		line = "preset-file-import";
		for (size_t index = 0; index < paths.size (); index ++) {
			line += " " + Quote_Token (paths[index]);
		}
	}

	std::string answer;
	std::string why;
	if (!EditorBatchClass::Run_Command (line.c_str (), answer, why)) {
		error = "The package was downloaded and checked, but not imported: " + Ansi_To_Utf8 (why) + ". It is in " + Ansi_To_Utf8 (fetch.Folder) + ".";
		return false;
	}

	AJson import;
	if (!AJson::Parse (Ansi_To_Utf8 (answer), import, why)) {
		import = AJson::Make_String (Ansi_To_Utf8 (answer));
	}
	result = AJson::Make_Object ();
	result.Set ("installed", AJson::Make_String (plan.Name));
	result.Set ("id", AJson::Make_String (plan.Id));
	result.Set ("version", AJson::Make_Number (plan.Version));
	result.Set ("folder", AJson::Make_String (Ansi_To_Utf8 (fetch.Folder)));
	if (fetch.LeftOut > 0) {
		result.Set ("files_of_other_kinds_left_out", AJson::Make_Number (fetch.LeftOut));
	}
	result.Set ("import", import);
	bool noted = AssetLibrary::Note_Install (plan, EditorLibrary_Mod_Folder ());
	if (!EditorLibraryUpdate_Note (plan, fetch, names.empty (), import, why)) {
		result.Set ("not_noted", AJson::Make_String ("What was installed could not be noted in the mod (" + Ansi_To_Utf8 (why) + "), so an update will not know what you change from now on."));
	} else if (!noted) {
		result.Set ("not_noted", AJson::Make_String ("This install could not be noted on this PC; it is noted in the mod."));
	}

	std::vector<uint32> presets;
	std::vector<std::string> files;
	const AJson *list = import.Get ("presets_this_mod_already_had");
	for (size_t index = 0; list != NULL && index < list->Items.size (); index ++) {
		PresetClass *preset = PresetMgrClass::Find_Preset (Utf8_To_Ansi (list->Items[index].String).c_str ());
		if (preset != NULL) {
			presets.push_back (preset->Get_ID ());
		}
	}
	list = import.Get ("files");
	for (size_t index = 0; list != NULL && index < list->Items.size (); index ++) {
		files.push_back (Utf8_To_Ansi (list->Items[index].Get_String ("path")));
	}
	share.Finish ("installed", presets, files, result);
	return true;
}


static bool
Not_Yet_Here (const AssetLibrary::PlanStruct &plan, std::string &error)
{
	if (!EditorLibraryUpdate_Is_Allowed (error)) {
		return false;
	}
	int version = plan.IsPresetPackage ? AssetLibrary::Installed_Version (EditorLibrary_Mod_Folder (), plan.Id) : 0;
	if (version > 0) {
		char number[32];
		::sprintf (number, "%d", version);
		error = "This mod already has version " + std::string (number) + " of this package. library_update_plan shows what version ";
		::sprintf (number, "%d", plan.Version);
		error += std::string (number) + " would change, also when some of it was deleted; Tools > Asset Library > Updates does the same.";
	}
	return version == 0;
}


bool
EditorLibrary_Can_Install (const AssetLibrary::PlanStruct &plan, std::string &error)
{
	return Not_Yet_Here (plan, error);
}


bool
EditorLibrary_Import (const AssetLibrary::PlanStruct &plan, const AssetLibrary::FetchStruct &fetch, AJson &result, std::string &error)
{
	return Import (plan, fetch, std::vector<std::string> (), result, error);
}



static std::string
Make_Code (void)
{
	unsigned char bytes[8];
	std::string code;
	if (::BCryptGenRandom (NULL, bytes, sizeof (bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0) {
		for (int index = 0; index < (int)sizeof (bytes); index ++) {
			char number[4];
			::sprintf (number, "%02x", bytes[index]);
			code += number;
		}
	}
	return code;
}


static AssetLibrary::PlanStruct	AskedPlan;
static std::string					AskedCode;
static ULONGLONG						AskedEnds	= 0;


static bool
Starts_With (const std::string &text, const char *start, std::string &rest)
{
	size_t length = ::strlen (start);
	if (text.size () < length || ::_strnicmp (text.c_str (), start, length) != 0) {
		return false;
	}
	rest = text.substr (length);
	return true;
}


static bool
Whole_Number (const std::string &text, int &number)
{
	if (text.empty () || text.size () > 9 || text.find_first_not_of ("0123456789") != std::string::npos) {
		return false;
	}
	number = ::atoi (text.c_str ());
	return true;
}


static bool
Install_Command (const std::vector<std::string> &tokens, AJson &result, std::string &error)
{
	std::string id = (tokens.size () > 1) ? tokens[1] : std::string ();
	std::string confirm;
	std::vector<std::string> names;
	int version = 0;
	for (size_t index = 2; index < tokens.size (); index ++) {
		std::string rest;
		if (Starts_With (tokens[index], "version=", rest) && Whole_Number (rest, version)) {
			continue;
		} else if (Starts_With (tokens[index], "confirm=", rest)) {
			confirm = rest;
		} else if (Starts_With (tokens[index], "file=", rest)) {
			names.push_back (rest);
		} else {
			error = "unknown option " + tokens[index];
			return false;
		}
	}

	AssetLibrary::SettingsStruct settings;
	AssetLibrary::Load_Settings (settings);
	if (!settings.Enabled) {
		error = AssetLibrary::OFF_TEXT;
		return false;
	}
	if (id.empty () || version < 1) {
		error = "usage: library-install <id> version=<n> [file=<name>...] [confirm=<code>]";
		return false;
	}

	if (confirm.empty ()) {
		AssetLibrary::PlanStruct plan;
		AskedCode.clear ();
		if (!AssetLibrary::Plan (id, version, plan, error) || !Not_Yet_Here (plan, error)) {
			return false;
		}
		AskedCode = Make_Code ();
		if (AskedCode.empty ()) {
			error = "Windows gave no random number for the code";
			return false;
		}
		AskedPlan = plan;
		AskedEnds = ::GetTickCount64 () + 10 * 60 * 1000;
		result = AJson::Make_Object ();
		result.Set ("needs_a_yes", AJson::Make_Bool (true));
		result.Set ("question", AJson::Make_String ("Install this package from the online library into the mod?\n\n" + plan.Question () + EditorLibraryShare_Question ()));
		result.Set ("confirm", AJson::Make_String (AskedCode));
		return true;
	}

	if (AskedCode.empty () || confirm != AskedCode || id != AskedPlan.Id || version != AskedPlan.Version || ::GetTickCount64 () > AskedEnds) {
		error = "that code is not for this package, or it is too old; start again without confirm";
		return false;
	}
	AskedCode.clear ();
	AssetLibrary::PlanStruct plan = AskedPlan;
	AssetLibrary::FetchStruct fetch;
	return AssetLibrary::Fetch (plan, fetch, error) && Import (plan, fetch, names, result, error);
}


static std::string	AskedUpdate;
static std::string	AskedUpdateCode;
static ULONGLONG		AskedUpdateEnds	= 0;


static bool
Update_Command (const std::vector<std::string> &tokens, bool undo, AJson &result, std::string &error)
{
	AssetLibrary::SettingsStruct settings;
	AssetLibrary::Load_Settings (settings);
	if (!settings.Enabled && !undo) {
		error = AssetLibrary::OFF_TEXT;
		return false;
	}
	std::string plan;
	std::string confirm;
	std::vector<std::string> take;
	std::vector<std::string> keep;
	bool rest_keep = false;
	std::string line;
	for (size_t index = 1; index < tokens.size (); index ++) {
		std::string rest;
		if (Starts_With (tokens[index], "confirm=", rest)) {
			confirm = rest;
			continue;
		} else if (undo) {
			error = "usage: library-update-undo [confirm=<code>]";
			return false;
		} else if (Starts_With (tokens[index], "take=", rest)) {
			take.push_back (rest);
		} else if (Starts_With (tokens[index], "keep=", rest)) {
			keep.push_back (rest);
		} else if (tokens[index] == "rest=keep") {
			rest_keep = true;
		} else if (index == 1) {
			plan = tokens[index];
		} else {
			error = "unknown option " + tokens[index];
			return false;
		}
		line += " " + tokens[index];
	}
	line = undo ? "undo" : line;
	if (!undo && plan.empty ()) {
		error = "usage: library-update-apply <plan> [take=<item>...] [keep=<item>...] [rest=keep] [confirm=<code>]";
		return false;
	}
	bool sure = !confirm.empty ();
	if (sure && (AskedUpdateCode.empty () || confirm != AskedUpdateCode || line != AskedUpdate || ::GetTickCount64 () > AskedUpdateEnds)) {
		error = "that code is not for this, or it is too old; start again without confirm";
		return false;
	}
	AskedUpdateCode.clear ();
	std::string question;
	bool ok = undo ? EditorLibraryUpdate_Undo (sure, question, result, error) :
		EditorLibraryUpdate_Apply (plan, take, keep, rest_keep, sure, question, result, error);
	if (!ok || sure || question.empty ()) {
		return ok;
	}
	AskedUpdate = line;
	AskedUpdateCode = Make_Code ();
	AskedUpdateEnds = ::GetTickCount64 () + 10 * 60 * 1000;
	if (AskedUpdateCode.empty ()) {
		error = "Windows gave no random number for the code";
		return false;
	}
	result = AJson::Make_Object ();
	result.Set ("needs_a_yes", AJson::Make_Bool (true));
	result.Set ("question", AJson::Make_String ((undo ? "" : "Update this package in the mod?\n\n") + question));
	result.Set ("confirm", AJson::Make_String (AskedUpdateCode));
	return true;
}


bool
EditorLibrary_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	std::string command = tokens.empty () ? std::string () : tokens[0];
	for (size_t index = 0; index < command.size (); index ++) {
		command[index] = (char)::tolower (command[index]);
	}
	handled = (command.compare (0, 8, "library-") == 0);
	if (!handled) {
		return false;
	}

	AJson answer;
	std::string why;
	bool ok = false;
	std::string rest;
	if (command == "library-status") {
		ok = AssetLibrary::Status (answer, why);
	} else if (command == "library-find-presets") {
		std::string query;
		AJson class_id;
		int page = 1;
		int number = 0;
		bool stock = false;
		for (size_t index = 1; index < tokens.size (); index ++) {
			if (Starts_With (tokens[index], "q=", rest)) {
				query = Ansi_To_Utf8 (rest);
			} else if (Starts_With (tokens[index], "class=", rest) && Whole_Number (rest, number)) {
				class_id = AJson::Make_Number (number);
			} else if (Starts_With (tokens[index], "page=", rest) && Whole_Number (rest, number)) {
				page = number;
			} else if (Starts_With (tokens[index], "source=", rest) && (rest == "game" || rest == "library")) {
				stock = (rest == "game");
			} else {
				error = "usage: library-find-presets [q=<words>] [class=<n>] [page=<n>] [source=game]";
				return false;
			}
		}
		ok = AssetLibrary::Find_Presets (query, class_id.Is_Number () ? &class_id : NULL, page, stock, answer, why);
	} else if (command == "library-find-packages") {
		std::string query;
		std::string type;
		int page = 1;
		int number = 0;
		for (size_t index = 1; index < tokens.size (); index ++) {
			if (Starts_With (tokens[index], "q=", rest)) {
				query = Ansi_To_Utf8 (rest);
			} else if (Starts_With (tokens[index], "type=", rest)) {
				type = Ansi_To_Utf8 (rest);
			} else if (Starts_With (tokens[index], "page=", rest) && Whole_Number (rest, number)) {
				page = number;
			} else {
				error = "usage: library-find-packages [q=<words>] [type=<type>] [page=<n>]";
				return false;
			}
		}
		ok = AssetLibrary::Find_Packages (query, type, page, answer, why);
	} else if (command == "library-resolve") {
		std::vector<std::string> files;
		std::vector<std::string> presets;
		for (size_t index = 1; index < tokens.size (); index ++) {
			if (Starts_With (tokens[index], "file=", rest)) {
				files.push_back (Ansi_To_Utf8 (rest));
			} else if (Starts_With (tokens[index], "preset=", rest)) {
				presets.push_back (Ansi_To_Utf8 (rest));
			} else {
				error = "usage: library-resolve [file=<name>...] [preset=<name>...]";
				return false;
			}
		}
		ok = AssetLibrary::Resolve (files, presets, answer, why);
	} else if (command == "library-package") {
		ok = AssetLibrary::Package ((tokens.size () > 1) ? tokens[1] : std::string (), answer, why);
		Shorten_List (answer, "files", 300);
		Shorten_List (answer, "presets", 300);
	} else if (command == "library-install") {
		ok = Install_Command (tokens, answer, why);
	} else if (command == "library-connect") {
		AssetLibrary::ConnectStruct connect;
		ok = AssetLibrary::Connect_Step (tokens.size () > 1 && ::_stricmp (tokens[1].c_str (), "again") == 0, connect, why);
		answer = Connect_Json (connect);
	} else if (command == "library-find-files" || command == "library-find-textures") {
		bool textures = (command == "library-find-textures");
		std::string name;
		std::string sha256;
		std::string kind;
		int page = 1;
		int number = 0;
		for (size_t index = 1; index < tokens.size (); index ++) {
			if (Starts_With (tokens[index], "name=", rest)) {
				name = Ansi_To_Utf8 (rest);
			} else if (Starts_With (tokens[index], "sha256=", rest)) {
				sha256 = Ansi_To_Utf8 (rest);
			} else if (!textures && Starts_With (tokens[index], "kind=", rest)) {
				kind = Ansi_To_Utf8 (rest);
			} else if (Starts_With (tokens[index], "page=", rest) && Whole_Number (rest, number)) {
				page = number;
			} else {
				error = "usage: " + command + " [name=<file>] [sha256=<hex>]" + (textures ? "" : " [kind=<kind>]") + " [page=<n>]";
				return false;
			}
		}
		ok = AssetLibrary::Find_Files (name, sha256, kind, textures, page, answer, why);
	} else if (command == "library-check-files") {
		ok = AssetLibrary::Check_Files (std::vector<std::string> (tokens.begin () + 1, tokens.end ()), answer, why);
		Shorten_List (answer, "files", 300);
	} else if (command == "library-updates") {
		ok = AssetLibrary::Updates (EditorLibrary_Mod_Folder (), answer, why);
	} else if (command == "library-update-plan") {
		LibraryUpdateFetchStruct fetch;
		if (tokens.size () != 2) {
			error = "usage: library-update-plan <id>";
			return false;
		}
		ok = EditorLibraryUpdate_Fetch (tokens[1], fetch, why) && EditorLibraryUpdate_Plan (fetch, answer, why);
	} else if (command == "library-update-apply" || command == "library-update-undo") {
		ok = Update_Command (tokens, command == "library-update-undo", answer, why);
	} else if (command == "library-my-uploads") {
		ok = AssetLibrary::My_Uploads (answer, why);
	} else if (command == "library-disconnect") {
		ok = Disconnect_Json (answer, why, NULL);
	} else {
		error = "unknown command " + tokens[0] + " (library-status, library-find-packages, library-find-presets, library-find-files, library-find-textures, "
			"library-check-files, library-resolve, library-package, library-install, library-updates, library-update-plan, library-update-apply, library-update-undo, library-my-uploads, library-connect, library-disconnect)";
		return false;
	}
	if (!ok) {
		error = Utf8_To_Ansi (why);
		return false;
	}
	result = AssetLibrary::Ascii_Json (answer);
	return true;
}


enum INSTALL_STAGE
{
	INSTALL_NONE = 0,
	INSTALL_ASK,
	INSTALL_FETCH,
	INSTALL_IMPORT,
	UPDATE_PLAN,
	UPDATE_APPLY,
	UPDATE_UNDO
};

static INSTALL_STAGE					InstallStage	= INSTALL_NONE;
static AssetLibrary::PlanStruct	InstallPlan;
static AssetLibrary::FetchStruct	InstallFetch;
static std::vector<std::string>	InstallNames;
static LibraryUpdateFetchStruct	UpdateFetch;
static std::string					UpdatePlan;
static std::vector<std::string>	UpdateTake;
static std::vector<std::string>	UpdateKeep;
static bool								UpdateRestKeep	= false;


bool
EditorLibrary_Is_Tool (const std::string &name)
{
	return name == "library_status" || name == "library_find_packages" || name == "library_find_presets" || name == "library_resolve" || name == "library_package" ||
		name == "library_install" || name == "library_connect" || name == "library_disconnect" || name == "library_find_files" ||
		name == "library_find_textures" || name == "library_check_files" || name == "library_updates" || name == "library_my_uploads" ||
		name == "library_update_plan" || name == "library_update_apply" || name == "library_update_undo";
}


bool
EditorLibrary_Is_Command (const std::string &line)
{
	size_t start = line.find_first_not_of (" \t\"");
	return start != std::string::npos && ::_strnicmp (line.c_str () + start, "library-", 8) == 0;
}


static std::vector<std::string>
Names_Of (const AJson &args, const char *key)
{
	std::vector<std::string> names;
	const AJson *list = args.Get (key);
	for (size_t index = 0; list != NULL && list->Is_Array () && index < list->Items.size (); index ++) {
		if (list->Items[index].Is_String ()) {
			names.push_back (list->Items[index].String);
		}
	}
	return names;
}


bool
EditorLibrary_Worker_Step (const AssistantToolCall &call, const volatile long &stop, bool first, AssistantToolResult &result)
{
	const AJson &args = call.Arguments;
	AJson answer;
	std::string error;
	bool ok = false;

	if (first) {
		InstallStage = INSTALL_NONE;
		result.CallId = call.Id;
	} else if (InstallStage != INSTALL_FETCH) {
		return false;
	}

	if (call.Name == "library_status") {
		ok = AssetLibrary::Status (answer, error, &stop);
	} else if (call.Name == "library_find_packages") {
		ok = AssetLibrary::Find_Packages (args.Get_String ("q"), args.Get_String ("type"), (int)args.Get_Number ("page", 1), answer, error, &stop);
	} else if (call.Name == "library_find_presets") {
		ok = AssetLibrary::Find_Presets (args.Get_String ("q"), args.Get ("class_id"), (int)args.Get_Number ("page", 1),
			args.Get_String ("source") == "game", answer, error, &stop);
	} else if (call.Name == "library_find_files" || call.Name == "library_find_textures") {
		ok = AssetLibrary::Find_Files (args.Get_String ("name"), args.Get_String ("sha256"), args.Get_String ("kind"),
			call.Name == "library_find_textures", (int)args.Get_Number ("page", 1), answer, error, &stop);
	} else if (call.Name == "library_check_files") {
		std::vector<std::string> paths = Names_Of (args, "paths");
		for (size_t index = 0; index < paths.size (); index ++) {
			paths[index] = Utf8_To_Ansi (paths[index]);
		}
		ok = AssetLibrary::Check_Files (paths, answer, error, &stop);
		Shorten_List (answer, "files", 300);
	} else if (call.Name == "library_updates") {
		ok = AssetLibrary::Updates (EditorLibrary_Mod_Folder (), answer, error, &stop);
	} else if (call.Name == "library_my_uploads") {
		ok = AssetLibrary::My_Uploads (answer, error, &stop);
	} else if (call.Name == "library_disconnect") {
		ok = Disconnect_Json (answer, error, &stop);
	} else if (call.Name == "library_resolve") {
		ok = AssetLibrary::Resolve (Names_Of (args, "files"), Names_Of (args, "presets"), answer, error, &stop);
	} else if (call.Name == "library_package") {
		ok = AssetLibrary::Package (args.Get_String ("id"), answer, error, &stop);
		Shorten_List (answer, "files", 300);
		Shorten_List (answer, "presets", 300);
	} else if (call.Name == "library_connect") {
		AssetLibrary::ConnectStruct connect;
		ok = AssetLibrary::Connect_Step (args.Get_Bool ("again"), connect, error, &stop);
		answer = Connect_Json (connect);
	} else if (call.Name == "library_update_plan") {
		if (EditorLibraryUpdate_Fetch (args.Get_String ("id"), UpdateFetch, error, &stop)) {
			InstallStage = UPDATE_PLAN;
			return true;
		}
	} else if (call.Name == "library_update_apply") {
		AssetLibrary::SettingsStruct settings;
		AssetLibrary::Load_Settings (settings);
		if (settings.Enabled) {
			UpdatePlan = args.Get_String ("plan");
			UpdateTake = Names_Of (args, "take");
			UpdateKeep = Names_Of (args, "keep");
			UpdateRestKeep = args.Get_Bool ("rest_keep");
			InstallStage = UPDATE_APPLY;
			return true;
		}
		error = AssetLibrary::OFF_TEXT;
	} else if (call.Name == "library_update_undo") {
		InstallStage = UPDATE_UNDO;
		return true;
	} else if (first) {
		InstallNames = Names_Of (args, "files");
		if (AssetLibrary::Plan (args.Get_String ("id"), (int)args.Get_Number ("version"), InstallPlan, error, &stop) && Not_Yet_Here (InstallPlan, error)) {
			InstallStage = INSTALL_ASK;
			return true;
		}
	} else {
		InstallStage = INSTALL_NONE;
		if (AssetLibrary::Fetch (InstallPlan, InstallFetch, error, &stop)) {
			InstallStage = INSTALL_IMPORT;
			return true;
		}
	}

	result.IsError = !ok;
	result.Text = ok ? answer.Dump () : error;
	return false;
}


bool
EditorLibrary_Editor_Step (bool (*ask) (const std::string &question), std::string &result, std::string &error)
{
	INSTALL_STAGE stage = InstallStage;
	InstallStage = INSTALL_NONE;
	if (stage == INSTALL_ASK) {
		InstallStage = stage;
		bool yes = ask ("The assistant wants to install this package from the online library into the mod:\n\n" + InstallPlan.Question () + EditorLibraryShare_Question () + "\n\nAllow it?");
		InstallStage = INSTALL_NONE;
		if (!yes) {
			error = "the user said no to this; ask them what they want instead";
			return false;
		}
		InstallStage = INSTALL_FETCH;
		return true;
	}
	if (stage == INSTALL_IMPORT) {
		AJson answer;
		if (!Import (InstallPlan, InstallFetch, InstallNames, answer, error)) {
			return false;
		}
		result = answer.Dump ();
		return true;
	}
	if (stage == UPDATE_PLAN) {
		AJson answer;
		if (!EditorLibraryUpdate_Plan (UpdateFetch, answer, error)) {
			return false;
		}
		result = answer.Dump ();
		return true;
	}
	if (stage == UPDATE_APPLY || stage == UPDATE_UNDO) {
		AJson answer;
		for (int sure = 0; sure < 2; sure ++) {
			std::string question;
			bool ok = (stage == UPDATE_UNDO) ? EditorLibraryUpdate_Undo (sure != 0, question, answer, error) :
				EditorLibraryUpdate_Apply (UpdatePlan, UpdateTake, UpdateKeep, UpdateRestKeep, sure != 0, question, answer, error);
			if (!ok) {
				return false;
			}
			if (sure != 0 || question.empty ()) {
				break;
			}
			InstallStage = stage;
			bool yes = ask (((stage == UPDATE_UNDO) ? "" : "The assistant wants to update this package in the mod:\n\n") + question + "\n\nAllow it?");
			InstallStage = INSTALL_NONE;
			if (!yes) {
				error = "the user said no to this; ask them what they want instead";
				return false;
			}
		}
		result = answer.Dump ();
		return true;
	}
	error = "there is no package to install";
	return false;
}


class LibraryDialogClass : public CDialog
{
public:
	LibraryDialogClass (CWnd *parent) : CDialog (IDD_ASSET_LIBRARY, parent) {}

protected:
	enum { TIMER_CONNECT = 1 };

	void Say (const char *text)
	{
		SetDlgItemText (IDC_LIB_STATUS, text);
	}

	void Complain (const std::string &text)
	{
		MessageBox (text.c_str (), "Asset Library", MB_OK | (::Is_Hidden_Run () ? MB_ICONQUESTION : MB_ICONEXCLAMATION));
	}

	void Show_State (void)
	{
		AssetLibrary::SettingsStruct settings;
		AssetLibrary::Load_Settings (settings);
		bool connected = AssetLibrary::Is_Connected (settings.Address);
		Say (!settings.Enabled ? "Off. The editor contacts no library." :
			connected ? "On. This editor is connected to the library." :
			"On, not connected. Looking things up in a public library works without connecting.");
		GetDlgItem (IDC_LIB_DISCONNECT)->EnableWindow (connected);
	}

	bool Apply (void)
	{
		CString address;
		GetDlgItemText (IDC_LIB_ADDRESS, address);
		std::string error;
		CWaitCursor wait_cursor;
		if (!AssetLibrary::Change_Settings (IsDlgButtonChecked (IDC_LIB_ENABLED) == BST_CHECKED, (LPCTSTR)address, error)) {
			Complain ("Nothing was changed: " + error);
			return false;
		}
		AssetLibrary::SettingsStruct settings;
		AssetLibrary::Load_Settings (settings);
		SetDlgItemText (IDC_LIB_ADDRESS, settings.Address.c_str ());
		return true;
	}

	void Connect (void)
	{
		KillTimer (TIMER_CONNECT);
		if (IsDlgButtonChecked (IDC_LIB_ENABLED) != BST_CHECKED) {
			Complain ("Tick \"Use an online asset library\" first.");
			return ;
		}
		if (!Apply ()) {
			return ;
		}
		AssetLibrary::ConnectStruct connect;
		std::string error;
		bool ok = false;
		{
			CWaitCursor wait_cursor;
			ok = AssetLibrary::Connect_Step (true, connect, error);
		}
		if (!ok) {
			Show_State ();
			Complain (error);
			return ;
		}
		Say (("Waiting for you to allow the code " + connect.UserCode + " at " + connect.Url).c_str ());
		std::string question = "Your code is " + connect.UserCode + "\n\nSign in to the library, check that it shows the same code, and allow it.\n\nOpen this page in your browser?\n" + connect.Url;
		if (MessageBox (question.c_str (), "Asset Library", MB_YESNO | MB_ICONQUESTION) == IDYES) {
			::ShellExecuteA (m_hWnd, "open", connect.Url.c_str (), NULL, NULL, SW_SHOWNORMAL);
		}
		SetTimer (TIMER_CONNECT, connect.Interval * 1000, NULL);
	}

	void Search (void)
	{
		if (IsDlgButtonChecked (IDC_LIB_ENABLED) != BST_CHECKED) {
			Complain ("Tick \"Use an online asset library\" first.");
			return ;
		}
		if (Apply ()) {
			Show_State ();
			EditorLibrarySearch_Show (this);
		}
	}

	void Ask_Again (void)
	{
		KillTimer (TIMER_CONNECT);
		AssetLibrary::ConnectStruct connect;
		std::string error;
		if (!AssetLibrary::Connect_Step (false, connect, error)) {
			Show_State ();
			Complain (error);
			return ;
		}
		if (connect.State == "waiting" || connect.State == "code") {
			SetTimer (TIMER_CONNECT, connect.Interval * 1000, NULL);
			return ;
		}
		Show_State ();
		if (connect.State == "denied") {
			Say ("Not connected: you did not allow the code.");
		} else if (connect.State == "expired") {
			Say ("Not connected: the code is too old. Click Connect for a new one.");
		}
	}

	virtual BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		AssetLibrary::SettingsStruct settings;
		AssetLibrary::Load_Settings (settings);
		CheckDlgButton (IDC_LIB_ENABLED, settings.Enabled ? BST_CHECKED : BST_UNCHECKED);
		SetDlgItemText (IDC_LIB_ADDRESS, settings.Address.c_str ());
		Show_State ();
		return TRUE;
	}

	virtual BOOL OnCommand (WPARAM wparam, LPARAM lparam)
	{
		if (HIWORD (wparam) == BN_CLICKED) {
			switch (LOWORD (wparam)) {
				case IDC_LIB_DEFAULT:
					SetDlgItemText (IDC_LIB_ADDRESS, AssetLibrary::DEFAULT_ADDRESS);
					return TRUE;

				case IDC_LIB_SEARCH:
					Search ();
					return TRUE;

				case IDC_LIB_UPDATES:
					EditorLibraryUpdate_Show (this);
					return TRUE;

				case IDC_LIB_CONNECT:
					Connect ();
					return TRUE;

				case IDC_LIB_DISCONNECT:
				{
					std::string note;
					std::string error;
					KillTimer (TIMER_CONNECT);
					{
						CWaitCursor wait_cursor;
						note = AssetLibrary::Disconnect (note, error) ? note : error;
					}
					Show_State ();
					Say (note.c_str ());
					return TRUE;
				}
			}
		}
		return CDialog::OnCommand (wparam, lparam);
	}

	virtual LRESULT WindowProc (UINT message, WPARAM wparam, LPARAM lparam)
	{
		if (message == WM_TIMER && wparam == TIMER_CONNECT) {
			Ask_Again ();
			return 0;
		}
		return CDialog::WindowProc (message, wparam, lparam);
	}

	virtual void OnOK (void)
	{
		KillTimer (TIMER_CONNECT);
		if (Apply ()) {
			CDialog::OnOK ();
		}
		return ;
	}
};


void
EditorLibrary_Show_Settings (void)
{
	LibraryDialogClass dialog (::AfxGetMainWnd ());
	dialog.DoModal ();
	return ;
}
