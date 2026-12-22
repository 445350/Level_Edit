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
	const NODE_LIST &nodes_affected
)
{
	if (Is_Paused ()) {
		return ;
	}

	UndoBufferClass *pbuffer = new UndoBufferClass;
	ASSERT (pbuffer != NULL);
	if (pbuffer != NULL) {

		// Pass the identifcation information onto the new buffer
		pbuffer->Set_ID (m_dwNextOperationID++);

		// Capture the current state of the world in the buffer
		pbuffer->Capture (type, nodes_affected);

		//
		//
		Drop_No_Op_Buffers ();

		if (pbuffer->Get_Node_Count () == 0) {
			SAFE_DELETE (pbuffer);
			return ;
		}

		//
		//
		Push_Buffer (m_UndoList, pbuffer);
		Free_List (m_RedoList);
	}

	return ;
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
	if (m_UndoList.Count () > 0) {
		pundo_name = m_UndoList[m_UndoList.Count () - 1]->Get_Operation_Name ();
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

	switch (m_RedoList[m_RedoList.Count () - 1]->Get_Operation_Type ())
	{
		case OPERATION_ADD:		return OPERATION_NAMES[OPERATION_DELETE];
		case OPERATION_DELETE:	return OPERATION_NAMES[OPERATION_ADD];
		default:						break;
	}

	return m_RedoList[m_RedoList.Count () - 1]->Get_Operation_Name ();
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
	inverse->Set_ID (m_dwOperationID);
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
				Box3DClass *box = NULL;
				if (node->Get_Type () == NODE_TYPE_ZONE) {
					box = ((ZoneNodeClass *)node)->Get_Box ();
				} else if (node->Get_Type () == NODE_TYPE_DAMAGE_ZONE) {
					box = ((DamageZoneNodeClass *)node)->Get_Box ();
				}

				if (box != NULL) {
					box->Set_Dimensions (state.dimensions);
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
UndoBufferClass::Get_Operation_Name (void)
{
	return OPERATION_NAMES[m_Type];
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
	DynamicVectorClass<UndoBufferClass *> *lists[2] = { &m_UndoList, &m_RedoList };
	for (int list = 0; list < 2; list ++) {
		for (int index = lists[list]->Count () - 1; index >= 0; index --) {
			UndoBufferClass *buffer = (*lists[list])[index];
			buffer->Forget_Node (node);
			if (buffer->Get_Node_Count () == 0) {
				lists[list]->Delete (index);
				SAFE_DELETE (buffer);
			}
		}
	}

	return ;
}
