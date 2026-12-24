// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "EditorLibraryShare.h"
#include "LibraryUpdate.h"
#include "EditorLibrary.h"
#include "AssistantNet.h"
#include "editorcollab.h"
#include "editorlevelcheck.h"
#include "preset.h"
#include "presetmgr.h"
#include "utils.h"
#include "resource.h"
#include <algorithm>
#include <map>
#include <set>
#include <stdio.h>

bool	EditorPresetFiles_Write (const std::string &path, const std::string &data, std::string &error);

using namespace AssistantNet;
using namespace LibraryUpdate;

namespace
{

const char * const	NOTE_FOLDER			= "LibrarySession\\";
const char * const	NOTE_FORMAT			= "renegade-library-session";
const size_t			MAX_NOTE				= 16 * 1024 * 1024;
const unsigned			SETTLE_TIME			= 15000;
const unsigned			SEND_TIME			= 30000;
const DWORD				CLAIM_TIME			= 3 * 60 * 1000;

struct ClaimStruct
{
	std::string		Who;
	DWORD				Since;
};

std::map<std::string, ClaimStruct>	Claims;


std::string
Mod_Path (const std::string &path)
{
	std::string base = EditorLibrary_Mod_Folder ();
	while (!base.empty () && base[base.size () - 1] == '\\') {
		base.erase (base.size () - 1);
	}
	return path.empty () ? base : base + "\\" + path;
}

std::string
Lower (std::string text)
{
	for (size_t index = 0; index < text.size (); index ++) {
		text[index] = (char)::tolower ((unsigned char)text[index]);
	}
	return text;
}

std::string
Number_Text (unsigned number)
{
	char text[32];
	::sprintf (text, "%u", number);
	return text;
}

bool
Read_Note (const std::string &path, std::string &text)
{
	text.erase ();
	FILE *file = ::fopen (Mod_Path (path).c_str (), "rb");
	if (file == NULL) {
		return false;
	}
	std::vector<char> buffer (65536);
	size_t size = 0;
	while (text.size () < MAX_NOTE && (size = ::fread (&buffer[0], 1, buffer.size (), file)) > 0) {
		text.append (&buffer[0], size);
	}
	::fclose (file);
	return true;
}

bool
Parse_Note (const std::string &text, AJson &json)
{
	std::string why;
	return AJson::Parse (text, json, why) && json.Get_String ("format") == NOTE_FORMAT && json.Get_Number ("version") == 1;
}

std::string
Note_Path (const std::string &library, const std::string &id)
{
	std::string name;
	unsigned sum = 2166136261u;
	std::string all = library + "\n" + id;
	for (size_t index = 0; index < all.size (); index ++) {
		sum = (sum ^ (unsigned char)all[index]) * 16777619u;
	}
	for (size_t index = 0; index < id.size () && index < 60; index ++) {
		unsigned char letter = (unsigned char)id[index];
		name += (letter < 128 && ::isalnum (letter)) ? (char)letter : '-';
	}
	char number[16];
	::sprintf (number, "-%08x.ini", sum);
	return NOTE_FOLDER + name + number;
}

std::string
Note_Text (const PackageStruct *package, const char *what, bool busy)
{
	AJson json = AJson::Make_Object ();
	json.Set ("format", AJson::Make_String (NOTE_FORMAT));
	json.Set ("version", AJson::Make_Number (1));
	json.Set ("about", AJson::Make_String ("What a shared session has from the asset library. The Level Editor makes this file and deletes it after the session."));
	json.Set ("by", AJson::Make_String (Ansi_To_Utf8 (EditorCollabClass::Get_User_Name ())));
	json.Set ("what", AJson::Make_String (what));
	if (busy) {
		GUID guid;
		::CoCreateGuid (&guid);
		char text[40];
		::sprintf (text, "%08lx%04x%04x", guid.Data1, guid.Data2, guid.Data3);
		json.Set ("busy", AJson::Make_String (text));
	}
	if (package != NULL) {
		json.Set ("package", Package_Json (*package));
	}
	return json.Dump ();
}

bool
Is_Safe (const PackageStruct &package)
{
	for (size_t index = 0; index < package.Items.size (); index ++) {
		const RecordItemStruct &item = package.Items[index];
		if (item.Kind == KIND_FILE && (item.Name.find ("..") != std::string::npos || item.Name.find_first_of (":/*?\"<>|") != std::string::npos ||
			item.Name[0] == '\\' || item.Name[0] == '.'))
		{
			return false;
		}
	}
	return true;
}

void
Say (const std::string &utf8)
{
	::Output_Message (("Shared session: " + Utf8_To_Ansi (utf8) + "\r\n").c_str ());
	return ;
}

std::string
Twins (const PackageStruct &package)
{
	std::map<std::string, uint32> names;
	for (size_t index = 0; index < package.Items.size (); index ++) {
		if (package.Items[index].Kind == KIND_PRESET && !package.Items[index].Gone) {
			names[Lower (package.Items[index].Name)] = package.Items[index].Id;
		}
	}
	std::string text;
	int count = 0;
	for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
		std::map<std::string, uint32>::iterator item = names.find (Lower (preset->Get_Name ()));
		if (item != names.end () && item->second != preset->Get_ID () && PresetMgrClass::Find_Preset (item->second) != NULL && ++ count <= 3) {
			text += (text.empty () ? "" : ", ") + Ansi_To_Utf8 (preset->Get_Name ()) + " (number " + Number_Text (preset->Get_ID ()) + ")";
		}
	}
	return (count > 3) ? text + " and " + Number_Text (count - 3) + " more" : text;
}

