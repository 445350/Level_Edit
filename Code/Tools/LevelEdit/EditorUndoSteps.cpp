// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorundosteps.h"
#include "editorundodata.h"
#include "utils.h"
#include "node.h"
#include "nodemgr.h"
#include "waypathnode.h"
#include "waypointnode.h"
#include "sceneeditor.h"
#include "groupmgr.h"
#include <algorithm>
#include <iterator>


static void
Deselect (NodeClass *node)
{
	SelectionMgrClass &selection = ::Get_Scene_Editor ()->Get_Selection_Mgr ();
	if (selection.Is_Item_In_Group (node)) {
		selection.Remove_Node (node);
	}
	return ;
}


UndoChildrenStepClass::~UndoChildrenStepClass (void)
{
	while (!Parents.empty ()) {
		Free_Parent ((int)Parents.size () - 1);
	}
	return ;
}


void
UndoChildrenStepClass::Free_Parent (int index)
{
	ParentStruct parent = Parents[index];
	Parents.erase (Parents.begin () + index);
	for (size_t child = 0; child < parent.Children.size (); child ++) {
		parent.Children[child]->Release_Ref ();
	}
	parent.Node->Release_Ref ();
	return ;
}


NodeClass *
UndoChildrenStepClass::Find_Parent (NodeClass *node)
{
	if (node == NULL) {
		return NULL;
	}
	if (node->Get_Type () == NODE_TYPE_WAYPOINT) {
		return ((WaypointNodeClass *)node)->Peek_Waypath ();
	}
	return node->Get_Parent_Node ();
}


void
UndoChildrenStepClass::Capture_Parents (const NODE_LIST &parents)
{
	for (int index = 0; index < parents.Count (); index ++) {
		ParentStruct parent;
		parent.Node = parents[index];
		parent.Node->Add_Ref ();
		parent.InLevel = parent.Node->In_Scene ();
		for (int child = 0; child < parent.Node->Get_Sub_Node_Count (); child ++) {
			parent.Children.push_back (parent.Node->Get_Sub_Node (child));
			parent.Children.back ()->Add_Ref ();
		}
		Parents.push_back (parent);
	}
	return ;
}


void
UndoChildrenStepClass::Capture_Level (void)
{
	NODE_LIST parents;
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		NODE_TYPE type = node->Get_Type ();
		if (type == NODE_TYPE_WAYPATH || type == NODE_TYPE_SPAWNER || type == NODE_TYPE_BUILDING || type == NODE_TYPE_COVER_SPOT) {
			parents.Add (node);
		}
	}
	Capture_Parents (parents);
	return ;
}


bool
UndoChildrenStepClass::Is_Same (const ParentStruct &parent)
{
	if (parent.Node->In_Scene () != parent.InLevel || parent.Node->Get_Sub_Node_Count () != (int)parent.Children.size ()) {
		return false;
	}
	for (size_t child = 0; child < parent.Children.size (); child ++) {
		if (parent.Node->Get_Sub_Node ((int)child) != parent.Children[child]) {
			return false;
		}
	}
	return true;
}


void
UndoChildrenStepClass::Drop_Unchanged (void)
{
	for (int index = (int)Parents.size () - 1; index >= 0; index --) {
		ParentStruct as_now = Parents[index];
		as_now.InLevel = as_now.Node->In_Scene ();
		if (Is_Same (as_now)) {
			Free_Parent (index);
		}
	}
	return ;
}


bool
UndoChildrenStepClass::Has_Parent (NodeClass *node) const
{
	for (size_t index = 0; index < Parents.size (); index ++) {
		if (Parents[index].Node == node) {
			return true;
		}
	}
	return false;
}


bool
UndoChildrenStepClass::Is_No_Op (void) const
{
	for (size_t index = 0; index < Parents.size (); index ++) {
		if (!Is_Same (Parents[index])) {
			return false;
		}
	}
	return true;
}


UndoBufferClass *
UndoChildrenStepClass::Create_Inverse (void) const
{
	UndoChildrenStepClass *inverse = new UndoChildrenStepClass;
	Copy_Identity (inverse);
	NODE_LIST parents;
	for (size_t index = 0; index < Parents.size (); index ++) {
		parents.Add (Parents[index].Node);
	}
	inverse->Capture_Parents (parents);
	return inverse;
}


