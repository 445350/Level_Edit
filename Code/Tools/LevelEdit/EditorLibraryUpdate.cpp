// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "EditorLibraryUpdate.h"
#include "LibraryUpdate.h"
#include "EditorLibrary.h"
#include "AssistantNet.h"
#include "editorcollab.h"
#include "EditorLibraryShare.h"
#include "editorcommands.h"
#include "editorpresetcommands.h"
#include "editorpresetpackage.h"
#include "leveledit.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "preset.h"
#include "presetmgr.h"
#include "presetslibform.h"
#include "definition.h"
#include "definitionmgr.h"
#include "chunkio.h"
#include "ramfile.h"
#include "translatedb.h"
#include "translateobj.h"
#include "tdbcategory.h"
#include "stringsmgr.h"
#include "utils.h"
#include "resource.h"
#include <algorithm>
#include <stdio.h>

extern bool Is_Hidden_Run (void);

void	EditorPresetFiles_Show (const std::vector<std::string> &paths, const std::set<std::string> &replaced, int &rebuilt, bool &restart_needed);

using namespace AssistantNet;
using namespace LibraryUpdate;

namespace
{

const char * const	NO_LONGER_THERE = "";


std::string
Lower (std::string text)
{
	for (size_t index = 0; index < text.size (); index ++) {
		text[index] = (char)::tolower ((unsigned char)text[index]);
	}
	return text;
}

bool
Same (const std::string &a, const std::string &b)
{
	return Lower (a) == Lower (b);
}

std::string
File_Part (const std::string &path)
{
	size_t slash = path.find_last_of ('\\');
	return (slash == std::string::npos) ? path : path.substr (slash + 1);
}

std::string
Folder_Part (const std::string &path)
{
	size_t slash = path.find_last_of ('\\');
	return (slash == std::string::npos) ? std::string () : path.substr (0, slash);
}

std::string
Number_Text (int number)
{
	char text[32];
	::sprintf (text, "%d", number);
	return text;
}

std::string
Mod_Path (const std::string &path)
{
	std::string base = EditorLibrary_Mod_Folder ();
	while (!base.empty () && base[base.size () - 1] == '\\') {
		base.erase (base.size () - 1);
	}
	return path.empty () ? base : base + "\\" + path;
}

bool
File_Exists (const std::string &full)
{
	DWORD attributes = ::GetFileAttributesA (full.c_str ());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool
Folder_Exists (const std::string &full)
{
	DWORD attributes = ::GetFileAttributesA (full.c_str ());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool
Make_Folders (const std::string &full, std::vector<std::string> *made)
{
	if (full.empty () || Folder_Exists (full)) {
		return !full.empty ();
	}
	std::string parent = Folder_Part (full);
	if (!parent.empty () && !Folder_Exists (parent) && !Make_Folders (parent, made)) {
		return false;
	}
	if (::CreateDirectoryA (full.c_str (), NULL) == FALSE) {
		return Folder_Exists (full);
	}
	if (made != NULL) {
		made->push_back (full);
	}
	return true;
}

bool
Copy_Over (const std::string &from, const std::string &to)
{
	std::string temp = to + ".new";
	bool ok = ::CopyFileA (from.c_str (), temp.c_str (), FALSE) != FALSE;
	if (ok) {
		::SetFileAttributesA (temp.c_str (), FILE_ATTRIBUTE_NORMAL);
		ok = ::MoveFileExA (temp.c_str (), to.c_str (), MOVEFILE_REPLACE_EXISTING) != FALSE;
	}
	if (!ok) {
		::DeleteFileA (temp.c_str ());
	}
	return ok;
}

bool
Write_Text (const std::string &path, const std::string &text)
{
	std::string temp = path + ".new";
	FILE *file = ::fopen (temp.c_str (), "wb");
	bool ok = (file != NULL && ::fwrite (text.data (), 1, text.size (), file) == text.size ());
	if (file != NULL) {
		ok = (::fclose (file) == 0) && ok;
	}
	return ok && ::MoveFileExA (temp.c_str (), path.c_str (), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

bool
Read_Json (const std::string &path, AJson &json)
{
	std::string text;
	std::string why;
	char buffer[16384];
	size_t size = 0;
	FILE *file = ::fopen (path.c_str (), "rb");
	if (file == NULL) {
		return false;
	}
	while ((size = ::fread (buffer, 1, sizeof (buffer), file)) > 0) {
		text.append (buffer, size);
	}
	::fclose (file);
	return AJson::Parse (text, json, why);
}

bool
Fails_Here (const char *where)
{
	static const char *name = "LEVELEDIT_TEST_FAIL_UPDATE";
	char wanted[32] = { 0 };
	if (!::Is_Hidden_Run () || ::GetEnvironmentVariableA (name, wanted, sizeof (wanted)) == 0) {
		return false;
	}
	if (::strcmp (wanted, where) == 0) {
		::SetEnvironmentVariableA (name, NULL);
		return true;
	}
	return std::string (wanted) == std::string (where) + "!";
}


void
Add_Definition_Bytes (DefinitionClass *definition, std::string &bytes)
{
	static std::vector<unsigned char> _buffer (1024 * 1024);
	for (;;) {
		RAMFileClass file (&_buffer[0], (int)_buffer.size ());
		file.Open (FileClass::WRITE);
		{
			ChunkSaveClass csave (&file);
			csave.Begin_Chunk (definition->Get_Class_ID ());
			definition->Save (csave);
			csave.End_Chunk ();
		}
		file.Close ();
		uint32 size = 0;
		::memcpy (&size, &_buffer[4], 4);
		size = (size & 0x7FFFFFFF) + 8;
		if (size < _buffer.size () || _buffer.size () > 256 * 1024 * 1024) {
			bytes.append ((const char *)&_buffer[0], min ((size_t)size, _buffer.size ()));
			return ;
		}
		_buffer.resize (_buffer.size () * 4);
	}
}

void
Add_Part (std::string &bytes, const std::string &part)
{
	bytes += Number_Text ((int)part.size ()) + ":" + part;
	return ;
}

std::string
Preset_Hash (DefinitionClass *definition, DefinitionClass *physics, uint32 parent_id, const std::string &comments, const STRING_LIST &files)
{
	std::string bytes;
	Add_Definition_Bytes (definition, bytes);
	if (physics != NULL) {
		Add_Definition_Bytes (physics, bytes);
	}
	Add_Part (bytes, Number_Text ((int)parent_id));
	Add_Part (bytes, comments);
	STRING_LIST &list = const_cast<STRING_LIST &> (files);
	for (int index = 0; index < list.Count (); index ++) {
		Add_Part (bytes, (LPCTSTR)list[index]);
	}
	return AssetLibrary::Hash_Of (bytes.data (), bytes.size ());
}

std::string
Preset_Hash (PresetClass *preset)
{
	if (preset == NULL || preset->Get_Definition () == NULL) {
		return std::string ();
	}
	STRING_LIST files;
	preset->Get_Manual_Dependencies (files);
	return Preset_Hash (preset->Get_Definition (), Preset_Physics (preset->Get_Definition ()),
		(preset->Get_Parent () != NULL) ? preset->Get_Parent ()->Get_ID () : 0, (LPCTSTR)preset->Get_Comments (), files);
}


struct TextStruct
{
	TextStruct (void) : Id (0), Exists (false), SoundId (0) {}

	int			Id;
	bool			Exists;
	std::string	Name;
	std::string	English;
	std::string	Category;
	std::string	Animation;
	std::string	Shown;
	int			SoundId;

	std::string Hash (void) const
	{
		std::string bytes;
		Add_Part (bytes, Name);
		Add_Part (bytes, English);
		Add_Part (bytes, Category);
		Add_Part (bytes, Animation);
		Add_Part (bytes, Number_Text ((SoundId == -1) ? 0 : SoundId));
		return AssetLibrary::Hash_Of (bytes.data (), bytes.size ());
	}
};

std::string
Shown_Text (const std::string &english)
{
	WideStringClass wide;
	wide.Convert_From (english.c_str ());
	return Wide_To_Utf8 ((const WCHAR *)wide);
}

void
Read_Text (TDBObjClass *object, TextStruct &text)
{
	text = TextStruct ();
	if (object == NULL) {
		return ;
	}
	text.Exists = true;
	text.Id = (int)object->Get_ID ();
	text.Name = (const char *)object->Get_ID_Desc ();
	text.English = (const char *)object->Get_English_String ();
	text.Animation = (const char *)object->Get_Animation_Name ();
	text.SoundId = (int)object->Get_Sound_ID ();
	text.Shown = Wide_To_Utf8 ((const WCHAR *)object->Get_String (TranslateDBClass::Get_Current_Language ()));
	TDBCategoryClass *category = TranslateDBClass::Find_Category (object->Get_Category_ID ());
	text.Category = (category != NULL) ? (const char *)category->Get_Name () : "";
	return ;
}


struct PresetStateStruct
{
	PresetStateStruct (void) : Id (0), ClassId (0), Exists (false), ParentId (0), Definition (NULL), Physics (NULL) {}

	uint32				Id;
	uint32				ClassId;
	bool					Exists;
	std::string			Name;
	uint32				ParentId;
	std::string			Comments;
	STRING_LIST			Files;
	DefinitionClass *	Definition;
	DefinitionClass *	Physics;
};

struct FileStateStruct
{
	FileStateStruct (void) : Exists (false) {}

	std::string			Path;
	bool					Exists;
	std::string			Source;
};

class StateClass
{
public:
	StateClass (void) : HasRecord (false), Pool (&Definitions) {}

	std::vector<PresetStateStruct>	Presets;
	std::vector<FileStateStruct>		Files;
	std::vector<TextStruct>				Texts;
	std::string								Library;
	std::string								PackageId;
	bool										HasRecord;
	PackageStruct							Record;
	std::vector<std::string>			MadeFolders;

	LoadedDefinitions						Definitions;
	LoadedDefinitions *					Pool;

private:
	StateClass (const StateClass &);
	StateClass &operator= (const StateClass &);
};


void
Refresh_Tree (void)
{
	PresetsFormClass *form = ::Get_Presets_Form ();
	if (form != NULL) {
		form->Refresh_Presets ();
	}
	return ;
}


bool
Check_Put (const StateClass &state, std::string &error)
{
	std::set<PresetClass *> leaving;
	std::set<DefinitionClass *> replaced;
	for (size_t index = 0; index < state.Presets.size (); index ++) {
		PresetClass *preset = PresetMgrClass::Find_Preset (state.Presets[index].Id);
		if (preset == NULL) {
			continue;
		}
		if (state.Presets[index].Exists && preset->Get_Class_ID () != state.Presets[index].ClassId) {
			error = std::string (preset->Get_Name ()) + " is another kind of preset now";
			return false;
		}
		replaced.insert (preset->Get_Definition ());
		replaced.insert (Preset_Physics (preset->Get_Definition ()));
		if (!state.Presets[index].Exists) {
			leaving.insert (preset);
		}
	}
	if (!leaving.empty () && ::Get_Scene_Editor () != NULL) {
		std::map<PresetClass *, int> placed;
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			if (leaving.count (node->Get_Preset ()) != 0) {
				placed[node->Get_Preset ()] ++;
			}
		}
		if (!placed.empty ()) {
			error = "the level has " + Number_Text (placed.begin ()->second) + " object(s) placed from " + placed.begin ()->first->Get_Name () +
				", which would go away; delete them first";
			return false;
		}
	}
	for (PresetClass *other = PresetMgrClass::Get_First (); other != NULL && !leaving.empty (); other = PresetMgrClass::Get_Next (other)) {
		if (leaving.count (other) == 0 && leaving.count (other->Get_Parent ()) != 0) {
			error = std::string (other->Get_Name ()) + " is under " + other->Get_Parent ()->Get_Name () + ", which would go away; move or delete it first";
			return false;
		}
	}
	std::map<std::string, uint32> names;
	for (size_t index = 0; index < state.Presets.size (); index ++) {
		const PresetStateStruct &preset = state.Presets[index];
		DefinitionClass *own[2] = { preset.Definition, preset.Physics };
		for (int each = 0; each < 2 && preset.Exists; each ++) {
			DefinitionClass *there = (own[each] != NULL) ? DefinitionMgrClass::Find_Definition (own[each]->Get_ID (), false) : NULL;
			if (there != NULL && replaced.count (there) == 0) {
				error = "the number of " + preset.Name + " now belongs to " + there->Get_Name ();
				return false;
			}
		}
		if (preset.Exists) {
			PresetClass *named = PresetMgrClass::Find_Preset (preset.Name.c_str ());
			bool taken = (named != NULL) && named->Get_ID () != preset.Id;
			for (size_t each = 0; each < state.Presets.size () && taken; each ++) {
				taken = state.Presets[each].Id != named->Get_ID () || (state.Presets[each].Exists && Same (state.Presets[each].Name, preset.Name));
			}
			if (taken || !names.insert (std::make_pair (Lower (preset.Name), preset.Id)).second) {
				error = "the mod has another preset called " + preset.Name;
				return false;
			}
		}
	}
	for (size_t index = 0; index < state.Files.size (); index ++) {
		const FileStateStruct &file = state.Files[index];
		std::string full = Mod_Path (file.Path);
		DWORD attributes = ::GetFileAttributesA (full.c_str ());
		if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY)) != 0) {
			error = file.Path + (((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) ? " is a folder" : " is read-only");
			return false;
		}
		if (file.Exists && !File_Exists (file.Source)) {
			error = "the copy of " + file.Path + " is gone";
			return false;
		}
	}
	return true;
}


bool
Put_Files (const StateClass &state, std::vector<std::string> &changed, std::vector<std::string> *made, std::string &error)
{
	for (size_t index = 0; index < state.Files.size (); index ++) {
		const FileStateStruct &file = state.Files[index];
		std::string full = Mod_Path (file.Path);
		if (file.Exists) {
			std::string wanted = AssetLibrary::Hash_Of_File (file.Source);
			if (File_Exists (full) && AssetLibrary::Hash_Of_File (full) == wanted) {
				continue;
			}
			if (wanted.empty () || !Make_Folders (Folder_Part (full), made) || !Copy_Over (file.Source, full) || AssetLibrary::Hash_Of_File (full) != wanted) {
				error = "could not write " + file.Path;
				return false;
			}
		} else {
			if (!File_Exists (full)) {
				continue;
			}
			if (::DeleteFileA (full.c_str ()) == FALSE) {
				error = "could not remove " + file.Path;
				return false;
			}
		}
		changed.push_back (file.Path);
		if (Fails_Here ("files")) {
			error = "a test stopped it after a file";
			return false;
		}
	}
	return true;
}


bool
Put_Texts (const StateClass &state, std::string &error)
{
	bool any = false;
	for (size_t index = 0; index < state.Texts.size (); index ++) {
		const TextStruct &text = state.Texts[index];
		TDBObjClass *object = TranslateDBClass::Find_Object ((uint32)text.Id);
		TextStruct here;
		Read_Text (object, here);
		if (here.Exists == text.Exists && (!text.Exists || (here.Hash () == text.Hash () && here.Shown == text.Shown))) {
			continue;
		}
		if (!any && !StringsMgrClass::Check_Out ()) {
			error = "the text table could not be opened for writing";
			return false;
		}
		any = true;
		if (!text.Exists) {
			for (int each = 0; each < TranslateDBClass::Get_Object_Count (); each ++) {
				if (TranslateDBClass::Get_Object (each) == object) {
					TranslateDBClass::Remove_Object (each);
					break;
				}
			}
			continue;
		}
		if (object != NULL && !Same (here.Name, text.Name)) {
			error = "the number of the text " + text.Name + " now belongs to " + here.Name;
			return false;
		}
		bool fresh = (object == NULL);
		if (fresh) {
			object = new TDBObjClass;
			object->Set_ID ((uint32)text.Id);
			object->Set_ID_Desc (text.Name.c_str ());
		}
		object->Set_English_String (text.English.c_str ());
		object->Set_String (TranslateDBClass::Get_Current_Language (), Utf8_To_Wide (text.Shown).c_str ());
		object->Set_Animation_Name (text.Animation.c_str ());
		object->Set_Sound_ID ((uint32)text.SoundId);
		TDBCategoryClass *category = text.Category.empty () ? NULL : TranslateDBClass::Find_Category (text.Category.c_str ());
		if (category == NULL && !text.Category.empty ()) {
			category = TranslateDBClass::Add_Category (text.Category.c_str ());
		}
		object->Set_Category_ID ((category != NULL) ? category->Get_ID () : 0);
		if (fresh) {
			TranslateDBClass::Add_Object (object);
		}
	}
	if (any) {
		StringsMgrClass::Save_Translation_Database ();
	}
	if (Fails_Here ("texts")) {
		error = "a test stopped it after the texts";
		return false;
	}
	return true;
}


bool
Put_Presets (StateClass &state, std::vector<uint32> &changed, std::string &error)
{
	std::vector<PresetStateStruct *> work;
	for (size_t index = 0; index < state.Presets.size (); index ++) {
		PresetStateStruct &wanted = state.Presets[index];
		PresetClass *preset = PresetMgrClass::Find_Preset (wanted.Id);
		if (wanted.Exists ? (preset == NULL || Preset_Hash (preset) != Preset_Hash (wanted.Definition, wanted.Physics, wanted.ParentId, wanted.Comments, wanted.Files)) :
			 preset != NULL)
		{
			work.push_back (&wanted);
			changed.push_back (wanted.Id);
		}
	}

	std::vector<PresetClass *> presets (work.size (), (PresetClass *)NULL);
	std::vector<DefinitionClass *> old_physics (work.size (), (DefinitionClass *)NULL);
	for (size_t index = 0; index < work.size (); index ++) {
		PresetClass *preset = PresetMgrClass::Find_Preset (work[index]->Id);
		if (preset == NULL) {
			continue;
		}
		DefinitionClass *physics = Preset_Physics (preset->Get_Definition ());
		if (physics != NULL) {
			DefinitionMgrClass::Unregister_Definition (physics);
		}
		DefinitionMgrClass::Unregister_Definition (preset->Get_Definition ());
		presets[index] = preset;
		old_physics[index] = physics;
		if (!work[index]->Exists) {
			preset->Set_Parent (NULL);
			PresetMgrClass::Remove_Preset (preset);
			work[index] = NULL;
		}
	}
	size_t stopped = work.size ();
	for (size_t index = 0; index < work.size () && stopped == work.size (); index ++) {
		if (work[index] == NULL) {
			continue;
		}
		PresetStateStruct &wanted = *work[index];
		DefinitionClass *own[2] = { wanted.Definition, wanted.Physics };
		for (int each = 0; each < 2; each ++) {
			if (own[each] != NULL) {
				own[each]->Set_User_Data (0);
				DefinitionMgrClass::Register_Definition (own[each]);
				state.Pool->Keep (own[each]);
				if (DefinitionMgrClass::Find_Definition (own[each]->Get_ID (), false) != own[each]) {
					error = "could not add " + wanted.Name;
					stopped = index;
				}
			}
		}
		if (stopped == index) {
			break;
		}
		PresetClass *preset = presets[index];
		bool fresh = (preset == NULL);
		if (fresh) {
			preset = new PresetClass;
		}
		preset->Set_Definition (wanted.Definition);
		preset->Set_Name (wanted.Name.c_str ());
		preset->Set_Comments (wanted.Comments.c_str ());
		preset->Set_Manual_Dependencies (wanted.Files);
		if (fresh) {
			preset->Set_IsTemporary (false);
			PresetMgrClass::Add_Preset (preset);
		}
		if (Fails_Here ("presets")) {
			error = "a test stopped it after a preset";
			stopped = index + 1;
			break;
		}
	}
	if (!error.empty ()) {
		for (size_t index = stopped; index < work.size (); index ++) {
			DefinitionClass *old[2] = { NULL, NULL };
			if (work[index] != NULL && presets[index] != NULL) {
				old[0] = presets[index]->Get_Definition ();
				old[1] = old_physics[index];
			}
			for (int each = 0; each < 2; each ++) {
				if (old[each] != NULL && DefinitionMgrClass::Find_Definition (old[each]->Get_ID (), false) == NULL) {
					DefinitionMgrClass::Register_Definition (old[each]);
				}
			}
		}
		return false;
	}
	for (size_t index = 0; index < work.size (); index ++) {
		PresetClass *preset = (work[index] != NULL) ? PresetMgrClass::Find_Preset (work[index]->Id) : NULL;
		if (preset == NULL) {
			continue;
		}
		PresetClass *parent = (work[index]->ParentId != 0) ? PresetMgrClass::Find_Preset (work[index]->ParentId) : NULL;
		for (PresetClass *above = parent; above != NULL; above = above->Get_Parent ()) {
			if (above == preset) {
				parent = NULL;
				break;
			}
		}
		if (preset->Get_Parent () != parent) {
			preset->Set_Parent (NULL);
			if (parent != NULL) {
				preset->Set_Parent (parent);
				parent->Add_Child_Preset (preset->Get_ID ());
			}
		}
	}
	return true;
}


bool
Put_Record (const StateClass &state, std::string &error)
{
	std::vector<PackageStruct> packages;
	if (!Load_Record (Mod_Path (""), packages, error)) {
		return false;
	}
	PackageStruct *there = Find_Package (packages, state.Library, state.PackageId);
	if (state.HasRecord && there != NULL) {
		*there = state.Record;
	} else if (state.HasRecord) {
		packages.push_back (state.Record);
	} else if (there != NULL) {
		packages.erase (packages.begin () + (there - &packages[0]));
	}
	if (Fails_Here ("record")) {
		error = "a test stopped it before the record";
		return false;
	}
	return Save_Record (Mod_Path (""), packages, error);
}


struct DoneStruct
{
	DoneStruct (void) : Rebuilt (0), RestartNeeded (false) {}

	std::vector<std::string>	Files;
	std::vector<uint32>			Presets;
	int								Rebuilt;
	bool								RestartNeeded;
};

void
Show_Done (DoneStruct &done, const std::set<std::string> &replaced)
{
	for (size_t index = 0; index < done.Presets.size (); index ++) {
		PresetMgrClass::Add_Dirty_Preset (done.Presets[index]);
	}
	if (!done.Presets.empty ()) {
		PresetMgrClass::Set_Presets_Dirty ();
		Refresh_Tree ();
	}
	if (!done.Files.empty ()) {
		EditorPresetFiles_Show (done.Files, replaced, done.Rebuilt, done.RestartNeeded);
	}
	if (::Get_Scene_Editor () != NULL && !done.Presets.empty ()) {
		std::set<uint32> changed (done.Presets.begin (), done.Presets.end ());
		std::set<PresetClass *> placed;
		int count = 0;
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			PresetClass *preset = node->Get_Preset ();
			if (preset != NULL && changed.count (preset->Get_ID ()) != 0) {
				placed.insert (preset);
				count ++;
			}
		}
		for (std::set<PresetClass *>::iterator each = placed.begin (); each != placed.end (); ++ each) {
			NodeMgrClass::Reload_Nodes (*each);
		}
		done.Rebuilt = max (done.Rebuilt, count);
		if (!placed.empty ()) {
			::Set_Modified (true);
			::Refresh_Main_View ();
		}
	}
	return ;
}


bool
Put (StateClass &state, std::vector<std::string> *made_folders, DoneStruct &done, std::string &error)
{
	std::set<std::string> replaced;
	for (size_t index = 0; index < state.Files.size (); index ++) {
		if (File_Exists (Mod_Path (state.Files[index].Path))) {
			replaced.insert (state.Files[index].Path);
		}
	}
	bool ok = Put_Files (state, done.Files, made_folders, error) && Put_Texts (state, error) && Put_Presets (state, done.Presets, error) && Put_Record (state, error);
	if (ok) {
		for (size_t index = state.MadeFolders.size (); index -- > 0; ) {
			::RemoveDirectoryA (state.MadeFolders[index].c_str ());
		}
	}
	Show_Done (done, replaced);
	return ok;
}


AJson
Files_Json (const STRING_LIST &files)
{
	AJson list = AJson::Make_Array ();
	STRING_LIST &names = const_cast<STRING_LIST &> (files);
	for (int index = 0; index < names.Count (); index ++) {
		list.Add (AJson::Make_String (Ansi_To_Utf8 ((LPCTSTR)names[index])));
	}
	return list;
}


bool
Save_Backup (const StateClass &wanted, const char *start, const PackageStruct *record, AJson &about, std::string &folder, StateClass &before, std::string &error)
{
	SYSTEMTIME now;
	::GetLocalTime (&now);
	char name[96];
	::sprintf (name, ".backups\\%s-%04d%02d%02d-%02d%02d%02d-%03d", start, now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
	folder = Mod_Path (name);
	if (Folder_Exists (folder) || !Make_Folders (folder, NULL)) {
		error = "could not make a backup folder in the mod. Nothing was changed";
		return false;
	}

	before.Library = wanted.Library;
	before.PackageId = wanted.PackageId;
	before.HasRecord = (record != NULL);
	if (record != NULL) {
		before.Record = *record;
	}
	std::vector<DefinitionClass *> definitions;
	AJson presets = AJson::Make_Array ();
	for (size_t index = 0; index < wanted.Presets.size (); index ++) {
		PresetStateStruct state;
		state.Id = wanted.Presets[index].Id;
		state.ClassId = wanted.Presets[index].ClassId;
		AJson entry = AJson::Make_Object ();
		entry.Set ("id", AJson::Make_Number (state.Id));
		entry.Set ("class_id", AJson::Make_Number (state.ClassId));
		PresetClass *preset = PresetMgrClass::Find_Preset (state.Id);
		state.Exists = (preset != NULL);
		if (state.Exists) {
			state.Name = preset->Get_Name ();
			state.Comments = (LPCTSTR)preset->Get_Comments ();
			state.ParentId = (preset->Get_Parent () != NULL) ? preset->Get_Parent ()->Get_ID () : 0;
			preset->Get_Manual_Dependencies (state.Files);
			DefinitionClass *physics = Preset_Physics (preset->Get_Definition ());
			definitions.push_back (preset->Get_Definition ());
			if (physics != NULL) {
				definitions.push_back (physics);
			}
			entry.Set ("name", AJson::Make_String (Ansi_To_Utf8 (state.Name)));
			entry.Set ("comments", AJson::Make_String (Ansi_To_Utf8 (state.Comments)));
			entry.Set ("parent_id", AJson::Make_Number (state.ParentId));
			entry.Set ("physics_id", AJson::Make_Number ((physics != NULL) ? physics->Get_ID () : 0));
			entry.Set ("dependencies", Files_Json (state.Files));
			entry.Set ("sha256", AJson::Make_String (Preset_Hash (preset)));
		}
		before.Presets.push_back (state);
		presets.Add (entry);
	}
	if (!definitions.empty () && !PresetPackage_Save_Definitions (folder + "\\presets.bin", definitions, error)) {
		error += ". Nothing was changed";
		return false;
	}

	AJson files = AJson::Make_Array ();
	for (size_t index = 0; index < wanted.Files.size (); index ++) {
		FileStateStruct state;
		state.Path = wanted.Files[index].Path;
		std::string full = Mod_Path (state.Path);
		state.Exists = File_Exists (full);
		AJson entry = AJson::Make_Object ();
		entry.Set ("path", AJson::Make_String (Ansi_To_Utf8 (state.Path)));
		if (state.Exists) {
			state.Source = folder + "\\files\\" + state.Path;
			std::string hash = AssetLibrary::Hash_Of_File (full);
			if (hash.empty () || !Make_Folders (Folder_Part (state.Source), NULL) || !Copy_Over (full, state.Source) || AssetLibrary::Hash_Of_File (state.Source) != hash) {
				error = "could not keep a copy of " + state.Path + ". Nothing was changed";
				return false;
			}
			entry.Set ("sha256", AJson::Make_String (hash));
		}
		before.Files.push_back (state);
		files.Add (entry);
	}

	AJson texts = AJson::Make_Array ();
	for (size_t index = 0; index < wanted.Texts.size (); index ++) {
		TextStruct state;
		Read_Text (TranslateDBClass::Find_Object ((uint32)wanted.Texts[index].Id), state);
		state.Id = wanted.Texts[index].Id;
		AJson entry = AJson::Make_Object ();
		entry.Set ("id", AJson::Make_Number (state.Id));
		if (state.Exists) {
			entry.Set ("name", AJson::Make_String (Ansi_To_Utf8 (state.Name)));
			entry.Set ("english", AJson::Make_String (Ansi_To_Utf8 (state.English)));
			entry.Set ("category", AJson::Make_String (Ansi_To_Utf8 (state.Category)));
			entry.Set ("animation", AJson::Make_String (Ansi_To_Utf8 (state.Animation)));
			entry.Set ("shown", AJson::Make_String (state.Shown));
			entry.Set ("sound_id", AJson::Make_Number (state.SoundId));
			entry.Set ("sha256", AJson::Make_String (state.Hash ()));
		}
		before.Texts.push_back (state);
		texts.Add (entry);
	}

	about.Set ("format", AJson::Make_String ("renegade-library-update"));
	about.Set ("version", AJson::Make_Number (1));
	about.Set ("library", AJson::Make_String (wanted.Library));
	about.Set ("id", AJson::Make_String (wanted.PackageId));
	about.Set ("presets", presets);
	about.Set ("files", files);
	about.Set ("texts", texts);
	about.Set ("stage", AJson::Make_String ("applying"));
	if (record != NULL) {
		about.Set ("record", Package_Json (*record));
	}
	if (!Write_Text (folder + "\\update.json", about.Dump ())) {
		error = "could not write the backup. Nothing was changed";
		return false;
	}

	if (!definitions.empty () && !PresetPackage_Load_Definitions (folder + "\\presets.bin", before.Definitions, error)) {
		error = "the backup could not be read again: " + error + ". Nothing was changed";
		return false;
	}
	for (size_t index = 0; index < before.Presets.size (); index ++) {
		PresetStateStruct &state = before.Presets[index];
		if (state.Exists) {
			DefinitionClass *physics = Preset_Physics (PresetMgrClass::Find_Preset (state.Id)->Get_Definition ());
			state.Definition = before.Definitions.Find (state.Id);
			state.Physics = (physics != NULL) ? before.Definitions.Find (physics->Get_ID ()) : NULL;
			if (state.Definition == NULL || (physics != NULL && state.Physics == NULL) ||
				 Preset_Hash (state.Definition, state.Physics, state.ParentId, state.Comments, state.Files) != Preset_Hash (PresetMgrClass::Find_Preset (state.Id)))
			{
				error = "the backup of " + state.Name + " is not the same as the preset. Nothing was changed";
				return false;
			}
		}
	}
	return true;
}


bool
Load_Backup (const std::string &folder, AJson &about, StateClass &before, std::string &error)
{
	if (!Read_Json (folder + "\\update.json", about) || about.Get_String ("format") != "renegade-library-update" || about.Get_Number ("version") != 1) {
		error = "the backup in " + folder + " cannot be read";
		return false;
	}
	before.Library = about.Get_String ("library");
	before.PackageId = about.Get_String ("id");
	const AJson *record = about.Get ("record");
	before.HasRecord = (record != NULL);
	if (record != NULL && !Package_From_Json (*record, before.Record)) {
		error = "the backup in " + folder + " is damaged";
		return false;
	}
	bool any = false;
	const AJson *list = about.Get ("presets");
	for (size_t index = 0; list != NULL && index < list->Items.size (); index ++) {
		any = any || list->Items[index].Has ("name");
	}
	if (any && !PresetPackage_Load_Definitions (folder + "\\presets.bin", before.Definitions, error)) {
		return false;
	}
	for (size_t index = 0; list != NULL && index < list->Items.size (); index ++) {
		const AJson &entry = list->Items[index];
		PresetStateStruct state;
		state.Id = (uint32)entry.Get_Number ("id");
		state.ClassId = (uint32)entry.Get_Number ("class_id");
		state.Exists = entry.Has ("name");
		if (state.Exists) {
			uint32 physics_id = (uint32)entry.Get_Number ("physics_id");
			state.Name = Utf8_To_Ansi (entry.Get_String ("name"));
			state.Comments = Utf8_To_Ansi (entry.Get_String ("comments"));
			state.ParentId = (uint32)entry.Get_Number ("parent_id");
			const AJson *files = entry.Get ("dependencies");
			for (size_t each = 0; files != NULL && each < files->Items.size (); each ++) {
				state.Files.Add (CString (Utf8_To_Ansi (files->Items[each].String).c_str ()));
			}
			state.Definition = before.Definitions.Find (state.Id);
			state.Physics = (physics_id != 0) ? before.Definitions.Find (physics_id) : NULL;
			if (state.Definition == NULL || (physics_id != 0 && state.Physics == NULL) ||
				 Preset_Hash (state.Definition, state.Physics, state.ParentId, state.Comments, state.Files) != entry.Get_String ("sha256"))
			{
				error = "the backup of " + state.Name + " is damaged";
				return false;
			}
		}
		before.Presets.push_back (state);
	}
	list = about.Get ("files");
	for (size_t index = 0; list != NULL && index < list->Items.size (); index ++) {
		FileStateStruct state;
		state.Path = Utf8_To_Ansi (list->Items[index].Get_String ("path"));
		state.Exists = list->Items[index].Has ("sha256");
		state.Source = folder + "\\files\\" + state.Path;
		std::string checked;
		bool cached = (Lower (state.Path).compare (0, 12, "editorcache\\") == 0 && state.Path.find ('\\', 12) == std::string::npos);
		if (!cached && !PresetPackage_Safe_Path (state.Path, checked, error)) {
			return false;
		}
		if (state.Exists && AssetLibrary::Hash_Of_File (state.Source) != list->Items[index].Get_String ("sha256")) {
			error = "the backup of " + state.Path + " is missing or damaged";
			return false;
		}
		before.Files.push_back (state);
	}
	list = about.Get ("texts");
	for (size_t index = 0; list != NULL && index < list->Items.size (); index ++) {
		const AJson &entry = list->Items[index];
		TextStruct state;
		state.Id = (int)entry.Get_Number ("id");
		state.Exists = entry.Has ("name");
		state.Name = Utf8_To_Ansi (entry.Get_String ("name"));
		state.English = Utf8_To_Ansi (entry.Get_String ("english"));
		state.Category = Utf8_To_Ansi (entry.Get_String ("category"));
		state.Animation = Utf8_To_Ansi (entry.Get_String ("animation"));
		state.Shown = entry.Get_String ("shown");
		state.SoundId = (int)entry.Get_Number ("sound_id");
		before.Texts.push_back (state);
	}
	list = about.Get ("made_folders");
	for (size_t index = 0; list != NULL && index < list->Items.size (); index ++) {
		std::string path = Utf8_To_Ansi (list->Items[index].String);
		std::string checked;
		if (PresetPackage_Safe_Path (path, checked, error)) {
			before.MadeFolders.push_back (Mod_Path (checked));
		}
	}
	error.erase ();
	return true;
}


std::string
Last_Update (void)
{
	WIN32_FIND_DATAA info = { 0 };
	std::vector<std::string> names;
	HANDLE find = ::FindFirstFileA (Mod_Path (".backups\\library-update-*").c_str (), &info);
	if (find != INVALID_HANDLE_VALUE) {
		do {
			if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
				names.push_back (info.cFileName);
			}
		} while (::FindNextFileA (find, &info));
		::FindClose (find);
	}
	std::sort (names.begin (), names.end ());
	for (size_t index = names.size (); index -- > 0; ) {
		AJson about;
		std::string folder = Mod_Path (".backups\\" + names[index]);
		if (Read_Json (folder + "\\update.json", about)) {
			std::string stage = about.Get_String ("stage");
			if (stage == "applied" || stage == "applying") {
				return folder;
			}
		}
	}
	return std::string ();
}


const size_t	NO_RECORD = (size_t)-1;

struct PresetWorkStruct
{
	PresetWorkStruct (void) : Record (NO_RECORD), Local (NULL), Id (0), Physics (NULL), ParentId (0), Item (0) {}

