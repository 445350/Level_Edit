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
 *                     $Archive:: /Commando/Code/Tools/LevelEdit/UndoMgr.h                    $*
 *                                                                                             *
 *                       Author:: Patrick Smith                                                *
 *                                                                                             *
 *                     $Modtime:: 4/19/01 11:34a                                              $*
 *                                                                                             *
 *                    $Revision:: 4                                                           $*
 *                                                                                             *
 *---------------------------------------------------------------------------------------------*
 * Functions:                                                                                  *
 * - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - */


#if defined(_MSC_VER)
#pragma once
#endif


#ifndef __UNDO_MGR_H
#define __UNDO_MGR_H

#include "matrix3d.h"
#include "vector.h"
#include "listtypes.h"
#include "wwstring.h"
#include "bittype.h"
#include <string>


// Forward declarations
class NodeClass;
class EditScriptClass;


////////////////////////////////////////////////////////////////////////////////////
//
//	Data types
//
////////////////////////////////////////////////////////////////////////////////////
typedef enum
{
	OPERATION_MOVE,
	OPERATION_ROTATE,
	OPERATION_DELETE,
	OPERATION_RESIZE,
	OPERATION_ADD,
	OPERATION_PROPERTIES,
	OPERATION_COUNT
} OPERATION_TYPE;


////////////////////////////////////////////////////////////////////////////////////
//
//	Constants
//
////////////////////////////////////////////////////////////////////////////////////
const int UNDO_LEVELS			= 5;
const int UNDO_LEVELS_DEFAULT	= 100;


////////////////////////////////////////////////////////////////////////////////////
//
//	UndoBufferClass
//
////////////////////////////////////////////////////////////////////////////////////
class UndoBufferClass
{
public:

	//////////////////////////////////////////////////////////
	//	Public constructors/destructors
	//////////////////////////////////////////////////////////
	UndoBufferClass (void)
		: m_dwOperationID (0),
		  m_UndoneAt (0),
		  m_MergeTime (0),
		  m_Type (OPERATION_MOVE) {}

	virtual ~UndoBufferClass (void) {}

	//////////////////////////////////////////////////////////
	//	Public methods
	//////////////////////////////////////////////////////////

	//
	//	Inline Accessors
	//
	OPERATION_TYPE			Get_Operation_Type (void) const				{ return m_Type; }
	void						Set_Operation_Type (OPERATION_TYPE type)	{ m_Type = type; }
	DWORD						Get_ID (void) const								{ return m_dwOperationID; }
	void						Set_ID (DWORD id)									{ m_dwOperationID = id; }

	//
	//
	DWORD						Get_Undone_At (void) const						{ return m_UndoneAt; }
	void						Set_Undone_At (DWORD number)					{ m_UndoneAt = number; }

	//
	//
	void						Set_Name (const char *name)					{ m_Name = name; }

	//
	//
	void						Set_Merge_Key (const char *key)				{ m_MergeKey = key; m_MergeTime = ::GetTickCount (); }
	const char *			Get_Merge_Key (void) const						{ return m_MergeKey; }
	DWORD						Get_Merge_Time (void) const					{ return m_MergeTime; }

	//
	//	Operation methods
	//
	void						Capture (OPERATION_TYPE type, const NODE_LIST &node_list);
	void						Capture_Position (const NODE_LIST &node_list);
	void						Capture_Dimensions (const NODE_LIST &node_list);
	void						Capture_Existence (const NODE_LIST &node_list);
	void						Capture_Properties (const NODE_LIST &node_list);
	virtual void			Restore_State (void);

	//
	//
	virtual UndoBufferClass *	Create_Inverse (void) const;

	//
	//
	virtual bool			Is_No_Op (void) const;
	virtual int				Get_Node_Count (void) const	{ return m_StateList.Count (); }
	NodeClass *				Peek_Node (int index) const	{ return m_StateList[index].node_ptr; }
	virtual void			Forget_Node (NodeClass *node);

	//
	//
	virtual void			Forget_Setting (int kind, unsigned int id)	{ }

	//
	//	Information methods
	//
	LPCTSTR					Get_Operation_Name (void) const;
	LPCTSTR					Get_Redo_Name (void) const;

protected:

	//
	//
	void						Copy_Identity (UndoBufferClass *inverse) const;

private:

	//////////////////////////////////////////////////////////
	//	Private data types
	//////////////////////////////////////////////////////////
	class NodeStateClass
	{
		public:
			NodeStateClass (void)
				: node_ptr (0),
				  transform (1),
				  dimensions (0, 0, 0),
				  id (0),
				  locked (false),
				  restricted (false),
				  flags (0),
				  speed (0),
				  group (0),
				  proxied (false),
				  needs_save (true),
				  container (0),
				  own_settings (false),
				  has_scripts (false)	{}

			NodeStateClass (const NodeStateClass &src)
				: node_ptr (0),
				  transform (1),
				  dimensions (0, 0, 0),
				  has_scripts (false)	{ *this = src; }

			virtual ~NodeStateClass (void);