void
UndoChildrenStepClass::Restore_State (void)
{
	SceneEditorClass *scene = ::Get_Scene_Editor ();
	for (size_t index = 0; index < Parents.size (); index ++) {
		ParentStruct &parent = Parents[index];

		for (int child = 0; child < parent.Node->Get_Sub_Node_Count (); child ++) {
			NodeClass *node = parent.Node->Get_Sub_Node (child);
			if (std::find (parent.Children.begin (), parent.Children.end (), node) == parent.Children.end ()) {
				Deselect (node);
			}
		}

		bool in_level = parent.Node->In_Scene ();
		if (in_level && !parent.InLevel) {
			Deselect (parent.Node);
			scene->Delete_Node (parent.Node, false);
		}

		NODE_LIST children;
		for (size_t child = 0; child < parent.Children.size (); child ++) {
			children.Add (parent.Children[child]);
		}
		parent.Node->Set_Sub_Nodes (children);

		if (!in_level && parent.InLevel) {
			scene->Add_Node (parent.Node);
			parent.Node->On_Restore ();
			parent.Node->Hide (false);
		}
	}
	::Set_Modified (true);
	::Refresh_Main_View ();
	return ;
}


void
UndoChildrenStepClass::Forget_Node (NodeClass *node)
{
	for (int index = (int)Parents.size () - 1; index >= 0; index --) {
		if (Parents[index].Node == node) {
			Free_Parent (index);
		}
	}
	return ;
}


void
UndoSettingsStepClass::Capture_Setting (int kind, uint32 id)
{
	SettingStruct setting;
	setting.Kind		= kind;
	setting.Id			= id;
	setting.Data		= EditorUndoData_Save (kind, id, false);
	setting.Compare	= EditorUndoData_Save (kind, id, true);
	Settings.push_back (setting);
	return ;
}


void
UndoSettingsStepClass::Capture_New_Conversations (void)
{
	std::vector<uint32> ids;
	EditorUndoData_Conversations (ids);
	for (size_t index = 0; index < ids.size (); index ++) {
		if (!Has_Setting (UNDO_DATA_CONVERSATION, ids[index])) {
			SettingStruct setting;
			setting.Kind	= UNDO_DATA_CONVERSATION;
			setting.Id		= ids[index];
			Settings.push_back (setting);
		}
	}
	return ;
}


void
UndoSettingsStepClass::Drop_Unchanged (void)
{
	for (int index = (int)Settings.size () - 1; index >= 0; index --) {
		if (Settings[index].Compare == EditorUndoData_Save (Settings[index].Kind, Settings[index].Id, true)) {
			Settings.erase (Settings.begin () + index);
		}
	}
	return ;
}


bool
UndoSettingsStepClass::Has_Setting (int kind, uint32 id) const
{
	for (size_t index = 0; index < Settings.size (); index ++) {
		if (Settings[index].Kind == kind && Settings[index].Id == id) {
			return true;
		}
	}
	return false;
}


UndoBufferClass *
UndoSettingsStepClass::Create_Inverse (void) const
{
	UndoSettingsStepClass *inverse = new UndoSettingsStepClass;
	Copy_Identity (inverse);
	for (size_t index = 0; index < Settings.size (); index ++) {
		inverse->Capture_Setting (Settings[index].Kind, Settings[index].Id);
	}
	return inverse;
}


void
UndoSettingsStepClass::Restore_State (void)
{
	for (size_t index = 0; index < Settings.size (); index ++) {
		const SettingStruct &setting = Settings[index];
		bool exists = (setting.Kind != UNDO_DATA_CONVERSATION) || !setting.Data.empty ();
		EditorUndoData_Load (setting.Kind, setting.Id, exists, setting.Data);
	}
	::Set_Modified (true);
	::Refresh_Main_View ();
	return ;
}


void
UndoSettingsStepClass::Forget_Setting (int kind, unsigned int id)
{
	for (int index = (int)Settings.size () - 1; index >= 0; index --) {
		if (Settings[index].Kind == kind && Settings[index].Id == id) {
			Settings.erase (Settings.begin () + index);
		}
	}
	return ;
}


UndoIdStepClass::~UndoIdStepClass (void)
{
	for (size_t index = 0; index < Nodes.size (); index ++) {
		Nodes[index].Node->Release_Ref ();
	}
	return ;
}


void
UndoIdStepClass::Capture_Node (NodeClass *node)
{
	NodeStruct entry;
	entry.Node	= node;
	entry.Id		= node->Get_ID ();
	entry.Name	= (node->Get_Name () != NULL) ? node->Get_Name () : "";
	node->Add_Ref ();
	Nodes.push_back (entry);
	return ;
}


void
UndoIdStepClass::Capture_Level (void)
{
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		Capture_Node (node);
		for (int index = 0; index < node->Get_Sub_Node_Count (); index ++) {
			Capture_Node (node->Get_Sub_Node (index));
		}
	}
	return ;
}


void
UndoIdStepClass::Drop_Unchanged (void)
{
	std::vector<NodeStruct> keep;
	for (size_t index = 0; index < Nodes.size (); index ++) {
		NodeStruct &entry = Nodes[index];
		const char *name = (entry.Node->Get_Name () != NULL) ? entry.Node->Get_Name () : "";
		if (entry.Node->Get_ID () != entry.Id || entry.Name != name) {
			keep.push_back (entry);
		} else {
			entry.Node->Release_Ref ();
		}
	}
	Nodes.swap (keep);
	return ;
}


