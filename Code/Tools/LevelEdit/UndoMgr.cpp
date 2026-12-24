/*
**	Command & Conquer Renegade(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

/***********************************************************************************************
 ***              C O N F I D E N T I A L  ---  W E S T W O O D  S T U D I O S               ***
 ***********************************************************************************************
 *                                                                                             *
 *                 Project Name : LevelEdit                                                    *
 *                                                                                             *
 *                     $Archive:: /Commando/Code/Tools/LevelEdit/UndoMgr.cpp                  $*
 *                                                                                             *
 *                       Author:: Patrick Smith                                                *
 *                                                                                             *
 *                     $Modtime:: 4/19/01 11:34a                                              $*
 *                                                                                             *
 *                    $Revision:: 9                                                           $*
 *                                                                                             *
 *---------------------------------------------------------------------------------------------*
 * Functions:                                                                                  *
 * - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - */


#include "stdafx.h"
#include "undomgr.h"
#include "utils.h"
#include "nodemgr.h"
#include "node.h"
#include "objectnode.h"
#include "spawnernode.h"
#include "editscript.h"
#include "leveleditdoc.h"
#include "leveleditview.h"
#include "sceneeditor.h"
#include "groupmgr.h"
#include "mover.h"
#include "zonenode.h"
#include "damagezonenode.h"
#include "waypathnode.h"
#include "waypointnode.h"
#include "coverspotnode.h"
#include "lightnode.h"
#include "soundnode.h"
#include "editorundosteps.h"
#include "editorundodata.h"
#include "editorpresetcommands.h"


////////////////////////////////////////////////////////////////////////////////////
//
//	Local constants
//
////////////////////////////////////////////////////////////////////////////////////
const LPCTSTR OPERATION_NAMES[OPERATION_COUNT] =
{
	"Move",
	"Rotate",
	"Delete",
	"Resize",
	"Add",
	"Properties"
};

int UndoMgrClass::MaxLevels = UNDO_LEVELS_DEFAULT;
DWORD UndoMgrClass::LastChangeNumber = 0;

const DWORD MERGE_TIME	= 1500;


//**************************************************************************************************************//
//
//	Start of UndoMgrClass
//
//**************************************************************************************************************//


///////////////////////////////////////////////////////////
//
//
///////////////////////////////////////////////////////////
int
UndoMgrClass::Get_Max_Levels (void)
{
	return MaxLevels;
}

void
UndoMgrClass::Set_Max_Levels (int levels)
{
	MaxLevels = (levels < 1) ? 1 : levels;
	return ;
}


///////////////////////////////////////////////////////////
//
//
///////////////////////////////////////////////////////////
void
UndoMgrClass::Free_List (DynamicVectorClass<UndoBufferClass *> &list)
{
	for (int index = 0; index < list.Count (); index ++) {
		SAFE_DELETE (list[index]);
	}

	list.Delete_All ();
	return ;
}


///////////////////////////////////////////////////////////
//
//	Free_Buffer_List
//
///////////////////////////////////////////////////////////
void
UndoMgrClass::Free_Buffer_List (void)
{
	Free_List (m_UndoList);
	Free_List (m_RedoList);
	return ;
}


///////////////////////////////////////////////////////////
//
//	Begin_Operation
//
///////////////////////////////////////////////////////////
void
UndoMgrClass::Begin_Operation
(
	OPERATION_TYPE type,
	const NODE_LIST &nodes_affected,
	const char *name
)
{
	if (Is_Paused ()) {
		return ;
	}

	// Capture the current state of the world in the buffer
	UndoBufferClass *pbuffer = Make_Buffer (type, nodes_affected);
	if (name != NULL) {
		pbuffer->Set_Name (name);
	}
	Push_Step (pbuffer);
	return ;
}


