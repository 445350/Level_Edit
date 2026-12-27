// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorcommands.h"
#include "editorsafety.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "leveleditview.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "objectnode.h"
#include "editscript.h"
#include "preset.h"
#include "presetmgr.h"
#include "presetslibform.h"
#include "groupmgr.h"
#include "undomgr.h"
#include "mover.h"
#include "mousemgr.h"
#include "cameramgr.h"
#include "utils.h"
#include "chunkio.h"
#include "rawfile.h"
#include "ramfile.h"
#include "saveload.h"
#include "castres.h"
#include "collisiongroups.h"
#include "phys.h"
#include "rendobj.h"
#include "pathfind.h"
#include "definition.h"
#include "assetpackagemgr.h"
#include <algorithm>
#include <vector>
#include <stdio.h>
#include <math.h>
#include "waypathnode.h"


const EditorCommandsClass::WaypathFlagName EditorCommandsClass::WaypathFlagNames[] =
{
	{ "two_way",				WaypathNodeClass::FLAG_TWO_WAY },
	{ "looping",				WaypathNodeClass::FLAG_LOOPING },
	{ "human",					WaypathNodeClass::FLAG_HUMAN },
	{ "ground_vehicle",		WaypathNodeClass::FLAG_GROUND_VEHICLE },
	{ "flying_vehicle",		WaypathNodeClass::FLAG_FLYING_VEHICLE },
	{ "innate_pathfind",		WaypathNodeClass::FLAG_INNATE_PATHFIND },
	{ NULL,						0 }
};


static const char *NODE_TYPE_NAMES[] =
{
	"unknown", "terrain", "terrain_section", "tile", "object", "zone", "waypath",
	"waypoint", "light", "transition", "transition_character", "sound", "vis",
	"spawner", "vis_point", "pathfind_start", "dummy_object", "cover_spot",
	"cover_attack_point", "damage_zone", "building", "spawn_point",
	"building_child", "editor_only_object"
};


const char *
EditorCommandsClass::Get_Node_Type_Name (int type)
{
	if (type >= 0 && type < (int)(sizeof (NODE_TYPE_NAMES) / sizeof (NODE_TYPE_NAMES[0]))) {
		return NODE_TYPE_NAMES[type];
	}
	return "unknown";
}


int EditorAddTrackerClass::Depth = 0;


EditorAddTrackerClass::EditorAddTrackerClass (void)
	:	m_Finished (false),
		m_Outermost (Depth == 0)
{
	Depth ++;
	if (m_Outermost) {
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			m_Before.Add (node);
		}
		std::sort (&m_Before[0], &m_Before[0] + m_Before.Count ());
	}

	return ;
}


EditorAddTrackerClass::~EditorAddTrackerClass (void)
{
	Finish ();
	Depth --;
	return ;
}


void
EditorAddTrackerClass::Finish (NODE_LIST *added)
{
	if (m_Finished || !m_Outermost) {
		return ;
	}
	m_Finished = true;

	NodeClass **begin = (m_Before.Count () > 0) ? &m_Before[0] : NULL;
	NodeClass **end = begin + m_Before.Count ();

	NODE_LIST new_nodes;
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		if (begin == NULL || !std::binary_search (begin, end, node)) {
			new_nodes.Add (node);
		}
	}

	NODE_LIST record;
	for (int index = 0; index < new_nodes.Count (); index ++) {
		NodeClass *node = new_nodes[index];
		NodeClass *parent = node->Get_Parent_Node ();
		if (node->Get_Type () == NODE_TYPE_WAYPOINT) {
			continue;
		}
		if (parent != NULL && new_nodes.Is_Item_In_List (parent)) {
			continue;
		}
		record.Add (node);
	}

	if (record.Count () > 0 && ::Get_Scene_Editor () != NULL) {
		::Get_Scene_Editor ()->Get_Undo_Mgr ().Begin_Operation (OPERATION_ADD, record);
	}

	if (added != NULL) {
		*added = record;
	}

	return ;
}