	size_t				Record;
	PresetClass *		Local;
	uint32				Id;
	DefinitionClass *	Physics;
	uint32				ParentId;
	std::string			Fresh;
	std::string			Problem;
	size_t				Item;
};

struct FileWorkStruct
{
	FileWorkStruct (void) : Record (NO_RECORD), Item (0) {}

	size_t				Record;
	std::string			Target;
	std::string			Old;
	std::string			Source;
	std::string			Fresh;
	size_t				Item;
};

struct TextWorkStruct
{
	TextWorkStruct (void) : Record (NO_RECORD), Item (0) {}

	size_t				Record;
	TextStruct			Text;
	size_t				Item;
};

class WorkClass
{
public:
	WorkClass (void) : HadRecord (false) {}

	bool									HadRecord;
	PackageStruct						Record;
	UpdateStruct						Update;
	PresetPackageClass				Package;
	std::vector<PresetWorkStruct>	Presets;
	std::vector<FileWorkStruct>	Files;
	std::vector<TextWorkStruct>	Texts;

private:
	WorkClass (const WorkClass &);
	WorkClass &operator= (const WorkClass &);
};


std::string
Class_Text (uint32 class_id)
{
	const char *name = Preset_Class_Name (class_id);
	return (name != NULL && name[0] != 0) ? std::string (name) : Number_Text ((int)class_id);
}


uint32
Pick_Id (uint32 wanted, uint32 class_id, bool sure, std::set<uint32> &used)
{
	if (wanted >= class_id && used.count (wanted) == 0 && Preset_Id_Is_Free (wanted) && EditorCollabClass::May_Take_Preset_ID (wanted)) {
		used.insert (wanted);
		return wanted;
	}
	if (!sure) {
		return (uint32)-1;
	}
	uint32 id = Preset_New_Id (class_id, false);
	while (used.count (id) != 0 || !Preset_Id_Is_Free (id)) {
		id = EditorCollabClass::Take_Preset_ID (id + 1);
	}
	used.insert (id);
	return id;
}


void
Match_Presets (PresetPackageClass &package, PackageStruct &record, bool sure, std::vector<PresetWorkStruct> &work, std::vector<TextWorkStruct> &texts, std::vector<std::string> &notes)
{
	std::set<std::string> names;
	for (size_t index = 0; index < package.Presets.size (); index ++) {
		names.insert (Lower (package.Presets[index].Name));
	}
	work.assign (package.Presets.size (), PresetWorkStruct ());
	std::set<size_t> taken;
	for (int pass = 0; pass < 2; pass ++) {
		for (size_t index = 0; index < work.size (); index ++) {
			const PackagePreset &preset = package.Presets[index];
			for (size_t each = 0; each < record.Items.size () && work[index].Record == NO_RECORD; each ++) {
				const RecordItemStruct &item = record.Items[each];
				bool found = (pass == 0) ? Same (item.Name, preset.Name) :
					(item.PackageId == preset.Id && item.ClassId == preset.ClassId && names.count (Lower (item.Name)) == 0);
				if (item.Kind == KIND_PRESET && found && taken.count (each) == 0) {
					work[index].Record = each;
					taken.insert (each);
				}
			}
		}
	}

	std::set<PresetClass *> locals;
	for (size_t index = 0; index < work.size (); index ++) {
		if (work[index].Record != NO_RECORD) {
			const RecordItemStruct &item = record.Items[work[index].Record];
			PresetClass *local = (item.Id != 0) ? PresetMgrClass::Find_Preset (item.Id) : NULL;
			if (local != NULL && (item.ClassId == 0 || local->Get_Class_ID () == item.ClassId) && locals.insert (local).second) {
				work[index].Local = local;
			}
		}
	}
	std::set<uint32> used;
	for (size_t index = 0; index < work.size (); index ++) {
		const PackagePreset &preset = package.Presets[index];
		PresetWorkStruct &one = work[index];
		PresetClass *named = PresetMgrClass::Find_Preset (preset.Name.c_str ());
		if (one.Local == NULL && named != NULL && locals.count (named) == 0) {
			one.Record = NO_RECORD;
			one.Local = named;
			locals.insert (named);
		} else if (named != NULL && named != one.Local && locals.count (named) == 0) {
			one.Problem = "the mod has another preset called " + preset.Name;
		}
		if (one.Local != NULL && one.Local->Get_Class_ID () != preset.ClassId) {
			one.Problem = "the package's is a " + Class_Text (preset.ClassId) + " preset and the mod's a " + Class_Text (one.Local->Get_Class_ID ()) +
				" preset; that cannot be changed while objects can be placed from it";
			one.Id = 0;
		} else if (one.Local != NULL) {
			one.Id = one.Local->Get_ID ();
			if (one.Local->Get_IsTemporary ()) {
				one.Problem = "the mod's is a temporary preset";
			}
		} else {
			uint32 before = (one.Record != NO_RECORD) ? record.Items[one.Record].Id : 0;
			one.Id = Pick_Id ((before != 0 && Preset_Id_Is_Free (before)) ? before : preset.Id, preset.ClassId, sure, used);
		}
	}

	std::map<int, int> ids;
	for (size_t index = 0; index < work.size (); index ++) {
		const PackagePreset &preset = package.Presets[index];
		ids[(int)preset.Id] = (int)work[index].Id;
		work[index].Physics = PresetPackage_Physics (package, preset);
	}
	for (size_t index = 0; index < work.size (); index ++) {
		DefinitionClass *physics = work[index].Physics;
		if (physics != NULL) {
			DefinitionClass *local = (work[index].Local != NULL) ? Preset_Physics (work[index].Local->Get_Definition ()) : NULL;
			bool same_class = (local != NULL && local->Get_Class_ID () == physics->Get_Class_ID ());
			uint32 id = same_class ? local->Get_ID () : Pick_Id (physics->Get_ID (), physics->Get_Class_ID (), sure, used);
			ids[(int)physics->Get_ID ()] = (int)id;
		}
	}

	std::map<int, int> string_ids;
	int next_text = 1000 + TranslateDBClass::Get_Object_Count () - 1;
	const AJson *list = package.Manifest.Get ("strings");
	for (size_t index = 0; list != NULL && list->Is_Array () && index < list->Items.size (); index ++) {
		const AJson &entry = list->Items[index];
		TextWorkStruct text;
		int id = (int)entry.Get_Number ("id");
		text.Text.Name = Utf8_To_Ansi (entry.Get_String ("name"));
		if (text.Text.Name.empty () || id <= 0) {
			continue;
		}
		text.Text.Exists = true;
		text.Text.English = Utf8_To_Ansi (entry.Get_String ("english"));
		text.Text.Category = Utf8_To_Ansi (entry.Get_String ("category"));
		text.Text.Animation = Utf8_To_Ansi (entry.Get_String ("animation"));
		int sound_id = (int)(uint32)entry.Get_Number ("sound_id");
		std::map<int, int>::iterator sound = ids.find (sound_id);
		text.Text.SoundId = (sound != ids.end ()) ? sound->second : 0;
		text.Text.Shown = Shown_Text (text.Text.English);
		TDBObjClass *object = TranslateDBClass::Find_Object (text.Text.Name.c_str ());
		if (object == NULL) {
			do {
				next_text ++;
			} while (!TranslateDBClass::Is_New_ID_Allowed ((uint32)next_text));
		}
		text.Text.Id = (object != NULL) ? (int)object->Get_ID () : next_text;
		if (sound == ids.end () && object != NULL && (int)object->Get_Sound_ID () == sound_id) {
			text.Text.SoundId = sound_id;
		}
		string_ids[id] = text.Text.Id;
		texts.push_back (text);
	}

	std::set<int> unknown;
	for (size_t index = 0; index < work.size (); index ++) {
		const PackagePreset &preset = package.Presets[index];
		PresetWorkStruct &one = work[index];
		int physics_id = (one.Physics != NULL) ? ids[(int)one.Physics->Get_ID ()] : 0;
		PresetPackage_Remap (preset.Definition, ids, string_ids, unknown);
		preset.Definition->Set_ID (one.Id);
		if (one.Physics != NULL) {
			PresetPackage_Remap (one.Physics, ids, string_ids, unknown);
			one.Physics->Set_ID ((uint32)physics_id);
		}

		PresetClass *above = (one.Local != NULL) ? one.Local->Get_Parent () : NULL;
		bool stays = (above != NULL && Same (above->Get_Name (), preset.Parent));
		if (stays) {
			one.ParentId = above->Get_ID ();
		}
		for (size_t each = 0; each < work.size () && !stays && !preset.Parent.empty (); each ++) {
			if (Same (package.Presets[each].Name, preset.Parent)) {
				one.ParentId = (package.Presets[each].ClassId == preset.ClassId) ? work[each].Id : 0;
				break;
			} else if (each + 1 == work.size ()) {
				PresetClass *parent = PresetMgrClass::Find_Preset (preset.Parent.c_str ());
				one.ParentId = (parent != NULL && parent->Get_Class_ID () == preset.ClassId && !parent->Get_IsTemporary ()) ? parent->Get_ID () : 0;
			}
		}
		one.Fresh = Preset_Hash (preset.Definition, one.Physics, one.ParentId, preset.Comments, preset.Dependencies);
	}
	for (std::set<int>::iterator each = unknown.begin (); each != unknown.end (); ++ each) {
		if (DefinitionMgrClass::Find_Definition ((uint32)*each, false) == NULL) {
			notes.push_back ("a preset of the package refers to preset " + Number_Text (*each) + ", which is not in the package or this mod");
		}
	}
	return ;
}


bool
Package_Files (const PresetPackageClass &package, const AssetLibrary::FetchStruct &fetch, bool preset_package, std::vector<FileWorkStruct> &files, std::string &error)
{
	std::vector<std::string> sources;
	if (!preset_package && !AssetLibrary::Pick_Files (fetch, std::vector<std::string> (), sources, error)) {
		return false;
	}
	size_t count = preset_package ? package.Files.size () : sources.size ();
	std::map<std::string, size_t> names;
	for (size_t index = 0; index < count; index ++) {
		FileWorkStruct file;
		file.Target = preset_package ? package.Files[index] : "Imported\\" + File_Part (sources[index]);
		file.Source = preset_package ? package.Folder + "\\files\\" + package.Files[index] : sources[index];
		file.Fresh = AssetLibrary::Hash_Of_File (file.Source);
		if (file.Fresh.empty ()) {
			error = "the package is missing " + file.Target;
			return false;
		}
		if (!PresetPackage_Check_Model (file.Source, error)) {
			return false;
		}
		std::map<std::string, size_t>::iterator twin = names.find (Lower (File_Part (file.Target)));
		if (twin == names.end ()) {
			names[Lower (File_Part (file.Target))] = files.size ();
			files.push_back (file);
		} else if (files[twin->second].Fresh != file.Fresh) {
			error = "the package has two different files called " + File_Part (file.Target);
			return false;
		}
	}
	return true;
}


bool
Make_Record (const LibraryUpdateFetchStruct &fetch, PackageStruct &record, std::vector<std::string> &notes, std::string &error)
{
	record = PackageStruct ();
	record.Library = fetch.New.Address;
	record.Id = fetch.New.Id;
	record.Name = fetch.New.Name;
	record.Version = fetch.From;
	record.IsPresetPackage = fetch.New.IsPresetPackage;
	const AssetLibrary::FetchStruct &files = fetch.HasOld ? fetch.OldFiles : fetch.NewFiles;
	PresetPackageClass package;
	if (record.IsPresetPackage && !PresetPackage_Read (files.Folder, package, error)) {
		return false;
	}
	for (size_t index = 0; index < package.Presets.size (); index ++) {
		const PackagePreset &preset = package.Presets[index];
		PresetClass *local = PresetMgrClass::Find_Preset (preset.Name.c_str ());
		if (preset.AskedFor && (local != NULL || fetch.HasOld)) {
			RecordItemStruct item;
			item.Name = preset.Name;
			item.Id = (local != NULL && local->Get_Class_ID () == preset.ClassId) ? local->Get_ID () : 0;
			item.PackageId = preset.Id;
			item.ClassId = preset.ClassId;
			record.Items.push_back (item);
		}
	}
	std::vector<TextWorkStruct> texts;
	if (fetch.HasOld && record.IsPresetPackage) {
		std::vector<PresetWorkStruct> work;
		std::vector<std::string> ignored;
		Match_Presets (package, record, false, work, texts, ignored);
		for (size_t index = 0; index < work.size (); index ++) {
			if (work[index].Record != NO_RECORD) {
				record.Items[work[index].Record].Installed (work[index].Fresh);
			}
		}
	}
	std::vector<FileWorkStruct> list;
	if (!Package_Files (package, files, record.IsPresetPackage, list, error)) {
		return false;
	}
	for (size_t index = 0; index < list.size (); index ++) {
		if (!File_Exists (Mod_Path (list[index].Target))) {
			record.Whole = false;
			continue;
		}
		RecordItemStruct item;
		item.Kind = KIND_FILE;
		item.Name = list[index].Target;
		if (fetch.HasOld) {
			item.Installed (list[index].Fresh);
		}
		record.Items.push_back (item);
	}
	record.Whole = record.Whole || record.IsPresetPackage;
	notes.push_back (fetch.HasOld ? "This package was installed by an older editor that kept no list of what it added; version " + Number_Text (fetch.From) +
		" was downloaded again to see what was changed since" :
		"This package was installed by an older editor that kept no list of what it added, and the library no longer gives version " + Number_Text (fetch.From) +
		"; so it is not known what was changed since");
	return true;
}


ItemStruct &
Add_Item (UpdateStruct &update, KIND kind, const std::string &name, STATE state, const std::string &here)
{
	ItemStruct item;
	static const char *letters = "pft";
	int number = 1;
	for (size_t index = 0; index < update.Items.size (); index ++) {
		number += (update.Items[index].Kind == kind) ? 1 : 0;
	}
	item.Key = letters[kind] + Number_Text (number);
	item.Kind = kind;
	item.Name = name;
	item.State = state;
	item.Here = here;
	update.Items.push_back (item);
	return update.Items.back ();
}


bool
Examine (const LibraryUpdateFetchStruct &fetch, bool sure, WorkClass &work, std::string &error)
{
	std::vector<PackageStruct> packages;
	if (!Load_Record (Mod_Path (""), packages, error)) {
		return false;
	}
	UpdateStruct &update = work.Update;
	update.Library = fetch.New.Address;
	update.Id = fetch.New.Id;
	update.Name = fetch.New.Name;
	update.Author = fetch.New.Author;
	update.Rights = fetch.New.Rights;
	update.Licence = fetch.New.Licence;
	update.To = fetch.New.Version;
	update.Bytes = fetch.New.Bytes;
	PackageStruct *recorded = Find_Package (packages, fetch.New.Address, fetch.New.Id);
	work.HadRecord = (recorded != NULL);
	if (work.HadRecord) {
		work.Record = *recorded;
	} else if (!Make_Record (fetch, work.Record, update.Notes, error)) {
		return false;
	}
	PackageStruct &record = work.Record;
	update.From = record.Version;
	if (fetch.New.IsPresetPackage != record.IsPresetPackage) {
		error = "the new version is another kind of package (presets instead of files, or the other way round), so it cannot update the old one";
		return false;
	}
	if (record.IsPresetPackage && !PresetPackage_Read (fetch.NewFiles.Folder, work.Package, error)) {
		return false;
	}
	std::set<size_t> matched;

	Match_Presets (work.Package, record, sure, work.Presets, work.Texts, update.Notes);
	bool any_left = false;
	bool never_saved = false;
	for (size_t index = 0; index < work.Presets.size (); index ++) {
		const PresetWorkStruct &one = work.Presets[index];
		if (one.Local != NULL && one.Record != NO_RECORD) {
			const RecordItemStruct &item = record.Items[one.Record];
			std::string here = Preset_Hash (one.Local);
			any_left = true;
			never_saved = never_saved || (item.Knows (here) && item.Hashes[0] != here);
		}
	}
	for (size_t index = 0; index < work.Presets.size (); index ++) {
		PresetWorkStruct &one = work.Presets[index];
		const PackagePreset &preset = work.Package.Presets[index];
		const RecordItemStruct *item = (one.Record != NO_RECORD) ? &record.Items[one.Record] : NULL;
		if (item != NULL) {
			matched.insert (one.Record);
		}
		std::string here = Preset_Hash (one.Local);
		STATE state = Decide (item, here, one.Fresh);
		if (state == STATE_REMOVED && (!any_left || never_saved)) {
			state = STATE_ADD;
		}
		if (!one.Problem.empty ()) {
			state = (item != NULL && one.Local != NULL) ? STATE_BLOCKED : STATE_CLASH;
		}
		one.Item = update.Items.size ();
		ItemStruct &shown = Add_Item (update, KIND_PRESET, preset.Name, state, here);
		shown.CanTake = one.Problem.empty ();
		shown.Note = one.Problem;
		shown.Id = (one.Local != NULL) ? one.Local->Get_ID () : 0;
		if (one.Local != NULL && one.Problem.empty () && !Same (one.Local->Get_Name (), preset.Name)) {
			shown.Note = std::string ("is now called ") + one.Local->Get_Name ();
		} else if (state == STATE_CLASH && one.Problem.empty () && !preset.AskedFor) {
			shown.Note = "used by the package";
		}
	}

	std::vector<FileWorkStruct> files;
	if (!Package_Files (work.Package, fetch.NewFiles, record.IsPresetPackage, files, error)) {
		return false;
	}
	PackageFinderClass finder;
	for (size_t index = 0; index < files.size (); index ++) {
		FileWorkStruct file = files[index];
		std::string name = File_Part (file.Target);
		for (size_t each = 0; each < record.Items.size (); each ++) {
			if (record.Items[each].Kind == KIND_FILE && Same (File_Part (record.Items[each].Name), name)) {
				file.Record = each;
			}
		}
		if (file.Record == NO_RECORD && !record.Whole) {
			continue;
		}
		std::vector<std::string> found = finder.In_Mod (name);
		std::string place;
		std::string problem;
		if (!record.IsPresetPackage && file.Record != NO_RECORD) {
			file.Target = record.Items[file.Record].Name;
		}
		for (size_t each = 0; each < found.size (); each ++) {
			if (Same (found[each], file.Target)) {
				place = found[each];
			}
		}
		if (place.empty () && found.size () == 1 && file.Record != NO_RECORD) {
			place = found[0];
			if (Same (place, record.Items[file.Record].Name)) {
				file.Old = place;
			} else {
				file.Target = place;
			}
		}
		if (found.size () > (place.empty () ? 0u : 1u)) {
			problem = "the mod has another file of that name: " + (Same (found[0], place) ? found[1] : found[0]);
		}
		std::string here = place.empty () ? std::string () : AssetLibrary::Hash_Of_File (Mod_Path (place));
		if (!place.empty () && here.empty ()) {
			error = "could not read " + place;
			return false;
		}
		const RecordItemStruct *item = (file.Record != NO_RECORD) ? &record.Items[file.Record] : NULL;
		STATE state = Decide (item, here, file.Fresh);
		std::string note;
		if (!problem.empty ()) {
			state = STATE_CLASH;
			note = problem;
		} else if (state == STATE_UNCHANGED && !file.Old.empty ()) {
			state = STATE_UPDATE;
		} else if (state == STATE_ADD) {
			bool same = false;
			if (finder.In_Game (name, file.Source, same)) {
				state = same ? STATE_UNCHANGED : ((item != NULL) ? STATE_ADD : STATE_CLASH);
				note = same ? "the game has it" : "replaces the game's own file of that name everywhere in this mod";
			}
		}
		if (!file.Old.empty () && problem.empty ()) {
			note = "moves from " + file.Old;
		}
		if (file.Record != NO_RECORD) {
			matched.insert (file.Record);
		}
		file.Item = update.Items.size ();
		ItemStruct &shown = Add_Item (update, KIND_FILE, file.Target, state, here);
		shown.CanTake = problem.empty ();
		shown.Note = note;
		work.Files.push_back (file);
	}

	for (size_t index = 0; index < work.Texts.size (); index ++) {
		TextWorkStruct &one = work.Texts[index];
		for (size_t each = 0; each < record.Items.size (); each ++) {
			if (record.Items[each].Kind == KIND_TEXT && Same (record.Items[each].Name, one.Text.Name)) {
				one.Record = each;
				matched.insert (each);
			}
		}
		TextStruct here;
		Read_Text (TranslateDBClass::Find_Object (one.Text.Name.c_str ()), here);
		std::string hash = here.Exists ? here.Hash () : std::string ();
		if (here.Exists && here.Shown != Shown_Text (here.English)) {
			one.Text.Shown = here.Shown;
		}
		one.Text.Name = here.Exists ? here.Name : one.Text.Name;
		one.Item = update.Items.size ();
		Add_Item (update, KIND_TEXT, one.Text.Name, Decide ((one.Record != NO_RECORD) ? &record.Items[one.Record] : NULL, hash, one.Text.Hash ()), hash);
	}

	for (size_t index = 0; index < record.Items.size (); index ++) {
		const RecordItemStruct &item = record.Items[index];
		if (matched.count (index) != 0) {
			continue;
		}
		std::string name = item.Name;
		bool there = false;
		if (item.Kind == KIND_PRESET) {
			PresetClass *preset = PresetMgrClass::Find_Preset (item.Id);
			there = (preset != NULL && preset->Get_Class_ID () == item.ClassId);
			name = there ? preset->Get_Name () : name;
		} else if (item.Kind == KIND_FILE) {
			there = File_Exists (Mod_Path (item.Name));
		} else {
			there = (TranslateDBClass::Find_Object (item.Name.c_str ()) != NULL);
		}
		if (there) {
			Add_Item (update, item.Kind, name, STATE_GONE, NO_LONGER_THERE).Id = (item.Kind == KIND_PRESET) ? item.Id : 0;
		}
	}
	const AJson *missing = work.Package.Manifest.Get ("missing_files");
	for (size_t index = 0; missing != NULL && missing->Is_Array () && index < missing->Items.size () && index < 20; index ++) {
		update.Notes.push_back (Utf8_To_Ansi (missing->Items[index].String) + " was already missing when the package was made");
	}
	return true;
}


void
Make_Target (WorkClass &work, const LibraryUpdateFetchStruct &fetch, StateClass &target)
{
	const std::vector<ItemStruct> &items = work.Update.Items;
	target.Library = work.Update.Library;
	target.PackageId = work.Update.Id;
	target.HasRecord = true;
	target.Record = work.Record;
	PackageStruct &record = target.Record;
	record.Version = fetch.New.Version;
	record.Name = fetch.New.Name;
	record.Sha256 = fetch.New.Sha256;
	record.Installed = (double)::time (NULL);
	target.Pool = &work.Package.Definitions;

	std::set<size_t> kept;
	for (size_t index = 0; index < work.Presets.size (); index ++) {
		const PresetWorkStruct &one = work.Presets[index];
		const PackagePreset &preset = work.Package.Presets[index];
		const ItemStruct &item = items[one.Item];
		if (item.Is_Written ()) {
			PresetStateStruct state;
			state.Id = one.Id;
			state.ClassId = preset.ClassId;
			state.Exists = true;
			state.Name = preset.Name;
			state.ParentId = one.ParentId;
			state.Comments = preset.Comments;
			state.Files = preset.Dependencies;
			state.Definition = preset.Definition;
			state.Physics = one.Physics;
			target.Presets.push_back (state);
		}
		size_t number = one.Record;
		if (number == NO_RECORD && item.Is_Written ()) {
			RecordItemStruct fresh;
			number = record.Items.size ();
			record.Items.push_back (fresh);
		}
		if (number != NO_RECORD) {
			RecordItemStruct &noted = record.Items[number];
			kept.insert (number);
			noted.PackageId = preset.Id;
			noted.ClassId = preset.ClassId;
			noted.Gone = false;
			if (item.Is_Written () || item.State == STATE_UNCHANGED) {
				noted.Name = preset.Name;
				noted.Id = one.Id;
				noted.Installed (one.Fresh);
			}
		}
	}

	for (size_t index = 0; index < work.Files.size (); index ++) {
		const FileWorkStruct &one = work.Files[index];
		const ItemStruct &item = items[one.Item];
		if (item.Is_Written ()) {
			FileStateStruct state;
			state.Path = one.Target;
			state.Exists = true;
			state.Source = one.Source;
			target.Files.push_back (state);
			std::string others[2] = { one.Old, "EditorCache\\" + File_Part (one.Target) };
			for (int each = 0; each < 2; each ++) {
				if (!others[each].empty () && File_Exists (Mod_Path (others[each]))) {
					FileStateStruct gone;
					gone.Path = others[each];
					target.Files.push_back (gone);
				}
			}
		}
		size_t number = one.Record;
		if (number == NO_RECORD && item.Is_Written ()) {
			RecordItemStruct fresh;
			fresh.Kind = KIND_FILE;
			number = record.Items.size ();
			record.Items.push_back (fresh);
		}
		if (number != NO_RECORD) {
			RecordItemStruct &noted = record.Items[number];
			kept.insert (number);
			noted.Gone = false;
			if (item.Is_Written () || item.State == STATE_UNCHANGED) {
				noted.Name = one.Target;
				noted.Installed (one.Fresh);
			}
		}
	}

	for (size_t index = 0; index < work.Texts.size (); index ++) {
		const TextWorkStruct &one = work.Texts[index];
		const ItemStruct &item = items[one.Item];
		if (item.Is_Written ()) {
			target.Texts.push_back (one.Text);
		}
		size_t number = one.Record;
		if (number == NO_RECORD && item.Is_Written ()) {
			RecordItemStruct fresh;
			fresh.Kind = KIND_TEXT;
			number = record.Items.size ();
			record.Items.push_back (fresh);
		}
		if (number != NO_RECORD) {
			RecordItemStruct &noted = record.Items[number];
			kept.insert (number);
			noted.Gone = false;
			if (item.Is_Written () || item.State == STATE_UNCHANGED) {
				noted.Name = one.Text.Name;
				noted.Id = (unsigned)one.Text.Id;
				noted.Installed (one.Text.Hash ());
			}
		}
	}

	std::vector<RecordItemStruct> all;
	for (size_t index = 0; index < record.Items.size (); index ++) {
		RecordItemStruct &noted = record.Items[index];
		bool there = (kept.count (index) != 0);
		for (size_t each = 0; each < items.size () && !there; each ++) {
			there = items[each].State == STATE_GONE && items[each].Kind == noted.Kind &&
				((noted.Kind == KIND_PRESET) ? items[each].Id == noted.Id : Same (items[each].Name, noted.Name));
			noted.Gone = noted.Gone || there;
		}
		if (there) {
			all.push_back (noted);
		}
	}
	record.Items.swap (all);
	return ;
}


AJson
Hashes_Of (const StateClass &state)
{
	AJson list = AJson::Make_Array ();
	for (size_t index = 0; index < state.Presets.size (); index ++) {
		list.Add (AJson::Make_String (Preset_Hash (PresetMgrClass::Find_Preset (state.Presets[index].Id))));
	}
	for (size_t index = 0; index < state.Files.size (); index ++) {
		std::string full = Mod_Path (state.Files[index].Path);
		list.Add (AJson::Make_String (File_Exists (full) ? AssetLibrary::Hash_Of_File (full) : std::string ()));
	}
	for (size_t index = 0; index < state.Texts.size (); index ++) {
		TextStruct here;
		Read_Text (TranslateDBClass::Find_Object ((uint32)state.Texts[index].Id), here);
		list.Add (AJson::Make_String (here.Exists ? here.Hash () + here.Shown : std::string ()));
	}
	return list;
}


void
Add_Numbers (const StateClass &state, std::vector<uint32> &ids)
{
	for (size_t index = 0; index < state.Presets.size (); index ++) {
		ids.push_back (state.Presets[index].Id);
		if (state.Presets[index].Physics != NULL) {
			ids.push_back (state.Presets[index].Physics->Get_ID ());
		}
	}
	return ;
}


bool
Check_Out (const StateClass &target, std::string &error)
{
	std::set<uint32> classes;
	for (size_t index = 0; index < target.Presets.size (); index ++) {
		bool undo_check_out = false;
		if (classes.insert (target.Presets[index].ClassId).second && !PresetMgrClass::Check_Out_Database (target.Presets[index].ClassId, &undo_check_out)) {
			error = "could not check out the preset database";
			return false;
		}
	}
	return true;
}


bool
Put_Safely (StateClass &target, const char *backup_name, AJson &about, std::string &folder, StateClass &before, DoneStruct &done, std::string &error)
{
	if (!Check_Put (target, error) || !Check_Out (target, error)) {
		error += ". Nothing was changed";
		return false;
	}
	std::vector<PackageStruct> packages;
	if (!Load_Record (Mod_Path (""), packages, error)) {
		return false;
	}
	if (!Save_Backup (target, backup_name, Find_Package (packages, target.Library, target.PackageId), about, folder, before, error)) {
		return false;
	}
	std::vector<std::string> made;
	bool ok = Put (target, &made, done, error);
	if (!ok) {
		before.MadeFolders = made;
		DoneStruct back;
		std::string why;
		if (Put (before, NULL, back, why)) {
			error += ". Everything was put back as it was";
			about.Set ("stage", AJson::Make_String ("failed, put back"));
			Write_Text (folder + "\\update.json", about.Dump ());
		} else {
			error += ". Putting everything back failed as well (" + why + "). Copies of what there was are in " + folder + "; library-update-undo tries it again";
		}
		return false;
	}
	AJson folders = AJson::Make_Array ();
	for (size_t index = 0; index < made.size (); index ++) {
		folders.Add (AJson::Make_String (Ansi_To_Utf8 (made[index].substr (Mod_Path ("").size () + 1))));
	}
	about.Set ("made_folders", folders);
	about.Set ("after", Hashes_Of (target));
	about.Set ("stage", AJson::Make_String ("applied"));
	if (!Write_Text (folder + "\\update.json", about.Dump ())) {
		about.Set ("not_noted", AJson::Make_Bool (true));
	}
	return true;
}


void
Done_Json (const DoneStruct &done, const std::string &folder, AJson &result)
{
	result.Set ("presets_changed", AJson::Make_Number ((double)done.Presets.size ()));
	result.Set ("files_changed", AJson::Make_Number ((double)done.Files.size ()));
	result.Set ("objects_rebuilt", AJson::Make_Number (done.Rebuilt));
	result.Set ("backup", AJson::Make_String (Ansi_To_Utf8 (folder.substr (Mod_Path ("").size () + 1))));
	if (done.RestartNeeded) {
		result.Set ("restart_needed", AJson::Make_String ("A replaced skeleton or animation that was already loaded shows only after the editor is started again."));
	}
	if (!done.Presets.empty ()) {
		result.Set ("note", AJson::Make_String ("The files are in the mod already; the presets are not on disk yet: save the presets (presets_save)."));
	}
	return ;
}


bool
Undo_Backup (const std::string &folder, bool only_when_unchanged, bool sure, std::string &question, AJson &result, std::string &error)
{
	AJson about;
	StateClass before;
	if (!Load_Backup (folder, about, before, error)) {
		return false;
	}
	std::string name = about.Get_String ("name");
	LibraryShareClass share;
	if (EditorCollabClass::Is_Joined ()) {
		if (sure && !share.Begin (before.Library, before.PackageId, error)) {
			error = Utf8_To_Ansi (error);
			while (!error.empty () && error[error.size () - 1] == '.') {
				error.erase (error.size () - 1);
			}
			return false;
		}
		std::vector<PackageStruct> packages;
		if (!Load_Record (Mod_Path (""), packages, error)) {
			return false;
		}
		PackageStruct *there = Find_Package (packages, before.Library, before.PackageId);
		int version = (there != NULL) ? there->Version : 0;
		if (about.Get_String ("stage") == "applied" && version != (int)about.Get_Number ("to")) {
			error = "\"" + Utf8_To_Ansi (name) + "\" is not at version " + Number_Text ((int)about.Get_Number ("to")) + " any more: somebody else in the shared session updated it or put it back after you. "
				"Only the last one who changed it can undo that. Nothing was changed";
			return false;
		}
	}
	std::string versions = "version " + Number_Text ((int)about.Get_Number ("to")) + " to version " + Number_Text ((int)about.Get_Number ("from"));

	std::string lost;
	int count = 0;
	const AJson *after = about.Get ("after");
	AJson now = Hashes_Of (before);
	size_t files = before.Presets.size ();
	size_t texts = files + before.Files.size ();
	for (size_t index = 0; after != NULL && index < after->Items.size () && index < now.Items.size (); index ++) {
		const std::string &here = now.Items[index].String;
		std::string old;
		std::string what;
		if (index < files) {
			const PresetStateStruct &preset = before.Presets[index];
			old = preset.Exists ? Preset_Hash (preset.Definition, preset.Physics, preset.ParentId, preset.Comments, preset.Files) : std::string ();
			PresetClass *local = PresetMgrClass::Find_Preset (preset.Id);
			what = (local != NULL) ? local->Get_Name () : preset.Name;
		} else if (index < texts) {
			const FileStateStruct &file = before.Files[index - files];
			old = file.Exists ? AssetLibrary::Hash_Of_File (file.Source) : std::string ();
			what = file.Path;
		} else {
			const TextStruct &text = before.Texts[index - texts];
			old = text.Exists ? text.Hash () + text.Shown : std::string ();
			what = text.Name;
		}
		if (here != after->Items[index].String && here != old && !here.empty ()) {
			if (++ count <= 8) {
				lost += (lost.empty () ? "" : ", ") + Ansi_To_Utf8 (what);
			}
		}
	}
	if (count > 8) {
		lost += " and " + Number_Text (count - 8) + " more";
	}
	if (only_when_unchanged && count > 0) {
		error = "the last change was an update from the asset library, and these were changed after it: " + Utf8_To_Ansi (lost) +
			". Use library_update_undo (or Tools > Asset Library > Updates), which asks first";
		return false;
	}
	if (!Check_Put (before, error)) {
		error += ". Nothing was changed";
		return false;
	}
	int gone = 0;
	for (size_t index = 0; index < before.Presets.size (); index ++) {
		gone += before.Presets[index].Exists ? 0 : 1;
	}
	question = "Undo the last library update?\n\n\"" + name + "\" goes back from " + versions + ".";
	if (gone > 0) {
		question += "\n\n" + Number_Text (gone) + " preset(s) that came with the update are taken out. Objects placed from them in other levels of this mod would be lost.";
	}
	if (count > 0) {
		question += "\n\nChanged after the update, and put back too: " + lost + ". A copy is kept in the mod's .backups folder.";
	}
	question += EditorLibraryShare_Question ();
	if (!sure) {
		return true;
	}

	AJson safety = AJson::Make_Object ();
	safety.Set ("name", AJson::Make_String (name));
	std::string safety_folder;
	StateClass current;
	DoneStruct done;
	if (!Put_Safely (before, "library-undo", safety, safety_folder, current, done, error)) {
		return false;
	}
	about.Set ("stage", AJson::Make_String ("undone"));
	bool noted = Write_Text (folder + "\\update.json", about.Dump ());
	Preset_Library_Undone (folder);
	if (before.HasRecord) {
		AssetLibrary::PlanStruct plan;
		plan.Address = before.Library;
		plan.Id = before.PackageId;
		plan.Version = before.Record.Version;
		plan.Name = before.Record.Name;
		AssetLibrary::Note_Install (plan, EditorLibrary_Mod_Folder ());
	}
	result = AJson::Make_Object ();
	result.Set ("undone", AJson::Make_String (name));
	result.Set ("version", AJson::Make_Number (about.Get_Number ("from")));
	Done_Json (done, safety_folder, result);
	if (!noted) {
		result.Set ("not_noted", AJson::Make_String ("This could not be noted in the backup folder, so the same update is offered for undoing again."));
	}
	share.Finish ("put back", done.Presets, done.Files, result);
	return true;
}


bool									HasPlan		= false;
LibraryUpdateFetchStruct		PlanFetch;
UpdateStruct						PlanUpdate;
int									PlanNumber	= 0;

void
Forget_Plan (void)
{
	if (HasPlan) {
		AssetLibrary::Throw_Away (PlanFetch.NewFiles);
		AssetLibrary::Throw_Away (PlanFetch.OldFiles);
		HasPlan = false;
	}
	return ;
}

}