///////////////////////////////////////////////////////////
//
//
//
///////////////////////////////////////////////////////////
UndoBufferClass *
UndoMgrClass::Make_Buffer (OPERATION_TYPE type, const NODE_LIST &nodes)
{
	NODE_LIST parents;
	for (int index = 0; type == OPERATION_DELETE && index < nodes.Count (); index ++) {
		NodeClass *parent = UndoChildrenStepClass::Find_Parent (nodes[index]);
		if (parent != NULL) {
			parents.Add_Unique (parent);
		}
	}

	NODE_LIST others;
	for (int index = 0; index < nodes.Count (); index ++) {
		NodeClass *node = nodes[index];
		if (parents.Count () == 0 || (node != NULL && !parents.Is_Item_In_List (node) && UndoChildrenStepClass::Find_Parent (node) == NULL)) {
			others.Add (node);
		}
	}

	UndoBufferClass *buffer = NULL;
	if (parents.Count () == 0 || others.Count () > 0) {
		buffer = new UndoBufferClass;
		buffer->Capture (type, others);
	}
	if (parents.Count () > 0) {
		UndoChildrenStepClass *children = new UndoChildrenStepClass;
		children->Capture_Parents (parents);
		if (buffer != NULL) {
			UndoCompositeStepClass *both = new UndoCompositeStepClass;
			both->Add_Step (buffer);
			both->Add_Step (children);
			buffer = both;
		} else {
			buffer = children;
		}
		buffer->Set_Name (OPERATION_NAMES[type]);
	}
	return buffer;
}


///////////////////////////////////////////////////////////
//
//
///////////////////////////////////////////////////////////
bool
UndoMgrClass::Push_Step (UndoBufferClass *pbuffer)
{
	if (pbuffer == NULL || Is_Paused ()) {
		SAFE_DELETE (pbuffer);
		return false;
	}

	pbuffer->Set_ID (Next_Change_Number ());
	{
		//
		//
		Drop_No_Op_Buffers ();

		if (pbuffer->Get_Node_Count () == 0) {
			SAFE_DELETE (pbuffer);
			return false;
		}

		//
		//
		Push_Buffer (m_UndoList, pbuffer);
		Free_List (m_RedoList);
	}

	return true;
}


///////////////////////////////////////////////////////////
//
//
///////////////////////////////////////////////////////////
bool
UndoMgrClass::Drop_Oldest_Step (void)
{
	if (m_UndoList.Count () < 2) {
		return false;
	}

	Preset_Undo_Objects_Lost (m_UndoList[0]->Get_ID ());
	SAFE_DELETE (m_UndoList[0]);
	m_UndoList.Delete (0);
	return true;
}


///////////////////////////////////////////////////////////
//
//
///////////////////////////////////////////////////////////
void
UndoMgrClass::Purge_Buffers (void)
{
	for (int index = 0; index < m_UndoList.Count (); index ++) {
		Preset_Undo_Objects_Lost (m_UndoList[index]->Get_ID ());
	}
	Free_Buffer_List ();
	return ;
}


///////////////////////////////////////////////////////////
//
//
///////////////////////////////////////////////////////////
DWORD
UndoMgrClass::Next_Change_Number (void)
{
	return ++ LastChangeNumber;
}


///////////////////////////////////////////////////////////
//
//
///////////////////////////////////////////////////////////
bool
UndoMgrClass::Continue_Step (const char *key)
{
	int last = m_UndoList.Count () - 1;
	if (last < 0 || Is_Paused () || m_RedoList.Count () > 0) {
		return false;
	}

	UndoBufferClass *step = m_UndoList[last];
	if (::lstrcmp (step->Get_Merge_Key (), key) != 0 ||
		 ::GetTickCount () - step->Get_Merge_Time () > MERGE_TIME ||
		 Preset_Undo_Sequence () > step->Get_ID ())
	{
		return false;
	}

	step->Set_Merge_Key (key);
	return true;
}

void
UndoMgrClass::Set_Merge_Key (const char *key)
{
	if (m_UndoList.Count () > 0 && !Is_Paused ()) {
		m_UndoList[m_UndoList.Count () - 1]->Set_Merge_Key (key);
	}
	return ;
}


///////////////////////////////////////////////////////////
//
//
//
///////////////////////////////////////////////////////////
int
UndoMgrClass::Find_Next_Undo (void) const
{
	int index = m_UndoList.Count () - 1;
	while (index >= 0 && m_UndoList[index]->Is_No_Op ()) {
		index --;
	}
	return index;
}