UndoBufferClass *
UndoIdStepClass::Create_Inverse (void) const
{
	UndoIdStepClass *inverse = new UndoIdStepClass;
	Copy_Identity (inverse);
	for (size_t index = 0; index < Nodes.size (); index ++) {
		inverse->Capture_Node (Nodes[index].Node);
	}
	return inverse;
}


void
UndoIdStepClass::Restore_State (void)
{
	for (size_t index = 0; index < Nodes.size (); index ++) {
		if (Nodes[index].Node->Get_ID () != Nodes[index].Id) {
			Nodes[index].Node->Set_ID (Nodes[index].Id);
		}
		Nodes[index].Node->Set_Name (Nodes[index].Name.c_str ());
	}
	::Set_Modified (true);
	return ;
}


void
UndoIdStepClass::Forget_Node (NodeClass *node)
{
	for (int index = (int)Nodes.size () - 1; index >= 0; index --) {
		if (Nodes[index].Node == node) {
			Nodes[index].Node->Release_Ref ();
			Nodes.erase (Nodes.begin () + index);
		}
	}
	return ;
}


void
UndoStaticDataStepClass::Capture_Level (void)
{
	Data = EditorUndoData_Save_Static ();
	return ;
}


UndoBufferClass *
UndoStaticDataStepClass::Create_Inverse (void) const
{
	UndoStaticDataStepClass *inverse = new UndoStaticDataStepClass;
	Copy_Identity (inverse);
	inverse->Capture_Level ();
	return inverse;
}


void
UndoStaticDataStepClass::Restore_State (void)
{
	EditorUndoData_Load_Static (Data);
	::Set_Modified (true);
	return ;
}


UndoCompositeStepClass::~UndoCompositeStepClass (void)
{
	for (size_t index = 0; index < Steps.size (); index ++) {
		delete Steps[index];
	}
	return ;
}


UndoBufferClass *
UndoCompositeStepClass::Create_Inverse (void) const
{
	UndoCompositeStepClass *inverse = new UndoCompositeStepClass;
	Copy_Identity (inverse);
	for (size_t index = Steps.size (); index -- > 0; ) {
		inverse->Add_Step (Steps[index]->Create_Inverse ());
	}
	return inverse;
}


void
UndoCompositeStepClass::Restore_State (void)
{
	for (size_t index = Steps.size (); index -- > 0; ) {
		Steps[index]->Restore_State ();
	}
	return ;
}


bool
UndoCompositeStepClass::Is_No_Op (void) const
{
	for (size_t index = 0; index < Steps.size (); index ++) {
		if (!Steps[index]->Is_No_Op ()) {
			return false;
		}
	}
	return true;
}


int
UndoCompositeStepClass::Get_Node_Count (void) const
{
	int count = 0;
	for (size_t index = 0; index < Steps.size (); index ++) {
		count += Steps[index]->Get_Node_Count ();
	}
	return count;
}


void
UndoCompositeStepClass::Remove_Empty (void)
{
	for (int index = (int)Steps.size () - 1; index >= 0; index --) {
		if (Steps[index]->Get_Node_Count () == 0) {
			delete Steps[index];
			Steps.erase (Steps.begin () + index);
		}
	}
	return ;
}


void
UndoCompositeStepClass::Forget_Node (NodeClass *node)
{
	for (size_t index = 0; index < Steps.size (); index ++) {
		Steps[index]->Forget_Node (node);
	}
	Remove_Empty ();
	return ;
}


void
UndoCompositeStepClass::Forget_Setting (int kind, unsigned int id)
{
	for (size_t index = 0; index < Steps.size (); index ++) {
		Steps[index]->Forget_Setting (kind, id);
	}
	Remove_Empty ();
	return ;
}


int EditorUndoScopeClass::Depth = 0;

