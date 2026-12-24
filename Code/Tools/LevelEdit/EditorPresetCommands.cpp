// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorcollab.h"
#include "editorpresetcommands.h"
#include "editorundodata.h"
#include "editoredithistory.h"
#include "undomgr.h"
#include "EditorLibraryUpdate.h"
#include "editorcommands.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "preset.h"
#include "presetmgr.h"
#include "presetslibform.h"
#include "definition.h"
#include "definitionmgr.h"
#include "definitionfactory.h"
#include "definitionfactorymgr.h"
#include "definitionclassids.h"
#include "definitionutils.h"
#include "parameter.h"
#include "simpleparameter.h"
#include "phys.h"
#include "utils.h"
#include "filemgr.h"
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
#include <map>
#include <set>

namespace
{

std::string
Lower (const std::string &text)
{
	std::string out = text;
	for (size_t index = 0; index < out.size (); index ++) {
		out[index] = (char)::tolower ((unsigned char)out[index]);
	}
	return out;
}

bool
Is (const std::string &text, const char *word)
{
	return ::lstrcmpi (text.c_str (), word) == 0;
}

std::string
Name_Of (PresetClass *preset)
{
	return (preset != NULL && preset->Get_Name () != NULL) ? preset->Get_Name () : "";
}

std::string
Count_Text (int count, const char *one, const char *many)
{
	char text[96];
	::sprintf (text, "%d %s", count, (count == 1) ? one : many);
	return text;
}

std::string
Level_Name (void)
{
	CLevelEditDoc *doc = ::Get_Current_Document ();
	return (doc != NULL) ? std::string ((LPCTSTR)doc->GetPathName ()) : std::string ();
}

PresetClass *
Need_Preset (const std::string &name, std::string &error)
{
	PresetClass *preset = EditorCommandsClass::Find_Preset (name.c_str ());
	if (preset == NULL || preset->Get_Definition () == NULL) {
		error = "no preset with name or ID " + name;
		return NULL;
	}
	return preset;
}

bool
Good_Name (const std::string &name, std::string &error)
{
	if (name.find_first_not_of (" \t") == std::string::npos) {
		error = "the preset needs a name";
		return false;
	}
	if (name.size () > 100) {
		error = "the name is too long (100 characters at most)";
		return false;
	}
	if (name.find_first_not_of ("0123456789") == std::string::npos) {
		error = "the name cannot be only digits (it would be taken for a preset ID)";
		return false;
	}
	if (PresetMgrClass::Find_Preset (name.c_str ()) != NULL) {
		error = "there is already a preset called " + name;
		return false;
	}
	return true;
}

DefinitionClass *
Physics_Of (PresetClass *preset)
{
	std::vector<DefinitionClass *> list;
	Preset_Own_Definitions (preset, list);
	return (list.size () > 1) ? list[1] : NULL;
}

int
Find_Parameter_Index (DefinitionClass *definition, const std::string &name)
{
	int count = definition->Get_Parameter_Count ();
	char *end = NULL;
	long number = ::strtol (name.c_str (), &end, 10);
	if (!name.empty () && end != NULL && *end == 0) {
		return (number >= 0 && number < count) ? (int)number : -1;
	}
	int found = -1;
	for (int index = 0; index < count; index ++) {
		ParameterClass *parameter = definition->Lock_Parameter (index);
		if (parameter != NULL && parameter->Get_Name () != NULL && Is (name, parameter->Get_Name ())) {
			found = (found == -1) ? index : -2;
		}
		definition->Unlock_Parameter (index);
	}
	return found;
}


void
Refresh_Tree (void)
{
	PresetsFormClass *form = ::Get_Presets_Form ();
	if (form != NULL) {
		form->Refresh_Presets ();
	}
	return ;
}

void
Mark_Changed (bool temporary, const std::vector<uint32> &ids)
{
	if (temporary) {
		PresetsFormClass *form = ::Get_Presets_Form ();
		if (form != NULL) {
			form->Save_Temp_Presets ();
		}
	} else {
		for (size_t index = 0; index < ids.size (); index ++) {
			PresetMgrClass::Add_Dirty_Preset (ids[index]);
		}
		PresetMgrClass::Set_Presets_Dirty ();
	}
	return ;
}

void
Saved_Json (JsonWriterClass &json, bool temporary)
{
	bool failed = temporary && PresetMgrClass::Are_Temp_Presets_Unsaved ();
	json.Bool ("saved", temporary && !failed);
	if (failed) {
		json.String ("note", "the temporary presets could not be written to disk; they are still marked as changed: try presets_save");
	} else if (!temporary) {
		json.String ("note", "not on disk yet: save the presets (presets_save) as well as the level, or it is lost when the editor closes");
	}
	return ;
}


struct RemovedStruct
{
	PresetClass *	Preset;
	uint32			ParentId;
};

struct PresetStateStruct
{
	PresetStateStruct (void) : Id (0) { ParentId[0] = ParentId[1] = 0; }

	uint32			Id;
	uint32			ParentId[2];
	std::string		Data[2];
};

struct ChangeStruct
{
	enum KIND { VALUE = 0, MADE, DELETED, RENAMED, LIBRARY, SNAPSHOT };

	ChangeStruct (void) : Kind (VALUE), PresetId (0), DefinitionId (0), Index (0), ObjectSteps (0), Sequence (0), UndoneAt (0), Temporary (false) {}