DWORD
UndoMgrClass::Get_Next_Undo_ID (void) const
{
	int index = Find_Next_Undo ();
	return (index >= 0) ? m_UndoList[index]->Get_ID () : 0;
}

DWORD
UndoMgrClass::Get_Next_Redo_ID (void) const
{
	int count = m_RedoList.Count ();
	return (count > 0) ? m_RedoList[count - 1]->Get_ID () : 0;
}

DWORD
UndoMgrClass::Get_Next_Redo_Time (void) const
{
	int count = m_RedoList.Count ();
	return (count > 0) ? m_RedoList[count - 1]->Get_Undone_At () : 0;
}


///////////////////////////////////////////////////////////
//
//
///////////////////////////////////////////////////////////
void
UndoMgrClass::Drop_No_Op_Buffers (void)
{
	while (m_UndoList.Count () > 0) {
		int last = m_UndoList.Count () - 1;
		if (!m_UndoList[last]->Is_No_Op ()) {
			break;
		}

		SAFE_DELETE (m_UndoList[last]);
		m_UndoList.Delete (last);
	}

	return ;
}


///////////////////////////////////////////////////////////
//
//
///////////////////////////////////////////////////////////
void
UndoMgrClass::Discard_Last_If_No_Op (void)
{
	Drop_No_Op_Buffers ();
	return ;
}


///////////////////////////////////////////////////////////
//
//	Push_Buffer
//
///////////////////////////////////////////////////////////
void
UndoMgrClass::Push_Buffer
(
	DynamicVectorClass<UndoBufferClass *> &	list,
	UndoBufferClass *								pbuffer
)
{
	// Param OK?
	ASSERT (pbuffer != NULL);
	if (pbuffer != NULL) {

		//
		//
		while (list.Count () >= MaxLevels) {
			SAFE_DELETE (list[0]);
			list.Delete (0);
		}

		list.Add (pbuffer);
	}

	return ;
}


//////////////////////////////////////////////////////////
//
//	Get_Next_Undo_Name
//
//////////////////////////////////////////////////////////
LPCTSTR
UndoMgrClass::Get_Next_Undo_Name (void) const
{
	LPCTSTR pundo_name = NULL;

	// If we have an undo stack, then return the name of the topmost buffer
	int index = Find_Next_Undo ();
	if (index >= 0) {
		pundo_name = m_UndoList[index]->Get_Operation_Name ();
	}

	// Return the undo name
	return pundo_name;
}


//////////////////////////////////////////////////////////
//
//
//
//////////////////////////////////////////////////////////
LPCTSTR
UndoMgrClass::Get_Next_Redo_Name (void) const
{
	if (m_RedoList.Count () == 0) {
		return NULL;
	}

	return m_RedoList[m_RedoList.Count () - 1]->Get_Redo_Name ();
}


//////////////////////////////////////////////////////////
//
//	Perform_Undo
//
//////////////////////////////////////////////////////////
void
UndoMgrClass::Perform_Undo (int ilevels)
{
	Drop_No_Op_Buffers ();

	for (int level = 0; level < ilevels && m_UndoList.Count () > 0; level ++) {
		int last = m_UndoList.Count () - 1;
		UndoBufferClass *buffer = m_UndoList[last];
		m_UndoList.Delete (last);

		//
		//
		UndoBufferClass *inverse = buffer->Create_Inverse ();

		Pause (true);
		buffer->Restore_State ();
		Pause (false);
		SAFE_DELETE (buffer);

		if (inverse != NULL) {
			inverse->Set_Undone_At (Next_Change_Number ());
			Push_Buffer (m_RedoList, inverse);
		}
	}

	return ;
}


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
void
UndoMgrClass::Perform_Redo (int ilevels)
{
	for (int level = 0; level < ilevels && m_RedoList.Count () > 0; level ++) {
		int last = m_RedoList.Count () - 1;
		UndoBufferClass *buffer = m_RedoList[last];
		m_RedoList.Delete (last);

		UndoBufferClass *inverse = buffer->Create_Inverse ();

		Pause (true);
		buffer->Restore_State ();
		Pause (false);
		SAFE_DELETE (buffer);

		if (inverse != NULL) {
			Push_Buffer (m_UndoList, inverse);
		}
	}

	return ;
}