void
Take_One (const std::string &path, std::vector<PackageStruct> &packages, bool &changed, bool quiet)
{
	std::string text;
	if (!Read_Note (path, text)) {

		Claims.erase (Lower (path));
		for (size_t index = 0; index < packages.size (); index ++) {
			if (Lower (Note_Path (packages[index].Library, packages[index].Id)) == Lower (path)) {
				if (!quiet) {
					Say ("the library package \"" + packages[index].Name + "\" was taken out again.");
				}
				packages.erase (packages.begin () + index);
				changed = true;
				break;
			}
		}
		return ;
	}
	AJson json;
	if (!Parse_Note (text, json)) {
		return ;
	}
	std::string who = Utf8_To_Ansi (json.Get_String ("by")).substr (0, 40);
	if (json.Has ("busy")) {
		ClaimStruct claim;
		claim.Who = who;
		claim.Since = ::GetTickCount ();
		Claims[Lower (path)] = claim;
	} else {
		Claims.erase (Lower (path));
	}
	const AJson *entry = json.Get ("package");
	PackageStruct package;
	if ((json.Has ("busy") && !quiet) || entry == NULL || !Package_From_Json (*entry, package) || !Is_Safe (package) ||
		Lower (Note_Path (package.Library, package.Id)) != Lower (path))
	{
		return ;
	}

	PackageStruct *there = Find_Package (packages, package.Library, package.Id);
	int before = (there != NULL) ? there->Version : 0;
	for (size_t index = 0; there != NULL && index < package.Items.size (); index ++) {
		RecordItemStruct &item = package.Items[index];
		RecordItemStruct *old = there->Find (item.Kind, item.Name);
		for (size_t each = 0; old != NULL && each < old->Hashes.size () && item.Hashes.size () < 12; each ++) {
			if (!item.Knows (old->Hashes[each])) {
				item.Hashes.push_back (old->Hashes[each]);
			}
		}
	}
	if (there != NULL && Package_Json (*there).Dump () == Package_Json (package).Dump ()) {
		return ;
	}
	if (there != NULL) {
		*there = package;
	} else {
		packages.push_back (package);
	}
	changed = true;
	if (!quiet || before != package.Version) {
		std::string what = json.Get_String ("what");
		std::string message = quiet ? "it has" : Ansi_To_Utf8 (who) + ((what == "installed" || what == "updated" || what == "put back") ? " " + what : std::string (" changed"));
		Say (message + " the library package \"" + package.Name + "\", now version " + Number_Text (package.Version) +
			". Its presets, files and texts come with the session, also without the library. Save the presets to keep them.");
	}
	std::string twins = Twins (package);
	if (!twins.empty ()) {
		Say ("your mod also has presets of its own with the same names: " + twins + ". They stay, and are not the ones the others use.");
	}
	return ;
}

void
Take (const std::vector<std::string> &paths, bool quiet)
{
	std::vector<PackageStruct> packages;
	std::string error;
	bool changed = false;
	if (!Load_Record (Mod_Path (""), packages, error)) {
		Say (Ansi_To_Utf8 (error) + ". What others install from the library is not noted in your mod.");
		return ;
	}
	for (size_t index = 0; index < paths.size (); index ++) {
		Take_One (paths[index], packages, changed, quiet);
	}
	if (changed && !Save_Record (Mod_Path (""), packages, error)) {
		Say (Ansi_To_Utf8 (error) + ".");
	}
	return ;
}