	KIND								Kind;
	uint32							PresetId;
	uint32							DefinitionId;
	int								Index;
	int								ObjectSteps;
	DWORD								Sequence;
	DWORD								UndoneAt;
	std::string						Title;
	std::string						OldValue;
	std::string						NewValue;
	bool								Temporary;
	std::string						Level;
	std::vector<uint32>			Ids;
	std::vector<RemovedStruct>	Removed;
	std::vector<PresetStateStruct>	States;
};

std::vector<ChangeStruct>	UndoList;
std::vector<ChangeStruct>	RedoList;


std::string
Make_Title (const ChangeStruct &change)
{
	const char *action = "Change preset ";
	std::string name;
	if (change.Kind == ChangeStruct::LIBRARY) {
		return "Library update";
	} else if (change.Kind == ChangeStruct::MADE || change.Kind == ChangeStruct::DELETED) {
		bool made = (change.Kind == ChangeStruct::MADE);
		action = made ? "Add preset " : "Delete preset ";
		if (made) {
			name = change.Ids.empty () ? std::string () : Name_Of (PresetMgrClass::Find_Preset (change.Ids[0]));
		} else {
			name = change.Removed.empty () ? std::string () : Name_Of (change.Removed[0].Preset);
		}
	} else {
		action = (change.Kind == ChangeStruct::RENAMED) ? "Rename preset " : action;
		name = Name_Of (PresetMgrClass::Find_Preset (change.PresetId));
	}
	if (name.size () > 40) {
		name = name.substr (0, 40) + "...";
	}
	return action + name;
}


void
Remember (const ChangeStruct &change, DWORD linked_to = 0)
{
	UndoList.push_back (change);
	UndoList.back ().Sequence = (linked_to != 0) ? linked_to : UndoMgrClass::Next_Change_Number ();
	if (UndoList.back ().Title.empty ()) {
		UndoList.back ().Title = Make_Title (change);
	}
	if (::Get_Scene_Editor () != NULL) {
		UndoList.back ().ObjectSteps = ::Get_Scene_Editor ()->Get_Undo_Mgr ().Get_Possible_Undo_Count ();
	}
	RedoList.clear ();
	return ;
}


void
Take_Out (const std::vector<uint32> &ids, std::vector<RemovedStruct> &removed)
{
	removed.clear ();
	for (size_t index = 0; index < ids.size (); index ++) {
		PresetClass *preset = PresetMgrClass::Find_Preset (ids[index]);
		if (preset != NULL) {
			RemovedStruct entry;
			entry.Preset = preset;
			entry.ParentId = (preset->Get_Parent () != NULL) ? preset->Get_Parent ()->Get_ID () : 0;
			removed.push_back (entry);
		}
	}
	for (size_t index = removed.size (); index -- > 0; ) {
		PresetClass *preset = removed[index].Preset;
		preset->Set_Parent (NULL);
		PresetMgrClass::Remove_Preset (preset);
		DefinitionMgrClass::Unregister_Definition (preset->Get_Definition ());
	}
	return ;
}


bool
Put_Back (std::vector<RemovedStruct> &removed, std::string &error)
{
	for (size_t index = 0; index < removed.size (); index ++) {
		uint32 id = removed[index].Preset->Get_ID ();
		if (DefinitionMgrClass::Find_Definition (id, false) != NULL) {
			char text[128];
			::sprintf (text, "another preset now has ID %u, so %.60s cannot come back", id, Name_Of (removed[index].Preset).c_str ());
			error = text;
			return false;
		}
	}
	for (size_t index = 0; index < removed.size (); index ++) {
		PresetClass *preset = removed[index].Preset;
		DefinitionMgrClass::Register_Definition (preset->Get_Definition ());
		PresetMgrClass::Add_Preset (preset);
		PresetClass *parent = (removed[index].ParentId != 0) ? PresetMgrClass::Find_Preset (removed[index].ParentId) : NULL;
		if (parent != NULL) {
			preset->Set_Parent (parent);
			parent->Add_Child_Preset (preset->Get_ID ());
		}
	}
	removed.clear ();
	return true;
}


struct UsesStruct
{
	std::vector<PresetClass *>	Family;
	NODE_LIST						Objects;
	std::vector<std::string>	Presets;
};

void
Collect_Family (PresetClass *preset, std::vector<PresetClass *> &family)
{
	family.push_back (preset);
	for (PresetClass *child = PresetMgrClass::Get_First (); child != NULL; child = PresetMgrClass::Get_Next (child)) {
		if (child->Get_Parent () == preset && std::find (family.begin (), family.end (), child) == family.end ()) {
			Collect_Family (child, family);
		}
	}
	return ;
}

bool
Has_Value (const std::string &text, const std::set<std::string> &names)
{
	std::string value;
	for (size_t index = 0; index <= text.size (); index ++) {
		char ch = (index < text.size ()) ? text[index] : ',';
		if (ch == ',') {
			size_t first = value.find_first_not_of (" \t\"");
			size_t last = value.find_last_not_of (" \t\"");
			if (first != std::string::npos && names.count (Lower (value.substr (first, last - first + 1))) != 0) {
				return true;
			}
			value.erase ();
		} else {
			value += ch;
		}
	}
	return false;
}

void
Find_References (DefinitionClass *definition, const std::set<int> &ids, const std::set<std::string> &names, std::string &how)
{
	int count = definition->Get_Parameter_Count ();
	for (int index = 0; index < count && how.empty (); index ++) {
		ParameterClass *parameter = definition->Lock_Parameter (index);
		if (parameter != NULL) {
			int id = 0;
			bool found = false;
			if (parameter->Get_Type () == ParameterClass::TYPE_DEFINITIONIDLIST) {
				DynamicVectorClass<int> &list = ((DefIDListParameterClass *)parameter)->Get_List ();
				for (int entry = 0; entry < list.Count () && !found; entry ++) {
					found = ids.count (list[entry]) != 0;
				}
			} else if (parameter->Get_Type () == ParameterClass::TYPE_SCRIPTLIST) {
				DynamicVectorClass<StringClass> &params = ((ScriptListParameterClass *)parameter)->Get_Param_List ();
				for (int entry = 0; entry < params.Count () && !found; entry ++) {
					found = Has_Value ((const char *)params[entry], names);
				}
			} else if (parameter->Get_Type () != ParameterClass::TYPE_MODELDEFINITIONID && Preset_Get_Definition_Id (parameter, id)) {
				found = (id != 0) && ids.count (id) != 0;
			}
			if (found) {
				how = (parameter->Get_Name () != NULL) ? parameter->Get_Name () : "?";
			}
		}
		definition->Unlock_Parameter (index);
	}
	return ;
}

void
Find_Uses (PresetClass *preset, UsesStruct &uses)
{
	Collect_Family (preset, uses.Family);
	std::set<PresetClass *> family (uses.Family.begin (), uses.Family.end ());
	std::set<int> ids;
	std::set<std::string> names;
	for (size_t index = 0; index < uses.Family.size (); index ++) {
		ids.insert ((int)uses.Family[index]->Get_ID ());
		names.insert (Lower (Name_Of (uses.Family[index])));
	}

	if (::Get_Scene_Editor () != NULL) {
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			if (family.count (node->Get_Preset ()) != 0) {
				uses.Objects.Add (node);
			}
		}
	}

	for (PresetClass *other = PresetMgrClass::Get_First (); other != NULL; other = PresetMgrClass::Get_Next (other)) {
		if (family.count (other) != 0) {
			continue;
		}
		std::vector<DefinitionClass *> definitions;
		Preset_Own_Definitions (other, definitions);
		std::string how;
		for (size_t index = 0; index < definitions.size () && how.empty (); index ++) {
			Find_References (definitions[index], ids, names, how);
		}
		if (!how.empty ()) {
			uses.Presets.push_back (Name_Of (other) + " (" + how + ")");
		}
	}
	return ;
}

void
Uses_Json (JsonWriterClass &json, UsesStruct &uses)
{
	json.Integer ("placed_objects", uses.Objects.Count ());
	json.Begin_Array ("object_ids");
	for (int index = 0; index < uses.Objects.Count () && index < 50; index ++) {
		json.Unsigned (NULL, uses.Objects[index]->Get_ID ());
	}
	json.End_Array ();
	json.Integer ("child_presets", (int)uses.Family.size () - 1);
	json.Begin_Array ("children");
	for (size_t index = 1; index < uses.Family.size () && index < 50; index ++) {
		json.String (NULL, Name_Of (uses.Family[index]).c_str ());
	}
	json.End_Array ();
	json.Integer ("used_by_presets", (int)uses.Presets.size ());
	json.Begin_Array ("used_by");
	for (size_t index = 0; index < uses.Presets.size () && index < 50; index ++) {
		json.String (NULL, uses.Presets[index].c_str ());
	}
	json.End_Array ();
	json.String ("checked", "the open level only; other levels of this mod were not looked at");
	return ;
}