std::string
JsonWriterClass::Escape (const char *text)
{
	std::string result;
	if (text == NULL) {
		return result;
	}

	int chars = ::MultiByteToWideChar (CP_ACP, 0, text, -1, NULL, 0);
	std::wstring wide (chars > 0 ? chars : 1, L'\0');
	::MultiByteToWideChar (CP_ACP, 0, text, -1, &wide[0], chars);

	for (size_t index = 0; index < wide.size () && wide[index] != 0; index ++) {
		wchar_t ch = wide[index];
		switch (ch)
		{
			case L'"':	result += "\\\"";	break;
			case L'\\':	result += "\\\\";	break;
			case L'\n':	result += "\\n";	break;
			case L'\r':	result += "\\r";	break;
			case L'\t':	result += "\\t";	break;
			default:
				if (ch < 0x20) {
					char buffer[8];
					::sprintf (buffer, "\\u%04x", (unsigned)ch);
					result += buffer;
				} else if (ch < 0x80) {
					result += (char)ch;
				} else {
					char utf8[8] = { 0 };
					int bytes = ::WideCharToMultiByte (CP_UTF8, 0, &ch, 1, utf8, sizeof (utf8), NULL, NULL);
					result.append (utf8, bytes);
				}
				break;
		}
	}

	return result;
}


void
JsonWriterClass::Key (const char *key)
{
	if (m_NeedComma) {
		m_Text += ",";
	}
	if (key != NULL) {
		m_Text += "\"";
		m_Text += Escape (key);
		m_Text += "\":";
	}
	m_NeedComma = true;
	return ;
}

void JsonWriterClass::Begin_Object (const char *key)	{ Key (key); m_Text += "{"; m_NeedComma = false; m_Depth ++; }
void JsonWriterClass::End_Object (void)					{ m_Text += "}"; m_NeedComma = true; m_Depth --; }
void JsonWriterClass::Begin_Array (const char *key)	{ Key (key); m_Text += "["; m_NeedComma = false; m_Depth ++; }
void JsonWriterClass::End_Array (void)						{ m_Text += "]"; m_NeedComma = true; m_Depth --; }

void
JsonWriterClass::String (const char *key, const char *value)
{
	Key (key);
	m_Text += "\"";
	m_Text += Escape (value);
	m_Text += "\"";
	return ;
}

void
JsonWriterClass::Number (const char *key, double value)
{
	Key (key);
	char buffer[64];
	if (!_finite (value)) {
		::strcpy (buffer, "null");
	} else {
		::sprintf (buffer, "%.6g", value);
	}
	m_Text += buffer;
	return ;
}

void
JsonWriterClass::Integer (const char *key, int value)
{
	Key (key);
	char buffer[32];
	::sprintf (buffer, "%d", value);
	m_Text += buffer;
	return ;
}

void
JsonWriterClass::Unsigned (const char *key, unsigned int value)
{
	Key (key);
	char buffer[32];
	::sprintf (buffer, "%u", value);
	m_Text += buffer;
	return ;
}

void
JsonWriterClass::Bool (const char *key, bool value)
{
	Key (key);
	m_Text += value ? "true" : "false";
	return ;
}

void
JsonWriterClass::Vector (const char *key, const Vector3 &value)
{
	Begin_Array (key);
	Number (NULL, value.X);
	Number (NULL, value.Y);
	Number (NULL, value.Z);
	End_Array ();
	return ;
}

void
JsonWriterClass::Raw (const char *key, const char *json)
{
	Key (key);
	m_Text += json;
	return ;
}


static bool
Parse_Unsigned (const char *text, uint32 &value)
{
	if (text == NULL || text[0] == 0) {
		return false;
	}

	char *end = NULL;
	unsigned long number = ::strtoul (text, &end, 10);
	if (end == NULL || *end != 0) {
		return false;
	}

	value = (uint32)number;
	return true;
}


NodeClass *
EditorCommandsClass::Find_Node (const char *id_or_name)
{
	uint32 id = 0;
	if (Parse_Unsigned (id_or_name, id)) {
		NodeClass *node = NodeMgrClass::Find_Node (id);
		if (node != NULL) {
			return node;
		}
	}

	return (id_or_name != NULL) ? NodeMgrClass::Find_Node (id_or_name) : NULL;
}


PresetClass *
EditorCommandsClass::Find_Preset (const char *id_or_name)
{
	uint32 id = 0;
	if (Parse_Unsigned (id_or_name, id)) {
		PresetClass *preset = PresetMgrClass::Find_Preset (id);
		if (preset != NULL) {
			for (PresetClass *known = PresetMgrClass::Get_First (); known != NULL; known = PresetMgrClass::Get_Next (known)) {
				if (known == preset) {
					return preset;
				}
			}
		}
	}

	return (id_or_name != NULL) ? PresetMgrClass::Find_Preset (id_or_name) : NULL;
}