bool
EditorLibraryUpdate_Fetch (const std::string &id, LibraryUpdateFetchStruct &fetch, std::string &error, const volatile long *stop)
{
	fetch = LibraryUpdateFetchStruct ();
	AssetLibrary::SettingsStruct settings;
	AssetLibrary::Load_Settings (settings);
	if (!settings.Enabled) {
		error = AssetLibrary::OFF_TEXT;
		return false;
	}
	std::vector<PackageStruct> packages;
	std::string why;
	if (!Load_Record (Mod_Path (""), packages, why)) {
		error = Ansi_To_Utf8 (why);
		return false;
	}
	fetch.From = AssetLibrary::Installed_Version (Mod_Path (""), id);
	if (fetch.From < 1) {
		error = "This mod has no package \"" + AssetLibrary::Clean (id, 60) + "\" from the library in the settings. library_install installs one.";
		return false;
	}
	if (!AssetLibrary::Plan (id, 0, fetch.New, error, stop)) {
		return false;
	}
	if (fetch.New.Version < fetch.From) {
		error = "The library now has version " + Number_Text (fetch.New.Version) + ", which is older than version " + Number_Text (fetch.From) + " in this mod.";
		return false;
	}
	if (!AssetLibrary::Fetch (fetch.New, fetch.NewFiles, error, stop)) {
		return false;
	}
	if (Find_Package (packages, settings.Address, id) == NULL) {
		if (fetch.New.Version == fetch.From) {
			fetch.HasOld = AssetLibrary::Fetch (fetch.New, fetch.OldFiles, why, stop);
		} else {
			fetch.HasOld = AssetLibrary::Plan_Older (fetch.New, fetch.From, fetch.Old, why, stop) && AssetLibrary::Fetch (fetch.Old, fetch.OldFiles, why, stop);
		}
	}
	if (stop != NULL && *stop != 0) {
		AssetLibrary::Throw_Away (fetch.NewFiles);
		AssetLibrary::Throw_Away (fetch.OldFiles);
		error = "stopped";
		return false;
	}
	return true;
}