bool
Apply_Value (uint32 preset_id, uint32 definition_id, int index, const std::string &value, std::string &error)
{
	PresetClass *preset = PresetMgrClass::Find_Preset (preset_id);
	DefinitionClass *definition = DefinitionMgrClass::Find_Definition (definition_id, false);
	if (preset == NULL || definition == NULL) {
		error = "the preset no longer exists";
		return false;
	}
	if (index < 0 || index >= definition->Get_Parameter_Count ()) {
		error = "the parameter no longer exists";
		return false;
	}
	ParameterClass *parameter = definition->Lock_Parameter (index);
	bool ok = (parameter != NULL) && Preset_Text_To_Parameter (parameter, value, error);
	definition->Unlock_Parameter (index);
	if (!ok) {
		return false;
	}

	if (!preset->Get_IsTemporary ()) {
		PresetMgrClass::Add_Dirty_Preset (preset->Get_ID ());
	}
	PresetMgrClass::Set_Presets_Dirty ();
	NodeMgrClass::Reload_Nodes (preset);
	::Set_Modified (true);
	return true;
}


bool
Set_Value (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	if (tokens.size () < 4) {
		error = "usage: set-preset <preset> <parameter name or index> <value...>";
		return false;
	}
	PresetClass *preset = Need_Preset (tokens[1], error);
	if (preset == NULL) {
		return false;
	}
	std::string value = tokens[3];
	for (size_t index = 4; index < tokens.size (); index ++) {
		value += " " + tokens[index];
	}

	DefinitionClass *definition = preset->Get_Definition ();
	DefinitionClass *physics = Physics_Of (preset);
	std::string name = tokens[2];
	int index = -1;
	if (Lower (name).compare (0, 5, "phys.") == 0) {
		if (physics == NULL) {
			error = "this preset has no physics settings";
			return false;
		}
		name = name.substr (5);
		definition = physics;
		index = Find_Parameter_Index (definition, name);
	} else {
		index = Find_Parameter_Index (definition, name);
		if (index == -1 && physics != NULL && name.find_first_not_of ("0123456789") != std::string::npos) {
			definition = physics;
			index = Find_Parameter_Index (definition, name);
		}
	}
	if (index < 0) {
		error = (index == -2) ? "several parameters are called " + name + "; give its index (see preset)" :
										"the preset has no parameter " + tokens[2];
		return false;
	}

	ParameterClass *parameter = definition->Lock_Parameter (index);
	ParameterClass::Type type = parameter->Get_Type ();
	std::string old_value;
	bool editable = Preset_Parameter_To_Text (parameter, old_value);
	std::string type_name = Preset_Parameter_Type_Name (parameter);
	definition->Unlock_Parameter (index);
	if (!editable) {
		error = "parameters of type " + type_name + " cannot be set yet";
		return false;
	}
	if (type == ParameterClass::TYPE_MODELDEFINITIONID) {
		error = "that is the preset's own set of physics settings; change them one by one (phys.<name>), for example phys.ModelName";
		return false;
	}

	std::string warning;
	if ((type == ParameterClass::TYPE_FILENAME || type == ParameterClass::TYPE_SOUND_FILENAME) &&
		 !Preset_Tidy_File_Value (value, warning, error)) {
		return false;
	}
	if (!Apply_Value (preset->Get_ID (), definition->Get_ID (), index, value, error)) {
		return false;
	}

	std::string new_value;
	JsonWriterClass json;
	parameter = definition->Lock_Parameter (index);
	Preset_Parameter_To_Text (parameter, new_value);
	Preset_Parameter_Json (json, index, parameter);
	definition->Unlock_Parameter (index);

	ChangeStruct change;
	change.PresetId = preset->Get_ID ();
	change.DefinitionId = definition->Get_ID ();
	change.Index = index;
	change.OldValue = old_value;
	change.NewValue = new_value;
	Remember (change);

	result = json.Get_Text ();
	std::string extra;
	if (definition != preset->Get_Definition ()) {
		extra += ",\"physics\":true";
	}
	if (!warning.empty ()) {
		extra += ",\"warning\":\"" + JsonWriterClass::Escape (warning.c_str ()) + "\"";
	}
	size_t brace = result.find_last_of ('}');
	if (!extra.empty () && brace != std::string::npos) {
		result.insert (brace, extra);
	}
	return true;
}


void
Rename (PresetClass *preset, const std::string &name)
{
	DefinitionClass *definition = preset->Get_Definition ();
	DefinitionMgrClass::Unregister_Definition (definition);
	preset->Set_Name (name.c_str ());
	DefinitionMgrClass::Register_Definition (definition);
	Mark_Changed (preset->Get_IsTemporary (), std::vector<uint32> (1, preset->Get_ID ()));
	Refresh_Tree ();
	return ;
}


int
Count_Objects (const std::set<PresetClass *> &presets)
{
	int objects = 0;
	if (::Get_Scene_Editor () != NULL) {
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			objects += (presets.count (node->Get_Preset ()) != 0) ? 1 : 0;
		}
	}
	return objects;
}


bool
Apply_States (ChangeStruct &change, int side, std::string &error)
{
	std::set<uint32> coming;
	std::set<PresetClass *> going;
	for (size_t index = 0; index < change.States.size (); index ++) {
		const PresetStateStruct &state = change.States[index];
		PresetClass *preset = PresetMgrClass::Find_Preset (state.Id);
		bool should_exist = !state.Data[1 - side].empty ();
		if (should_exist != (preset != NULL)) {
			error = should_exist ? "the preset no longer exists" : "another preset now has its ID";
			return false;
		}
		if (state.Data[side].empty ()) {
			going.insert (preset);
			continue;
		}
		if (state.ParentId[side] != 0 && coming.count (state.ParentId[side]) == 0 &&
			 PresetMgrClass::Find_Preset (state.ParentId[side]) == NULL) {
			error = "the preset it was under no longer exists";
			return false;
		}
		coming.insert (state.Id);
	}
	int objects = going.empty () ? 0 : Count_Objects (going);
	if (objects > 0) {
		error = Count_Text (objects, "object placed from it is", "objects placed from it are") + " still in the level: undo placing or delete them first";
		return false;
	}

	bool ok = true;
	bool temporary = false;
	for (size_t index = 0; index < change.States.size (); index ++) {
		const PresetStateStruct &state = change.States[index];
		if (state.Data[side].empty ()) {
			continue;
		}
		ok = EditorUndoData_Load_Preset (state.Id, state.Data[side], error) && ok;
	}
	if (!going.empty ()) {
		std::vector<uint32> ids;
		for (size_t index = 0; index < change.States.size (); index ++) {
			if (change.States[index].Data[side].empty ()) {
				PresetClass *preset = PresetMgrClass::Find_Preset (change.States[index].Id);
				temporary = temporary || (preset != NULL && preset->Get_IsTemporary ());
				ids.push_back (change.States[index].Id);
			}
		}
		std::vector<RemovedStruct> removed;
		Take_Out (ids, removed);
		Mark_Changed (temporary, ids);
		if (temporary) {
			PresetMgrClass::Set_Presets_Dirty ();
		}
		Refresh_Tree ();
	}
	EditorUndoData_Presets_Loaded ();
	::Refresh_Main_View ();
	return ok;
}