NodeClass *
EditorCommandsClass::Place_Preset (PresetClass *preset, const Matrix3D *transform, CString &error)
{
	if (preset == NULL) {
		error = "no such preset";
		return NULL;
	}

	if (preset->Get_Definition () == NULL) {
		error = "the preset has no definition";
		return NULL;
	}

	CString missing_model;
	if (::Find_Missing_Model (preset->Get_Definition (), missing_model)) {
		error.Format ("the preset's model %s is missing from the game data (always.dat, always2.dat and the mix files)", (LPCTSTR)missing_model);
		return NULL;
	}

	EditorAddTrackerClass add_tracker;
	Matrix3D tm (1);
	if (transform != NULL) {
		tm = *transform;
	}

	NodeClass *node = ::Get_Scene_Editor ()->Create_Node (preset, (transform != NULL) ? &tm : NULL);
	if (node == NULL) {
		error = "the editor could not create a node for this preset";
		return NULL;
	}

	add_tracker.Finish ();

	if (node->Get_Type () == NODE_TYPE_WAYPATH && ::Get_Mouse_Mgr () != NULL &&
		 ::Get_Mouse_Mgr ()->Get_Mouse_Mode () == MouseMgrClass::MODE_WAYPATH_EDIT)
	{
		MMWaypathEditClass *mode = (MMWaypathEditClass *)::Get_Mouse_Mgr ()->Get_Mode_Mgr ();
		if (mode != NULL) {
			mode->Set_Waypath (NULL, -1);
		}
		::Get_Mouse_Mgr ()->Set_Mouse_Mode (MouseMgrClass::MODE_OBJECT_MANIPULATE);
	}

	::Refresh_Main_View ();
	return node;
}


bool
EditorCommandsClass::Delete_Nodes (const NODE_LIST &nodes, CString &error)
{
	if (nodes.Count () == 0) {
		error = "no objects given";
		return false;
	}

	SceneEditorClass *scene = ::Get_Scene_Editor ();
	NODE_LIST list;
	for (int index = 0; index < nodes.Count (); index ++) {
		list.Add_Unique (nodes[index]);
	}

	scene->Get_Selection_Mgr ().Free_List ();
	scene->Begin_Operation (OPERATION_DELETE, &list);
	for (int index = 0; index < list.Count (); index ++) {
		scene->Delete_Node (list[index], false);
	}
	scene->End_Operation ();
	::Refresh_Main_View ();
	return true;
}


bool
EditorCommandsClass::Move_Nodes (const NODE_LIST &nodes, const Vector3 &offset, CString &error)
{
	if (nodes.Count () == 0) {
		error = "no objects given";
		return false;
	}

	NODE_LIST list;
	for (int index = 0; index < nodes.Count (); index ++) {
		if (nodes[index]->Is_Locked ()) {
			error.Format ("object %u (%s) is locked", nodes[index]->Get_ID (), nodes[index]->Get_Name ());
			return false;
		}
		list.Add_Unique (nodes[index]);
	}

	::Get_Scene_Editor ()->Begin_Operation (OPERATION_MOVE, &list);
	MoverClass::Simple_Move_Nodes (list, offset);
	::Get_Scene_Editor ()->End_Operation ();
	::Set_Modified ();
	::Refresh_Main_View ();
	return true;
}


bool
EditorCommandsClass::Set_Node_Transform (NodeClass *node, const Matrix3D &transform, CString &error)
{
	if (node == NULL) {
		error = "no such object";
		return false;
	}
	if (node->Is_Locked ()) {
		error = "the object is locked";
		return false;
	}

	::Get_Scene_Editor ()->Begin_Operation (OPERATION_MOVE, node);
	node->Set_Transform (transform);
	::Get_Scene_Editor ()->End_Operation ();
	::Set_Modified ();
	::Refresh_Main_View ();
	return true;
}


bool
EditorCommandsClass::Set_Node_Name (NodeClass *node, const char *name, CString &error)
{
	if (node == NULL || name == NULL || name[0] == 0) {
		error = (node == NULL) ? "no such object" : "the name is empty";
		return false;
	}

	NodeClass *other = NodeMgrClass::Find_Node (name);
	if (other != NULL && other != node) {
		error.Format ("another object (%u) already has the name %s", other->Get_ID (), name);
		return false;
	}

	NODE_LIST list;
	list.Add (node);
	::Get_Scene_Editor ()->Get_Undo_Mgr ().Begin_Operation (OPERATION_PROPERTIES, list);
	node->Set_Name (name);
	::Set_Modified ();
	return true;
}


bool
EditorCommandsClass::Set_Node_Comments (NodeClass *node, const char *comments, CString &error)
{
	if (node == NULL) {
		error = "no such object";
		return false;
	}

	NODE_LIST list;
	list.Add (node);
	::Get_Scene_Editor ()->Get_Undo_Mgr ().Begin_Operation (OPERATION_PROPERTIES, list);
	node->Set_Comments ((comments != NULL) ? comments : "");
	::Set_Modified ();
	return true;
}