bool
EditorLibraryUpdate_Is_Allowed (std::string &error)
{
	return EditorLibraryShare_Is_Allowed (error);
}


bool
EditorLibraryUpdate_Plan (const LibraryUpdateFetchStruct &fetch, AJson &result, std::string &error)
{
	Forget_Plan ();
	PlanFetch = fetch;
	HasPlan = true;
	WorkClass work;
	std::string why;
	if (!Examine (PlanFetch, false, work, why)) {
		Forget_Plan ();
		error = Ansi_To_Utf8 (why);
		return false;
	}
	PlanUpdate = work.Update;
	char code[48];
	::sprintf (code, "plan%d-%08x", ++ PlanNumber, (unsigned)::GetTickCount ());
	PlanUpdate.Code = code;
	result = PlanUpdate.To_Json ();
	if (!EditorLibraryUpdate_Is_Allowed (why)) {
		result.Set ("cannot_be_applied_now", AJson::Make_String (why));
	}
	return true;
}


bool
EditorLibraryUpdate_Apply (const std::string &plan, const std::vector<std::string> &take, const std::vector<std::string> &keep, bool rest_keep,
	bool sure, std::string &question, AJson &result, std::string &error)
{
	question.erase ();
	std::string why;
	if (!EditorLibraryUpdate_Is_Allowed (error)) {
		return false;
	}
	if (!HasPlan || plan != PlanUpdate.Code) {
		error = "There is no such plan (any more); make one with library_update_plan.";
		return false;
	}
	UpdateStruct wanted = PlanUpdate;
	if (!Answer (wanted, take, keep, rest_keep, why)) {
		error = Ansi_To_Utf8 (why);
		return false;
	}
	LibraryShareClass share;
	if (sure && !share.Begin (PlanFetch.New.Address, PlanFetch.New.Id, error)) {
		return false;
	}

	WorkClass work;
	if (!Examine (PlanFetch, sure, work, why)) {
		error = Ansi_To_Utf8 (why);
		return false;
	}
	std::string changed = Changed_Since (PlanUpdate, work.Update);
	if (!changed.empty ()) {
		error = "The mod was changed after this plan was made (" + Ansi_To_Utf8 (changed) + "), so nothing was updated. Make a new plan.";
		return false;
	}
	for (size_t index = 0; index < work.Update.Items.size (); index ++) {
		if (work.Update.Items[index].State == STATE_BLOCKED) {
			error = "This package cannot be updated: " + Ansi_To_Utf8 (work.Update.Items[index].Name + ": " + work.Update.Items[index].Note) + ". Nothing was changed.";
			return false;
		}
		work.Update.Items[index].Take = wanted.Items[index].Take;
	}
	bool nothing = (work.Update.From == work.Update.To);
	for (size_t index = 0; index < work.Update.Items.size () && nothing; index ++) {
		nothing = !work.Update.Items[index].Is_Written ();
	}
	if (nothing) {
		result = AJson::Make_Object ();
		result.Set ("nothing_to_do", AJson::Make_Bool (true));
		result.Set ("message", AJson::Make_String ("Nothing was changed: the mod already has this version, apart from what stays yours."));
		return true;
	}

	StateClass target;
	Make_Target (work, PlanFetch, target);
	if (!Check_Put (target, why)) {
		error = Ansi_To_Utf8 (why) + ". Nothing was changed.";
		return false;
	}
	question = work.Update.Question () + EditorLibraryShare_Question ();
	if (!sure) {
		return true;
	}

	AJson about = AJson::Make_Object ();
	about.Set ("name", AJson::Make_String (work.Update.Name));
	about.Set ("from", AJson::Make_Number (work.Update.From));
	about.Set ("to", AJson::Make_Number (work.Update.To));
	std::string folder;
	StateClass before;
	DoneStruct done;
	std::vector<uint32> ids;
	Add_Numbers (target, ids);
	if (!Put_Safely (target, "library-update", about, folder, before, done, why)) {
		error = Ansi_To_Utf8 (why) + ".";
		return false;
	}
	Add_Numbers (before, ids);
	Preset_Library_Changed (ids, folder);
	AssetLibrary::Note_Install (PlanFetch.New, EditorLibrary_Mod_Folder ());

	result = AJson::Make_Object ();
	result.Set ("updated", AJson::Make_String (work.Update.Name));
	result.Set ("id", AJson::Make_String (work.Update.Id));
	result.Set ("from_version", AJson::Make_Number (work.Update.From));
	result.Set ("version", AJson::Make_Number (work.Update.To));
	Done_Json (done, folder, result);
	AJson stays = AJson::Make_Array ();
	for (size_t index = 0; index < work.Update.Items.size () && stays.Items.size () < 200; index ++) {
		const ItemStruct &item = work.Update.Items[index];
		if (item.State != STATE_UNCHANGED && !item.Is_Written ()) {
			stays.Add (AJson::Make_String (Ansi_To_Utf8 (item.Name + ": " + What_Happens (item))));
		}
	}
	result.Set ("stayed_as_it_was", stays);
	result.Set ("undo", AJson::Make_String ("library_update_undo puts everything back; preset_undo does too, while it is the last preset change"));
	if (about.Has ("not_noted")) {
		result.Set ("not_noted", AJson::Make_String ("The backup folder could not be completed; undoing works, but cannot tell what is changed after this."));
	}
	share.Finish ("updated", done.Presets, done.Files, result);
	Forget_Plan ();
	return true;
}