bool
Undo_Or_Redo (bool undo, std::string &result, std::string &error)
{
	std::vector<ChangeStruct> &from = undo ? UndoList : RedoList;
	std::vector<ChangeStruct> &to = undo ? RedoList : UndoList;
	if (from.empty ()) {
		error = undo ? "there is no preset change to undo" : "there is no preset change to redo";
		return false;
	}
	ChangeStruct change = from.back ();

	if (change.Temporary && ::lstrcmpi (change.Level.c_str (), Level_Name ().c_str ()) != 0) {
		from.pop_back ();
		error = "that change was to a temporary preset of another level (" + change.Level + "); it was dropped from the list";
		return false;
	}

	if (change.Kind == ChangeStruct::LIBRARY) {
		return EditorLibraryUpdate_Undo_Step (change.OldValue, result, error);
	}

	JsonWriterClass json;
	json.Begin_Object ();
	if (change.Kind == ChangeStruct::VALUE) {
		const std::string &value = undo ? change.OldValue : change.NewValue;
		if (!Apply_Value (change.PresetId, change.DefinitionId, change.Index, value, error)) {
			return false;
		}
		json.Unsigned ("preset_id", change.PresetId);
		json.Integer ("index", change.Index);
		json.String ("value", value.c_str ());

	} else if (change.Kind == ChangeStruct::RENAMED) {
		PresetClass *preset = PresetMgrClass::Find_Preset (change.PresetId);
		const std::string &name = undo ? change.OldValue : change.NewValue;
		if (preset == NULL) {
			error = "the preset no longer exists";
			return false;
		}
		Rename (preset, name);
		json.Unsigned ("preset_id", change.PresetId);
		json.String ("name", name.c_str ());

	} else if (change.Kind == ChangeStruct::SNAPSHOT) {
		if (!Apply_States (change, undo ? 0 : 1, error)) {
			return false;
		}
		json.Begin_Array ("changed");
		for (size_t index = 0; index < change.States.size (); index ++) {
			PresetClass *preset = PresetMgrClass::Find_Preset (change.States[index].Id);
			if (preset != NULL && index < 50) {
				json.String (NULL, Name_Of (preset).c_str ());
			}
		}
		json.End_Array ();

	} else if ((change.Kind == ChangeStruct::MADE) == undo) {
		std::set<PresetClass *> all;
		for (size_t index = 0; index < change.Ids.size (); index ++) {
			PresetClass *preset = PresetMgrClass::Find_Preset (change.Ids[index]);
			if (preset != NULL) {
				all.insert (preset);
			}
		}
		int objects = Count_Objects (all);
		if (objects > 0) {
			error = Count_Text (objects, "object placed from it is", "objects placed from it are") + " still in the level: undo placing or delete them first";
			return false;
		}
		for (PresetClass *other = PresetMgrClass::Get_First (); other != NULL; other = PresetMgrClass::Get_Next (other)) {
			if (all.count (other) == 0 && other->Get_Parent () != NULL && all.count (other->Get_Parent ()) != 0) {
				error = "it has a child preset made some other way: " + Name_Of (other);
				return false;
			}
		}
		Take_Out (change.Ids, change.Removed);
		Mark_Changed (change.Temporary, change.Ids);
		Refresh_Tree ();
		json.Begin_Array ("removed");
		for (size_t index = 0; index < change.Removed.size (); index ++) {
			json.String (NULL, Name_Of (change.Removed[index].Preset).c_str ());
		}
		json.End_Array ();

	} else {
		json.Begin_Array ("brought_back");
		for (size_t index = 0; index < change.Removed.size (); index ++) {
			json.String (NULL, Name_Of (change.Removed[index].Preset).c_str ());
		}
		json.End_Array ();
		if (!Put_Back (change.Removed, error)) {
			return false;
		}
		Mark_Changed (change.Temporary, change.Ids);
		Refresh_Tree ();
		if (undo) {
			json.String ("note", "objects that were deleted with it come back with undo");
		}
	}
	json.End_Object ();
	from.pop_back ();
	change.UndoneAt = undo ? UndoMgrClass::Next_Change_Number () : 0;
	to.push_back (change);
	result = json.Get_Text ();
	return true;
}


bool
Can_Make (DefinitionFactoryClass *factory)
{
	return factory->Is_Displayed () && ::SuperClassID_From_ClassID (factory->Get_Class_ID ()) != CLASSID_PHYSICS;
}

void
Physics_Choices (const char *base_class, std::vector<DefinitionFactoryClass *> &list)
{
	list.clear ();
	if (base_class == NULL || base_class[0] == 0) {
		return ;
	}
	for (DefinitionFactoryClass *factory = DefinitionFactoryMgrClass::Get_First (CLASSID_PHYSICS); factory != NULL;
		  factory = DefinitionFactoryMgrClass::Get_Next (factory, CLASSID_PHYSICS)) {
		DefinitionClass *definition = factory->Create ();
		if (definition != NULL) {
			if (((PhysDefClass *)definition)->Is_Type (base_class)) {
				list.push_back (factory);
			}
			delete definition;
		}
	}
	return ;
}

int
Empty_Physics_Parameter (DefinitionClass *definition, std::string &base_class)
{
	int found = -1;
	int count = definition->Get_Parameter_Count ();
	for (int index = 0; index < count && found < 0; index ++) {
		ParameterClass *parameter = definition->Lock_Parameter (index);
		if (parameter != NULL && parameter->Get_Type () == ParameterClass::TYPE_MODELDEFINITIONID) {
			ModelDefParameterClass *model = (ModelDefParameterClass *)parameter;
			if (DefinitionMgrClass::Find_Definition (model->Get_Value (), false) == NULL) {
				found = index;
				base_class = (model->Get_Base_Class () != NULL) ? model->Get_Base_Class () : "";
			}
		}
		definition->Unlock_Parameter (index);
	}
	return found;
}

void
Count_Physics (uint32 class_id, std::map<uint32, int> &counts)
{
	for (PresetClass *preset = PresetMgrClass::Get_First (class_id, PresetMgrClass::ID_CLASS); preset != NULL;
		  preset = PresetMgrClass::Get_Next (preset, class_id, PresetMgrClass::ID_CLASS)) {
		DefinitionClass *physics = Physics_Of (preset);
		if (physics != NULL) {
			counts[physics->Get_Class_ID ()] ++;
		}
	}
	return ;
}

bool
Make_Physics (DefinitionClass *definition, bool temporary, const std::string &wanted, std::string &error)
{
	std::string base_class;
	int index = Empty_Physics_Parameter (definition, base_class);
	if (index < 0) {
		if (!wanted.empty ()) {
			error = "this class has no physics settings to choose";
			return false;
		}
		return true;
	}

	std::vector<DefinitionFactoryClass *> choices;
	Physics_Choices (base_class.c_str (), choices);
	std::map<uint32, int> counts;
	Count_Physics (definition->Get_Class_ID (), counts);
	DefinitionFactoryClass *chosen = NULL;
	std::string names;
	for (size_t entry = 0; entry < choices.size (); entry ++) {
		names += (names.empty () ? "" : ", ") + std::string (choices[entry]->Get_Name ());
		if (!wanted.empty ()) {
			if (Is (wanted, choices[entry]->Get_Name ())) {
				chosen = choices[entry];
			}
		} else if (chosen == NULL || counts[choices[entry]->Get_Class_ID ()] > counts[chosen->Get_Class_ID ()]) {
			chosen = choices[entry];
		}
	}
	if (chosen == NULL) {
		error = wanted.empty () ? std::string ("no physics class fits this preset class") : "physics must be one of: " + names;
		return false;
	}

	DefinitionClass *physics = chosen->Create ();
	if (physics == NULL) {
		error = "the physics settings could not be made";
		return false;
	}
	physics->Set_ID (Preset_New_Id (chosen->Get_Class_ID (), temporary));
	physics->Set_User_Data (0);
	DefinitionMgrClass::Register_Definition (physics);
	ParameterClass *parameter = definition->Lock_Parameter (index);
	((ModelDefParameterClass *)parameter)->Set_Value (physics->Get_ID ());
	definition->Unlock_Parameter (index);
	return true;
}