class IgnoreListClass
{
public:
	~IgnoreListClass (void)
	{
		for (size_t index = 0; index < List.size (); index ++) {
			List[index]->Dec_Ignore_Counter ();
		}
	}

	void Add (PhysClass *object)
	{
		object->Inc_Ignore_Counter ();
		List.push_back (object);
	}

private:
	std::vector<PhysClass *>	List;
};


float
EditorCommandsClass::Get_Origin_Height (NodeClass *node)
{
	PhysClass *phys_obj = (node != NULL) ? node->Peek_Physics_Obj () : NULL;
	RenderObjClass *model = (phys_obj != NULL) ? phys_obj->Peek_Model () : NULL;
	if (model == NULL || phys_obj->As_MoveablePhysClass () == NULL) {
		return 0;
	}

	float origin = node->Get_Position ().Z;
	float bottom = origin;
	for (int index = 0; index < model->Get_Num_Sub_Objects (); index ++) {
		RenderObjClass *sub_obj = model->Get_Sub_Object (index);
		if (sub_obj != NULL) {
			CString name = sub_obj->Get_Name ();
			name.MakeUpper ();
			if (sub_obj->Is_Not_Hidden_At_All () && name.Find ("BOX") < 0 && name.Find ("SHAD") < 0) {
				const AABoxClass &sub_box = sub_obj->Get_Bounding_Box ();
				bottom = min (bottom, sub_box.Center.Z - sub_box.Extent.Z);
			}
			sub_obj->Release_Ref ();
		}
	}
	float height = origin - bottom;
	return (height > 0.0F && height < 10.0F) ? height : 0;
}


bool
EditorCommandsClass::Drop_To_Surface (const NODE_LIST &nodes, bool align, CString &error)
{
	if (nodes.Count () == 0) {
		error = "nothing is selected";
		return false;
	}

	NODE_LIST list;
	for (int index = 0; index < nodes.Count (); index ++) {
		if (!nodes[index]->Is_Locked ()) {
			list.Add_Unique (nodes[index]);
		}
	}

	if (list.Count () == 0) {
		error = "the selected objects are locked";
		return false;
	}

	::Get_Scene_Editor ()->Begin_Operation (OPERATION_MOVE, &list);

	std::vector<AABoxClass> boxes (list.Count ());
	std::vector<float> heights (list.Count (), 0.0F);
	for (int index = 0; index < list.Count (); index ++) {
		boxes[index].Init (Vector3 (0, 0, 0), Vector3 (0, 0, 0));
		if (list[index]->Peek_Physics_Obj () != NULL) {
			boxes[index] = list[index]->Peek_Physics_Obj ()->Get_Cull_Box ();
			heights[index] = list[index]->Get_Position ().Z;
		}
	}

	int dropped = 0;
	for (int index = 0; index < list.Count (); index ++) {
		NodeClass *node = list[index];
		PhysClass *phys_obj = node->Peek_Physics_Obj ();
		if (phys_obj == NULL) {
			continue;
		}

		IgnoreListClass neighbours;
		float area = boxes[index].Extent.X * boxes[index].Extent.Y;
		for (int other = 0; other < list.Count (); other ++) {
			PhysClass *other_obj = list[other]->Peek_Physics_Obj ();
			if (other == index || other_obj == NULL || ::fabs (heights[other] - heights[index]) > 0.5F) {
				continue;
			}
			Vector3 apart = boxes[other].Center - boxes[index].Center;
			Vector3 reach = boxes[other].Extent + boxes[index].Extent;
			if (::fabs (apart.X) < reach.X && ::fabs (apart.Y) < reach.Y && ::fabs (apart.Z) < reach.Z &&
				 boxes[other].Extent.X * boxes[other].Extent.Y <= area * 4.0F)
			{
				neighbours.Add (other_obj);
			}
		}

		Vector3 position = node->Get_Position ();
		Vector3 start = position + Vector3 (0, 0, 0.5F);
		Vector3 end = position - Vector3 (0, 0, 500.0F);

		phys_obj->Inc_Ignore_Counter ();
		CastResultStruct result;
		PhysClass *hit = MoverClass::Cast_Ray (result, start, end, GAME_COLLISION_GROUP);
		phys_obj->Dec_Ignore_Counter ();
		if (hit == NULL) {
			continue;
		}

		if (align && node->Can_Be_Rotated_Freely () && !node->Is_Rotation_Restricted ()) {
			Vector3 up = result.Normal;
			up.Normalize ();
			Matrix3D tm = node->Get_Transform ();
			Vector3 x_axis = tm.Get_X_Vector ();
			x_axis = x_axis - up * Vector3::Dot_Product (x_axis, up);
			if (x_axis.Length2 () < 0.0001F) {
				x_axis = Vector3 (1, 0, 0) - up * up.X;
			}
			x_axis.Normalize ();
			Vector3 y_axis;
			Vector3::Cross_Product (up, x_axis, &y_axis);
			node->Set_Transform (Matrix3D (x_axis, y_axis, up, tm.Get_Translation ()));
		}

		MoverClass::Position_Node_Along_Ray (node, start, end);

		float lift = Get_Origin_Height (node);
		if (lift > 0.0F) {
			node->Translate (Vector3 (0, 0, lift));
		}

		dropped ++;
	}

	::Get_Scene_Editor ()->End_Operation ();
	::Set_Modified ();
	::Refresh_Main_View ();

	if (dropped == 0) {
		error = "there is no surface below the selected objects";
		return false;
	}

	return true;
}