//**************************************************************************************************************//
//
//	End of UndoMgrClass
//
//**************************************************************************************************************//

//**************************************************************************************************************//
//
//	Start of UndoBufferClass
//
//**************************************************************************************************************//


//////////////////////////////////////////////////////////
//
//	operator=
//
//////////////////////////////////////////////////////////
const UndoBufferClass::NodeStateClass &
UndoBufferClass::NodeStateClass::operator= (const NodeStateClass &src)
{
	if (this == &src) {
		return *this;
	}

	MEMBER_ADD (node_ptr, src.node_ptr);
	transform	= src.transform;
	dimensions	= src.dimensions;
	name			= src.name;
	comments		= src.comments;
	id				= src.id;
	locked		= src.locked;
	restricted	= src.restricted;
	flags			= src.flags;
	speed			= src.speed;
	group			= src.group;
	proxied		= src.proxied;
	needs_save	= src.needs_save;
	container	= src.container;
	own_settings	= src.own_settings;
	settings		= src.settings;
	has_scripts	= src.has_scripts;

	Free_Scripts ();
	for (int index = 0; index < src.scripts.Count (); index ++) {
		scripts.Add (src.scripts[index]->Clone ());
	}

	return *this;
}


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::NodeStateClass::Free_Scripts (void)
{
	for (int index = 0; index < scripts.Count (); index ++) {
		SAFE_DELETE (scripts[index]);
	}

	scripts.Delete_All ();
	return ;
}


//////////////////////////////////////////////////////////
//
//	~NodeStateClass
//
//////////////////////////////////////////////////////////
UndoBufferClass::NodeStateClass::~NodeStateClass (void)
{
	Free_Scripts ();
	MEMBER_RELEASE (node_ptr);
	return ;
}


//////////////////////////////////////////////////////////
//
//	Capture
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::Capture (OPERATION_TYPE type, const NODE_LIST &node_list)
{
	m_Type = type;
	switch (type)
	{
		case OPERATION_MOVE:
		case OPERATION_ROTATE:
			// Record the positions and orientations of the nodes
			Capture_Position (node_list);
			break;

		case OPERATION_DELETE:
		case OPERATION_ADD:
			Capture_Existence (node_list);
			break;

		case OPERATION_RESIZE:
			// Record the width, height, and depth of the nodes
			Capture_Dimensions (node_list);
			break;

		case OPERATION_PROPERTIES:
			Capture_Properties (node_list);
			break;
	}

	return ;
}


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
bool
UndoBufferClass::Get_Box_Dimensions (NodeClass *node, Vector3 &dimensions)
{
	Box3DClass *box = NULL;
	if (node->Get_Type () == NODE_TYPE_ZONE) {
		box = ((ZoneNodeClass *)node)->Get_Box ();
	} else if (node->Get_Type () == NODE_TYPE_DAMAGE_ZONE) {
		box = ((DamageZoneNodeClass *)node)->Get_Box ();
	}

	if (box == NULL) {
		return false;
	}

	dimensions = box->Get_Dimensions ();
	return true;
}


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::Set_Box_Dimensions (NodeClass *node, const Vector3 &dimensions)
{
	if (node->Get_Type () == NODE_TYPE_ZONE) {
		((ZoneNodeClass *)node)->Set_Size (dimensions);
	} else if (node->Get_Type () == NODE_TYPE_DAMAGE_ZONE) {
		((DamageZoneNodeClass *)node)->Set_Size (dimensions);
	}
	return ;
}


//////////////////////////////////////////////////////////
//
//	Capture_Dimensions
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::Capture_Dimensions (const NODE_LIST &node_list)
{
	// Loop through all the nodes in the list and copy their dimensions
	for (int index = 0; index < node_list.Count (); index ++) {

		NodeClass *node = node_list[index];
		Vector3 dimensions;

		//
		// This operation only applies to zones.  Is this a zone?
		//
		if (node != NULL && Get_Box_Dimensions (node, dimensions)) {

			//
			// Copy the node's dimensions
			//
			NodeStateClass state;
			MEMBER_ADD (state.node_ptr, node);
			state.dimensions	= dimensions;
			state.transform	= node->Get_Transform ();

			//
			// Add this state information to our list
			//
			m_StateList.Add (state);
		}
	}

	return ;
}


