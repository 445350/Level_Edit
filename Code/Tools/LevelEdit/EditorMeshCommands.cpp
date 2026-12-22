// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editormeshcommands.h"
#include "meshedit.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "sceneeditor.h"
#include "utils.h"
#include "filemgr.h"
#include "node.h"
#include "nodemgr.h"
#include "terrainnode.h"
#include "terraindefinition.h"
#include "zonenode.h"
#include "waypathnode.h"
#include "preset.h"
#include "groupmgr.h"
#include "_assetmgr.h"
#include "assetmgr.h"
#include "ramfile.h"
#include "ffactory.h"
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>
#include <algorithm>

#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

using namespace MeshEdit;

namespace
{

const size_t MAX_UNDO = 30;

std::string
Lower_Text (const std::string &text)
{
	std::string out = text;
	for (size_t index = 0; index < out.size (); index ++) {
		out[index] = (char)::tolower ((unsigned char)out[index]);
	}
	return out;
}

std::string
Number_Text (double value)
{
	char buffer[64];
	::sprintf (buffer, "%.15g", value);
	return buffer;
}

Mat
To_Mat (const Matrix3D &tm)
{
	Mat m;
	for (int row = 0; row < 3; row ++) {
		for (int col = 0; col < 4; col ++) {
			m.M[row][col] = tm[row][col];
		}
	}
	return m;
}

std::string
File_Part (const std::string &path)
{
	size_t slash = path.find_last_of ("\\/");
	return slash == std::string::npos ? path : path.substr (slash + 1);
}

std::string
Folder_Part (const std::string &path)
{
	size_t slash = path.find_last_of ("\\/");
	return slash == std::string::npos ? std::string () : path.substr (0, slash);
}

bool
File_Exists (const std::string &path)
{
	DWORD attributes = ::GetFileAttributes (path.c_str ());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool
Is_Absolute (const std::string &path)
{
	return (path.size () > 2 && path[1] == ':') || (path.size () > 1 && (path[0] == '\\' || path[0] == '/'));
}

std::string
Full_Path (const std::string &path)
{
	std::string out = Is_Absolute (path) ? path : std::string ((LPCTSTR)::Get_File_Mgr ()->Make_Full_Path (path.c_str ()));
	for (size_t index = 0; index < out.size (); index ++) {
		if (out[index] == '/') {
			out[index] = '\\';
		}
	}
	return out;
}

bool
Texture_Exists (const std::string &name)
{
	if (_TheFileFactory == NULL) {
		return true;
	}
	std::string names[2] = { name, name };
	size_t dot = name.find_last_of ('.');
	if (dot != std::string::npos) {
		names[1] = name.substr (0, dot) + (Lower_Text (name.substr (dot)) == ".dds" ? ".tga" : ".dds");
	}
	for (int index = 0; index < 2; index ++) {
		FileClass *file = _TheFileFactory->Get_File (names[index].c_str ());
		if (file != NULL) {
			bool found = file->Is_Available () != 0;
			_TheFileFactory->Return_File (file);
			if (found) {
				return true;
			}
		}
	}
	return false;
}

bool
Read_Disk_File (const std::string &path, std::vector<u8> &data)
{
	FILE *file = ::fopen (path.c_str (), "rb");
	if (file == NULL) {
		return false;
	}
	::fseek (file, 0, SEEK_END);
	long size = ::ftell (file);
	::fseek (file, 0, SEEK_SET);
	data.resize (size > 0 ? size : 0);
	bool ok = size <= 0 || ::fread (&data[0], 1, size, file) == (size_t)size;
	::fclose (file);
	return ok;
}

bool
Read_Any_File (const std::string &name, std::vector<u8> &data, std::string &found_at)
{
	std::string full = Full_Path (name);
	if (File_Exists (full) && Read_Disk_File (full, data)) {
		found_at = full;
		return true;
	}
	if (_TheFileFactory != NULL) {
		FileClass *file = _TheFileFactory->Get_File (name.c_str ());
		if (file != NULL) {
			bool ok = false;
			if (file->Is_Available () && file->Open ()) {
				int size = file->Size ();
				data.resize (size > 0 ? size : 0);
				ok = size <= 0 || file->Read (&data[0], size) == size;
				file->Close ();
			}
			_TheFileFactory->Return_File (file);
			if (ok) {
				found_at = full;
				return true;
			}
		}
	}
	return false;
}

NodeClass *
Find_Node_By_Text (const std::string &id)
{
	char *end = NULL;
	unsigned long number = ::strtoul (id.c_str (), &end, 10);
	if (end != NULL && *end == 0 && !id.empty ()) {
		return NodeMgrClass::Find_Node ((uint32)number);
	}
	return NodeMgrClass::Find_Node (id.c_str ());
}

class EditorHostClass : public HostClass
{
public:
	bool Zone_Box (const std::string &id, Mat &transform, Vec3 &half_size, std::string &error)
	{
		NodeClass *node = Find_Node_By_Text (id);
		if (node == NULL || node->Get_Type () != NODE_TYPE_ZONE) {
			error = "there is no zone with id or name '" + id + "'";
			return false;
		}
		Box3DClass *box = ((ZoneNodeClass *)node)->Get_Box ();
		Vector3 size = box != NULL ? box->Get_Dimensions () : Vector3 (1, 1, 1);
		transform = To_Mat (node->Get_Transform ());
		half_size = Vec3 (size.X * 0.5, size.Y * 0.5, size.Z * 0.5);
		return true;
	}

	bool Waypath_Points (const std::string &id, std::vector<Vec3> &points, std::string &error)
	{
		NodeClass *node = Find_Node_By_Text (id);
		if (node == NULL || node->Get_Type () != NODE_TYPE_WAYPATH) {
			error = "there is no waypath with id or name '" + id + "'";
			return false;
		}
		WaypathNodeClass *path = (WaypathNodeClass *)node;
		points.clear ();
		for (int index = 0; index < path->Get_Point_Count (); index ++) {
			Vector3 point;
			path->Get_Point (index, point);
			points.push_back (Vec3 (point.X, point.Y, point.Z));
		}
		if (points.size () < 2) {
			error = "the waypath has fewer than 2 points";
			return false;
		}
		return true;
	}

	bool Selection_Box (Vec3 &mn, Vec3 &mx, std::string &error)
	{
		if (::Get_Scene_Editor () == NULL) {
			error = "no level is open";
			return false;
		}
		SelectionMgrClass &selection = ::Get_Scene_Editor ()->Get_Selection_Mgr ();
		if (selection.Get_Count () == 0) {
			error = "nothing is selected";
			return false;
		}
		const AABoxClass &box = selection.Get_Bounding_Box ();
		mn = Vec3 (box.Center.X - box.Extent.X, box.Center.Y - box.Extent.Y, box.Center.Z - box.Extent.Z);
		mx = Vec3 (box.Center.X + box.Extent.X, box.Center.Y + box.Extent.Y, box.Center.Z + box.Extent.Z);
		return true;
	}

	bool Read_File (const std::string &name, std::vector<u8> &data, std::string &error)
	{
		std::string found_at;
		if (!Read_Any_File (name, data, found_at)) {
			error = "cannot read " + name;
			return false;
		}
		return true;
	}
};

struct MeshSessionClass
{
	bool								IsOpen;
	bool								Modified;
	bool								LiveDiffers;
	std::string						Path;
	std::string						FromMix;
	ModelClass						Model;
	std::vector<uint32>			Nodes;
	std::vector<std::string>	Loaded;
	std::vector<std::vector<Chunk> >	Undo;
	std::vector<std::vector<Chunk> >	Redo;

	MeshSessionClass (void) : IsOpen (false), Modified (false), LiveDiffers (false) {}

	void Reset (void)
	{
		IsOpen = Modified = LiveDiffers = false;
		Path.erase ();
		FromMix.erase ();
		Model = ModelClass ();
		Nodes.clear ();
		Loaded.clear ();
		Undo.clear ();
		Redo.clear ();
	}
};

MeshSessionClass	Session;
EditorHostClass	Host;

bool
Need_Open (std::string &error)
{
	if (!Session.IsOpen) {
		error = "no model is open: use mesh-open node=<terrain object id> or mesh-open file=<model.w3d>";
		return false;
	}
	return true;
}

TerrainNodeClass *
Find_Terrain (const std::string &id)
{
	NodeClass *node = Find_Node_By_Text (id);
	if (node == NULL) {
		return NULL;
	}
	if (node->Get_Type () == NODE_TYPE_TERRAIN_SECTION) {
		return ((TerrainSectionNodeClass *)node)->Peek_Terrain ();
	}
	if (node->Get_Type () == NODE_TYPE_TERRAIN) {
		return (TerrainNodeClass *)node;
	}
	return NULL;
}

std::string
Terrain_Model_File (TerrainNodeClass *terrain)
{
	PresetClass *preset = terrain->Get_Preset ();
	if (preset == NULL || preset->Get_Definition () == NULL) {
		return std::string ();
	}
	TerrainDefinitionClass *definition = static_cast<TerrainDefinitionClass *> (preset->Get_Definition ());
	return (LPCTSTR)definition->Get_Model_Name ();
}

void
Find_Terrains_Using (const std::string &file_name, std::vector<uint32> &ids)
{
	ids.clear ();
	std::string wanted = Lower_Text (File_Part (file_name));
	for (NodeClass *node = NodeMgrClass::Get_First (NODE_TYPE_TERRAIN); node != NULL; node = NodeMgrClass::Get_Next (node, NODE_TYPE_TERRAIN)) {
		std::string model = Terrain_Model_File ((TerrainNodeClass *)node);
		if (!model.empty () && Lower_Text (File_Part (model)) == wanted) {
			ids.push_back (node->Get_ID ());
		}
	}
}

bool
Apply_Live (bool from_disk, std::string &error, int &nodes_reloaded)
{
	nodes_reloaded = 0;
	WW3DAssetManager *assets = WW3DAssetManager::Get_Instance ();
	if (assets == NULL) {
		error = "the asset manager is not ready";
		return false;
	}
	for (size_t index = 0; index < Session.Loaded.size (); index ++) {
		assets->Remove_Prototype (Session.Loaded[index].c_str ());
	}
	std::string folder = Folder_Part (Session.Path);
	if (!folder.empty ()) {
		::Set_Current_Directory (folder.c_str ());
	}
	if (from_disk) {
		std::vector<u8> data;
		std::string found_at;
		ModelClass disk;
		std::string why;
		if (Read_Any_File (Session.FromMix.empty () ? Session.Path : Session.FromMix, data, found_at) && disk.Load (data, why)) {
			RAMFileClass file (&data[0], (int)data.size ());
			assets->Load_3D_Assets (file);
			Session.Loaded = disk.Prototype_Names ();
		}
	} else {
		std::vector<u8> data;
		Session.Model.Save (data);
		RAMFileClass file (&data[0], (int)data.size ());
		if (!assets->Load_3D_Assets (file)) {
			error = "the asset manager did not load the edited model";
			return false;
		}
		Session.Loaded = Session.Model.Prototype_Names ();
	}
	for (size_t index = 0; index < Session.Nodes.size (); index ++) {
		NodeClass *node = NodeMgrClass::Find_Node (Session.Nodes[index]);
		if (node != NULL) {
			node->Reload ();
			nodes_reloaded ++;
		}
	}
	::Refresh_Main_View ();
	Session.LiveDiffers = from_disk && Session.Modified;
	return true;
}

void
Add_Field (std::string &json, const char *key, const std::string &value_json)
{
	size_t close = json.find_last_of ('}');
	if (close == std::string::npos) {
		return;
	}
	bool empty = json.find_first_not_of (" \t\r\n", json.find ('{') + 1) == close;
	json.insert (close, std::string (empty ? "" : ",") + "\"" + key + "\":" + value_json);
}

void
Push_Undo (void)
{
	Session.Undo.push_back (Session.Model.Top);
	if (Session.Undo.size () > MAX_UNDO) {
		Session.Undo.erase (Session.Undo.begin ());
	}
	Session.Redo.clear ();
}

std::string
Status_Json (void)
{
	std::string json = "{";
	json += "\"open\":" + std::string (Session.IsOpen ? "true" : "false");
	if (Session.IsOpen) {
		std::vector<int> meshes = Session.Model.Mesh_Indices ();
		json += ",\"model\":" + Json_Quote (Session.Model.HLod_Name ().empty () ? Session.Model.Container_Name () : Session.Model.HLod_Name ());
		json += ",\"file\":" + Json_Quote (Session.Path);
		if (!Session.FromMix.empty ()) {
			json += ",\"read_from_mix\":true";
		}
		json += ",\"meshes\":" + Number_Text ((double)meshes.size ());
		json += ",\"modified\":" + std::string (Session.Modified ? "true" : "false");
		json += ",\"undo_steps\":" + Number_Text ((double)Session.Undo.size ());
		json += ",\"redo_steps\":" + Number_Text ((double)Session.Redo.size ());
		json += ",\"world_coordinates\":" + std::string (Session.Model.Has_Placement () ? "true" : "false");
		json += ",\"terrain_objects\":[";
		for (size_t index = 0; index < Session.Nodes.size (); index ++) {
			json += (index ? "," : "") + Number_Text ((double)Session.Nodes[index]);
		}
		json += "]";
	}
	json += "}";
	return json;
}

bool
Open_Model (const MeshParams &params, std::string &result, std::string &error)
{
	if (Session.IsOpen && Session.Modified && !params.Bool ("discard", false)) {
		error = "the open model has unsaved changes: mesh-save it, or mesh-open again with discard=true";
		return false;
	}
	std::string node_id = params.Get ("node");
	std::string file = params.Get ("file", params.Get ("_1").c_str ());
	std::string model_name = params.Get ("model");
	TerrainNodeClass *terrain = NULL;

	if (!node_id.empty ()) {
		terrain = Find_Terrain (node_id);
		if (terrain == NULL) {
			error = "object " + node_id + " is not a terrain object (or a section of one)";
			return false;
		}
		if (file.empty ()) {
			file = Terrain_Model_File (terrain);
			if (file.empty ()) {
				error = "the terrain object's preset has no model file";
				return false;
			}
		}
	} else if (!model_name.empty () || (!file.empty () && Lower_Text (file).find (".w3d") == std::string::npos)) {
		std::string name = model_name.empty () ? file : model_name;
		std::vector<uint32> ids;
		Find_Terrains_Using (name + ".w3d", ids);
		if (ids.empty ()) {
			error = "no terrain object in the level uses " + name + ".w3d (give file= with a path to open a model that is not placed)";
			return false;
		}
		terrain = (TerrainNodeClass *)NodeMgrClass::Find_Node (ids[0]);
		file = Terrain_Model_File (terrain);
	}
	if (file.empty ()) {
		error = "usage: mesh-open node=<terrain object id> | file=<model.w3d> | model=<name> [placement=false] [discard=true]";
		return false;
	}

	std::vector<u8> data;
	std::string found_at;
	if (!Read_Any_File (file, data, found_at)) {
		error = "cannot read " + file + " (not in the mod folder, the game folders or the mix files)";
		return false;
	}
	ModelClass model;
	if (!model.Load (data, error)) {
		error = file + ": " + error;
		return false;
	}

	if (Session.IsOpen && Session.LiveDiffers == false && Session.Modified) {
		int reloaded = 0;
		std::string why;
		Apply_Live (true, why, reloaded);
	}
	Session.Reset ();
	Session.IsOpen = true;
	Session.Path = found_at;
	Session.FromMix = File_Exists (found_at) ? std::string () : file;
	Session.Model = model;
	Session.Loaded = model.Prototype_Names ();
	Find_Terrains_Using (found_at, Session.Nodes);
	if (terrain != NULL && std::find (Session.Nodes.begin (), Session.Nodes.end (), terrain->Get_ID ()) == Session.Nodes.end ()) {
		Session.Nodes.push_back (terrain->Get_ID ());
	}
	if (params.Bool ("placement", true)) {
		if (terrain == NULL && !Session.Nodes.empty ()) {
			terrain = (TerrainNodeClass *)NodeMgrClass::Find_Node (Session.Nodes[0]);
		}
		if (terrain != NULL) {
			Session.Model.Set_Placement (To_Mat (terrain->Get_Transform ()));
		}
	}
	if (Session.Nodes.size () > 1) {
	}

	MeshParams info;
	std::string info_result;
	bool handled = false;
	Run_Query ("info", Session.Model, info, Host, info_result, error, handled);
	result = Status_Json ();
	Add_Field (result, "summary", info_result.empty () ? "{}" : info_result);
	if (Session.Nodes.size () > 1) {
		Add_Field (result, "note", Json_Quote ("several terrain objects use this model: coordinates are those of the first one, and every one changes"));
	}
	error.erase ();
	return true;
}

bool
Save_Model (const MeshParams &params, std::string &result, std::string &error)
{
	if (!Need_Open (error)) {
		return false;
	}
	std::string rename = params.Get ("rename");
	std::string target = params.Get ("file", params.Get ("_1").c_str ());
	if (!rename.empty ()) {
		ModelClass renamed = Session.Model;
		if (!renamed.Rename_Container (rename, error)) {
			return false;
		}
		Push_Undo ();
		Session.Model = renamed;
		if (target.empty ()) {
			target = Folder_Part (Session.Path) + "\\" + Lower_Text (rename) + ".w3d";
		}
	}
	target = target.empty () ? Session.Path : Full_Path (target);
	if (Lower_Text (target).find (".w3d") == std::string::npos) {
		error = "the file name must end in .w3d";
		return false;
	}

	std::string backup;
	if (File_Exists (target) && params.Bool ("backup", true)) {
		backup = target + ".orig";
		if (!File_Exists (backup)) {
			::CopyFile (target.c_str (), backup.c_str (), TRUE);
		} else {
			backup.erase ();
		}
	}
	std::string folder = Folder_Part (target);
	if (!folder.empty ()) {
		::CreateDirectory (folder.c_str (), NULL);
	}
	std::vector<u8> data;
	Session.Model.Save (data);
	FILE *file = ::fopen (target.c_str (), "wb");
	if (file == NULL) {
		error = "cannot write " + target;
		return false;
	}
	bool ok = ::fwrite (&data[0], 1, data.size (), file) == data.size ();
	ok = (::fclose (file) == 0) && ok;
	if (!ok) {
		error = "writing " + target + " failed (disk full?)";
		return false;
	}
	bool same_file = Lower_Text (target) == Lower_Text (Session.Path);
	if (same_file) {
		Session.Modified = false;
		Session.FromMix.erase ();
	}

	result = "{";
	result += "\"saved\":" + Json_Quote (target);
	result += ",\"bytes\":" + Number_Text ((double)data.size ());
	if (!backup.empty ()) {
		result += ",\"original_kept_as\":" + Json_Quote (backup);
	}
	std::string model = Session.Model.HLod_Name ().empty () ? Session.Model.Container_Name () : Session.Model.HLod_Name ();
	result += ",\"model\":" + Json_Quote (model);
	std::string notes = "collision trees are rebuilt by the game when the model loads; regenerate pathfind and VIS after terrain changes";
	if (!same_file) {
		notes += "; this is a new file: a terrain preset must point at " + File_Part (target) + " to use it";
		if (Lower_Text (File_Part (target)) != Lower_Text (model) + ".w3d") {
			notes += " (warning: the file name differs from the model name " + model + ", the editor and game find models by file name)";
		}
	}
	result += ",\"note\":" + Json_Quote (notes);
	result += "}";
	return true;
}

bool
Step_History (bool undo, const MeshParams &params, std::string &result, std::string &error)
{
	if (!Need_Open (error)) {
		return false;
	}
	int steps = std::max (1, params.Integer ("steps", ::atoi (params.Get ("_1", "1").c_str ())));
	std::vector<std::vector<Chunk> > &from = undo ? Session.Undo : Session.Redo;
	std::vector<std::vector<Chunk> > &to = undo ? Session.Redo : Session.Undo;
	if (from.empty ()) {
		error = undo ? "nothing to undo" : "nothing to redo";
		return false;
	}
	int done = 0;
	while (done < steps && !from.empty ()) {
		to.push_back (Session.Model.Top);
		Session.Model.Top = from.back ();
		from.pop_back ();
		done ++;
	}
	Session.Modified = true;
	result = "{\"" + std::string (undo ? "undone" : "redone") + "\":" + Number_Text (done) + "}";
	if (params.Bool ("apply", true)) {
		int reloaded = 0;
		std::string why;
		Apply_Live (false, why, reloaded);
	}
	Add_Field (result, "status", Status_Json ());
	return true;
}

}


bool
EditorMesh_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = false;
	if (tokens.empty ()) {
		return false;
	}
	std::string command = Lower_Text (tokens[0]);
	if (command.compare (0, 5, "mesh-") != 0) {
		return false;
	}
	handled = true;
	command = command.substr (5);