std::vector<std::string>
All_Notes (void)
{
	std::vector<std::string> paths;
	WIN32_FIND_DATAA found;
	HANDLE find = ::FindFirstFileA (Mod_Path (std::string (NOTE_FOLDER) + "*.ini").c_str (), &found);
	if (find != INVALID_HANDLE_VALUE) {
		do {
			paths.push_back (std::string (NOTE_FOLDER) + found.cFileName);
		} while (::FindNextFileA (find, &found));
		::FindClose (find);
	}
	return paths;
}

std::string
List_Text (const std::vector<std::string> &names)
{
	std::string text;
	for (size_t index = 0; index < names.size () && index < 8; index ++) {
		text += (text.empty () ? "" : ", ") + names[index];
	}
	return (names.size () > 8) ? text + " and " + Number_Text ((unsigned)names.size () - 8) + " more" : text;
}

}


bool
EditorLibraryShare_Is_Allowed (std::string &error)
{
	if (!EditorCollabClass::Is_Joined ()) {
		return true;
	}
	if (!EditorCollabClass::Is_Connected ()) {
		error = "The connection to the shared session is lost, so the others would not get this. Wait until it is back, or leave the session first. Nothing was changed.";
		return false;
	}
	if (!EditorCollabClass::Shares_Texts ()) {
		error = "The server of this shared session is too old to pass on texts, so the others would get only a part of a package. "
			"Leave the session, do it, and start a new session with the level. Nothing was changed.";
		return false;
	}
	return true;
}


std::string
EditorLibraryShare_Question (void)
{
	if (!EditorCollabClass::Is_Joined ()) {
		return std::string ();
	}
	std::vector<std::string> people = EditorCollabClass::Get_People ();
	std::vector<std::string>::iterator me = std::find (people.begin (), people.end (), EditorCollabClass::Get_User_Name ());
	if (me != people.end ()) {
		people.erase (me);
	}
	return "\n\nYou are in the shared session \"" + Ansi_To_Utf8 (EditorCollabClass::Get_Session_Name ()) + "\": " +
		(people.empty () ? std::string ("everybody who joins it") : Ansi_To_Utf8 (List_Text (people)) + ((people.size () == 1) ? " gets this too, and everybody who joins later" : " get this too, and everybody who joins later")) +
		(people.empty () ? " gets this too." : ".");
}


LibraryShareClass::~LibraryShareClass (void)
{
	if (Begun && EditorCollabClass::Is_Joined ()) {
		std::string error;
		if (Before.empty ()) {
			::DeleteFileA (Mod_Path (Path).c_str ());
		} else {
			EditorPresetFiles_Write (Path, Before, error);
		}
		EditorCollabClass::Share_File (Path);
	}
	return ;
}


bool
LibraryShareClass::Begin (const std::string &library, const std::string &id, std::string &error)
{
	if (!EditorCollabClass::Is_Joined ()) {
		return true;
	}
	if (!EditorLibraryShare_Is_Allowed (error)) {
		return false;
	}
	const char *busy = "There are still changes on their way to or from the shared session. Nothing was changed; try again in a moment.";
	if (!EditorCollabClass::Catch_Up (SETTLE_TIME)) {
		error = busy;
		return false;
	}
	Library = library;
	Id = id;
	Path = Note_Path (library, id);
	std::map<std::string, ClaimStruct>::iterator claim = Claims.find (Lower (Path));
	std::vector<std::string> people = EditorCollabClass::Get_People ();
	if (claim != Claims.end () && ::GetTickCount () - claim->second.Since < CLAIM_TIME && std::find (people.begin (), people.end (), claim->second.Who) != people.end ()) {
		error = Ansi_To_Utf8 (claim->second.Who) + " is installing or updating this package in the shared session just now. Nothing was changed; wait until that is done.";
		return false;
	}

	std::vector<PackageStruct> packages;
	std::string why;
	if (!Load_Record (Mod_Path (""), packages, why)) {
		error = Ansi_To_Utf8 (why);
		return false;
	}
	Read_Note (Path, Before);
	std::string mine = Note_Text (Find_Package (packages, library, id), "", true);
	if (!EditorPresetFiles_Write (Path, mine, why)) {
		error = Ansi_To_Utf8 (why) + ". Nothing was changed.";
		return false;
	}
	EditorCollabClass::Share_File (Path);
	bool sent = EditorCollabClass::Catch_Up (SETTLE_TIME);
	std::string now;
	if (Read_Note (Path, now) && now != mine) {
		error = "Somebody else in the shared session started with this package a moment before you. Nothing was changed; wait until that is done.";
		return false;
	}
	Begun = true;
	if (!sent) {
		error = busy;
		return false;
	}
	std::vector<std::string> names;
	EditorCollabClass::Take_Conflicts (names);
	return true;
}