bool
EditorLibraryUpdate_Undo (bool sure, std::string &question, AJson &result, std::string &error)
{
	if (!EditorLibraryUpdate_Is_Allowed (error)) {
		return false;
	}
	std::string folder = Last_Update ();
	std::string why;
	if (folder.empty ()) {
		error = "There is no library update to undo in this mod.";
		return false;
	}
	if (!Undo_Backup (folder, false, sure, question, result, why)) {
		error = Ansi_To_Utf8 (why) + ".";
		return false;
	}
	return true;
}


bool
EditorLibraryUpdate_Undo_Step (const std::string &backup, std::string &result, std::string &error)
{
	std::string question;
	AJson answer;
	if (!EditorLibraryUpdate_Is_Allowed (error)) {
		error = "The last change was an update from the asset library. " + error;
		return false;
	}
	if (!Undo_Backup (backup, true, true, question, answer, error)) {
		return false;
	}
	result = AssetLibrary::Ascii_Json (answer);
	return true;
}


bool
EditorLibraryUpdate_Note (const AssetLibrary::PlanStruct &plan, const AssetLibrary::FetchStruct &fetch, bool whole, const AJson &import, std::string &error)
{
	std::vector<PackageStruct> packages;
	if (!Load_Record (Mod_Path (""), packages, error)) {
		return false;
	}
	PackageStruct *there = Find_Package (packages, plan.Address, plan.Id);
	if (there == NULL) {
		packages.push_back (PackageStruct ());
		there = &packages.back ();
		there->Whole = whole;
	}
	there->Library = plan.Address;
	there->Id = plan.Id;
	there->Version = plan.Version;
	there->Name = plan.Name;
	there->Sha256 = plan.Sha256;
	there->IsPresetPackage = plan.IsPresetPackage;
	there->Whole = there->Whole || whole;
	there->Installed = (double)::time (NULL);

	std::map<std::string, unsigned> numbers;
	AJson manifest;
	if (plan.IsPresetPackage && Read_Json (fetch.Folder + "\\package.json", manifest)) {
		const AJson *presets = manifest.Get ("presets");
		for (size_t index = 0; presets != NULL && index < presets->Items.size (); index ++) {
			numbers[Lower (Utf8_To_Ansi (presets->Items[index].Get_String ("name")))] = (unsigned)presets->Items[index].Get_Number ("id");
		}
	}
	const AJson *list = import.Get ("presets_added");
	for (size_t index = 0; list != NULL && index < list->Items.size (); index ++) {
		PresetClass *preset = PresetMgrClass::Find_Preset ((uint32)list->Items[index].Get_Number ("id"));
		if (preset == NULL) {
			continue;
		}
		RecordItemStruct item;
		item.Name = preset->Get_Name ();
		item.Id = preset->Get_ID ();
		item.ClassId = preset->Get_Class_ID ();
		item.PackageId = numbers[Lower (item.Name)];
		item.Installed (Preset_Hash (preset));
		RecordItemStruct *old = there->Find (KIND_PRESET, item.Name);
		if (old != NULL) {
			*old = item;
		} else {
			there->Items.push_back (item);
		}
	}
	list = import.Get ("files");
	for (size_t index = 0; list != NULL && index < list->Items.size (); index ++) {
		std::string result = list->Items[index].Get_String ("result");
		if (result != "added" && result != "replaced") {
			continue;
		}
		RecordItemStruct item;
		item.Kind = KIND_FILE;
		item.Name = Utf8_To_Ansi (list->Items[index].Get_String ("path"));
		item.Installed (AssetLibrary::Hash_Of_File (Mod_Path (item.Name)));
		RecordItemStruct *old = there->Find (KIND_FILE, item.Name);
		if (old != NULL) {
			*old = item;
		} else {
			there->Items.push_back (item);
		}
	}
	list = import.Get ("strings_added");
	for (size_t index = 0; list != NULL && index < list->Items.size (); index ++) {
		TextStruct text;
		Read_Text (TranslateDBClass::Find_Object (Utf8_To_Ansi (list->Items[index].String).c_str ()), text);
		if (text.Exists && there->Find (KIND_TEXT, text.Name) == NULL) {
			RecordItemStruct item;
			item.Kind = KIND_TEXT;
			item.Name = text.Name;
			item.Id = (unsigned)text.Id;
			item.Installed (text.Hash ());
			there->Items.push_back (item);
		}
	}
	return Save_Record (Mod_Path (""), packages, error);
}


