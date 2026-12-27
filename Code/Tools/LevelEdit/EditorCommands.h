// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_COMMANDS_H
#define __EDITOR_COMMANDS_H

#include "listtypes.h"
#include "matrix3d.h"
#include "vector.h"
#include <string>

class NodeClass;
class PresetClass;


class EditorAddTrackerClass
{
public:
	EditorAddTrackerClass (void);
	~EditorAddTrackerClass (void);

	void					Finish (NODE_LIST *added = NULL);

private:
	DynamicVectorClass<NodeClass *>	m_Before;
	bool										m_Finished;
	bool										m_Outermost;
	static int								Depth;
};


class JsonWriterClass
{
public:
	JsonWriterClass (void) : m_NeedComma (false), m_Depth (0) {}

	void					Begin_Object (const char *key = NULL);
	void					End_Object (void);
	void					Begin_Array (const char *key = NULL);
	void					End_Array (void);
	void					String (const char *key, const char *value);
	void					Number (const char *key, double value);
	void					Integer (const char *key, int value);
	void					Unsigned (const char *key, unsigned int value);
	void					Bool (const char *key, bool value);
	void					Vector (const char *key, const Vector3 &value);
	void					Raw (const char *key, const char *json);

	const std::string &	Get_Text (void) const	{ return m_Text; }
	static std::string	Escape (const char *text);

private:
	void					Key (const char *key);
	std::string			m_Text;
	bool					m_NeedComma;
	int					m_Depth;
};


class EditorCommandsClass
{
public:

	static NodeClass *		Find_Node (const char *id_or_name);
	static PresetClass *		Find_Preset (const char *id_or_name);
	static const char *		Get_Node_Type_Name (int type);

	static NodeClass *		Place_Preset (PresetClass *preset, const Matrix3D *transform, CString &error);
	static bool					Delete_Nodes (const NODE_LIST &nodes, CString &error);
	static bool					Move_Nodes (const NODE_LIST &nodes, const Vector3 &offset, CString &error);
	static bool					Set_Node_Transform (NodeClass *node, const Matrix3D &transform, CString &error);
	static bool					Set_Node_Name (NodeClass *node, const char *name, CString &error);
	static bool					Set_Node_Comments (NodeClass *node, const char *comments, CString &error);
	static bool					Drop_To_Surface (const NODE_LIST &nodes, bool align, CString &error);

	static float				Get_Origin_Height (NodeClass *node);

	static NodeClass *		Create_Waypath (PresetClass *preset, const DynamicVectorClass<Vector3> &points, int flags, CString &error);

	struct WaypathFlagName
	{
		const char *	Name;
		int				Flag;
	};
	static const WaypathFlagName	WaypathFlagNames[];

	static bool					Edit_Node_Properties (NodeClass *node);

	static void					Select_Nodes (const NODE_LIST &nodes, bool go_to = false);
	static void					Get_Selection (NODE_LIST &nodes);
	static int					Select_Same_Preset (void);

	static void					Copy_To_System_Clipboard (DynamicVectorClass<NodeClass *> &nodes);
	static void					Paste_From_System_Clipboard (DynamicVectorClass<NodeClass *> &local_clipboard);
	static bool					System_Clipboard_Has_Objects (void);

	static void					Describe_Node (JsonWriterClass &json, NodeClass *node, bool details);
	static std::string		Describe_Level (bool include_nodes);
	static bool					Export_Level_Json (const char *path, CString &error);
};


#endif