			bool operator== (const NodeStateClass &src) { return (node_ptr == src.node_ptr); }
			bool operator!= (const NodeStateClass &src) { return !((*this) == src); }
			const NodeStateClass &operator= (const NodeStateClass &src);

			void			Free_Scripts (void);

			Matrix3D		transform;
			Vector3		dimensions;
			NodeClass *	node_ptr;

			//
			//
			StringClass	name;
			StringClass	comments;
			uint32		id;
			bool			locked;
			bool			restricted;
			int			flags;
			float			speed;
			int			group;
			bool			proxied;
			bool			needs_save;
			int			container;
			bool			own_settings;
			std::string	settings;
			bool			has_scripts;
			DynamicVectorClass<EditScriptClass *>	scripts;
	};

	//////////////////////////////////////////////////////////
	//////////////////////////////////////////////////////////
	static bool				Get_Box_Dimensions (NodeClass *node, Vector3 &dimensions);
	static void				Capture_Node_Properties (NodeClass *node, NodeStateClass &state);
	static bool				Same_Properties (NodeClass *node, const NodeStateClass &state);
	static void				Restore_Node_Properties (NodeClass *node, const NodeStateClass &state);
	static void				Capture_Node_Settings (NodeClass *node, NodeStateClass &state);
	static void				Restore_Node_Settings (NodeClass *node, const NodeStateClass &state);
	static void				Set_Box_Dimensions (NodeClass *node, const Vector3 &dimensions);

	//////////////////////////////////////////////////////////
	//	Private member data
	//////////////////////////////////////////////////////////
	DWORD											m_dwOperationID;
	DWORD											m_UndoneAt;
	DWORD											m_MergeTime;
	StringClass									m_MergeKey;
	StringClass									m_Name;
	OPERATION_TYPE								m_Type;
	DynamicVectorClass<NodeStateClass>	m_StateList;
};


////////////////////////////////////////////////////////////////////////////////////
//
//	UndoMgrClass
//
//
////////////////////////////////////////////////////////////////////////////////////
class UndoMgrClass
{
public:

	//////////////////////////////////////////////////////////
	//	Public constructors/destructors
	//////////////////////////////////////////////////////////
	UndoMgrClass (void)
		: m_Paused (0) {}

	virtual ~UndoMgrClass (void) { Free_Buffer_List (); }

	//////////////////////////////////////////////////////////
	//	Public methods
	//////////////////////////////////////////////////////////

	//
	//	Operation management
	//
	void					Begin_Operation (OPERATION_TYPE type, const NODE_LIST &nodes_affected, const char *name = NULL);

	//
	//
	bool					Push_Step (UndoBufferClass *step);

	//
	//
	bool					Continue_Step (const char *key);
	void					Set_Merge_Key (const char *key);

	//
	//
	bool					Drop_Oldest_Step (void);
	void					End_Operation (void) { }
	void					Perform_Undo (int ilevels = 1);
	void					Perform_Redo (int ilevels = 1);
	void					Purge_Buffers (void);

	//
	//
	void					Forget_Node (NodeClass *node);
	void					Forget_Setting (int kind, unsigned int id);

	//
	//
	void					Discard_Last_If_No_Op (void);

	//
	//
	void					Pause (bool onoff)	{ m_Paused += onoff ? 1 : -1; }
	bool					Is_Paused (void) const	{ return m_Paused > 0; }

	//
	//	Information methods
	//
	int					Get_Possible_Undo_Count (void) const { return m_UndoList.Count (); }
	int					Get_Possible_Redo_Count (void) const { return m_RedoList.Count (); }
	LPCTSTR				Get_Next_Undo_Name (void) const;
	LPCTSTR				Get_Next_Redo_Name (void) const;

	//
	//
	static DWORD		Next_Change_Number (void);
	DWORD					Get_Next_Undo_ID (void) const;
	DWORD					Get_Next_Redo_ID (void) const;
	DWORD					Get_Next_Redo_Time (void) const;

	//
	//
	static int			Get_Max_Levels (void);
	static void			Set_Max_Levels (int levels);

protected:

	//////////////////////////////////////////////////////////
	//	Protected methods
	//////////////////////////////////////////////////////////
	void					Push_Buffer (DynamicVectorClass<UndoBufferClass *> &list, UndoBufferClass *pbuffer);
	void					Free_Buffer_List (void);
	static void			Free_List (DynamicVectorClass<UndoBufferClass *> &list);
	void					Drop_No_Op_Buffers (void);
	static UndoBufferClass *	Make_Buffer (OPERATION_TYPE type, const NODE_LIST &nodes);
	int					Find_Next_Undo (void) const;
	void					Remove_Empty_Steps (void);

private:

	//////////////////////////////////////////////////////////
	//	Private member data
	//////////////////////////////////////////////////////////
	int					m_Paused;
	DynamicVectorClass<UndoBufferClass *>	m_UndoList;
	DynamicVectorClass<UndoBufferClass *>	m_RedoList;
	static int			MaxLevels;
	static DWORD		LastChangeNumber;
};


#endif //__UNDO_MGR_H