NodeClass *
EditorCommandsClass::Create_Waypath (PresetClass *preset, const DynamicVectorClass<Vector3> &points, int flags, CString &error)
{
	if (preset == NULL || points.Count () == 0) {
		error = "a waypath needs a preset and at least one point";
		return NULL;
	}

	Matrix3D tm (points[0]);
	NodeClass *node = Place_Preset (preset, &tm, error);
	if (node == NULL) {
		return NULL;
	}

	WaypathNodeClass *waypath = node->As_WaypathNodeClass ();
	if (waypath == NULL) {
		NODE_LIST list;
		list.Add (node);
		CString ignored;
		Delete_Nodes (list, ignored);
		error = CString ("preset ") + preset->Get_Name () + " is not a waypath";
		return NULL;
	}

	for (int index = 1; index < points.Count (); index ++) {
		waypath->Add_Point (points[index]);
	}
	if (flags >= 0) {
		waypath->Set_Flags (flags);
	}
	waypath->Update_Line ();

	::Set_Modified ();
	::Refresh_Main_View ();
	return node;
}


bool
EditorCommandsClass::Edit_Node_Properties (NodeClass *node)
{
	if (node == NULL) {
		return false;
	}

	UndoMgrClass &undo_mgr = ::Get_Scene_Editor ()->Get_Undo_Mgr ();
	NODE_LIST list;
	list.Add (node);

	undo_mgr.Begin_Operation (OPERATION_PROPERTIES, list);
	bool ok = node->Show_Settings_Dialog ();
	undo_mgr.Discard_Last_If_No_Op ();
	if (ok) {
		::Set_Modified ();
	}

	return ok;
}


void
EditorCommandsClass::Select_Nodes (const NODE_LIST &nodes, bool go_to)
{
	SceneEditorClass *scene = ::Get_Scene_Editor ();
	SelectionMgrClass &selection = scene->Get_Selection_Mgr ();
	selection.Reset ();
	for (int index = 0; index < nodes.Count (); index ++) {
		selection.Add_Node (nodes[index]);
	}

	if (go_to && nodes.Count () == 1) {
		::Get_Camera_Mgr ()->Goto_Node (nodes[0]);
	} else if (go_to && nodes.Count () > 1) {
		::Get_Camera_Mgr ()->Goto_Group (&selection);
	}

	::Refresh_Main_View ();
	return ;
}


void
EditorCommandsClass::Get_Selection (NODE_LIST &nodes)
{
	SelectionMgrClass &selection = ::Get_Scene_Editor ()->Get_Selection_Mgr ();
	for (int index = 0; index < selection.Get_Count (); index ++) {
		nodes.Add_Unique (selection.Get_At (index));
	}

	return ;
}


int
EditorCommandsClass::Select_Same_Preset (void)
{
	NODE_LIST selected;
	Get_Selection (selected);

	NODE_LIST result;
	for (int index = 0; index < selected.Count (); index ++) {
		PresetClass *preset = selected[index]->Get_Preset ();
		if (preset == NULL) {
			continue;
		}
		for (NodeClass *node = NodeMgrClass::Get_First (preset); node != NULL; node = NodeMgrClass::Get_Next (node, preset)) {
			if (!node->Is_Hidden ()) {
				result.Add_Unique (node);
			}
		}
	}

	if (result.Count () > 0) {
		Select_Nodes (result, false);
		CString message;
		message.Format ("Selected %d objects with the same preset.\r\n", result.Count ());
		::Output_Message (message);
	}

	return result.Count ();
}