class LibraryUpdatesDialogClass : public CDialog
{
public:
	LibraryUpdatesDialogClass (CWnd *parent) : CDialog (IDD_LIBRARY_UPDATES, parent), Filling (false) {}

protected:
	void Complain (const std::string &utf8, bool good = false)
	{
		MessageBoxW (Utf8_To_Wide (utf8).c_str (), L"Asset Library Updates",
			MB_OK | (::Is_Hidden_Run () ? MB_ICONQUESTION : (good ? MB_ICONINFORMATION : MB_ICONEXCLAMATION)));
	}

	int MessageBoxW (const wchar_t *text, const wchar_t *title, UINT type)
	{
		return ::MessageBoxW (m_hWnd, text, title, type);
	}

	void Say (const std::string &utf8)
	{
		::SetWindowTextW (GetDlgItem (IDC_LUP_TEXT)->m_hWnd, Utf8_To_Wide (utf8).c_str ());
	}

	HWND List (void)		{ return GetDlgItem (IDC_LUP_LIST)->m_hWnd; }
	HWND Choice (void)	{ return GetDlgItem (IDC_LUP_PACKAGE)->m_hWnd; }

	void Clear_Plan (void)
	{
		Shown = UpdateStruct ();
		Filling = true;
		ListView_DeleteAllItems (List ());
		Filling = false;
		GetDlgItem (IDOK)->EnableWindow (FALSE);
	}

