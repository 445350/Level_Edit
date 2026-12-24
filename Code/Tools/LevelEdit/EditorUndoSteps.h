// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_UNDO_STEPS_H
#define __EDITOR_UNDO_STEPS_H

#include <string>
#include <vector>
#include "undomgr.h"
#include "bittype.h"


class UndoChildrenStepClass : public UndoBufferClass
{
public:
	virtual ~UndoChildrenStepClass (void);

	static NodeClass *			Find_Parent (NodeClass *node);

	void								Capture_Parents (const NODE_LIST &parents);
	void								Capture_Level (void);
	void								Drop_Unchanged (void);
	bool								Has_Parent (NodeClass *node) const;

	virtual void					Restore_State (void);
	virtual UndoBufferClass *	Create_Inverse (void) const;
	virtual bool					Is_No_Op (void) const;
	virtual int						Get_Node_Count (void) const	{ return (int)Parents.size (); }
	virtual void					Forget_Node (NodeClass *node);

private:
	struct ParentStruct
	{
		NodeClass *					Node;
		bool							InLevel;
		std::vector<NodeClass *>	Children;
	};

	static bool						Is_Same (const ParentStruct &parent);
	void								Free_Parent (int index);

	std::vector<ParentStruct>	Parents;
};


class UndoSettingsStepClass : public UndoBufferClass
{
public:
	void								Capture_Setting (int kind, uint32 id);
	void								Capture_New_Conversations (void);
	void								Drop_Unchanged (void);
	bool								Has_Setting (int kind, uint32 id) const;

	virtual void					Restore_State (void);
	virtual UndoBufferClass *	Create_Inverse (void) const;
	virtual bool					Is_No_Op (void) const			{ return false; }
	virtual int						Get_Node_Count (void) const	{ return (int)Settings.size (); }
	virtual void					Forget_Node (NodeClass *node)	{ }
	virtual void					Forget_Setting (int kind, unsigned int id);

private:
	struct SettingStruct
	{
		int				Kind;
		uint32			Id;
		std::string		Data;
		std::string		Compare;
	};

	std::vector<SettingStruct>	Settings;
};


class UndoIdStepClass : public UndoBufferClass
{
public:
	virtual ~UndoIdStepClass (void);

	void								Capture_Node (NodeClass *node);
	void								Capture_Level (void);
	void								Drop_Unchanged (void);

	virtual void					Restore_State (void);
	virtual UndoBufferClass *	Create_Inverse (void) const;
	virtual bool					Is_No_Op (void) const			{ return false; }
	virtual int						Get_Node_Count (void) const	{ return (int)Nodes.size (); }
	virtual void					Forget_Node (NodeClass *node);

private:
	struct NodeStruct
	{
		NodeClass *		Node;
		uint32			Id;
		std::string		Name;
	};

	std::vector<NodeStruct>		Nodes;
};


class UndoStaticDataStepClass : public UndoBufferClass
{
public:
	void								Capture_Level (void);

	virtual void					Restore_State (void);
	virtual UndoBufferClass *	Create_Inverse (void) const;
	virtual bool					Is_No_Op (void) const			{ return false; }
	virtual int						Get_Node_Count (void) const	{ return 1; }
	virtual void					Forget_Node (NodeClass *node)	{ }

private:
	std::string						Data;
};


class UndoCompositeStepClass : public UndoBufferClass
{
public:
	virtual ~UndoCompositeStepClass (void);

	void								Add_Step (UndoBufferClass *step)		{ Steps.push_back (step); }
	void								Remove_Empty (void);

	virtual void					Restore_State (void);
	virtual UndoBufferClass *	Create_Inverse (void) const;
	virtual bool					Is_No_Op (void) const;
	virtual int						Get_Node_Count (void) const;
	virtual void					Forget_Node (NodeClass *node);
	virtual void					Forget_Setting (int kind, unsigned int id);

private:
	std::vector<UndoBufferClass *>	Steps;
};


class EditorUndoScopeClass
{
public:
	enum
	{
		OBJECTS			= 1,
		IDS				= 2,
		SETTINGS			= 4,
		CONVERSATIONS	= 8,
		STATIC_DATA		= 16
	};

	EditorUndoScopeClass (const char *name, int parts, const char *merge_key = NULL);
	~EditorUndoScopeClass (void);

	bool								Finish (void);

private:
	EditorUndoScopeClass (const EditorUndoScopeClass &);
	void operator= (const EditorUndoScopeClass &);

	bool								Active;
	int								Parts;
	std::string						Name;
	std::string						MergeKey;
	std::vector<NodeClass *>	Before;
	UndoChildrenStepClass *		Children;
	UndoIdStepClass *				Ids;
	UndoSettingsStepClass *		Settings;
	UndoStaticDataStepClass *	StaticData;

	static int						Depth;
};

void	EditorUndo_Begin_Merged (OPERATION_TYPE type, NODE_LIST &nodes, const char *name);

#endif