static UINT		ClipboardFormat			= 0;
static DWORD	LastClipboardSequence	= 0;

struct ClipboardHeaderStruct
{
	char		tag[8];
	uint32	version;
	uint32	process_id;
	uint32	node_count;
	char		package[64];
};


static UINT
Get_Clipboard_Format (void)
{
	if (ClipboardFormat == 0) {
		ClipboardFormat = ::RegisterClipboardFormat ("Renegade LevelEdit objects");
	}
	return ClipboardFormat;
}


static bool
Read_File_Bytes (const char *path, std::vector<char> &bytes)
{
	FILE *file = ::fopen (path, "rb");
	if (file == NULL) {
		return false;
	}
	char buffer[65536];
	size_t read = 0;
	while ((read = ::fread (buffer, 1, sizeof (buffer), file)) > 0) {
		bytes.insert (bytes.end (), buffer, buffer + read);
	}
	::fclose (file);
	return true;
}


void
EditorCommandsClass::Copy_To_System_Clipboard (DynamicVectorClass<NodeClass *> &nodes)
{
	if (nodes.Count () == 0 || ::Is_Silent_Mode ()) {
		return ;
	}

	char temp_folder[MAX_PATH] = { 0 };
	char temp_path[MAX_PATH] = { 0 };
	::GetTempPath (MAX_PATH, temp_folder);
	::GetTempFileName (temp_folder, "lec", 0, temp_path);

	{
		RawFileClass file (temp_path);
		if (!file.Open (RawFileClass::WRITE)) {
			return ;
		}
		ChunkSaveClass csave (&file);
		NODE_LIST list;
		for (int index = 0; index < nodes.Count (); index ++) {
			list.Add (nodes[index]);
		}
		NodeMgrClass::Save_Node_List (csave, list);
		file.Close ();
	}

	std::vector<char> bytes;
	bool read_ok = Read_File_Bytes (temp_path, bytes);
	::DeleteFile (temp_path);
	if (!read_ok) {
		return ;
	}

	HGLOBAL memory = ::GlobalAlloc (GMEM_MOVEABLE, sizeof (ClipboardHeaderStruct) + bytes.size ());
	if (memory == NULL) {
		return ;
	}

	char *data = (char *)::GlobalLock (memory);
	ClipboardHeaderStruct header;
	::memset (&header, 0, sizeof (header));
	::strcpy (header.tag, "RGLEOBJ");
	header.version		= 1;
	header.process_id	= ::GetCurrentProcessId ();
	header.node_count	= nodes.Count ();
	::lstrcpyn (header.package, AssetPackageMgrClass::Get_Current_Package (), sizeof (header.package));
	::memcpy (data, &header, sizeof (header));
	if (!bytes.empty ()) {
		::memcpy (data + sizeof (header), &bytes[0], bytes.size ());
	}
	::GlobalUnlock (memory);

	CWnd *main_wnd = ::AfxGetMainWnd ();
	if (::OpenClipboard (main_wnd != NULL ? main_wnd->m_hWnd : NULL)) {
		::EmptyClipboard ();
		if (::SetClipboardData (Get_Clipboard_Format (), memory) == NULL) {
			::GlobalFree (memory);
		}

		CString text;
		for (int index = 0; index < nodes.Count (); index ++) {
			Vector3 pos = nodes[index]->Get_Position ();
			CString line;
			line.Format ("%s\t%s\t%.3f %.3f %.3f\r\n", nodes[index]->Get_Name (),
				(nodes[index]->Get_Preset () != NULL) ? nodes[index]->Get_Preset ()->Get_Name () : "",
				pos.X, pos.Y, pos.Z);
			text += line;
		}
		HGLOBAL text_memory = ::GlobalAlloc (GMEM_MOVEABLE, text.GetLength () + 1);
		if (text_memory != NULL) {
			::memcpy (::GlobalLock (text_memory), (LPCTSTR)text, text.GetLength () + 1);
			::GlobalUnlock (text_memory);
			if (::SetClipboardData (CF_TEXT, text_memory) == NULL) {
				::GlobalFree (text_memory);
			}
		}

		::CloseClipboard ();
		LastClipboardSequence = ::GetClipboardSequenceNumber ();
	} else {
		::GlobalFree (memory);
	}

	return ;
}


bool
EditorCommandsClass::System_Clipboard_Has_Objects (void)
{
	return	::GetClipboardSequenceNumber () != LastClipboardSequence &&
				::IsClipboardFormatAvailable (Get_Clipboard_Format ());
}


