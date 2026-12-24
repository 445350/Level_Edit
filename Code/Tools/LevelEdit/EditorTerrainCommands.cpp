// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorterraincommands.h"
#include "editorcommands.h"
#include "editableheightfield.h"
#include "heightfieldeditor.h"
#include "heightfieldmgr.h"
#include "heightfieldpage.h"
#include "heightfieldundo.h"
#include "terrainmaterial.h"
#include "renegadeterrainpatch.h"
#include "staticphys.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "sceneeditor.h"
#include "utils.h"
#include "node.h"
#include "nodemgr.h"
#include "realcrc.h"
#include "phys.h"
#include "rendobj.h"
#include <stdio.h>
#include <math.h>
#include <vector>
#include <string>


class EditorTerrainAccessClass
{
public:

	static int		Points_X (EditableHeightfieldClass *field)		{ return field->GridPointsX; }
	static int		Points_Y (EditableHeightfieldClass *field)		{ return field->GridPointsY; }
	static int		Hidden_Quads (EditableHeightfieldClass *field)
	{
		int count = 0;
		int quad_count = (field->GridPointsX - 1) * (field->GridPointsY - 1);
		for (int index = 0; index < quad_count; index ++) {
			if (field->QuadFlags[index] & EditableHeightfieldClass::QF_HIDDEN) {
				count ++;
			}
		}
		return count;
	}

	static void		Height_Range (EditableHeightfieldClass *field, float &min_z, float &max_z)
	{
		min_z = 0;
		max_z = 0;
		for (int index = 0; index < field->GridPointCount; index ++) {
			float z = field->Grid[index].Z;
			if (index == 0 || z < min_z) {
				min_z = z;
			}
			if (index == 0 || z > max_z) {
				max_z = z;
			}
		}
	}

	static float	Height_At (EditableHeightfieldClass *field, float x, float y)
	{
		float fx = x / field->Density;
		float fy = y / field->Density;
		fx = WWMath::Clamp (fx, 0.0F, (float)(field->GridPointsX - 1));
		fy = WWMath::Clamp (fy, 0.0F, (float)(field->GridPointsY - 1));
		int x0 = (int)fx;
		int y0 = (int)fy;
		int x1 = min (x0 + 1, field->GridPointsX - 1);
		int y1 = min (y0 + 1, field->GridPointsY - 1);
		float tx = fx - x0;
		float ty = fy - y0;
		float z00 = field->Grid[field->Grid_Index (x0, y0)].Z;
		float z10 = field->Grid[field->Grid_Index (x1, y0)].Z;
		float z01 = field->Grid[field->Grid_Index (x0, y1)].Z;
		float z11 = field->Grid[field->Grid_Index (x1, y1)].Z;
		float a = z00 + (z10 - z00) * tx;
		float b = z01 + (z11 - z01) * tx;
		return a + (b - a) * ty;
	}

	static float	Sample (const std::vector<float> &map, int columns, int rows, EditableHeightfieldClass *field, int x, int y)
	{
		float u = (field->GridPointsX > 1) ? (float)x / (float)(field->GridPointsX - 1) : 0.0F;
		float v = (field->GridPointsY > 1) ? (float)y / (float)(field->GridPointsY - 1) : 0.0F;
		float fx = u * (columns - 1);
		float fy = v * (rows - 1);
		int x0 = (int)fx;
		int y0 = (int)fy;
		int x1 = min (x0 + 1, columns - 1);
		int y1 = min (y0 + 1, rows - 1);
		float tx = fx - x0;
		float ty = fy - y0;
		float a = map[y0 * columns + x0] + (map[y0 * columns + x1] - map[y0 * columns + x0]) * tx;
		float b = map[y1 * columns + x0] + (map[y1 * columns + x1] - map[y1 * columns + x0]) * tx;
		return a + (b - a) * ty;
	}

	static void		Set_Heights (EditableHeightfieldClass *field, const std::vector<float> &map, int columns, int rows)
	{
		HeightfieldUndoClass::Before_Change (field, HeightfieldUndoClass::HEIGHTS, 0, 0, field->GridPointsX - 1, field->GridPointsY - 1);
		for (int y = 0; y < field->GridPointsY; y ++) {
			for (int x = 0; x < field->GridPointsX; x ++) {
				field->Grid[field->Grid_Index (x, y)].Z = Sample (map, columns, rows, field, x, y);
			}
		}
		Refresh (field);
	}