	MeshParams params;
	if (!params.Parse (tokens, 1, error)) {
		return false;
	}
	params.Read.insert ("apply");

	bool ok = false;
	if (command == "help") {
		result = "{\"help\":" + Json_Quote (EditorMesh_Help_Text ()) + "}";
		return true;
	} else if (command == "status") {
		result = Status_Json ();
		return true;
	} else if (command == "open") {
		ok = Open_Model (params, result, error);
	} else if (command == "save") {
		ok = Save_Model (params, result, error);
	} else if (command == "undo" || command == "redo") {
		ok = Step_History (command == "undo", params, result, error);
	} else if (command == "apply") {
		if (!Need_Open (error)) {
			return false;
		}
		int reloaded = 0;
		ok = Apply_Live (false, error, reloaded);
		if (ok) {
			result = "{\"applied\":true,\"terrain_objects_rebuilt\":" + Number_Text (reloaded) + "}";
		}
	} else if (command == "close") {
		if (!Session.IsOpen) {
			result = "{\"closed\":false,\"note\":\"no model was open\"}";
			return true;
		}
		if (Session.Modified && !params.Bool ("discard", false)) {
			error = "the model has unsaved changes: mesh-save it, or mesh-close discard=true (the editor goes back to the saved file)";
			return false;
		}
		if (Session.Modified) {
			int reloaded = 0;
			std::string why;
			Apply_Live (true, why, reloaded);
		}
		std::string path = Session.Path;
		Session.Reset ();
		result = "{\"closed\":true,\"file\":" + Json_Quote (path) + "}";
		return true;
	} else {
		if (!Need_Open (error)) {
			return false;
		}
		bool query = false;
		ok = Run_Query (command, Session.Model, params, Host, result, error, query);
		if (!query) {
			std::vector<Chunk> before = Session.Model.Top;
			bool edited = false;
			ok = Run_Edit (command, Session.Model, params, Host, result, error, edited);
			if (!edited) {
				error = "unknown mesh command 'mesh-" + command + "' (mesh-help lists them)";
				return false;
			}
			if (!ok) {
				Session.Model.Top.swap (before);
				return false;
			}
			Session.Undo.push_back (before);
			if (Session.Undo.size () > MAX_UNDO) {
				Session.Undo.erase (Session.Undo.begin ());
			}
			Session.Redo.clear ();
			Session.Modified = true;
			if (params.Bool ("apply", true)) {
				int reloaded = 0;
				std::string why;
				if (Apply_Live (false, why, reloaded)) {
					Add_Field (result, "applied", "true");
				} else {
					Add_Field (result, "applied", "false");
					Add_Field (result, "apply_error", Json_Quote (why));
				}
			}
			Add_Field (result, "undo_steps", Number_Text ((double)Session.Undo.size ()));
			const char *texture_keys[] = { "texture", "top_texture", "side_texture", "bottom_texture" };
			std::string missing;
			for (int index = 0; index < 4; index ++) {
				std::string name = params.Get (texture_keys[index]);
				if (command == "texture" && index == 0) {
					name = params.Get ("to");
				}
				if (!name.empty () && !Texture_Exists (name)) {
					missing += (missing.empty () ? "" : ", ") + name;
				}
			}
			if (!missing.empty ()) {
				Add_Field (result, "warning", Json_Quote ("texture not found (it will show as the W placeholder): " + missing + ". mesh-info lists the textures the map has"));
			}
		}
	}
	if (ok) {
		std::string unused = params.Unused ();
		if (!unused.empty ()) {
			Add_Field (result, "ignored_parameters", Json_Quote (unused));
		}
	}
	return ok;
}