void
EditorCommandsClass::Paste_From_System_Clipboard (DynamicVectorClass<NodeClass *> &local_clipboard)
{
	DWORD sequence = ::GetClipboardSequenceNumber ();
	if (sequence == LastClipboardSequence || !::IsClipboardFormatAvailable (Get_Clipboard_Format ())) {
		return ;
	}

	CWnd *main_wnd = ::AfxGetMainWnd ();
	if (!::OpenClipboard (main_wnd != NULL ? main_wnd->m_hWnd : NULL)) {
		return ;
	}

	std::vector<char> bytes;
	ClipboardHeaderStruct header;
	::memset (&header, 0, sizeof (header));
	HANDLE memory = ::GetClipboardData (Get_Clipboard_Format ());
	if (memory != NULL) {
		SIZE_T size = ::GlobalSize (memory);
		const char *data = (const char *)::GlobalLock (memory);
		if (data != NULL && size >= sizeof (header)) {
			::memcpy (&header, data, sizeof (header));
			bytes.assign (data + sizeof (header), data + size);
		}
		::GlobalUnlock (memory);
	}
	::CloseClipboard ();
	LastClipboardSequence = sequence;

	if (::strcmp (header.tag, "RGLEOBJ") != 0 || header.version != 1 || bytes.empty ()) {
		return ;
	}

	NODE_LIST loaded;
	{
		RAMFileClass file (&bytes[0], (int)bytes.size ());
		file.Open (RAMFileClass::READ);
		ChunkLoadClass cload (&file);
		NodeMgrClass::Load_Node_List (cload, loaded);
		SaveLoadSystemClass::Post_Load_Processing (NULL);
	}

	for (int index = 0; index < local_clipboard.Count (); index ++) {
		MEMBER_RELEASE (local_clipboard[index]);
	}
	local_clipboard.Delete_All ();

	for (int index = 0; index < loaded.Count (); index ++) {
		NodeClass *node = loaded[index];
		node->Remove_From_Scene ();
		local_clipboard.Add (node);
	}

	CString message;
	message.Format ("Pasted %d of %u objects from the Windows clipboard (copied in package \"%s\").\r\n",
		loaded.Count (), header.node_count, header.package);
	::Output_Message (message);
	if ((uint32)loaded.Count () < header.node_count) {
		::Output_Message ("Objects whose presets do not exist in this mod package were left out.\r\n");
	}

	return ;
}


void
EditorCommandsClass::Describe_Node (JsonWriterClass &json, NodeClass *node, bool details)
{
	json.Begin_Object ();
	json.Unsigned ("id", node->Get_ID ());
	json.String ("name", node->Get_Name ());
	json.String ("type", Get_Node_Type_Name (node->Get_Type ()));

	PresetClass *preset = node->Get_Preset ();
	if (preset != NULL) {
		json.String ("preset", preset->Get_Name ());
		json.Unsigned ("preset_id", preset->Get_ID ());
	} else {
		json.Unsigned ("preset_id", node->Get_Preset_ID ());
	}

	Matrix3D tm = node->Get_Transform ();
	json.Vector ("position", tm.Get_Translation ());
	json.Number ("heading_deg", RAD_TO_DEG (tm.Get_Z_Rotation ()));

	if (details) {
		json.Begin_Array ("transform");
		for (int row = 0; row < 3; row ++) {
			for (int column = 0; column < 4; column ++) {
				json.Number (NULL, tm[row][column]);
			}
		}
		json.End_Array ();

		json.Bool ("locked", node->Is_Locked ());
		json.Bool ("hidden", node->Is_Hidden ());
		json.Bool ("static", node->Is_Static ());
		if (node->Get_Comments () != NULL && node->Get_Comments ()[0] != 0) {
			json.String ("comments", node->Get_Comments ());
		}
		if (node->Get_Model_Name () != NULL && node->Get_Model_Name ()[0] != 0) {
			json.String ("model", node->Get_Model_Name ());
		}

		NodeClass *parent = node->Get_Parent_Node ();
		if (parent != NULL) {
			json.Unsigned ("parent_id", parent->Get_ID ());
		}

		ObjectNodeClass *object = node->As_ObjectNodeClass ();
		if (object != NULL && object->Get_Scripts ().Count () > 0) {
			json.Begin_Array ("scripts");
			SCRIPT_LIST &scripts = object->Get_Scripts ();
			for (int index = 0; index < scripts.Count (); index ++) {
				EditScriptClass *script = scripts[index];
				if (script == NULL) {
					continue;
				}
				json.Begin_Object ();
				json.String ("name", script->Get_Name ());
				json.Begin_Object ("params");
				for (int param = 0; param < script->Get_Param_Count (); param ++) {
					CString name = script->Get_Param_Name (param);
					if (name.IsEmpty ()) {
						name.Format ("#%d", param + 1);
					}
					json.String (name, script->Get_Param_Value (param));
				}
				json.End_Object ();
				json.End_Object ();
			}
			json.End_Array ();
		}

		WaypathNodeClass *waypath = node->As_WaypathNodeClass ();
		if (waypath != NULL) {
			json.Begin_Array ("points");
			for (int index = 0; index < waypath->Get_Point_Count (); index ++) {
				Vector3 point (0, 0, 0);
				waypath->Get_Point (index, point);
				json.Vector (NULL, point);
			}
			json.End_Array ();
			json.Begin_Array ("flags");
			for (int index = 0; WaypathFlagNames[index].Name != NULL; index ++) {
				if (waypath->Get_Flag (WaypathFlagNames[index].Flag)) {
					json.String (NULL, WaypathFlagNames[index].Name);
				}
			}
			json.End_Array ();
		}
	}

	json.End_Object ();
	return ;
}