	static void		Set_Weights (EditableHeightfieldClass *field, int slot, const std::vector<float> &map, int columns, int rows)
	{
		HeightfieldUndoClass::Before_Change (field, HeightfieldUndoClass::WEIGHTS, 0, 0, field->GridPointsX - 1, field->GridPointsY - 1);
		for (int y = 0; y < field->GridPointsY; y ++) {
			for (int x = 0; x < field->GridPointsX; x ++) {
				int index = field->Grid_Index (x, y);
				float weight = WWMath::Clamp (Sample (map, columns, rows, field, x, y), 0.0F, 1.0F);
				float others = 0;
				for (int layer = 0; layer < EditableHeightfieldClass::MAX_TEXTURE_PASSES; layer ++) {
					if (layer != slot) {
						others += field->TextureWeights[layer][index];
					}
				}
				float remainder = 1.0F - weight;
				for (int layer = 0; layer < EditableHeightfieldClass::MAX_TEXTURE_PASSES; layer ++) {
					if (layer == slot) {
						continue;
					}
					if (others > 0.0F) {
						field->TextureWeights[layer][index] *= remainder / others;
					} else {
						field->TextureWeights[layer][index] = (layer == 0) ? remainder : 0.0F;
					}
				}
				field->TextureWeights[slot][index] = weight;
			}
		}
		field->Update_Texture_Quad_List (0, 0, field->GridPointsX - 1, field->GridPointsY - 1);
	}

	static void		Refresh (EditableHeightfieldClass *field)
	{
		field->Update_Normals (0, 0, field->GridPointsX - 1, field->GridPointsY - 1);
		field->Update_Patch_Pos_And_Normals (0, 0, field->GridPointsX - 1, field->GridPointsY - 1);
		field->Update_UVs ();
		field->Update_Texture_Quad_List (0, 0, field->GridPointsX - 1, field->GridPointsY - 1);
	}

	static void		Hash_Json (JsonWriterClass &json, EditableHeightfieldClass *field)
	{
		unsigned long heights = 0;
		for (int index = 0; index < field->GridPointCount; index ++) {
			heights = CRC_Memory ((const unsigned char *)&field->Grid[index].Z, sizeof (float), heights);
		}
		unsigned long weights = 0;
		for (int layer = 0; layer < EditableHeightfieldClass::MAX_TEXTURE_PASSES; layer ++) {
			weights = CRC_Memory ((const unsigned char *)field->TextureWeights[layer], field->GridPointCount * sizeof (float), weights);
		}
		unsigned long holes = CRC_Memory ((const unsigned char *)field->QuadFlags, (field->GridPointsX - 1) * (field->GridPointsY - 1), 0);
		std::string materials;
		for (int layer = 0; layer < EditableHeightfieldClass::MAX_TEXTURE_PASSES; layer ++) {
			TerrainMaterialClass *material = field->MaterialList[layer];
			char text[80] = "none;";
			if (material != NULL) {
				materials += material->Get_Texture_Name ();
				::sprintf (text, " %.9g %d %d;", material->Get_Meters_Per_Tile (), material->Are_UVs_Mirrored () ? 1 : 0, material->Get_Surface_Type ());
			}
			materials += text;
		}
		char text[80];
		::sprintf (text, "%08lx %08lx %08lx %08lx", heights, weights, holes,
				CRC_Memory ((const unsigned char *)materials.data (), (int)materials.size (), 0));
		json.String ("hash", text);
	}

	static void		Material_Json (JsonWriterClass &json, EditableHeightfieldClass *field)
	{
		json.Begin_Array ("materials");
		for (int index = 0; index < EditableHeightfieldClass::MAX_TEXTURE_PASSES; index ++) {
			TerrainMaterialClass *material = field->MaterialList[index];
			if (material == NULL) {
				continue;
			}
			float total = 0;
			for (int point = 0; point < field->GridPointCount; point ++) {
				total += field->TextureWeights[index][point];
			}
			json.Begin_Object ();
			json.Integer ("slot", index);
			json.String ("texture", material->Get_Texture_Name ());
			json.Bool ("texture_loaded", material->Peek_Texture () != NULL);
			json.Number ("metres_per_tile", material->Get_Meters_Per_Tile ());
			json.Number ("coverage", (field->GridPointCount > 0) ? total / field->GridPointCount : 0.0);
			json.End_Object ();
		}
		json.End_Array ();
	}
};