bool
EditorMesh_Run_Line (const char *line, std::string &result, std::string &error)
{
	std::vector<std::string> tokens;
	std::string text = line != NULL ? line : "";
	size_t pos = 0;
	while (pos < text.size ()) {
		while (pos < text.size () && (text[pos] == ' ' || text[pos] == '\t')) {
			pos ++;
		}
		if (pos >= text.size ()) {
			break;
		}
		std::string token;
		bool quoted = false;
		while (pos < text.size () && (quoted || (text[pos] != ' ' && text[pos] != '\t'))) {
			if (text[pos] == '"') {
				quoted = !quoted;
			} else {
				token += text[pos];
			}
			pos ++;
		}
		tokens.push_back (token);
	}
	bool handled = false;
	bool ok = EditorMesh_Run_Command (tokens, result, error, handled);
	if (!handled) {
		error = "not a mesh command";
		return false;
	}
	return ok;
}


bool			EditorMesh_Is_Open (void)		{ return Session.IsOpen; }
bool			EditorMesh_Can_Undo (void)		{ return Session.IsOpen && !Session.Undo.empty (); }
bool			EditorMesh_Can_Redo (void)		{ return Session.IsOpen && !Session.Redo.empty (); }
bool			EditorMesh_Is_Modified (void)	{ return Session.IsOpen && Session.Modified; }

std::string
EditorMesh_Model_Name (void)
{
	if (!Session.IsOpen) {
		return std::string ();
	}
	return Session.Model.HLod_Name ().empty () ? Session.Model.Container_Name () : Session.Model.HLod_Name ();
}

const char *
EditorMesh_Help_Text (void)
{
	static std::string text;
	if (text.empty ()) {
		text = Help_Text ();
		text +=
			"Session: mesh-open node=<terrain object id> | file=<model.w3d> | model=<name>  [placement=false] [discard=true]\n"
			"  Each edit shows at once in the editor (apply=false to skip); mesh-undo/mesh-redo keep 30 steps.\n"
			"  mesh-save [file=<path.w3d>] [rename=NEWNAME] [backup=false] writes the model; the first overwrite keeps <file>.orig.\n";
	}
	return text.c_str ();
}