	void Fill_Packages (const AJson *newer)
	{
		int chosen = (int)::SendMessageW (Choice (), CB_GETCURSEL, 0, 0);
		std::string error;
		::SendMessageW (Choice (), CB_RESETCONTENT, 0, 0);
		if (!AssetLibrary::Installed_Packages (EditorLibrary_Mod_Folder (), Packages, error)) {
			Say (error);
		}
		int first = -1;
		for (size_t index = 0; index < Packages.size (); index ++) {
			std::string text = Packages[index].Name + " (version " + Number_Text (Packages[index].Version);
			const AJson *list = (newer != NULL) ? newer->Get ("updates") : NULL;
			for (size_t each = 0; list != NULL && each < list->Items.size (); each ++) {
				if (list->Items[each].Get_String ("id") == Packages[index].Id) {
					text += "; version " + Number_Text ((int)list->Items[each].Get_Number ("version")) + " is out";
					first = (first < 0) ? (int)index : first;
				}
			}
			::SendMessageW (Choice (), CB_ADDSTRING, 0, (LPARAM)Utf8_To_Wide (text + ")").c_str ());
		}
		if (newer == NULL || first < 0) {
			first = (chosen >= 0 && chosen < (int)Packages.size ()) ? chosen : 0;
		}
		::SendMessageW (Choice (), CB_SETCURSEL, Packages.empty () ? (WPARAM)-1 : first, 0);
		GetDlgItem (IDC_LUP_SHOW)->EnableWindow (!Packages.empty ());
		GetDlgItem (IDC_LUP_LOOK)->EnableWindow (!Packages.empty ());
		GetDlgItem (IDC_LUP_UNDO)->EnableWindow (!Last_Update ().empty ());
	}