//////////////////////////////////////////////////////////
//
//	Capture_Existence
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::Capture_Existence (const NODE_LIST &node_list)
{
	// Loop through all the nodes in the list and copy their pointers
	for (int index = 0; index < node_list.Count (); index ++) {

		NodeClass *node = node_list[index];
		if (node != NULL && node->Get_Type () != NODE_TYPE_WAYPOINT) {

			// Store this node in our state manager
			NodeStateClass state;
			MEMBER_ADD (state.node_ptr, node);
			state.transform = node->Get_Transform ();

			// Add this state information to our list
			m_StateList.Add (state);
		}
	}

	return ;
}


//////////////////////////////////////////////////////////
//
//	Capture_Position
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::Capture_Position (const NODE_LIST &node_list)
{
	// Loop through all the nodes in the list and copy their position information
	for (int index = 0; index < node_list.Count (); index ++) {

		NodeClass *node = node_list[index];
		if (node != NULL) {

			// Copy the node's state information
			NodeStateClass state;
			MEMBER_ADD (state.node_ptr, node);
			state.transform = node->Get_Transform ();

			// Add this state information to our list
			m_StateList.Add (state);
		}
	}

	return ;
}


//////////////////////////////////////////////////////////
//
//
//
//////////////////////////////////////////////////////////
static SCRIPT_LIST *
Scripts_Of (NodeClass *node)
{
	if (node->Get_Type () == NODE_TYPE_SPAWNER) {
		return &((SpawnerNodeClass *)node)->Get_Scripts ();
	}
	ObjectNodeClass *object = node->As_ObjectNodeClass ();
	return (object != NULL) ? &object->Get_Scripts () : NULL;
}