EditorUndoScopeClass::EditorUndoScopeClass (const char *name, int parts, const char *merge_key)
	:	Active (false),
		Parts (parts),
		Name (name),
		MergeKey ((merge_key != NULL) ? merge_key : ""),
		Children (NULL),
		Ids (NULL),
		Settings (NULL),
		StaticData (NULL)
{
	SceneEditorClass *scene = ::Get_Scene_Editor ();
	if (scene == NULL || Depth > 0 || scene->Get_Undo_Mgr ().Is_Paused ()) {
		return ;
	}
	Active = true;
	Depth ++;

	if (Parts & OBJECTS) {
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			node->Add_Ref ();
			Before.push_back (node);
		}
		std::sort (Before.begin (), Before.end ());
		Children = new UndoChildrenStepClass;
		Children->Capture_Level ();
	}
	if (Parts & IDS) {
		Ids = new UndoIdStepClass;
		Ids->Capture_Level ();
	}
	if (Parts & (SETTINGS | CONVERSATIONS)) {
		Settings = new UndoSettingsStepClass;
		if (Parts & SETTINGS) {
			for (int id = 1; id <= EditorUndoData_Setting_Count (); id ++) {
				Settings->Capture_Setting (UNDO_DATA_SETTING, id);
			}
		}
		if (Parts & CONVERSATIONS) {
			std::vector<uint32> ids;
			EditorUndoData_Conversations (ids);
			for (size_t index = 0; index < ids.size (); index ++) {
				Settings->Capture_Setting (UNDO_DATA_CONVERSATION, ids[index]);
			}
		}
	}
	if (Parts & STATIC_DATA) {
		StaticData = new UndoStaticDataStepClass;
		StaticData->Capture_Level ();
	}
	scene->Get_Undo_Mgr ().Pause (true);
	return ;
}


EditorUndoScopeClass::~EditorUndoScopeClass (void)
{
	Finish ();
	return ;
}


bool
EditorUndoScopeClass::Finish (void)
{
	if (!Active) {
		return false;
	}
	Active = false;
	Depth --;
	UndoMgrClass &undo_mgr = ::Get_Scene_Editor ()->Get_Undo_Mgr ();
	undo_mgr.Pause (false);

	UndoCompositeStepClass *step = new UndoCompositeStepClass;
	UndoBufferClass *deleted = NULL;
	UndoBufferClass *added = NULL;
	if (Parts & OBJECTS) {
		std::vector<NodeClass *> after;
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			after.push_back (node);
		}
		std::sort (after.begin (), after.end ());

		Children->Drop_Unchanged ();
		std::vector<NodeClass *> gone, come;
		std::set_difference (Before.begin (), Before.end (), after.begin (), after.end (), std::back_inserter (gone));
		std::set_difference (after.begin (), after.end (), Before.begin (), Before.end (), std::back_inserter (come));
		NODE_LIST gone_list, come_list;
		for (size_t index = 0; index < gone.size (); index ++) {
			if (!Children->Has_Parent (gone[index])) {
				gone_list.Add (gone[index]);
			}
		}
		for (size_t index = 0; index < come.size (); index ++) {
			come_list.Add (come[index]);
		}
		if (gone_list.Count () > 0) {
			deleted = new UndoBufferClass;
			deleted->Capture (OPERATION_DELETE, gone_list);
		}
		if (come_list.Count () > 0) {
			added = new UndoBufferClass;
			added->Capture (OPERATION_ADD, come_list);
		}
	}

	if (deleted != NULL) {
		step->Add_Step (deleted);
	}
	if (StaticData != NULL) {
		if (deleted != NULL || added != NULL) {
			step->Add_Step (StaticData);
		} else {
			delete StaticData;
		}
	}
	if (added != NULL) {
		step->Add_Step (added);
	}
	if (Children != NULL) {
		step->Add_Step (Children);
	}
	if (Ids != NULL) {
		Ids->Drop_Unchanged ();
		step->Add_Step (Ids);
	}
	if (Settings != NULL) {
		if (Parts & CONVERSATIONS) {
			Settings->Capture_New_Conversations ();
		}
		Settings->Drop_Unchanged ();
		step->Add_Step (Settings);
	}

	bool changed = step->Get_Node_Count () > 0;
	if (!changed) {
		delete step;
	} else {
		step->Remove_Empty ();
		step->Set_Name (Name.c_str ());
		if (!MergeKey.empty () && undo_mgr.Continue_Step (MergeKey.c_str ())) {
			delete step;
		} else if (undo_mgr.Push_Step (step) && !MergeKey.empty ()) {
			undo_mgr.Set_Merge_Key (MergeKey.c_str ());
		}
		::Set_Modified (true);
	}
	for (size_t index = 0; index < Before.size (); index ++) {
		Before[index]->Release_Ref ();
	}
	Before.clear ();
	return changed;
}


void
EditorUndo_Begin_Merged (OPERATION_TYPE type, NODE_LIST &nodes, const char *name)
{
	UndoMgrClass &undo_mgr = ::Get_Scene_Editor ()->Get_Undo_Mgr ();
	std::string key = name;
	for (int index = 0; index < nodes.Count (); index ++) {
		char text[24];
		::sprintf (text, " %p", nodes[index]);
		key += text;
	}
	if (nodes.Count () > 0 && !undo_mgr.Continue_Step (key.c_str ())) {
		undo_mgr.Begin_Operation (type, nodes, name);
		undo_mgr.Set_Merge_Key (key.c_str ());
	}
	return ;
}