namespace
{

bool
Terrain_Parse_Float (const std::string &text, float &value)
{
	if (text.empty ()) {
		return false;
	}
	char *end = NULL;
	double number = ::strtod (text.c_str (), &end);
	if (end == NULL || *end != 0) {
		return false;
	}
	value = (float)number;
	return true;
}


bool
Terrain_Parse_Int (const std::string &text, int &value)
{
	float number = 0;
	if (!Terrain_Parse_Float (text, number) || number != (float)(int)number) {
		return false;
	}
	value = (int)number;
	return true;
}


bool
Terrain_Need_Field (EditableHeightfieldClass *&field, std::string &error)
{
	if (::Get_Current_Document () == NULL || ::Get_Scene_Editor () == NULL) {
		error = "no level is open";
		return false;
	}
	field = HeightfieldEditorClass::Get_Current_Heightfield ();
	if (field == NULL) {
		error = "the level has no heightfield (use heightfield-new)";
		return false;
	}
	return true;
}


bool
Terrain_Read_Map (const std::string &path, int columns, int rows, std::vector<float> &map, std::string &error)
{
	if (columns < 2 || rows < 2 || columns > 8192 || rows > 8192) {
		error = "columns and rows must be 2 to 8192";
		return false;
	}
	FILE *file = ::fopen (path.c_str (), "rb");
	if (file == NULL) {
		error = "cannot open " + path;
		return false;
	}
	map.resize ((size_t)columns * rows);
	size_t count = ::fread (&map[0], sizeof (float), map.size (), file);
	::fclose (file);
	if (count != map.size ()) {
		char text[200];
		::sprintf (text, "%s holds %u floats, expected %d x %d", path.c_str (), (unsigned)count, columns, rows);
		error = text;
		return false;
	}
	for (size_t index = 0; index < map.size (); index ++) {
		if (!(map[index] == map[index]) || ::fabs (map[index]) > 100000.0F) {
			error = "the map holds a value that is not a number or is out of range";
			return false;
		}
	}
	return true;
}


std::string
Terrain_Info (EditableHeightfieldClass *field)
{
	JsonWriterClass json;
	json.Begin_Object ();
	json.Integer ("heightfields", HeightfieldMgrClass::Get_Heightfield_Count ());
	json.Number ("width", field->Get_Width ());
	json.Number ("height", field->Get_Height ());
	json.Number ("metres_per_point", field->Get_Density ());
	json.Integer ("points_x", EditorTerrainAccessClass::Points_X (field));
	json.Integer ("points_y", EditorTerrainAccessClass::Points_Y (field));
	float min_z = 0;
	float max_z = 0;
	EditorTerrainAccessClass::Height_Range (field, min_z, max_z);
	json.Number ("min_z", min_z);
	json.Number ("max_z", max_z);
	json.Integer ("hidden_quads", EditorTerrainAccessClass::Hidden_Quads (field));
	EditorTerrainAccessClass::Material_Json (json, field);
	json.End_Object ();
	return json.Get_Text ();
}

}