std::string
EditorCommandsClass::Describe_Level (bool include_nodes)
{
	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("format", "renegade-leveledit-level");
	json.Integer ("version", 1);

	CLevelEditDoc *doc = ::Get_Current_Document ();
	json.String ("level", (doc != NULL) ? (LPCTSTR)doc->GetPathName () : "");
	json.String ("package", AssetPackageMgrClass::Get_Current_Package ());
	json.Bool ("modified", (doc != NULL) && doc->IsModified ());

	int counts[NODE_TYPE_COUNT] = { 0 };
	int total = 0;
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		int type = node->Get_Type ();
		if (type >= 0 && type < NODE_TYPE_COUNT) {
			counts[type] ++;
		}
		total ++;
	}

	json.Integer ("node_count", total);
	json.Begin_Object ("node_counts");
	for (int type = 0; type < NODE_TYPE_COUNT; type ++) {
		if (counts[type] > 0) {
			json.Integer (Get_Node_Type_Name (type), counts[type]);
		}
	}
	json.End_Object ();

	DynamicVectorClass<PathfindSectorClass *> sectors;
	PathfindClass::Get_Instance ()->Get_Sector_List (sectors);
	json.Integer ("pathfind_sectors", sectors.Count ());

	if (include_nodes) {

		std::vector<NodeClass *> nodes;
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			nodes.push_back (node);
		}
		std::sort (nodes.begin (), nodes.end (), [] (NodeClass *a, NodeClass *b) {
			if (a->Get_ID () != b->Get_ID ()) {
				return a->Get_ID () < b->Get_ID ();
			}
			return ::lstrcmp (a->Get_Name (), b->Get_Name ()) < 0;
		});

		json.Begin_Array ("nodes");
		for (size_t index = 0; index < nodes.size (); index ++) {
			Describe_Node (json, nodes[index], true);
		}
		json.End_Array ();
	}

	json.End_Object ();
	return json.Get_Text ();
}


bool
EditorCommandsClass::Export_Level_Json (const char *path, CString &error)
{
	std::string text = Describe_Level (true);

	std::string pretty;
	pretty.reserve (text.size () + 4096);
	size_t nodes_at = text.find ("\"nodes\":[");
	if (nodes_at == std::string::npos) {
		pretty = text;
	} else {
		pretty = text.substr (0, nodes_at) + "\n\"nodes\":[\n";
		int depth = 0;
		bool in_string = false;
		size_t index = nodes_at + 9;
		for (; index < text.size (); index ++) {
			char ch = text[index];
			if (in_string) {
				pretty += ch;
				if (ch == '\\' && index + 1 < text.size ()) {
					pretty += text[++ index];
				} else if (ch == '"') {
					in_string = false;
				}
				continue;
			}
			if (ch == '"') {
				in_string = true;
			} else if (ch == '{' || ch == '[') {
				depth ++;
			} else if (ch == '}' || ch == ']') {
				if (depth == 0) {
					pretty += "\n";
					pretty += text.substr (index);
					break;
				}
				depth --;
			} else if (ch == ',' && depth == 0) {
				pretty += ",\n";
				continue;
			}
			pretty += ch;
		}
	}
	pretty += "\n";

	SafeSaveFileClass file (path, false);
	if (!file.Is_Open ()) {
		error.Format ("could not create %s (error %lu)", path, file.Get_Error ());
		return false;
	}

	file.Write (pretty.c_str (), (int)pretty.size ());
	if (!file.Commit (false)) {
		error.Format ("could not write %s (error %lu)", path, file.Get_Error ());
		return false;
	}

	return true;
}