DefinitionFactoryClass *
Find_Class (const std::string &name)
{
	char *end = NULL;
	unsigned long number = ::strtoul (name.c_str (), &end, 0);
	bool is_number = !name.empty () && end != NULL && *end == 0;
	for (DefinitionFactoryClass *factory = DefinitionFactoryMgrClass::Get_First (); factory != NULL;
		  factory = DefinitionFactoryMgrClass::Get_Next (factory)) {
		if (Can_Make (factory) && ((is_number && factory->Get_Class_ID () == number) || Is (name, factory->Get_Name ()))) {
			return factory;
		}
	}
	return NULL;
}

bool
List_Classes (const std::string &filter, std::string &result)
{
	JsonWriterClass json;
	json.Begin_Object ();
	json.Begin_Array ("classes");
	for (DefinitionFactoryClass *factory = DefinitionFactoryMgrClass::Get_First (); factory != NULL;
		  factory = DefinitionFactoryMgrClass::Get_Next (factory)) {
		if (!Can_Make (factory) || Lower (factory->Get_Name ()).find (Lower (filter)) == std::string::npos) {
			continue;
		}
		uint32 class_id = factory->Get_Class_ID ();
		int count = 0;
		for (PresetClass *preset = PresetMgrClass::Get_First (class_id, PresetMgrClass::ID_CLASS); preset != NULL;
			  preset = PresetMgrClass::Get_Next (preset, class_id, PresetMgrClass::ID_CLASS)) {
			count ++;
		}
		json.Begin_Object ();
		json.String ("class", factory->Get_Name ());
		json.Unsigned ("class_id", class_id);
		json.Integer ("presets", count);
		DefinitionClass *definition = factory->Create ();
		if (definition != NULL) {
			std::string base_class;
			if (Empty_Physics_Parameter (definition, base_class) >= 0) {
				std::vector<DefinitionFactoryClass *> choices;
				Physics_Choices (base_class.c_str (), choices);
				std::map<uint32, int> counts;
				Count_Physics (class_id, counts);
				json.Begin_Array ("physics");
				for (size_t index = 0; index < choices.size (); index ++) {
					json.Begin_Object ();
					json.String ("class", choices[index]->Get_Name ());
					json.Integer ("presets", counts[choices[index]->Get_Class_ID ()]);
					json.End_Object ();
				}
				json.End_Array ();
			}
			delete definition;
		}
		json.End_Object ();
	}
	json.End_Array ();
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}

bool
Make_Preset (const std::vector<std::string> &tokens, bool from_class, std::string &result, std::string &error)
{
	if (tokens.size () < 3) {
		error = from_class ? "usage: preset-add-class <class> <new name> [temp] [physics=<class>]" :
									"usage: preset-add <parent preset> <new name> [temp] [sibling]";
		return false;
	}
	bool temporary = false;
	bool sibling = false;
	std::string physics;
	for (size_t index = 3; index < tokens.size (); index ++) {
		if (Is (tokens[index], "temp")) {
			temporary = true;
		} else if (!from_class && Is (tokens[index], "sibling")) {
			sibling = true;
		} else if (from_class && Lower (tokens[index]).compare (0, 8, "physics=") == 0) {
			physics = tokens[index].substr (8);
		} else {
			error = "unknown option " + tokens[index];
			return false;
		}
	}

	PresetClass *source = NULL;
	uint32 class_id = 0;
	if (from_class) {
		DefinitionFactoryClass *factory = Find_Class (tokens[1]);
		if (factory == NULL) {
			error = "no preset class " + tokens[1] + " (preset-classes lists them)";
			return false;
		}
		class_id = factory->Get_Class_ID ();
	} else {
		source = Need_Preset (tokens[1], error);
		if (source == NULL) {
			return false;
		}
		class_id = source->Get_Class_ID ();
	}
	if (!Good_Name (tokens[2], error)) {
		return false;
	}
	if (::Get_Presets_Form () == NULL) {
		error = "the presets window is not available";
		return false;
	}
	if (temporary && ::Get_Scene_Editor () == NULL) {
		error = "a temporary preset belongs to a level, and no level is open";
		return false;
	}
	PresetClass *parent = (source == NULL) ? NULL : (sibling ? source->Get_Parent () : source);
	if (parent != NULL && parent->Get_IsTemporary () && !temporary) {
		error = "a permanent preset cannot be under a temporary one; make this one temporary too";
		return false;
	}

	bool undo_check_out = false;
	if (!temporary && !PresetMgrClass::Check_Out_Database (class_id, &undo_check_out)) {
		error = "could not check out the preset database for this class";
		return false;
	}
	PresetClass *preset = PresetMgrClass::Create_Preset (class_id, tokens[2].c_str (), temporary);
	if (preset == NULL) {
		if (undo_check_out) {
			PresetMgrClass::Undo_Database_Check_Out (class_id);
		}
		error = "the preset could not be created";
		return false;
	}
	DefinitionClass *definition = preset->Get_Definition ();
	if (!Preset_Id_Is_Free (definition->Get_ID ())) {
		definition->Set_ID (Preset_New_Id (class_id, temporary));
		preset->Set_Definition (definition);
	}
	if (source != NULL) {
		preset->Set_Parent (parent);
		preset->Copy_Properties (*source);
	} else if (!Make_Physics (definition, temporary, physics, error)) {
		preset->Set_Definition (NULL);
		delete definition;
		delete preset;
		return false;
	}
	preset->Set_Name (tokens[2].c_str ());
	PresetMgrClass::Add_Preset (preset);
	DefinitionMgrClass::Register_Definition (definition);
	if (parent != NULL) {
		parent->Add_Child_Preset (preset->Get_ID ());
	}
	Preset_Made (std::vector<uint32> (1, preset->Get_ID ()));

	JsonWriterClass json;
	json.Begin_Object ();
	json.Unsigned ("id", preset->Get_ID ());
	json.String ("name", preset->Get_Name ());
	json.String ("class", Preset_Class_Name (class_id));
	if (parent != NULL) {
		json.String ("parent", parent->Get_Name ());
	}
	DefinitionClass *own_physics = Physics_Of (preset);
	if (own_physics != NULL) {
		json.String ("physics", Preset_Class_Name (own_physics->Get_Class_ID ()));
	}
	json.Bool ("temporary", temporary);
	Saved_Json (json, temporary);
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}



std::string
Short_List (const std::vector<std::string> &names)
{
	const size_t limit = 8;
	std::string text;
	for (size_t index = 0; index < names.size () && index < limit; index ++) {
		text += ((index == 0) ? "" : ", ") + names[index];
	}
	if (names.size () > limit) {
		text += " ...";
	}
	return text.empty () ? text : " (" + text + ")";
}

