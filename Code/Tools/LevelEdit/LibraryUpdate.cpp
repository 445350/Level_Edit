// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "LibraryUpdate.h"
#include "AssistantNet.h"
#include <algorithm>
#include <set>
#include <stdio.h>

using namespace AssistantNet;


namespace LibraryUpdate
{

const char * const	RECORD_FILE			= "library-packages.json";
static const char *	RECORD_FORMAT		= "renegade-library-packages";
static const size_t	MAX_RECORD			= 64 * 1024 * 1024;
static const size_t	MAX_HASHES			= 12;


static bool
Same_Text (const std::string &a, const std::string &b)
{
	return ::_stricmp (a.c_str (), b.c_str ()) == 0;
}


static std::string
Number_Text (int number)
{
	char text[32];
	::sprintf (text, "%d", number);
	return text;
}


bool
RecordItemStruct::Knows (const std::string &hash) const
{
	return !hash.empty () && std::find (Hashes.begin (), Hashes.end (), hash) != Hashes.end ();
}


void
RecordItemStruct::Installed (const std::string &hash)
{
	if (!hash.empty ()) {
		Hashes.erase (std::remove (Hashes.begin (), Hashes.end (), hash), Hashes.end ());
		Hashes.insert (Hashes.begin (), hash);
		if (Hashes.size () > MAX_HASHES) {
			Hashes.resize (MAX_HASHES);
		}
	}
	return ;
}


RecordItemStruct *
PackageStruct::Find (KIND kind, const std::string &name)
{
	for (size_t index = 0; index < Items.size (); index ++) {
		if (Items[index].Kind == kind && Same_Text (Items[index].Name, name)) {
			return &Items[index];
		}
	}
	return NULL;
}


AJson
Package_Json (const PackageStruct &package)
{
	AJson json = AJson::Make_Object ();
	json.Set ("library", AJson::Make_String (package.Library));
	json.Set ("id", AJson::Make_String (package.Id));
	json.Set ("version", AJson::Make_Number (package.Version));
	json.Set ("name", AJson::Make_String (package.Name));
	json.Set ("sha256", AJson::Make_String (package.Sha256));
	json.Set ("kind", AJson::Make_String (package.IsPresetPackage ? "preset_package" : "files"));
	json.Set ("whole", AJson::Make_Bool (package.Whole));
	json.Set ("installed", AJson::Make_Number (package.Installed));
	static const char *lists[] = { "presets", "files", "texts" };
	for (int kind = KIND_PRESET; kind <= KIND_TEXT; kind ++) {
		AJson list = AJson::Make_Array ();
		for (size_t index = 0; index < package.Items.size (); index ++) {
			const RecordItemStruct &item = package.Items[index];
			if (item.Kind != kind) {
				continue;
			}
			AJson entry = AJson::Make_Object ();
			entry.Set ((kind == KIND_FILE) ? "path" : "name", AJson::Make_String (Ansi_To_Utf8 (item.Name)));
			if (kind != KIND_FILE) {
				entry.Set ("id", AJson::Make_Number (item.Id));
			}
			if (kind == KIND_PRESET) {
				entry.Set ("package_id", AJson::Make_Number (item.PackageId));
				entry.Set ("class_id", AJson::Make_Number (item.ClassId));
			}
			AJson hashes = AJson::Make_Array ();
			for (size_t each = 0; each < item.Hashes.size (); each ++) {
				hashes.Add (AJson::Make_String (item.Hashes[each]));
			}
			entry.Set ("sha256", hashes);
			if (item.Gone) {
				entry.Set ("no_longer_in_package", AJson::Make_Bool (true));
			}
			list.Add (entry);
		}
		json.Set (lists[kind], list);
	}
	return json;
}


bool
Package_From_Json (const AJson &json, PackageStruct &package)
{
	package = PackageStruct ();
	package.Library = json.Get_String ("library");
	package.Id = json.Get_String ("id");
	package.Version = (int)json.Get_Number ("version");
	package.Name = json.Get_String ("name");
	package.Sha256 = json.Get_String ("sha256");
	package.IsPresetPackage = (json.Get_String ("kind") != "files");
	package.Whole = json.Get_Bool ("whole", true);
	package.Installed = json.Get_Number ("installed");
	static const char *lists[] = { "presets", "files", "texts" };
	for (int kind = KIND_PRESET; kind <= KIND_TEXT; kind ++) {
		const AJson *list = json.Get (lists[kind]);
		for (size_t index = 0; list != NULL && list->Is_Array () && index < list->Items.size (); index ++) {
			const AJson &entry = list->Items[index];
			RecordItemStruct item;
			item.Kind = (KIND)kind;
			item.Name = Utf8_To_Ansi (entry.Get_String ((kind == KIND_FILE) ? "path" : "name"));
			item.Id = (unsigned)entry.Get_Number ("id");
			item.PackageId = (unsigned)entry.Get_Number ("package_id");
			item.ClassId = (unsigned)entry.Get_Number ("class_id");
			item.Gone = entry.Get_Bool ("no_longer_in_package");
			const AJson *hashes = entry.Get ("sha256");
			for (size_t each = 0; hashes != NULL && hashes->Is_Array () && each < hashes->Items.size (); each ++) {
				item.Hashes.push_back (hashes->Items[each].String);
			}
			if (item.Name.empty ()) {
				return false;
			}
			package.Items.push_back (item);
		}
	}
	return json.Is_Object () && !package.Id.empty () && !package.Library.empty () && package.Version > 0;
}


bool
Load_Record (const std::string &mod_folder, std::vector<PackageStruct> &packages, std::string &error)
{
	packages.clear ();
	std::string path = mod_folder + "\\" + RECORD_FILE;
	FILE *file = ::fopen (path.c_str (), "rb");
	if (file == NULL) {
		if (::GetFileAttributesA (path.c_str ()) == INVALID_FILE_ATTRIBUTES && (::GetLastError () == ERROR_FILE_NOT_FOUND || ::GetLastError () == ERROR_PATH_NOT_FOUND)) {
			return true;
		}
		error = std::string ("could not read ") + RECORD_FILE + " in the mod";
		return false;
	}
	std::string text;
	std::vector<char> buffer (65536);
	size_t size = 0;
	while (text.size () < MAX_RECORD && (size = ::fread (&buffer[0], 1, buffer.size (), file)) > 0) {
		text.append (&buffer[0], size);
	}
	::fclose (file);

	AJson json;
	std::string why;
	bool ok = AJson::Parse (text, json, why) && json.Get_String ("format") == RECORD_FORMAT;
	if (ok && json.Get_Number ("version") != 1) {
		error = std::string (RECORD_FILE) + " in the mod was made by a newer editor";
		return false;
	}
	const AJson *list = json.Get ("packages");
	ok = ok && list != NULL && list->Is_Array ();
	for (size_t index = 0; ok && index < list->Items.size (); index ++) {
		PackageStruct package;
		ok = Package_From_Json (list->Items[index], package);
		packages.push_back (package);
	}
	if (!ok) {
		packages.clear ();
		error = std::string (RECORD_FILE) + " in the mod is damaged; it says what came from the asset library, so nothing was done. "
			"Put an older copy back, or move it away to start without it";
	}
	return ok;
}


bool
Save_Record (const std::string &mod_folder, const std::vector<PackageStruct> &packages, std::string &error)
{
	AJson json = AJson::Make_Object ();
	json.Set ("format", AJson::Make_String (RECORD_FORMAT));
	json.Set ("version", AJson::Make_Number (1));
	AJson list = AJson::Make_Array ();
	for (size_t index = 0; index < packages.size (); index ++) {
		list.Add (Package_Json (packages[index]));
	}
	json.Set ("packages", list);
	std::string text = json.Dump ();

	std::string path = mod_folder + "\\" + RECORD_FILE;
	std::string fresh = path + ".new";
	FILE *file = ::fopen (fresh.c_str (), "wb");
	bool ok = (file != NULL && ::fwrite (text.data (), 1, text.size (), file) == text.size ());
	if (file != NULL) {
		ok = (::fclose (file) == 0) && ok;
	}
	ok = ok && ::MoveFileExA (fresh.c_str (), path.c_str (), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
	if (!ok) {
		::DeleteFileA (fresh.c_str ());
		error = std::string ("could not write ") + RECORD_FILE + " in the mod";
	}
	return ok;
}


PackageStruct *
Find_Package (std::vector<PackageStruct> &packages, const std::string &library, const std::string &id)
{
	for (size_t index = 0; index < packages.size (); index ++) {
		if (packages[index].Library == library && packages[index].Id == id) {
			return &packages[index];
		}
	}
	return NULL;
}


STATE
Decide (const RecordItemStruct *recorded, const std::string &here, const std::string &fresh)
{
	if (here.empty ()) {
		return (recorded != NULL && recorded->Kind == KIND_PRESET) ? STATE_REMOVED : STATE_ADD;
	}
	if (here == fresh) {
		return STATE_UNCHANGED;
	}
	if (recorded == NULL) {
		return STATE_CLASH;
	}
	if (recorded->Hashes.empty ()) {
		return STATE_MAYBE_CHANGED;
	}
	return recorded->Knows (here) ? STATE_UPDATE : STATE_CHANGED;
}


bool
ItemStruct::Is_Question (void) const
{
	return CanTake && (State == STATE_CHANGED || State == STATE_MAYBE_CHANGED || State == STATE_CLASH || State == STATE_REMOVED);
}


bool
ItemStruct::Is_Written (void) const
{
	return State == STATE_ADD || State == STATE_UPDATE || (Is_Question () && Take);
}


const char *
State_Name (STATE state)
{
	static const char *names[] = { "unchanged", "add", "update", "changed_by_you", "maybe_changed_by_you", "name_clash", "removed_by_you",
		"no_longer_in_package", "cannot" };
	return names[state];
}


const char *
Kind_Name (KIND kind)
{
	static const char *names[] = { "preset", "file", "text" };
	return names[kind];
}


std::string
What_Happens (const ItemStruct &item)
{
	std::string text;
	bool take = item.Is_Question () && item.Take;
	switch (item.State) {
		case STATE_UNCHANGED:		text = "Already the same";		break;
		case STATE_ADD:				text = "Will be added";		break;
		case STATE_UPDATE:			text = "Will be updated";		break;
		case STATE_CHANGED:			text = take ? "You changed it; yours will be replaced" : "You changed it; yours stays";		break;
		case STATE_MAYBE_CHANGED:	text = take ? "Perhaps changed by you; will be replaced" : "Perhaps changed by you; stays as it is";		break;
		case STATE_CLASH:				text = take ? "The mod's own, with the same name; will be replaced" : "The mod's own, with the same name; stays";		break;
		case STATE_REMOVED:			text = take ? "You deleted it; will be added again" : "You deleted it; stays out";		break;
		case STATE_GONE:				text = "No longer in the package; stays in the mod";		break;
		case STATE_BLOCKED:			text = "Cannot be updated";		break;
	}
	if (!item.Note.empty ()) {
		text += " (" + item.Note + ")";
	}
	return text;
}


bool
UpdateStruct::Has_State (STATE state) const
{
	for (size_t index = 0; index < Items.size (); index ++) {
		if (Items[index].State == state) {
			return true;
		}
	}
	return false;
}


bool
UpdateStruct::Is_Nothing (void) const
{
	bool nothing = (From == To);
	for (size_t index = 0; index < Items.size () && nothing; index ++) {
		nothing = !Items[index].Is_Question () && !Items[index].Is_Written () && Items[index].State != STATE_BLOCKED;
	}
	return nothing;
}


static std::string
Count_Text (int count, const char *what)
{
	return Number_Text (count) + " " + what + ((count == 1) ? "" : "s");
}


static std::string
Counts_Of (const std::vector<ItemStruct> &items, STATE state)
{
	std::string text;
	for (int kind = KIND_PRESET; kind <= KIND_TEXT; kind ++) {
		int count = 0;
		for (size_t index = 0; index < items.size (); index ++) {
			count += (items[index].Kind == kind && items[index].State == state) ? 1 : 0;
		}
		if (count > 0) {
			text += (text.empty () ? "" : ", ") + Count_Text (count, Kind_Name ((KIND)kind));
		}
	}
	return text;
}


std::string
UpdateStruct::Summary (void) const
{
	char size[48];
	if (Bytes >= 1024.0 * 1024.0) {
		::sprintf (size, "%.1f MB", Bytes / (1024.0 * 1024.0));
	} else {
		::sprintf (size, "%d KB", (int)((Bytes + 1023) / 1024));
	}
	std::string text = "\"" + Name + "\", " + ((From == To) ? "version " + Number_Text (To) + " again" :
		"from version " + Number_Text (From) + " to version " + Number_Text (To));
	text += "\nAuthor: " + (Author.empty () ? std::string ("not given") : Author) + "\nRights: " + Rights + (Licence.empty () ? "" : " (" + Licence + ")");
	text += std::string ("\nSize: ") + size + "\nFrom: " + Library;
	static const STATE states[] = { STATE_UPDATE, STATE_ADD, STATE_UNCHANGED, STATE_CHANGED, STATE_MAYBE_CHANGED, STATE_CLASH, STATE_REMOVED, STATE_GONE, STATE_BLOCKED };
	static const char *texts[] = { "To update", "To add", "Already the same", "Changed by you", "Perhaps changed by you", "The mod's own with the same name",
		"Deleted by you", "No longer in the package (stay in the mod)", "Cannot be updated" };
	for (int index = 0; index < 9; index ++) {
		std::string counts = Counts_Of (Items, states[index]);
		if (!counts.empty ()) {
			text += std::string ("\n") + texts[index] + ": " + counts;
		}
	}
	return text;
}


static std::string
Names_Text (const std::vector<ItemStruct> &items, bool clashes, bool take)
{
	std::string text;
	int count = 0;
	for (size_t index = 0; index < items.size (); index ++) {
		const ItemStruct &item = items[index];
		bool question = item.Is_Question () || item.State == STATE_CLASH;
		if (question && (item.State == STATE_CLASH) == clashes && (item.Is_Question () && item.Take) == take) {
			if (++ count <= 8) {
				text += (text.empty () ? "" : ", ") + Ansi_To_Utf8 (item.Name);
			}
		}
	}
	return (count > 8) ? text + " and " + Number_Text (count - 8) + " more" : text;
}


std::string
UpdateStruct::Question (void) const
{
	std::string text = Summary ();
	std::string names = Names_Text (Items, false, true);
	if (!names.empty ()) {
		text += "\n\nYour own version is replaced: " + names;
	}
	names = Names_Text (Items, true, true);
	if (!names.empty ()) {
		text += "\n\nNot from this package, but replaced: " + names;
	}
	names = Names_Text (Items, false, false);
	if (!names.empty ()) {
		text += "\n\nYour own version stays: " + names;
	}
	names = Names_Text (Items, true, false);
	if (!names.empty ()) {
		text += "\n\nThe mod's own stays: " + names + ". The package may then not work fully.";
	}
	text += "\n\nA copy of everything that is replaced is kept in the mod's .backups folder, and the update can be undone.";
	return text;
}


AJson
UpdateStruct::To_Json (void) const
{
	AJson json = AJson::Make_Object ();
	json.Set ("plan", AJson::Make_String (Code));
	json.Set ("id", AJson::Make_String (Id));
	json.Set ("name", AJson::Make_String (Name));
	json.Set ("installed_version", AJson::Make_Number (From));
	json.Set ("new_version", AJson::Make_Number (To));
	json.Set ("author", AJson::Make_String (Author));
	json.Set ("rights", AJson::Make_String (Rights));
	json.Set ("licence", AJson::Make_String (Licence));
	json.Set ("bytes", AJson::Make_Number (Bytes));
	json.Set ("library", AJson::Make_String (Library));
	json.Set ("nothing_to_do", AJson::Make_Bool (Is_Nothing ()));
	json.Set ("possible", AJson::Make_Bool (!Has_State (STATE_BLOCKED)));

	AJson list = AJson::Make_Array ();
	AJson questions = AJson::Make_Array ();
	int same = 0;
	for (size_t index = 0; index < Items.size (); index ++) {
		const ItemStruct &item = Items[index];
		if (item.State == STATE_UNCHANGED && ++ same > 100) {
			continue;
		}
		AJson entry = AJson::Make_Object ();
		entry.Set ("item", AJson::Make_String (item.Key));
		entry.Set ("kind", AJson::Make_String (Kind_Name (item.Kind)));
		entry.Set ("name", AJson::Make_String (Ansi_To_Utf8 (item.Name)));
		if (item.Id != 0) {
			entry.Set ("id", AJson::Make_Number (item.Id));
		}
		entry.Set ("state", AJson::Make_String (State_Name (item.State)));
		if (!item.Note.empty ()) {
			entry.Set ("note", AJson::Make_String (Ansi_To_Utf8 (item.Note)));
		}
		if (item.Is_Question ()) {
			entry.Set ("answer_keep_or_take", AJson::Make_Bool (true));
			questions.Add (AJson::Make_String (item.Key));
		}
		list.Add (entry);
	}
	json.Set ("items", list);
	json.Set ("unchanged_in_all", AJson::Make_Number (same));
	json.Set ("needs_an_answer", questions);
	AJson notes = AJson::Make_Array ();
	for (size_t index = 0; index < Notes.size () && index < 50; index ++) {
		notes.Add (AJson::Make_String (Ansi_To_Utf8 (Notes[index])));
	}
	json.Set ("notes", notes);
	return json;
}


bool
Answer (UpdateStruct &update, const std::vector<std::string> &take, const std::vector<std::string> &keep, bool rest_keep, std::string &error)
{
	std::set<std::string> wanted (take.begin (), take.end ());
	std::set<std::string> kept (keep.begin (), keep.end ());
	std::string open;
	for (size_t index = 0; index < update.Items.size (); index ++) {
		ItemStruct &item = update.Items[index];
		bool yes = (wanted.erase (item.Key) != 0);
		bool no = (kept.erase (item.Key) != 0);
		if (yes && no) {
			error = item.Key + " has both answers";
			return false;
		}
		if ((yes || no) && !item.Is_Question ()) {
			error = item.Key + " (" + item.Name + ") is not a question; only items with answer_keep_or_take are";
			return false;
		}
		item.Take = yes;
		if (item.Is_Question () && !yes && !no && !rest_keep) {
			open += (open.empty () ? "" : ", ") + item.Key + " (" + item.Name + ")";
		}
	}
	if (!wanted.empty () || !kept.empty ()) {
		error = "this plan has no item " + (wanted.empty () ? *kept.begin () : *wanted.begin ());
		return false;
	}
	if (!open.empty ()) {
		error = "say for each of these whether to keep what the mod has or take the package's: " + open.substr (0, 1500);
		return false;
	}
	return true;
}


std::string
Changed_Since (const UpdateStruct &then, const UpdateStruct &now)
{
	if (then.From != now.From || then.To != now.To) {
		return "the installed version";
	}
	for (size_t index = 0; index < then.Items.size () && index < now.Items.size (); index ++) {
		const ItemStruct &a = then.Items[index];
		const ItemStruct &b = now.Items[index];
		if (a.Key != b.Key || a.Kind != b.Kind || !Same_Text (a.Name, b.Name) || a.State != b.State || a.Here != b.Here || a.CanTake != b.CanTake || a.Id != b.Id) {
			return a.Name;
		}
	}
	return (then.Items.size () == now.Items.size ()) ? std::string () : std::string ("what came from the package");
}

}