//////////////////////////////////////////////////////////
//
//
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::Capture_Node_Settings (NodeClass *node, NodeStateClass &state)
{
	state.id				= node->Get_ID ();
	state.locked		= node->Is_Locked ();
	state.restricted	= node->Is_Rotation_Restricted ();
	state.proxied		= node->Is_Proxied ();
	state.needs_save	= node->Needs_Save ();
	state.container	= node->Get_Container_Preset_ID ();
	Get_Box_Dimensions (node, state.dimensions);

	switch (node->Get_Type ())
	{
		case NODE_TYPE_WAYPATH:
			for (int flag = 1; flag <= WaypathNodeClass::FLAG_INNATE_PATHFIND; flag <<= 1) {
				state.flags |= ((WaypathNodeClass *)node)->Get_Flag (flag) ? flag : 0;
			}
			break;

		case NODE_TYPE_WAYPOINT:
			state.flags = ((WaypointNodeClass *)node)->Get_Flag (WaypointNodeClass::FLAG_REQUIRES_JUMP) ? 1 : 0;
			state.speed = ((WaypointNodeClass *)node)->Get_Speed ();
			break;

		case NODE_TYPE_COVER_SPOT:
			state.flags = ((CoverSpotNodeClass *)node)->Requires_Crouch () ? 1 : 0;
			break;

		case NODE_TYPE_LIGHT:
			state.group				= ((LightNodeClass *)node)->Get_Group_ID ();
			state.own_settings	= ((LightNodeClass *)node)->Has_Own_Settings ();
			state.settings			= EditorUndoData_Save_Definition (((LightNodeClass *)node)->Get_Instance_Settings ());
			break;

		case NODE_TYPE_SOUND:
			state.own_settings	= ((SoundNodeClass *)node)->Has_Own_Settings ();
			state.settings			= EditorUndoData_Save_Definition (((SoundNodeClass *)node)->Get_Instance_Settings ());
			break;

		default:
			break;
	}
	return ;
}


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::Restore_Node_Settings (NodeClass *node, const NodeStateClass &state)
{
	NodeStateClass now;
	Capture_Node_Settings (node, now);

	if (now.id != state.id) {
		node->Set_ID (state.id);
	}
	if (now.locked != state.locked) {
		node->Lock (state.locked);
	}
	node->Restrict_Rotation (state.restricted);
	node->Set_Is_Proxied (state.proxied);
	node->Set_Needs_Save (state.needs_save);
	node->Set_Container_Preset_ID (state.container);
	if (!(now.dimensions == state.dimensions)) {
		Set_Box_Dimensions (node, state.dimensions);
	}

	switch (node->Get_Type ())
	{
		case NODE_TYPE_WAYPATH:
			if (now.flags != state.flags) {
				((WaypathNodeClass *)node)->Set_Flags (state.flags);
				((WaypathNodeClass *)node)->Update_Line ();
			}
			break;

		case NODE_TYPE_WAYPOINT:
			((WaypointNodeClass *)node)->Set_Flag (WaypointNodeClass::FLAG_REQUIRES_JUMP, state.flags != 0);
			((WaypointNodeClass *)node)->Set_Speed (state.speed);
			break;

		case NODE_TYPE_COVER_SPOT:
			((CoverSpotNodeClass *)node)->Set_Requires_Crouch (state.flags != 0);
			break;

		case NODE_TYPE_LIGHT:
		{
			LightNodeClass *light = (LightNodeClass *)node;
			if (now.group != state.group) {
				light->Set_Group_ID (state.group);
			}
			if (now.settings != state.settings || now.own_settings != state.own_settings) {
				EditorUndoData_Load_Definition (light->Get_Instance_Settings (), state.settings);
				light->Settings_Restored (state.own_settings);
			}
		}
		break;

		case NODE_TYPE_SOUND:
		{
			SoundNodeClass *sound = (SoundNodeClass *)node;
			if (now.settings != state.settings || now.own_settings != state.own_settings) {
				EditorUndoData_Load_Definition (sound->Get_Instance_Settings (), state.settings);
				sound->Settings_Restored (state.own_settings);
			}
		}
		break;

		default:
			break;
	}
	return ;
}


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::Capture_Node_Properties (NodeClass *node, NodeStateClass &state)
{
	MEMBER_ADD (state.node_ptr, node);
	state.transform	= node->Get_Transform ();
	state.name			= node->Get_Name ();
	state.comments		= node->Get_Comments ();
	state.has_scripts	= false;
	state.Free_Scripts ();
	Capture_Node_Settings (node, state);

	SCRIPT_LIST *script_list = Scripts_Of (node);
	if (script_list != NULL) {
		state.has_scripts = true;
		SCRIPT_LIST &scripts = *script_list;
		for (int index = 0; index < scripts.Count (); index ++) {
			if (scripts[index] != NULL) {
				state.scripts.Add (scripts[index]->Clone ());
			}
		}
	}

	return ;
}


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::Capture_Properties (const NODE_LIST &node_list)
{
	for (int index = 0; index < node_list.Count (); index ++) {
		NodeClass *node = node_list[index];
		if (node != NULL) {
			NodeStateClass state;
			Capture_Node_Properties (node, state);
			m_StateList.Add (state);
		}
	}

	return ;
}


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
bool
UndoBufferClass::Same_Properties (NodeClass *node, const NodeStateClass &state)
{
	if (!(node->Get_Transform () == state.transform)) {
		return false;
	}

	if (::lstrcmp (node->Get_Name (), state.name) != 0 ||
		::lstrcmp (node->Get_Comments (), state.comments) != 0)
	{
		return false;
	}

	NodeStateClass now;
	Capture_Node_Settings (node, now);
	if (now.id != state.id || now.locked != state.locked || now.restricted != state.restricted ||
		 now.proxied != state.proxied || now.needs_save != state.needs_save || now.container != state.container ||
		 !(now.dimensions == state.dimensions) || now.flags != state.flags || now.speed != state.speed ||
		 now.group != state.group || now.own_settings != state.own_settings || now.settings != state.settings)
	{
		return false;
	}

	SCRIPT_LIST *script_list = Scripts_Of (node);
	if (script_list != NULL && state.has_scripts) {
		SCRIPT_LIST &scripts = *script_list;
		if (scripts.Count () != state.scripts.Count ()) {
			return false;
		}

		for (int index = 0; index < scripts.Count (); index ++) {
			if (scripts[index] == NULL || !(*scripts[index] == *state.scripts[index])) {
				return false;
			}
		}
	}

	return true;
}


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::Restore_Node_Properties (NodeClass *node, const NodeStateClass &state)
{
	bool scripts_changed = false;

	SCRIPT_LIST *script_list = Scripts_Of (node);
	if (script_list != NULL && state.has_scripts) {
		SCRIPT_LIST &scripts = *script_list;
		scripts_changed = (scripts.Count () != state.scripts.Count ());
		for (int index = 0; !scripts_changed && index < scripts.Count (); index ++) {
			scripts_changed = (scripts[index] == NULL || !(*scripts[index] == *state.scripts[index]));
		}

		if (scripts_changed) {
			for (int index = 0; index < scripts.Count (); index ++) {
				SAFE_DELETE (scripts[index]);
			}
			scripts.Delete_All ();
			for (int index = 0; index < state.scripts.Count (); index ++) {
				scripts.Add (state.scripts[index]->Clone ());
			}
		}
	}

	Restore_Node_Settings (node, state);

	if (::lstrcmp (node->Get_Name (), state.name) != 0) {
		node->Set_Name (state.name);
	}

	node->Set_Comments (state.comments);
	node->Set_Transform (state.transform);

	//
	//
	if (scripts_changed) {
		node->Reload ();
	}

	return ;
}


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
bool
UndoBufferClass::Is_No_Op (void) const
{
	if (m_StateList.Count () == 0) {
		return true;
	}

	for (int index = 0; index < m_StateList.Count (); index ++) {
		const NodeStateClass &state = m_StateList[index];
		NodeClass *node = state.node_ptr;
		if (node == NULL) {
			continue;
		}

		switch (m_Type)
		{
			case OPERATION_MOVE:
			case OPERATION_ROTATE:
				if (!(node->Get_Transform () == state.transform)) {
					return false;
				}
				break;

			case OPERATION_RESIZE:
			{
				Vector3 dimensions;
				if (!(node->Get_Transform () == state.transform) ||
					(Get_Box_Dimensions (node, dimensions) && !(dimensions == state.dimensions)))
				{
					return false;
				}
			}
			break;

			case OPERATION_PROPERTIES:
				if (!Same_Properties (node, state)) {
					return false;
				}
				break;

			default:
				return false;
		}
	}

	return true;
}


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
UndoBufferClass *
UndoBufferClass::Create_Inverse (void) const
{
	NODE_LIST nodes;
	for (int index = 0; index < m_StateList.Count (); index ++) {
		if (m_StateList[index].node_ptr != NULL) {
			nodes.Add (m_StateList[index].node_ptr);
		}
	}

	OPERATION_TYPE type = m_Type;
	if (type == OPERATION_DELETE) {
		type = OPERATION_ADD;
	} else if (type == OPERATION_ADD) {
		type = OPERATION_DELETE;
	}

	UndoBufferClass *inverse = new UndoBufferClass;
	Copy_Identity (inverse);
	inverse->Capture (type, nodes);
	return inverse;
}