std::string
In_Use_Text (PresetClass *preset, UsesStruct &uses)
{
	std::vector<std::string> objects;
	for (int index = 0; index < uses.Objects.Count (); index ++) {
		char text[32];
		::sprintf (text, "ID %u", uses.Objects[index]->Get_ID ());
		objects.push_back (text);
	}
	std::vector<std::string> children;
	for (size_t index = 1; index < uses.Family.size (); index ++) {
		children.push_back (Name_Of (uses.Family[index]));
	}
	return Name_Of (preset) + " is in use, so it was not deleted: " +
		Count_Text ((int)objects.size (), "placed object", "placed objects") + Short_List (objects) + ", " +
		Count_Text ((int)children.size (), "child preset", "child presets") + Short_List (children) + ", used by " +
		Count_Text ((int)uses.Presets.size (), "other preset", "other presets") + Short_List (uses.Presets) +
		". Only the open level was checked. With force, its placed objects and child presets are deleted too.";
}

bool
Delete_Family (UsesStruct &uses, bool temporary, std::string &error)
{
	DWORD object_step = 0;
	if (uses.Objects.Count () > 0) {
		CString why;
		if (!EditorCommandsClass::Delete_Nodes (uses.Objects, why)) {
			error = "its placed objects could not be deleted: " + std::string ((LPCTSTR)why);
			return false;
		}
		::Set_Modified (true);
		object_step = ::Get_Scene_Editor ()->Get_Undo_Mgr ().Get_Next_Undo_ID ();
	}

	ChangeStruct change;
	change.Kind = ChangeStruct::DELETED;
	change.Temporary = temporary;
	change.Level = Level_Name ();
	bool temporary_child = false;
	for (size_t index = 0; index < uses.Family.size (); index ++) {
		change.Ids.push_back (uses.Family[index]->Get_ID ());
		temporary_child = temporary_child || uses.Family[index]->Get_IsTemporary ();
	}
	Take_Out (change.Ids, change.Removed);
	Mark_Changed (temporary, change.Ids);
	if (!temporary && temporary_child) {
		Mark_Changed (true, change.Ids);
	}
	Remember (change, object_step);
	return true;
}


bool
Delete_Preset (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	if (tokens.size () < 2 || tokens.size () > 3 || (tokens.size () == 3 && !Is (tokens[2], "force"))) {
		error = "usage: preset-delete <preset> [force]";
		return false;
	}
	PresetClass *preset = Need_Preset (tokens[1], error);
	if (preset == NULL) {
		return false;
	}
	UsesStruct uses;
	Find_Uses (preset, uses);
	int objects = uses.Objects.Count ();
	if (tokens.size () == 2 && (objects > 0 || uses.Family.size () > 1 || !uses.Presets.empty ())) {
		error = In_Use_Text (preset, uses);
		return false;
	}

	bool temporary = preset->Get_IsTemporary ();
	bool undo_check_out = false;
	if (!temporary && !PresetMgrClass::Check_Out_Database (preset->Get_Class_ID (), &undo_check_out)) {
		error = "could not check out the preset database for this class";
		return false;
	}
	if (!Delete_Family (uses, temporary, error)) {
		return false;
	}
	Refresh_Tree ();

	JsonWriterClass json;
	json.Begin_Object ();
	json.Begin_Array ("deleted");
	for (size_t index = 0; index < uses.Family.size (); index ++) {
		json.String (NULL, Name_Of (uses.Family[index]).c_str ());
	}
	json.End_Array ();
	json.Integer ("objects_deleted", objects);
	json.Begin_Array ("presets_that_still_refer_to_it");
	for (size_t index = 0; index < uses.Presets.size () && index < 50; index ++) {
		json.String (NULL, uses.Presets[index].c_str ());
	}
	json.End_Array ();
	json.String ("undo", (objects > 0) ? "preset_undo brings the presets back; after that, undo brings the placed objects back" : "preset_undo brings it back");
	Saved_Json (json, temporary);
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}


bool
Rename_Preset (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	if (tokens.size () != 3) {
		error = "usage: preset-rename <preset> <new name>";
		return false;
	}
	PresetClass *preset = Need_Preset (tokens[1], error);
	if (preset == NULL) {
		return false;
	}
	std::string old_name = Name_Of (preset);
	if (!Is (tokens[2], old_name.c_str ()) && !Good_Name (tokens[2], error)) {
		return false;
	}
	bool undo_check_out = false;
	if (!preset->Get_IsTemporary () && !PresetMgrClass::Check_Out_Database (preset->Get_Class_ID (), &undo_check_out)) {
		error = "could not check out the preset database for this class";
		return false;
	}

	std::vector<std::string> by_name;
	std::set<std::string> names;
	names.insert (Lower (old_name));
	std::set<int> no_ids;
	for (PresetClass *other = PresetMgrClass::Get_First (); other != NULL; other = PresetMgrClass::Get_Next (other)) {
		std::string how;
		if (other->Get_Definition () != NULL) {
			Find_References (other->Get_Definition (), no_ids, names, how);
		}
		if (!how.empty ()) {
			by_name.push_back (Name_Of (other));
		}
	}

	Rename (preset, tokens[2]);
	ChangeStruct change;
	change.Kind = ChangeStruct::RENAMED;
	change.PresetId = preset->Get_ID ();
	change.OldValue = old_name;
	change.NewValue = tokens[2];
	change.Temporary = preset->Get_IsTemporary ();
	change.Level = Level_Name ();
	Remember (change);

	JsonWriterClass json;
	json.Begin_Object ();
	json.Unsigned ("id", preset->Get_ID ());
	json.String ("old_name", old_name.c_str ());
	json.String ("name", preset->Get_Name ());
	json.Begin_Array ("presets_whose_scripts_use_the_old_name");
	for (size_t index = 0; index < by_name.size () && index < 50; index ++) {
		json.String (NULL, by_name[index].c_str ());
	}
	json.End_Array ();
	Saved_Json (json, preset->Get_IsTemporary ());
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}

}


int
Preset_Undo_Count (void)
{
	return (int)UndoList.size ();
}

int
Preset_Undo_Object_Steps (void)
{
	return UndoList.empty () ? 0 : UndoList.back ().ObjectSteps;
}

int
Preset_Redo_Count (void)
{
	return (int)RedoList.size ();
}


PresetSnapshotClass::PresetSnapshotClass (PresetClass *preset, const char *action)
	:	Action (action),
		All (preset == NULL)
{
	if (preset != NULL) {
		Name = Name_Of (preset);
		std::vector<PresetClass *> family;
		Collect_Family (preset, family);
		for (size_t index = 0; index < family.size (); index ++) {
			Add (family[index]);
		}
	} else {
		for (PresetClass *each = PresetMgrClass::Get_First (); each != NULL; each = PresetMgrClass::Get_Next (each)) {
			Add (each);
		}
	}
	return ;
}


void
PresetSnapshotClass::Add (PresetClass *preset)
{
	if (preset->Get_Definition () == NULL) {
		return ;
	}
	StateStruct state;
	state.Id				= preset->Get_ID ();
	state.ParentId		= (preset->Get_Parent () != NULL) ? preset->Get_Parent ()->Get_ID () : 0;
	state.Temporary	= preset->Get_IsTemporary ();
	state.Data			= EditorUndoData_Save_Preset (preset);
	States.push_back (state);
	return ;
}