	void Look (void)
	{
		AJson result;
		std::string error;
		bool ok = false;
		{
			CWaitCursor wait_cursor;
			ok = AssetLibrary::Updates (EditorLibrary_Mod_Folder (), result, error);
		}
		if (!ok) {
			Complain (error);
			return ;
		}
		Clear_Plan ();
		Fill_Packages (&result);
		const AJson *list = result.Get ("updates");
		int count = (list != NULL) ? (int)list->Items.size () : 0;
		Say ((count == 0) ? std::string ("Nothing in this mod has a newer version.") :
			Number_Text (count) + ((count == 1) ? " package has a newer version." : " packages have a newer version.") + " Click Show changes to see what it would change.");
	}

	void Show_Row (int row)
	{
		const ItemStruct &item = Shown.Items[Rows[row]];
		std::string text = What_Happens (item);
		LVITEMA cell = { 0 };
		cell.iSubItem = 2;
		cell.pszText = (char *)text.c_str ();
		::SendMessageA (List (), LVM_SETITEMTEXTA, row, (LPARAM)&cell);
	}

	void Show_Changes (void)
	{
		int chosen = (int)::SendMessageW (Choice (), CB_GETCURSEL, 0, 0);
		if (chosen < 0 || chosen >= (int)Packages.size ()) {
			return ;
		}
		Clear_Plan ();
		Say ("Downloading and comparing...");
		GetDlgItem (IDC_LUP_TEXT)->UpdateWindow ();
		LibraryUpdateFetchStruct fetch;
		AJson result;
		std::string error;
		bool ok = false;
		{
			CWaitCursor wait_cursor;
			ok = EditorLibraryUpdate_Fetch (Packages[chosen].Id, fetch, error) && EditorLibraryUpdate_Plan (fetch, result, error);
		}
		if (!ok) {
			Say ("");
			Complain (error);
			return ;
		}
		Shown = PlanUpdate;

		static const STATE order[] = { STATE_BLOCKED, STATE_CHANGED, STATE_MAYBE_CHANGED, STATE_CLASH, STATE_REMOVED, STATE_UPDATE, STATE_ADD, STATE_GONE, STATE_UNCHANGED };
		Rows.clear ();
		for (int state = 0; state < 9; state ++) {
			for (size_t index = 0; index < Shown.Items.size (); index ++) {
				if (Shown.Items[index].State == order[state]) {
					Rows.push_back (index);
				}
			}
		}
		Filling = true;
		for (size_t row = 0; row < Rows.size (); row ++) {
			const ItemStruct &item = Shown.Items[Rows[row]];
			LVITEMA cell = { 0 };
			cell.mask = LVIF_TEXT;
			cell.iItem = (int)row;
			cell.pszText = (char *)item.Name.c_str ();
			::SendMessageA (List (), LVM_INSERTITEMA, 0, (LPARAM)&cell);
			cell.iSubItem = 1;
			cell.pszText = (char *)Kind_Name (item.Kind);
			::SendMessageA (List (), LVM_SETITEMTEXTA, row, (LPARAM)&cell);
			Show_Row ((int)row);
			if (!item.Is_Question ()) {
				ListView_SetItemState (List (), (int)row, INDEXTOSTATEIMAGEMASK (0), LVIS_STATEIMAGEMASK);
			}
		}
		Filling = false;
		std::string text = Shown.Summary ();
		for (size_t index = 0; index < Shown.Notes.size () && index < 3; index ++) {
			text += "\n" + Ansi_To_Utf8 (Shown.Notes[index]) + ".";
		}
		if (Shown.Is_Nothing ()) {
			text += "\nThere is nothing to update.";
		}
		Say (text);
		GetDlgItem (IDOK)->EnableWindow (!Shown.Is_Nothing () && !Shown.Has_State (STATE_BLOCKED));
	}

	void Update (void)
	{
		std::vector<std::string> take;
		for (size_t index = 0; index < Shown.Items.size (); index ++) {
			if (Shown.Items[index].Is_Question () && Shown.Items[index].Take) {
				take.push_back (Shown.Items[index].Key);
			}
		}
		std::string question;
		std::string error;
		AJson result;
		std::vector<std::string> none;
		if (!EditorLibraryUpdate_Apply (Shown.Code, take, none, true, false, question, result, error)) {
			Complain (error);
			return ;
		}
		if (question.empty ()) {
			Complain (result.Get_String ("message"), true);
			return ;
		}
		if (MessageBoxW (Utf8_To_Wide ("Update this package in the mod?\n\n" + question).c_str (), L"Asset Library Updates", MB_YESNO | MB_ICONQUESTION) != IDYES) {
			return ;
		}
		bool ok = false;
		{
			CWaitCursor wait_cursor;
			ok = EditorLibraryUpdate_Apply (Shown.Code, take, none, true, true, question, result, error);
		}
		Finish (ok, "Updated. The files are in the mod; the presets are written when you save the presets.", result, error);
	}

	void Undo (void)
	{
		std::string question;
		std::string error;
		AJson result;
		if (!EditorLibraryUpdate_Undo (false, question, result, error)) {
			Complain (error);
			return ;
		}
		if (MessageBoxW (Utf8_To_Wide (question).c_str (), L"Asset Library Updates", MB_YESNO | MB_ICONQUESTION) != IDYES) {
			return ;
		}
		bool ok = false;
		{
			CWaitCursor wait_cursor;
			ok = EditorLibraryUpdate_Undo (true, question, result, error);
		}
		Finish (ok, "The last library update was undone. The presets are written when you save the presets.", result, error);
	}

	void Finish (bool ok, const std::string &text, const AJson &result, const std::string &error)
	{
		Clear_Plan ();
		Fill_Packages (NULL);
		const AJson *shared = ok ? result.Get ("shared_session") : NULL;
		Say (ok ? text + ((shared != NULL) ? "\n" + shared->Get_String ("message") : std::string ()) : std::string ());
		std::string restart = ok ? result.Get_String ("restart_needed") : std::string ();
		if (!ok) {
			Complain (error);
		} else if (!restart.empty ()) {
			Complain (restart, true);
		}
	}

	virtual BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		ListView_SetExtendedListViewStyle (List (), LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);
		static const char *titles[] = { "Name (tick to take the package's version)", "Kind", "What happens" };
		static const int widths[] = { 220, 50, 300 };
		CClientDC screen (this);
		for (int index = 0; index < 3; index ++) {
			LVCOLUMNA column = { 0 };
			column.mask = LVCF_TEXT | LVCF_WIDTH;
			column.cx = ::MulDiv (widths[index], screen.GetDeviceCaps (LOGPIXELSX), 96);
			column.pszText = (char *)titles[index];
			::SendMessageA (List (), LVM_INSERTCOLUMNA, index, (LPARAM)&column);
		}
		Clear_Plan ();
		Fill_Packages (NULL);
		AssetLibrary::SettingsStruct settings;
		AssetLibrary::Load_Settings (settings);
		if (!settings.Enabled) {
			Say ("The library is off, so it cannot be asked for updates.");
			GetDlgItem (IDC_LUP_LOOK)->EnableWindow (FALSE);
			GetDlgItem (IDC_LUP_SHOW)->EnableWindow (FALSE);
		} else if (Packages.empty ()) {
			Say ("Nothing in this mod came from this library.");
		} else {
			Say ("These packages in this mod came from the library. Look for updates asks it for newer versions.");
		}
		std::string why;
		if (!EditorLibraryUpdate_Is_Allowed (why)) {
			Say (why);
		}
		return TRUE;
	}

	virtual BOOL OnCommand (WPARAM wparam, LPARAM lparam)
	{
		if (LOWORD (wparam) == IDC_LUP_PACKAGE && HIWORD (wparam) == CBN_SELCHANGE) {
			Clear_Plan ();
			Say ("Click Show changes to see what the newest version would change.");
			return TRUE;
		}
		if (HIWORD (wparam) == BN_CLICKED) {
			switch (LOWORD (wparam)) {
				case IDC_LUP_LOOK:	Look ();				return TRUE;
				case IDC_LUP_SHOW:	Show_Changes ();	return TRUE;
				case IDC_LUP_UNDO:	Undo ();				return TRUE;
			}
		}
		return CDialog::OnCommand (wparam, lparam);
	}

	virtual BOOL OnNotify (WPARAM wparam, LPARAM lparam, LRESULT *result)
	{
		NMLISTVIEW *change = (NMLISTVIEW *)lparam;
		if (wparam == IDC_LUP_LIST && !Filling && change->iItem >= 0 && change->iItem < (int)Rows.size () && (change->uChanged & LVIF_STATE) != 0) {
			ItemStruct &item = Shown.Items[Rows[change->iItem]];
			bool box = ((change->uNewState ^ change->uOldState) & LVIS_STATEIMAGEMASK) != 0;
			if (box && change->hdr.code == LVN_ITEMCHANGING && !item.Is_Question ()) {
				*result = TRUE;
				return TRUE;
			}
			if (box && change->hdr.code == LVN_ITEMCHANGED && item.Is_Question ()) {
				item.Take = (ListView_GetCheckState (List (), change->iItem) != FALSE);
				Show_Row (change->iItem);
			}
		}
		return CDialog::OnNotify (wparam, lparam, result);
	}

	virtual void OnOK (void)
	{
		if (GetDlgItem (IDOK)->IsWindowEnabled ()) {
			Update ();
		}
		return ;
	}

private:
	std::vector<AssetLibrary::InstalledStruct>	Packages;
	UpdateStruct											Shown;
	std::vector<size_t>									Rows;
	bool														Filling;
};


void
EditorLibraryUpdate_Show (CWnd *parent)
{
	LibraryUpdatesDialogClass dialog (parent);
	dialog.DoModal ();
	return ;
}