//////////////////////////////////////////////////////////
//
//	Restore_State
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::Restore_State (void)
{
	// Turn painting off
	CLevelEditView::Allow_Repaint (false);

	bool removed_selected = false;

	//
	// Loop through all the entries in our state list,
	// and restore their state
	//
	for (int index = 0; index < m_StateList.Count (); index ++) {

		// Alias the state structure
		NodeStateClass &state = m_StateList[index];
		NodeClass *node = state.node_ptr;
		if (node == NULL) {
			continue;
		}

		// What type of undo operation is this?
		switch (m_Type)
		{
			case OPERATION_MOVE:
			case OPERATION_ROTATE:
			{
				//
				// Reset this node's position and orientation
				//
				node->Set_Transform (state.transform);
			}
			break;

			case OPERATION_RESIZE:
			{
				//
				// This operation only applies to zones, so if
				// this node is a zone, then resize it.
				//
				Vector3 dimensions;
				if (Get_Box_Dimensions (node, dimensions)) {
					Set_Box_Dimensions (node, state.dimensions);
					node->Set_Transform (state.transform);
				}
			}
			break;

			case OPERATION_DELETE:
			{
				// Add the 'deleted' node back into the world
				::Get_Scene_Editor ()->Add_Node (node);
				node->On_Restore ();
				node->Hide (false);
			}
			break;

			case OPERATION_ADD:
			{
				//
				//
				SelectionMgrClass &selection = ::Get_Scene_Editor ()->Get_Selection_Mgr ();
				for (int sel = 0; sel < selection.Get_Count (); sel ++) {
					if (selection.Get_At (sel) == node) {
						removed_selected = true;
					}
				}
				::Get_Scene_Editor ()->Delete_Node (node, false);
			}
			break;

			case OPERATION_PROPERTIES:
				Restore_Node_Properties (node, state);
				break;
		}
	}

	if (removed_selected) {
		::Get_Scene_Editor ()->Get_Selection_Mgr ().Free_List ();
	}

	Set_Modified (true);

	// Ensure the main view is updated
	::Refresh_Main_View ();

	// Turn painting back on
	CLevelEditView::Allow_Repaint (true);
	return ;
}