bool
PresetSnapshotClass::Finish (DWORD linked_to)
{
	ChangeStruct change;
	change.Kind		= ChangeStruct::SNAPSHOT;
	change.Level	= Level_Name ();

	std::set<uint32> known;
	for (size_t index = 0; index < States.size (); index ++) {
		StateStruct &state = States[index];
		known.insert (state.Id);
		PresetClass *preset = PresetMgrClass::Find_Preset (state.Id);
		std::string now = (preset != NULL && preset->Get_Definition () != NULL) ? EditorUndoData_Save_Preset (preset) : state.Data;
		if (now != state.Data) {
			PresetStateStruct entry;
			entry.Id				= state.Id;
			entry.ParentId[0]	= state.ParentId;
			entry.ParentId[1]	= (preset->Get_Parent () != NULL) ? preset->Get_Parent ()->Get_ID () : 0;
			entry.Data[0].swap (state.Data);
			entry.Data[1].swap (now);
			change.States.push_back (entry);
			change.Temporary = change.Temporary || state.Temporary;
		}
	}
	if (All) {
		std::vector<PresetClass *> added;
		for (PresetClass *each = PresetMgrClass::Get_First (); each != NULL; each = PresetMgrClass::Get_Next (each)) {
			if (known.count (each->Get_ID ()) == 0 && each->Get_Definition () != NULL && each->Get_Parent () == NULL) {
				Collect_Family (each, added);
			}
		}
		for (PresetClass *each = PresetMgrClass::Get_First (); each != NULL; each = PresetMgrClass::Get_Next (each)) {
			if (known.count (each->Get_ID ()) == 0 && each->Get_Definition () != NULL && each->Get_Parent () != NULL &&
				 known.count (each->Get_Parent ()->Get_ID ()) != 0) {
				Collect_Family (each, added);
			}
		}
		for (size_t index = 0; index < added.size (); index ++) {
			PresetStateStruct entry;
			entry.Id				= added[index]->Get_ID ();
			entry.ParentId[1]	= (added[index]->Get_Parent () != NULL) ? added[index]->Get_Parent ()->Get_ID () : 0;
			entry.Data[1]		= EditorUndoData_Save_Preset (added[index]);
			change.States.push_back (entry);
			change.Temporary = change.Temporary || added[index]->Get_IsTemporary ();
		}
	}
	States.clear ();
	if (change.States.empty ()) {
		return false;
	}

	change.PresetId = change.States[0].Id;
	change.Title = Action + " presets";
	if (!All) {
		PresetClass *preset = PresetMgrClass::Find_Preset (change.States[0].Id);
		std::string name = Name.size () > 40 ? Name.substr (0, 40) + "..." : Name;
		change.Title = Action + " preset " + (name.empty () ? Name_Of (preset) : name);
	}
	Remember (change, linked_to);
	return true;
}


void
Preset_Made_By_Hand (const std::vector<uint32> &ids)
{
	PresetClass *first = ids.empty () ? NULL : PresetMgrClass::Find_Preset (ids[0]);
	if (first == NULL) {
		return ;
	}
	ChangeStruct change;
	change.Kind			= ChangeStruct::MADE;
	change.Temporary	= first->Get_IsTemporary ();
	change.Level		= Level_Name ();
	change.Ids			= ids;
	if (ids.size () > 1) {
		change.Title = "Add " + Count_Text ((int)ids.size (), "preset", "presets");
	}
	Remember (change);
	return ;
}


std::string
Preset_Delete_Question (PresetClass *preset)
{
	UsesStruct uses;
	Find_Uses (preset, uses);
	int children = (int)uses.Family.size () - 1;
	int objects = uses.Objects.Count ();

	std::string text = "Delete the preset " + Name_Of (preset);
	if (children > 0) {
		text += " and the " + Count_Text (children, "preset", "presets") + " under it";
	}
	text += "?\n\n";
	if (objects > 0) {
		text += Count_Text (objects, "object in this level was", "objects in this level were") + " made from " +
			((children > 0) ? "them" : "it") + " and will be deleted too.";
	} else {
		text += std::string ("No object in this level was made from ") + ((children > 0) ? "them." : "it.");
	}
	text += " Other levels are not checked.";
	if (!uses.Presets.empty ()) {
		text += "\n\n" + Count_Text ((int)uses.Presets.size (), "other preset refers", "other presets refer") + " to " +
			((children > 0) ? "them" : "it") + Short_List (uses.Presets) + ".";
	}
	text += "\n\nEdit > Undo brings everything back.";
	return text;
}


bool
Preset_Delete_By_Hand (PresetClass *preset, std::string &error)
{
	UsesStruct uses;
	Collect_Family (preset, uses.Family);
	std::set<PresetClass *> family (uses.Family.begin (), uses.Family.end ());
	if (::Get_Scene_Editor () != NULL) {
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			if (family.count (node->Get_Preset ()) != 0) {
				uses.Objects.Add (node);
			}
		}
	}
	return Delete_Family (uses, preset->Get_IsTemporary (), error);
}



static const ChangeStruct *
Find_Next (const std::vector<ChangeStruct> &list)
{
	for (size_t index = list.size (); index -- > 0; ) {
		if (!list[index].Temporary || ::lstrcmpi (list[index].Level.c_str (), Level_Name ().c_str ()) == 0) {
			return &list[index];
		}
	}
	return NULL;
}


DWORD
Preset_Undo_Sequence (void)
{
	const ChangeStruct *change = Find_Next (UndoList);
	return (change != NULL) ? change->Sequence : 0;
}


void
Preset_Undo_Objects_Lost (DWORD sequence)
{
	for (size_t index = 0; index < UndoList.size (); index ++) {
		ChangeStruct &change = UndoList[index];
		if (change.ObjectSteps > 0) {
			change.ObjectSteps --;
		}
		if (change.Sequence == sequence && change.Kind == ChangeStruct::DELETED) {
			change.Title += ", without its objects";
		}
	}
	return ;
}


bool
Preset_Undo_Is_Library (bool undo)
{
	const ChangeStruct *change = Find_Next (undo ? UndoList : RedoList);
	return (change != NULL) && (change->Kind == ChangeStruct::LIBRARY);
}


DWORD
Preset_Redo_Sequence (void)
{
	const ChangeStruct *change = Find_Next (RedoList);
	return (change != NULL) ? change->Sequence : 0;
}


DWORD
Preset_Redo_Time (void)
{
	const ChangeStruct *change = Find_Next (RedoList);
	return (change != NULL) ? change->UndoneAt : 0;
}


std::string
Preset_Undo_Name (bool undo)
{
	const ChangeStruct *change = Find_Next (undo ? UndoList : RedoList);
	return (change != NULL) ? change->Title : std::string ();
}


bool
Preset_Undo_Step (bool undo, std::string &error)
{
	std::vector<ChangeStruct> &list = undo ? UndoList : RedoList;
	const ChangeStruct *next = Find_Next (list);
	while (next != NULL && next != &list.back ()) {
		list.pop_back ();
	}
	std::string result;
	return Undo_Or_Redo (undo, result, error);
}


