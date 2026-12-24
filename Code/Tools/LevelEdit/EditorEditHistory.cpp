// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editoredithistory.h"
#include "editorpresetcommands.h"
#include "editorcommands.h"
#include "undomgr.h"
#include "utils.h"
#include "leveledit.h"
#include "phys.h"
#include "sceneeditor.h"
#include "mousemgr.h"
#include "heightfieldundo.h"
#include "EditorLibraryShare.h"


EditorEditHistoryClass::KIND
EditorEditHistoryClass::Find_Next (bool undo)
{
	SceneEditorClass *scene = ::Get_Scene_Editor ();
	DWORD object_id = 0;
	DWORD preset_id = 0;
	if (undo) {
		object_id = (scene != NULL) ? scene->Get_Undo_Mgr ().Get_Next_Undo_ID () : 0;
		preset_id = ::Preset_Undo_Sequence ();
		if (object_id == 0 && preset_id == 0) {
			return NOTHING;
		}
		return (preset_id >= object_id) ? PRESETS : OBJECTS;
	}

	DWORD object_time = 0;
	DWORD preset_time = ::Preset_Redo_Time ();
	if (scene != NULL) {
		UndoMgrClass &undo_mgr = scene->Get_Undo_Mgr ();
		object_time	= undo_mgr.Get_Next_Redo_Time ();
		object_id	= undo_mgr.Get_Next_Undo_ID ();
	}
	preset_id = ::Preset_Undo_Sequence ();
	if (object_time < preset_id) {
		object_time = 0;
	}
	if (preset_time < object_id) {
		preset_time = 0;
	}
	if (object_time == 0 && preset_time == 0) {
		return NOTHING;
	}
	return (preset_time > object_time) ? PRESETS : OBJECTS;
}


std::string
EditorEditHistoryClass::Get_Name (bool undo)
{
	KIND kind = Find_Next (undo);
	if (kind == PRESETS) {
		return ::Preset_Undo_Name (undo);
	}
	if (kind == NOTHING) {
		return std::string ();
	}

	UndoMgrClass &undo_mgr = ::Get_Scene_Editor ()->Get_Undo_Mgr ();
	if (!undo && undo_mgr.Get_Next_Redo_ID () == ::Preset_Redo_Sequence ()) {
		return ::Preset_Undo_Name (undo);
	}
	LPCTSTR name = undo ? undo_mgr.Get_Next_Undo_Name () : undo_mgr.Get_Next_Redo_Name ();
	return (name != NULL) ? name : "";
}


bool
EditorEditHistoryClass::Do_Step (bool undo, std::string &error)
{
	HeightfieldUndoClass::Interrupt_Stroke ();

	KIND kind = Find_Next (undo);
	if (kind == NOTHING) {
		error = undo ? "There is nothing to undo." : "There is nothing to redo.";
		return false;
	}

	if (::Get_Mouse_Mgr () != NULL && ::Get_Mouse_Mgr ()->Get_Mouse_Mode () == MouseMgrClass::MODE_WAYPATH_EDIT) {
		::Get_Mouse_Mgr ()->Set_Mouse_Mode (MouseMgrClass::MODE_OBJECT_MANIPULATE);
	}

	SceneEditorClass *scene = ::Get_Scene_Editor ();
	DWORD object_id = 0;
	if (scene != NULL) {
		object_id = undo ? scene->Get_Undo_Mgr ().Get_Next_Undo_ID () : scene->Get_Undo_Mgr ().Get_Next_Redo_ID ();
	}
	DWORD preset_id = undo ? ::Preset_Undo_Sequence () : ::Preset_Redo_Sequence ();
	bool both = (object_id != 0 && object_id == preset_id);

	if (kind == OBJECTS && (undo || !both)) {
		if (undo) {
			scene->Undo ();
		} else {
			scene->Redo ();
		}
		return true;
	}
	if (::Preset_Undo_Is_Library (undo) && !::EditorLibraryShare_Is_Allowed (error)) {
		return false;
	}
	std::string name = ::Preset_Undo_Name (undo);
	if (both && !undo) {
		scene->Redo ();
	}
	if (!::Preset_Undo_Step (undo, error)) {
		error = std::string (undo ? "This change could not be undone and was skipped: " : "This change could not be redone and was skipped: ") +
			name + "\n\n" + error;
		::Preset_Undo_Drop_Last (undo);
		return false;
	}
	if (both && undo) {
		scene->Undo ();
	}
	return true;
}


void
EditorEditHistoryClass::On_Menu (bool undo)
{
	std::string error;
	HeightfieldUndoClass::Interrupt_Stroke ();
	if (Find_Next (undo) == NOTHING || Do_Step (undo, error)) {
		return ;
	}
	if (::Is_Unattended_Run ()) {
		::Output_Message (CString (error.c_str ()) + "\r\n");
	} else {
		::MessageBox (::AfxGetMainWnd ()->m_hWnd, error.c_str (), undo ? "Undo" : "Redo", MB_ICONINFORMATION | MB_OK);
	}
	return ;
}


bool
EditorEditHistoryClass::Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	std::string command = tokens.empty () ? std::string () : tokens[0];
	bool undo = (command == "edit-undo");
	if (undo || command == "edit-redo") {
		std::string name = Get_Name (undo);
		if (!Do_Step (undo, error)) {
			return false;
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.String (undo ? "undone" : "redone", name.c_str ());
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}
	if (command == "edit-history") {
		JsonWriterClass json;
		json.Begin_Object ();
		json.String ("undo", Get_Name (true).c_str ());
		json.String ("redo", Get_Name (false).c_str ());
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}
	handled = false;
	return false;
}