//////////////////////////////////////////////////////////
//
//	Get_Operation_Name
//
//////////////////////////////////////////////////////////
LPCTSTR
UndoBufferClass::Get_Operation_Name (void) const
{
	return m_Name.Is_Empty () ? OPERATION_NAMES[m_Type] : (LPCTSTR)m_Name;
}


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
LPCTSTR
UndoBufferClass::Get_Redo_Name (void) const
{
	if (m_Name.Is_Empty () && m_Type == OPERATION_ADD) {
		return OPERATION_NAMES[OPERATION_DELETE];
	} else if (m_Name.Is_Empty () && m_Type == OPERATION_DELETE) {
		return OPERATION_NAMES[OPERATION_ADD];
	}
	return Get_Operation_Name ();
}


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::Copy_Identity (UndoBufferClass *inverse) const
{
	inverse->m_dwOperationID	= m_dwOperationID;
	inverse->m_Name				= m_Name;
	return ;
}


//**************************************************************************************************************//
//
//	End of UndoBufferClass
//
//**************************************************************************************************************//


//////////////////////////////////////////////////////////
//
//
//////////////////////////////////////////////////////////
void
UndoBufferClass::Forget_Node (NodeClass *node)
{
	for (int index = m_StateList.Count () - 1; index >= 0; index --) {
		if (m_StateList[index].node_ptr == node) {
			m_StateList.Delete (index);
		}
	}

	return ;
}


void
UndoMgrClass::Forget_Node (NodeClass *node)
{
	for (int index = 0; index < m_UndoList.Count (); index ++) {
		m_UndoList[index]->Forget_Node (node);
	}
	for (int index = 0; index < m_RedoList.Count (); index ++) {
		m_RedoList[index]->Forget_Node (node);
	}
	Remove_Empty_Steps ();
	return ;
}


void
UndoMgrClass::Forget_Setting (int kind, unsigned int id)
{
	for (int index = 0; index < m_UndoList.Count (); index ++) {
		m_UndoList[index]->Forget_Setting (kind, id);
	}
	for (int index = 0; index < m_RedoList.Count (); index ++) {
		m_RedoList[index]->Forget_Setting (kind, id);
	}
	Remove_Empty_Steps ();
	return ;
}


void
UndoMgrClass::Remove_Empty_Steps (void)
{
	DynamicVectorClass<UndoBufferClass *> *lists[2] = { &m_UndoList, &m_RedoList };
	for (int list = 0; list < 2; list ++) {
		for (int index = lists[list]->Count () - 1; index >= 0; index --) {
			UndoBufferClass *buffer = (*lists[list])[index];
			if (buffer->Get_Node_Count () == 0) {
				lists[list]->Delete (index);
				SAFE_DELETE (buffer);
			}
		}
	}

	return ;
}