void
Preset_Undo_Drop_Last (bool undo)
{
	std::vector<ChangeStruct> &list = undo ? UndoList : RedoList;
	if (!list.empty ()) {
		list.pop_back ();
	}
	return ;
}


void
Preset_Undo_Forget (uint32 id, bool all)
{
	for (int side = 0; side < 2; side ++) {
		std::vector<ChangeStruct> &list = (side == 0) ? UndoList : RedoList;
		for (int index = (int)list.size () - 1; index >= 0; index --) {
			const ChangeStruct &change = list[index];
			bool found = all && (change.PresetId == id || std::find (change.Ids.begin (), change.Ids.end (), id) != change.Ids.end ());
			for (size_t state = 0; state < change.States.size (); state ++) {
				found = found || change.States[state].Id == id;
			}
			if (found) {
				list.erase (list.begin () + index);
			}
		}
	}
	return ;
}


bool
Preset_Is_Physics (DefinitionClass *definition)
{
	return ::SuperClassID_From_ClassID (definition->Get_Class_ID ()) == CLASSID_PHYSICS;
}


void
Preset_Own_Definitions (PresetClass *preset, std::vector<DefinitionClass *> &list)
{
	list.clear ();
	DEFINITION_LIST definitions;
	preset->Collect_Definitions (definitions);
	for (int index = 0; index < definitions.Count (); index ++) {
		if (definitions[index] != NULL) {
			list.push_back (definitions[index]);
		}
	}
	return ;
}


bool
Preset_Id_Is_Free (uint32 id)
{
	if (id == 0 || DefinitionMgrClass::Find_Definition (id, false) != NULL) {
		return false;
	}
	for (int list = 0; list < 2; list ++) {
		const std::vector<ChangeStruct> &changes = (list == 0) ? UndoList : RedoList;
		for (size_t index = 0; index < changes.size (); index ++) {
			for (size_t state = 0; state < changes[index].States.size (); state ++) {
				if (changes[index].States[state].Id == id) {
					return false;
				}
			}
			if (std::find (changes[index].Ids.begin (), changes[index].Ids.end (), id) != changes[index].Ids.end ()) {
				return false;
			}
		}
	}
	return true;
}


uint32
Preset_New_Id (uint32 class_id, bool temporary)
{
	uint32 id = EditorCollabClass::Take_Preset_ID (temporary ? (uint32)::Get_Next_Temp_ID () : DefinitionMgrClass::Get_New_ID (class_id));
	while (!Preset_Id_Is_Free (id)) {
		id = EditorCollabClass::Take_Preset_ID (temporary ? (uint32)::Get_Next_Temp_ID () : (id + 1));
	}
	return id;
}


void
Preset_Made (const std::vector<uint32> &ids)
{
	PresetClass *first = ids.empty () ? NULL : PresetMgrClass::Find_Preset (ids[0]);
	if (first == NULL) {
		return ;
	}
	ChangeStruct change;
	change.Kind = ChangeStruct::MADE;
	change.Temporary = first->Get_IsTemporary ();
	change.Level = Level_Name ();
	change.Ids = ids;
	Mark_Changed (change.Temporary, ids);
	Refresh_Tree ();
	Remember (change);
	return ;
}


void
Preset_Library_Changed (const std::vector<uint32> &ids, const std::string &backup)
{
	ChangeStruct change;
	change.Kind = ChangeStruct::LIBRARY;
	change.Ids = ids;
	change.OldValue = backup;
	Remember (change);
	return ;
}


void
Preset_Library_Undone (const std::string &backup)
{
	size_t keep = 0;
	for (size_t index = 0; index < UndoList.size (); index ++) {
		if (UndoList[index].Kind == ChangeStruct::LIBRARY && UndoList[index].OldValue == backup) {
			keep = index;
		}
	}
	UndoList.resize (keep);
	RedoList.clear ();
	return ;
}


void
Preset_Physics_Json (JsonWriterClass &json, PresetClass *preset)
{
	DefinitionClass *physics = Physics_Of (preset);
	if (physics == NULL) {
		return ;
	}
	json.Begin_Object ("physics");
	json.String ("class", Preset_Class_Name (physics->Get_Class_ID ()));
	json.String ("how_to_set", "as phys.<name>, for example phys.ModelName");
	json.Begin_Array ("parameters");
	int count = physics->Get_Parameter_Count ();
	for (int index = 0; index < count; index ++) {
		ParameterClass *parameter = physics->Lock_Parameter (index);
		if (parameter != NULL && parameter->Get_Type () != ParameterClass::TYPE_SEPARATOR) {
			Preset_Parameter_Json (json, index, parameter);
		}
		physics->Unlock_Parameter (index);
	}
	json.End_Array ();
	json.End_Object ();
	return ;
}


bool
EditorPreset_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = true;
	std::string command = tokens.empty () ? std::string () : Lower (tokens[0]);
	if (command == "preset-classes") {
		return List_Classes ((tokens.size () > 1) ? tokens[1] : std::string (), result);
	} else if (command == "preset-add") {
		return Make_Preset (tokens, false, result, error);
	} else if (command == "preset-add-class") {
		return Make_Preset (tokens, true, result, error);
	} else if (command == "preset-rename") {
		return Rename_Preset (tokens, result, error);
	} else if (command == "preset-uses") {
		if (tokens.size () != 2) {
			error = "usage: preset-uses <preset>";
			return false;
		}
		PresetClass *preset = Need_Preset (tokens[1], error);
		if (preset == NULL) {
			return false;
		}
		UsesStruct uses;
		Find_Uses (preset, uses);
		JsonWriterClass json;
		json.Begin_Object ();
		json.Unsigned ("id", preset->Get_ID ());
		json.String ("name", preset->Get_Name ());
		Uses_Json (json, uses);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	} else if (command == "preset-delete") {
		return Delete_Preset (tokens, result, error);
	} else if (command == "set-preset") {
		return Set_Value (tokens, result, error);
	} else if (command == "preset-undo") {
		return Undo_Or_Redo (true, result, error);
	} else if (command == "preset-redo") {
		return Undo_Or_Redo (false, result, error);
	}
	if (command == "preset-select" || command == "preset-move") {
		bool move = (command == "preset-move");
		PresetClass *preset = (tokens.size () >= 2) ? EditorCommandsClass::Find_Preset (tokens[1].c_str ()) : NULL;
		PresetClass *parent = (tokens.size () >= 3) ? EditorCommandsClass::Find_Preset (tokens[2].c_str ()) : NULL;
		PresetsFormClass *form = ::Get_Presets_Form ();
		if (preset == NULL || (move && parent == NULL) || form == NULL) {
			error = move ? "usage: preset-move <preset> <new parent>" : "usage: preset-select <preset>";
			return false;
		}
		if (move ? !form->Drag_Preset (preset->Get_ID (), parent->Get_ID ()) : !form->Select_Preset (preset->Get_ID ())) {
			error = move ? "this preset cannot be moved there" : "the preset is not in the Presets window";
			return false;
		}
		result = "true";
		return true;
	}
	bool history = true;
	bool ok = EditorEditHistoryClass::Run_Command (tokens, result, error, history);
	return history ? ok : EditorPresetFiles_Run_Command (tokens, result, error, handled);
}