void
LibraryShareClass::Finish (const char *what, const std::vector<uint32> &presets, const std::vector<std::string> &files, AJson &result)
{
	if (!Begun) {
		return ;
	}
	Begun = false;

	std::vector<PackageStruct> packages;
	std::string why;
	Load_Record (Mod_Path (""), packages, why);
	PackageStruct *package = Find_Package (packages, Library, Id);
	std::vector<uint32> all_presets = presets;
	std::vector<uint32> texts;
	std::vector<std::string> all_files = files;
	for (size_t index = 0; package != NULL && index < package->Items.size (); index ++) {
		const RecordItemStruct &item = package->Items[index];
		if (item.Kind == KIND_PRESET) {
			all_presets.push_back (item.Id);
		} else if (item.Kind == KIND_TEXT) {
			texts.push_back (item.Id);
		} else {
			all_files.push_back (item.Name);
		}
	}
	EditorCollabClass::Share_Things (all_presets, all_files, texts);
	bool sent = EditorCollabClass::Catch_Up (SEND_TIME);
	std::vector<std::string> names;
	EditorCollabClass::Take_Conflicts (names);

	if (package != NULL) {
		EditorPresetFiles_Write (Path, Note_Text (package, what, false), why);
	} else {
		::DeleteFileA (Mod_Path (Path).c_str ());
	}
	EditorCollabClass::Share_File (Path);
	sent = EditorCollabClass::Catch_Up (sent ? SETTLE_TIME : 100) && sent;

	AJson answer = AJson::Make_Object ();
	answer.Set ("session", AJson::Make_String (Ansi_To_Utf8 (EditorCollabClass::Get_Session_Name ())));
	answer.Set ("sent", AJson::Make_Bool (sent));
	std::string message = sent ? "The others in the shared session have it too, and so does everybody who joins later. Each of you has to save the presets." :
		"It is not all sent to the shared session yet. That goes on by itself; do not close the editor or leave the session before Session shows it is connected.";
	if (!names.empty ()) {
		AJson list = AJson::Make_Array ();
		for (size_t index = 0; index < names.size () && index < 100; index ++) {
			list.Add (AJson::Make_String (Ansi_To_Utf8 (names[index])));
		}
		answer.Set ("changed_by_others_first", list);
		message += " Somebody else changed these at the same moment, and everybody now has theirs instead of the package's: " + Ansi_To_Utf8 (List_Text (names)) + ".";
	}
	answer.Set ("message", AJson::Make_String (message));
	result.Set ("shared_session", answer);
	return ;
}


bool
EditorLibraryShare_Is_Note (const std::string &path)
{
	std::string folder = Lower (NOTE_FOLDER);
	return Lower (path).compare (0, folder.size (), folder) == 0;
}


void
EditorLibraryShare_Clean (void)
{
	Claims.clear ();
	std::vector<std::string> paths = All_Notes ();
	for (size_t index = 0; index < paths.size (); index ++) {
		std::string text;
		AJson json;
		if (Read_Note (paths[index], text) && Parse_Note (text, json)) {
			::DeleteFileA (Mod_Path (paths[index]).c_str ());
		}
	}
	std::string folder = Mod_Path (NOTE_FOLDER);
	::RemoveDirectoryA (folder.substr (0, folder.size () - 1).c_str ());
	return ;
}


void
EditorLibraryShare_Start (void)
{
	EditorLibraryShare_Clean ();
	std::vector<PackageStruct> packages;
	std::string error;
	bool ok = Load_Record (Mod_Path (""), packages, error);
	for (size_t index = 0; ok && index < packages.size (); index ++) {
		ok = EditorPresetFiles_Write (Note_Path (packages[index].Library, packages[index].Id), Note_Text (&packages[index], "installed", false), error);
	}
	if (!ok) {
		Say (Ansi_To_Utf8 (error) + ". The others will not know which library packages are in this mod.");
	}
	return ;
}


void
EditorLibraryShare_Joined (void)
{
	std::vector<std::string> paths = All_Notes ();
	if (!paths.empty ()) {
		Take (paths, true);
	}
	return ;
}


void
EditorLibraryShare_Take (const std::vector<std::string> &paths)
{
	Take (paths, false);
	return ;
}