bool
EditorTerrain_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = true;
	if (tokens.empty ()) {
		handled = false;
		return false;
	}
	std::string command = tokens[0];
	for (size_t index = 0; index < command.size (); index ++) {
		command[index] = (char)::tolower (command[index]);
	}
	size_t argc = tokens.size () - 1;
	EditableHeightfieldClass *field = NULL;

	if (command == "heightfield-new") {
		float width = 0;
		float height = 0;
		float density = 0;
		float scale = 0;
		if (::Get_Current_Document () == NULL || ::Get_Scene_Editor () == NULL) {
			error = "no level is open";
			return false;
		}
		if (	(argc != 3 && argc != 5) ||
				!Terrain_Parse_Float (tokens[1], width) ||
				!Terrain_Parse_Float (tokens[2], height) ||
				!Terrain_Parse_Float (tokens[3], density) ||
				(argc == 5 && !Terrain_Parse_Float (tokens[5], scale)))
		{
			error = "usage: heightfield-new <width> <height> <metres per point> [heightmap.bmp height_scale]";
			return false;
		}
		if (width < 2 || height < 2 || density < 0.25F || width > 4000 || height > 4000) {
			error = "width and height must be 2 to 4000 metres and metres per point at least 0.25";
			return false;
		}
		if ((width / density) * (height / density) > 4000000.0F) {
			error = "that is more than 4 million grid points; use a larger metres per point";
			return false;
		}
		if (argc == 5) {
			if (::GetFileAttributes (tokens[4].c_str ()) == INVALID_FILE_ATTRIBUTES) {
				error = "the heightmap does not exist: " + tokens[4];
				return false;
			}
		}
		CString reason;
		field = HeightfieldUndoClass::Create ((argc == 5) ? tokens[4].c_str () : NULL, width, height, density, scale, reason);
		if (field == NULL) {
			error = (LPCTSTR)reason;
			return false;
		}
		result = Terrain_Info (field);
		return true;
	}

	if (command == "heightfield-list") {
		if (::Get_Current_Document () == NULL || ::Get_Scene_Editor () == NULL) {
			error = "no level is open";
			return false;
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Begin_Array ("heightfields");
		for (int index = 0; index < HeightfieldMgrClass::Get_Heightfield_Count (); index ++) {
			field = HeightfieldMgrClass::Get_Heightfield (index);
			json.Begin_Object ();
			json.Integer ("number", index + 1);
			json.Number ("width", field->Get_Width ());
			json.Number ("height", field->Get_Height ());
			json.Bool ("current", field == HeightfieldEditorClass::Get_Current_Heightfield ());
			json.Bool ("chosen", field == HeightfieldUndoClass::Get_Chosen ());
			EditorTerrainAccessClass::Hash_Json (json, field);
			json.End_Object ();
		}
		json.End_Array ();
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "heightfield-select" || command == "heightfield-delete") {
		bool is_delete = (command == "heightfield-delete");
		int number = 0;
		if (!Terrain_Need_Field (field, error)) {
			return false;
		}
		if (argc > 1 || (argc == 0 && !is_delete)) {
			error = is_delete ? "usage: heightfield-delete [number]" : "usage: heightfield-select <number|cursor>";
			return false;
		}
		if (argc == 1) {
			if (!is_delete && ::lstrcmpi (tokens[1].c_str (), "cursor") == 0) {
				field = NULL;
			} else if (Terrain_Parse_Int (tokens[1], number) && number >= 1 && number <= HeightfieldMgrClass::Get_Heightfield_Count ()) {
				field = HeightfieldMgrClass::Get_Heightfield (number - 1);
			} else {
				error = "there is no heightfield " + tokens[1] + " (see heightfield-list)";
				return false;
			}
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.String (is_delete ? "deleted" : "selected", (field != NULL) ? (LPCTSTR)HeightfieldUndoClass::Get_Name (field) : "cursor");
		json.End_Object ();
		result = json.Get_Text ();
		if (is_delete) {
			HeightfieldUndoClass::Delete (field);
		} else {
			HeightfieldUndoClass::Choose (field);
		}
		return true;
	}

	if (command == "heightfield-info") {
		if (!Terrain_Need_Field (field, error)) {
			return false;
		}
		result = Terrain_Info (field);
		return true;
	}

	if (command == "heightfield-import") {
		int columns = 0;
		int rows = 0;
		std::vector<float> map;
		if (!Terrain_Need_Field (field, error)) {
			return false;
		}
		if (argc != 3 || !Terrain_Parse_Int (tokens[2], columns) || !Terrain_Parse_Int (tokens[3], rows)) {
			error = "usage: heightfield-import <heights.raw> <columns> <rows>";
			return false;
		}
		if (!Terrain_Read_Map (tokens[1], columns, rows, map, error)) {
			return false;
		}
		HeightfieldStrokeClass stroke ("Import Heights");
		EditorTerrainAccessClass::Set_Heights (field, map, columns, rows);
		result = Terrain_Info (field);
		return true;
	}

	if (command == "heightfield-material") {
		int slot = 0;
		float metres = 25.0F;
		if (!Terrain_Need_Field (field, error)) {
			return false;
		}
		if (	(argc != 2 && argc != 3) || !Terrain_Parse_Int (tokens[1], slot) ||
				(argc == 3 && !Terrain_Parse_Float (tokens[3], metres)))
		{
			error = "usage: heightfield-material <slot 0-9> <texture> [metres per tile]";
			return false;
		}
		if (slot < 0 || slot >= 10 || metres <= 0.1F) {
			error = "slot must be 0 to 9 and metres per tile above 0.1";
			return false;
		}
		TerrainMaterialClass *material = new TerrainMaterialClass;
		material->Set_Texture (tokens[2].c_str ());
		material->Set_Meters_Per_Tile (metres);
		if (material->Peek_Texture () == NULL) {
			material->Release_Ref ();
			error = "the texture " + tokens[2] + " was not found";
			return false;
		}
		HeightfieldStrokeClass stroke ("Terrain Texture");
		HeightfieldUndoClass::Before_Material (field, slot);
		HeightfieldEditorClass::Set_Material (slot, material);
		field->Set_Material (slot, material);
		if (HeightfieldPageClass::Get_Instance () != NULL && field == HeightfieldEditorClass::Get_Current_Heightfield ()) {
			HeightfieldPageClass::Get_Instance ()->Update_Material_Button (slot);
		}
		material->Release_Ref ();
		result = Terrain_Info (field);
		return true;
	}

	if (command == "heightfield-weights") {
		int slot = 0;
		int columns = 0;
		int rows = 0;
		std::vector<float> map;
		if (!Terrain_Need_Field (field, error)) {
			return false;
		}
		if (	argc != 4 || !Terrain_Parse_Int (tokens[1], slot) ||
				!Terrain_Parse_Int (tokens[3], columns) || !Terrain_Parse_Int (tokens[4], rows))
		{
			error = "usage: heightfield-weights <slot 0-9> <weights.raw> <columns> <rows>";
			return false;
		}
		if (slot < 0 || slot >= 10 || field->Peek_Material (slot) == NULL) {
			error = "set a texture in that slot first (heightfield-material)";
			return false;
		}
		if (!Terrain_Read_Map (tokens[2], columns, rows, map, error)) {
			return false;
		}
		HeightfieldStrokeClass stroke ("Import Texture Weights");
		EditorTerrainAccessClass::Set_Weights (field, slot, map, columns, rows);
		result = Terrain_Info (field);
		return true;
	}

	if (command == "heightfield-height") {
		float x = 0;
		float y = 0;
		if (!Terrain_Need_Field (field, error)) {
			return false;
		}
		if (argc != 2 || !Terrain_Parse_Float (tokens[1], x) || !Terrain_Parse_Float (tokens[2], y)) {
			error = "usage: heightfield-height <x> <y>";
			return false;
		}
		char text[64];
		::sprintf (text, "%.3f", EditorTerrainAccessClass::Height_At (field, x, y));
		result = text;
		return true;
	}

	if (command == "heightfield-brush") {
		float x = 0;
		float y = 0;
		float amount = HeightfieldEditorClass::Get_Brush_Amount ();
		float inner = HeightfieldEditorClass::Get_Brush_Inner_Radius ();
		float outer = HeightfieldEditorClass::Get_Brush_Outter_Radius ();
		int slot = HeightfieldEditorClass::Get_Current_Texture ();
		if (!Terrain_Need_Field (field, error)) {
			return false;
		}
		std::string mode = (argc >= 1) ? tokens[1] : "";
		for (size_t index = 0; index < mode.size (); index ++) {
			mode[index] = (char)::tolower (mode[index]);
		}
		bool ok = (argc >= 3 && argc <= 7 && argc != 4 && argc != 5);
		ok = ok && Terrain_Parse_Float (tokens[2], x) && Terrain_Parse_Float (tokens[3], y);
		if (ok && argc >= 6) {
			ok = Terrain_Parse_Float (tokens[4], amount) && Terrain_Parse_Float (tokens[5], inner) &&
					Terrain_Parse_Float (tokens[6], outer);
		}
		if (ok && argc == 7) {
			ok = Terrain_Parse_Int (tokens[7], slot);
		}
		if (!ok || outer <= 0 || inner < 0 || inner > outer) {
			error = "usage: heightfield-brush <raise|lower|smooth|flatten|paint|hole|unhole> <x> <y> "
					  "[amount inner_radius outer_radius [slot]] (inner <= outer)";
			return false;
		}
		Vector3 center (x, y, EditorTerrainAccessClass::Height_At (field, x, y));
		HeightfieldStrokeClass stroke (	(mode == "smooth") ? "Smooth Terrain" : (mode == "flatten") ? "Flatten Terrain" :
													(mode == "paint") ? "Paint Terrain" : (mode == "hole" || mode == "unhole") ? "Cut Out Terrain" : "Shape Terrain");
		if (mode == "raise") {
			field->Deform_Heightfield (center, amount, inner, outer);
		} else if (mode == "lower") {
			field->Deform_Heightfield (center, -amount, inner, outer);
		} else if (mode == "smooth") {
			field->Smooth_Heightfield (center, amount, inner, outer);
		} else if (mode == "flatten") {
			field->Smooth_Foundation_Heightfield (center, amount, inner, outer);
		} else if (mode == "paint") {
			if (slot < 0 || slot >= 10 || field->Peek_Material (slot) == NULL) {
				error = "set a texture in that slot first (heightfield-material)";
				return false;
			}
			field->Paint_Heightfield (center, slot, amount, inner, outer);
		} else if (mode == "hole") {
			field->Cutout_Heightfield (center, outer, true);
		} else if (mode == "unhole") {
			field->Cutout_Heightfield (center, outer, false);
		} else {
			error = "unknown brush " + mode + " (raise, lower, smooth, flatten, paint, hole, unhole)";
			return false;
		}
		char text[64];
		::sprintf (text, "%.3f", EditorTerrainAccessClass::Height_At (field, x, y));
		result = text;
		return true;
	}

	if (command == "node-bounds") {
		if (::Get_Current_Document () == NULL || argc != 1) {
			error = "usage: node-bounds <id or name>";
			return false;
		}
		NodeClass *node = NULL;
		if (::lstrcmpi (tokens[1].c_str (), "last") == 0) {

			for (NodeClass *current = NodeMgrClass::Get_First (); current != NULL; current = NodeMgrClass::Get_Next (current)) {
				if (node == NULL || current->Get_ID () > node->Get_ID ()) {
					node = current;
				}
			}
		} else {
			node = EditorCommandsClass::Find_Node (tokens[1].c_str ());
		}
		if (node == NULL) {
			error = "no object " + tokens[1];
			return false;
		}
		bool found = false;
		Vector3 min_point (0, 0, 0);
		Vector3 max_point (0, 0, 0);
		DynamicVectorClass<NodeClass *> stack;
		stack.Add (node);
		while (stack.Count () > 0) {
			NodeClass *current = stack[stack.Count () - 1];
			stack.Delete (stack.Count () - 1);
			for (int index = 0; index < current->Get_Sub_Node_Count (); index ++) {
				if (current->Get_Sub_Node (index) != NULL) {
					stack.Add (current->Get_Sub_Node (index));
				}
			}
			PhysClass *phys = current->Peek_Physics_Obj ();
			if (phys == NULL) {
				continue;
			}
			const AABoxClass &box = phys->Get_Cull_Box ();
			Vector3 low = box.Center - box.Extent;
			Vector3 high = box.Center + box.Extent;
			if (!found) {
				min_point = low;
				max_point = high;
				found = true;
			} else {
				min_point.Update_Min (low);
				max_point.Update_Max (high);
			}
		}
		if (!found) {
			error = "the object has no geometry";
			return false;
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Vector ("min", min_point);
		json.Vector ("max", max_point);
		json.Vector ("center", (min_point + max_point) * 0.5F);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "node-parts") {
		if (::Get_Current_Document () == NULL || argc < 1) {
			error = "usage: node-parts <id or name> [model filter]";
			return false;
		}
		NodeClass *node = EditorCommandsClass::Find_Node (tokens[1].c_str ());
		if (node == NULL) {
			error = "no object " + tokens[1];
			return false;
		}
		std::string filter = (argc >= 2) ? tokens[2] : "";
		JsonWriterClass json;
		json.Begin_Array ();
		DynamicVectorClass<NodeClass *> stack;
		stack.Add (node);
		while (stack.Count () > 0) {
			NodeClass *current = stack[stack.Count () - 1];
			stack.Delete (stack.Count () - 1);
			for (int index = 0; index < current->Get_Sub_Node_Count (); index ++) {
				if (current->Get_Sub_Node (index) != NULL) {
					stack.Add (current->Get_Sub_Node (index));
				}
			}
			PhysClass *phys = current->Peek_Physics_Obj ();
			if (phys == NULL || phys->Peek_Model () == NULL) {
				continue;
			}
			const char *name = phys->Peek_Model ()->Get_Name ();
			if (name == NULL || (!filter.empty () && ::strstr (name, filter.c_str ()) == NULL)) {
				continue;
			}
			const Matrix3D &tm = phys->Get_Transform ();
			json.Begin_Object ();
			json.String ("model", name);
			json.Vector ("position", tm.Get_Translation ());
			json.Number ("heading_deg", tm.Get_Z_Rotation () * 180.0 / 3.14159265358979);
			json.End_Object ();
		}
		json.End_Array ();
		result = json.Get_Text ();
		return true;
	}

	handled = false;
	return false;
}
