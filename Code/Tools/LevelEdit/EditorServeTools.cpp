// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorundosteps.h"
#include "editorfind.h"
#include "editorservetools.h"
#include "editorterraincommands.h"
#include "editormeshcommands.h"
#include "editormiximport.h"
#include "editorbulk.h"
#include "EditorLibrary.h"
#include "editormissioncommands.h"
#include "editorbatch.h"
#include "editorlightmap.h"
#include "editorcommands.h"
#include "editorsafety.h"
#include "damagezonenode.h"
#include "editorlevelfile.h"
#include "editorsaveload.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "objectnode.h"
#include "buildingnode.h"
#include "zonenode.h"
#include "waypathnode.h"
#include "preset.h"
#include "presetmgr.h"
#include "presetslibform.h"
#include "presetexport.h"
#include "definition.h"
#include "definitionmgr.h"
#include "definitionfactory.h"
#include "definitionfactorymgr.h"
#include "editscript.h"
#include "scriptmgr.h"
#include "utils.h"
#include "regkeys.h"
#include "export.h"
#include "reportmgr.h"
#include "stringsmgr.h"
#include "translatedb.h"
#include "translateobj.h"
#include "tdbcategory.h"
#include "chunkio.h"
#include "rawfile.h"
#include "saveload.h"
#include "physstaticsavesystem.h"
#include "textfile.h"
#include "pathfind.h"
#include "path.h"
#include "pathsolve.h"
#include "pathmgr.h"
#include "pathobject.h"
#include "pathfindsectorbuilder.h"
#include "heightdb.h"
#include "lightsolve.h"
#include "lightsolvecontext.h"
#include "renegadeterrainpatch.h"
#include "mesh.h"
#include "light.h"
#include "vissectorstats.h"
#include "vistable.h"
#include "visoptprogress.h"
#include "backgroundmgr.h"
#include "weathermgr.h"
#include "mapmgr.h"
#include "combat.h"
#include "building.h"
#include "refinerygameobj.h"
#include "vehiclefactorygameobj.h"
#include "scriptzone.h"
#include "staticanimphys.h"
#include "playertype.h"
#include "rendobj.h"
#include "staticphys.h"
#include "physcoltest.h"
#include "collisiongroups.h"
#include "wwphysids.h"
#include "persistfactory.h"
#include "lightnode.h"
#include "w3d_file.h"
#include "cameramgr.h"
#include "soundnode.h"
#include "conversation.h"
#include "conversationmgr.h"
#include "conversationremark.h"
#include "orator.h"
#include "conversationpage.h"
#include "vismgr.h"
#include "vissample.h"
#include "vislog.h"
#include "filemgr.h"
#include "filelocations.h"
#include "leveleditview.h"
#include <stdio.h>
#include <math.h>
#include <vector>
#include <string>

static double _LastLightSolveMs = 0;

static void Hash_Light_Solve_Bytes (const void *data, int size, unsigned int &hash)
{
	const unsigned char *bytes = (const unsigned char *)data;
	for (int index = 0; index < size; index ++) {
		hash = (hash ^ bytes[index]) * 16777619u;
	}
	return ;
}

static void Hash_Light_Solve (RenderObjClass *model, unsigned int &hash, int &meshes, int &vertices)
{
	if (model == NULL) {
		return ;
	}
	for (int index = 0; index < model->Get_Num_Sub_Objects (); index ++) {
		RenderObjClass *sub_obj = model->Get_Sub_Object (index);
		if (sub_obj != NULL) {
			Hash_Light_Solve (sub_obj, hash, meshes, vertices);
			sub_obj->Release_Ref ();
		}
	}
	if (model->Class_ID () == RenderObjClass::CLASSID_MESH) {
		MeshClass *mesh = (MeshClass *)model;
		unsigned int *colors = mesh->Get_User_Lighting_Array (false);
		int count = mesh->Peek_Model ()->Get_Vertex_Count ();
		int has = (colors != NULL) ? 1 : 0;
		Hash_Light_Solve_Bytes (&has, sizeof (has), hash);
		if (colors != NULL) {
			Hash_Light_Solve_Bytes (colors, count * sizeof (unsigned int), hash);
			meshes ++;
			vertices += count;
		}
	} else if (model->Class_ID () == RenderObjClass::CLASSID_RENEGADE_TERRAIN) {
		RenegadeTerrainPatchClass *patch = (RenegadeTerrainPatchClass *)model;
		int count = patch->Get_Vertex_Count ();
		for (int index = 0; index < count; index ++) {
			Hash_Light_Solve_Bytes (&patch->Get_Vertex_Color (index), sizeof (Vector3), hash);
		}
		meshes ++;
		vertices += count;
	}
	return ;
}

extern NodeMgrClass _TheNodeMgr;


namespace
{


bool
Need_Level (std::string &error)
{
	if (::Get_Current_Document () == NULL || ::Get_Scene_Editor () == NULL) {
		error = "no level is open";
		return false;
	}
	return true;
}


bool
Is (const std::string &a, const char *b)
{
	return ::lstrcmpi (a.c_str (), b) == 0;
}


bool
Parse_Float (const std::string &text, float &value)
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
Parse_Int (const std::string &text, int &value)
{
	if (text.empty ()) {
		return false;
	}
	char *end = NULL;
	long number = ::strtol (text.c_str (), &end, 10);
	if (end == NULL || *end != 0) {
		return false;
	}
	value = (int)number;
	return true;
}


bool
Parse_Bool (const std::string &text, bool &value)
{
	if (Is (text, "on") || Is (text, "true") || Is (text, "yes") || Is (text, "1")) {
		value = true;
		return true;
	}
	if (Is (text, "off") || Is (text, "false") || Is (text, "no") || Is (text, "0")) {
		value = false;
		return true;
	}
	return false;
}


bool
Parse_Vector (const std::vector<std::string> &tokens, size_t first, Vector3 &value)
{
	return tokens.size () >= first + 3 && Parse_Float (tokens[first], value.X) &&
				Parse_Float (tokens[first + 1], value.Y) && Parse_Float (tokens[first + 2], value.Z);
}


std::string
Join (const std::vector<std::string> &tokens, size_t first)
{
	std::string text;
	for (size_t index = first; index < tokens.size (); index ++) {
		text += (index > first) ? " " + tokens[index] : tokens[index];
	}
	return text;
}


std::string
Lower (std::string text)
{
	for (size_t index = 0; index < text.size (); index ++) {
		text[index] = (char)::tolower (text[index]);
	}
	return text;
}


bool
File_Exists (const std::string &path)
{
	return ::GetFileAttributes (path.c_str ()) != INVALID_FILE_ATTRIBUTES;
}


bool
Wrote_File (const std::string &path, std::string &error)
{
	if (!File_Exists (path)) {
		error = "nothing was written to " + path;
		return false;
	}
	return true;
}


NodeClass *
Find_Node (const std::string &token)
{
	return EditorCommandsClass::Find_Node (token.c_str ());
}


bool
Collect_Nodes (const std::vector<std::string> &tokens, size_t first, NODE_LIST &nodes, std::string &error)
{
	for (size_t index = first; index < tokens.size (); index ++) {
		NodeClass *node = Find_Node (tokens[index]);
		if (node == NULL) {
			error = "no object with ID or name " + tokens[index];
			return false;
		}
		nodes.Add_Unique (node);
	}
	if (nodes.Count () == 0) {
		error = "no objects given";
		return false;
	}
	return true;
}


std::string
Node_Json (NodeClass *node)
{
	JsonWriterClass json;
	EditorCommandsClass::Describe_Node (json, node, true);
	return json.Get_Text ();
}


void
Id_List_Json (JsonWriterClass &json, const char *key, const NODE_LIST &nodes)
{
	json.Begin_Array (key);
	for (int index = 0; index < nodes.Count (); index ++) {
		json.Unsigned (NULL, nodes[index]->Get_ID ());
	}
	json.End_Array ();
	return ;
}


std::string
Narrow (const WCHAR *text)
{
	std::string result;
	if (text == NULL) {
		return result;
	}
	int length = ::WideCharToMultiByte (CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
	if (length > 1) {
		result.resize (length - 1);
		::WideCharToMultiByte (CP_UTF8, 0, text, -1, &result[0], length, NULL, NULL);
	}
	return result;
}


WideStringClass
Widen (const std::string &text)
{
	WideStringClass result;
	int length = ::MultiByteToWideChar (CP_UTF8, 0, text.c_str (), -1, NULL, 0);
	if (length > 0) {
		WCHAR *buffer = new WCHAR[length];
		::MultiByteToWideChar (CP_UTF8, 0, text.c_str (), -1, buffer, length);
		result = buffer;
		delete [] buffer;
	}
	return result;
}


Matrix3D
Make_Transform (const Vector3 &position, float heading_deg)
{
	Matrix3D tm (1);
	tm.Rotate_Z (DEG_TO_RADF (heading_deg));
	tm.Set_Translation (position);
	return tm;
}


float
Heading_Of (const Matrix3D &tm)
{
	Vector3 x = tm.Get_X_Vector ();
	return RAD_TO_DEGF (::atan2 (x.Y, x.X));
}




BuildingNodeClass *
As_Building (NodeClass *node)
{
	if (node != NULL && node->Get_Parent_Node () != NULL) {
		node = node->Get_Parent_Node ();
	}
	if (node == NULL || node->Get_Type () != NODE_TYPE_BUILDING) {
		return NULL;
	}
	return (BuildingNodeClass *)node;
}


void
Points_Json (JsonWriterClass &json, BuildingNodeClass *building)
{
	json.Begin_Array ("points");
	for (int index = 0; index < building->Get_Sub_Node_Count (); index ++) {
		NodeClass *child = building->Get_Sub_Node (index);
		if (child == NULL) {
			continue;
		}
		const Matrix3D &tm = child->Get_Transform ();
		json.Begin_Object ();
		json.Unsigned ("id", child->Get_ID ());
		json.Vector ("position", tm.Get_Translation ());
		json.Number ("heading_deg", Heading_Of (tm));
		json.End_Object ();
	}
	json.End_Array ();
	return ;
}



PresetClass *
Find_Preset (const std::string &token)
{
	return EditorCommandsClass::Find_Preset (token.c_str ());
}



const char *ZONE_TYPE_NAMES[] = { "default", "ctf", "vehicle_construction", "vehicle_repair", "tiberium_field",
											 "beacon", "gdi_tib_field", "nod_tib_field", "naval_spawn" };

int
Zone_Type_Of (NodeClass *node)
{
	if (node == NULL || node->Get_Type () != NODE_TYPE_ZONE) {
		return -1;
	}
	PresetClass *preset = node->Get_Preset ();
	DefinitionClass *definition = (preset != NULL) ? preset->Get_Definition () : NULL;
	if (definition == NULL || definition->Get_Class_ID () != CLASSID_GAME_OBJECT_DEF_SCRIPT_ZONE) {
		return -1;
	}
	return ((ScriptZoneGameObjDef *)definition)->Get_Type ();
}


OBBoxClass
Zone_Box (NodeClass *node)
{
	ZoneNodeClass *zone = (ZoneNodeClass *)node;
	Box3DClass *box = zone->Get_Box ();
	OBBoxClass obbox;
	obbox.Center = node->Get_Transform ().Get_Translation ();
	obbox.Extent = (box != NULL) ? box->Get_Dimensions () * 0.5F : Vector3 (0.5F, 0.5F, 0.5F);
	obbox.Basis.Set (node->Get_Transform ());
	return obbox;
}


bool
Box_Contains (const OBBoxClass &box, const Vector3 &point, float slack = 0.0F)
{
	Vector3 local = point - box.Center;
	Vector3 axis_x (box.Basis[0][0], box.Basis[1][0], box.Basis[2][0]);
	Vector3 axis_y (box.Basis[0][1], box.Basis[1][1], box.Basis[2][1]);
	Vector3 axis_z (box.Basis[0][2], box.Basis[1][2], box.Basis[2][2]);
	return WWMath::Fabs (Vector3::Dot_Product (local, axis_x)) <= box.Extent.X + slack &&
			 WWMath::Fabs (Vector3::Dot_Product (local, axis_y)) <= box.Extent.Y + slack &&
			 WWMath::Fabs (Vector3::Dot_Product (local, axis_z)) <= box.Extent.Z + slack;
}


NodeClass *
Closest_Zone (const Vector3 &position, int type)
{
	NodeClass *best = NULL;
	float best_distance2 = 0;
	for (NodeClass *node = NodeMgrClass::Get_First (NODE_TYPE_ZONE); node != NULL; node = NodeMgrClass::Get_Next (node, NODE_TYPE_ZONE)) {
		if (Zone_Type_Of (node) != type) {
			continue;
		}
		float distance2 = (node->Get_Transform ().Get_Translation () - position).Length2 ();
		if (best == NULL || distance2 < best_distance2) {
			best = node;
			best_distance2 = distance2;
		}
	}
	return best;
}


PresetClass *
Find_Zone_Preset (int type)
{
	for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
		DefinitionClass *definition = preset->Get_Definition ();
		if (definition != NULL && definition->Get_Class_ID () == CLASSID_GAME_OBJECT_DEF_SCRIPT_ZONE &&
			 ((ScriptZoneGameObjDef *)definition)->Get_Type () == type)
		{
			return preset;
		}
	}
	return NULL;
}



bool
Test_Path (const Vector3 &start, const Vector3 &end, bool vehicle, float &length, std::string &state)
{
	for (NodeClass *node = NodeMgrClass::Get_First (NODE_TYPE_WAYPATH); node != NULL; node = NodeMgrClass::Get_Next (node, NODE_TYPE_WAYPATH)) {
		node->Pre_Export ();
	}
	PathfindClass::Get_Instance ()->Generate_Waypath_Sectors_And_Portals ();

	length = 0;
	PathObjectClass path_obj;
	if (vehicle) {
		OBBoxClass box (Vector3 (0, 0, 1.5F), Vector3 (3.5F, 2.0F, 1.5F));
		path_obj.Set_Collision_Box (box);
		path_obj.Set_Turn_Radius (6.0F);
		path_obj.Set_Flag (PathObjectClass::IS_VEHICLE, true);
	} else {
		path_obj.Init_Human ();
	}
	path_obj.Set_Max_Speed (10);

	PathSolveClass *path = PathMgrClass::Request_Path_Object ();
	path->Set_Path_Object (path_obj);
	path->Reset (start, end, 3);
	path->Process_Initial_Sector ();
	int steps = 0;
	while (path->Timestep () == PathSolveClass::THINKING && steps < 200000) {
		steps ++;
	}
	path->Unlink_Pathfind_Hooks ();

	bool solved = (path->Get_State () == PathSolveClass::SOLVED_PATH);
	state = solved ? "solved" : (steps >= 200000 ? "gave up" : "no path");
	if (solved) {
		PathClass *solved_path = new PathClass;
		solved_path->Set_Path_Object (path_obj);
		solved_path->Initialize (*path);
		length = solved_path->Get_Remaining_Path_Length ();
		REF_PTR_RELEASE (solved_path);
	}
	PathMgrClass::Return_Path_Object (path);

	for (NodeClass *node = NodeMgrClass::Get_First (NODE_TYPE_WAYPATH); node != NULL; node = NodeMgrClass::Get_Next (node, NODE_TYPE_WAYPATH)) {
		node->Post_Export ();
	}
	return solved;
}


bool
Has_Pathfind_Data (void)
{
	PathfindClass *pathfind = PathfindClass::Get_Instance ();
	return pathfind != NULL && pathfind->Does_Pathfind_Data_Exist ();
}



struct TeamBaseStruct
{
	BuildingNodeClass *	Refinery;
	BuildingNodeClass *	Factory;
	NodeClass *				Field;
	NodeClass *				Construction;
	NodeClass *				DeliveryPath;
	PhysClass *				DumpAnim;
	int						HarvesterDefId;
};


const char *
Team_Name (int team)
{
	return (team == PLAYERTYPE_GDI) ? "gdi" : "nod";
}


bool
Parse_Team (const std::string &text, int &team)
{
	if (Is (text, "gdi")) {
		team = PLAYERTYPE_GDI;
		return true;
	}
	if (Is (text, "nod")) {
		team = PLAYERTYPE_NOD;
		return true;
	}
	return false;
}


void
Find_Team_Base (int team, TeamBaseStruct &base)
{
	::memset (&base, 0, sizeof (base));
	for (NodeClass *node = NodeMgrClass::Get_First (NODE_TYPE_BUILDING); node != NULL; node = NodeMgrClass::Get_Next (node, NODE_TYPE_BUILDING)) {
		BuildingNodeClass *building_node = (BuildingNodeClass *)node;
		BuildingGameObj *building = building_node->Get_Building ();
		if (building == NULL || building->Get_Player_Type () != team) {
			continue;
		}
		if (base.Refinery == NULL && building->As_RefineryGameObj () != NULL) {
			base.Refinery = building_node;
			base.HarvesterDefId = building->As_RefineryGameObj ()->Get_Harvester_Def_ID ();
		}
		if (base.Factory == NULL && building->As_VehicleFactoryGameObj () != NULL) {
			base.Factory = building_node;
		}
	}

	if (base.Refinery != NULL) {
		Vector3 position = base.Refinery->Get_Transform ().Get_Translation ();
		base.Field = Closest_Zone (position, (team == PLAYERTYPE_GDI) ? ZoneConstants::TYPE_GDI_TIB_FIELD : ZoneConstants::TYPE_NOD_TIB_FIELD);
		if (base.Field == NULL) {
			base.Field = Closest_Zone (position, ZoneConstants::TYPE_TIBERIUM_FIELD);
		}

		float closest2 = 0;
		RefPhysListIterator iterator = PhysicsSceneClass::Get_Instance ()->Get_Static_Object_Iterator ();
		for (iterator.First (); !iterator.Is_Done (); iterator.Next ()) {
			StaticAnimPhysClass *anim = iterator.Peek_Obj ()->As_StaticAnimPhysClass ();
			if (anim == NULL || anim->Peek_Model () == NULL) {
				continue;
			}
			StringClass name = anim->Peek_Model ()->Get_Name ();
			::strupr (name.Peek_Buffer ());
			if (::strstr (name, "REF_TIB_DUMP") == NULL) {
				continue;
			}
			Vector3 anim_pos;
			anim->Get_Position (&anim_pos);
			float distance2 = (anim_pos - position).Length2 ();
			if (base.DumpAnim == NULL || distance2 < closest2) {
				base.DumpAnim = anim;
				closest2 = distance2;
			}
		}
	}

	if (base.Factory != NULL) {
		base.Construction = Closest_Zone (base.Factory->Get_Transform ().Get_Translation (), ZoneConstants::TYPE_VEHICLE_CONSTRUCTION);

		if (base.Construction != NULL &&
			 (base.Construction->Get_Transform ().Get_Translation () - base.Factory->Get_Transform ().Get_Translation ()).Length () > 80.0F)
		{
			base.Construction = NULL;
		}
		if (base.Construction != NULL) {
			OBBoxClass box = Zone_Box (base.Construction);
			for (NodeClass *node = NodeMgrClass::Get_First (NODE_TYPE_WAYPATH); node != NULL; node = NodeMgrClass::Get_Next (node, NODE_TYPE_WAYPATH)) {
				WaypathNodeClass *path = (WaypathNodeClass *)node;
				if (path->Get_Point_Count () < 2) {
					continue;
				}
				Vector3 first;
				path->Get_Point (0, first);
				if (Box_Contains (box, first, 0.5F)) {
					base.DeliveryPath = node;
					break;
				}
			}
		}
	}
	return ;
}


bool
Dock_Points (TeamBaseStruct &base, Vector3 &dock, Vector3 &entrance)
{
	if (base.Refinery == NULL || base.Refinery->Get_Sub_Node_Count () == 0 || base.Refinery->Get_Sub_Node (0) == NULL) {
		return false;
	}
	const Matrix3D &tm = base.Refinery->Get_Sub_Node (0)->Get_Transform ();
	dock = tm.Get_Translation ();
	entrance = dock + tm.Get_X_Vector () * 10.0F;
	return true;
}


void
Add_Check (JsonWriterClass &json, const char *name, bool ok, const std::string &detail, int &failed)
{
	json.Begin_Object ();
	json.String ("check", name);
	json.Bool ("ok", ok);
	json.String ("detail", detail.c_str ());
	json.End_Object ();
	if (!ok) {
		failed ++;
	}
	return ;
}


std::string
Format_Vector (const Vector3 &value)
{
	char text[96];
	::sprintf (text, "%.1f %.1f %.1f", value.X, value.Y, value.Z);
	return text;
}


std::string
Format_Id (NodeClass *node)
{
	char text[32];
	::sprintf (text, "%u", node->Get_ID ());
	return text;
}


int
Harvester_Check (int team, bool test_paths, JsonWriterClass &json)
{
	TeamBaseStruct base;
	Find_Team_Base (team, base);
	int failed = 0;

	json.Begin_Object ();
	json.String ("team", Team_Name (team));
	json.Begin_Array ("checks");

	std::string detail;
	if (base.Refinery != NULL) {
		detail = "building controller " + Format_Id (base.Refinery) + " (" + std::string (base.Refinery->Get_Name ()) + ")";
	} else {
		detail = "place the team's refinery building controller (for example mp_GDI_Refinery or mp_Nod_Refinery) on the refinery";
	}
	Add_Check (json, "refinery", base.Refinery != NULL, detail, failed);

	DefinitionClass *harvester_def = (base.HarvesterDefId != 0) ? DefinitionMgrClass::Find_Definition (base.HarvesterDefId, false) : NULL;
	if (base.Refinery != NULL) {
		if (harvester_def != NULL) {
			detail = std::string ("refinery preset makes ") + harvester_def->Get_Name ();
		} else {
			detail = "the refinery preset's Harvester setting is empty or names a missing preset";
		}
		Add_Check (json, "harvester_preset", harvester_def != NULL, detail, failed);
	}

	Vector3 dock (0, 0, 0);
	Vector3 entrance (0, 0, 0);
	bool has_dock = Dock_Points (base, dock, entrance);
	if (base.Refinery != NULL) {
		if (has_dock) {
			detail = "dock " + Format_Vector (dock) + ", entrance " + Format_Vector (entrance) + " (10 m along the dock point's X axis)";
		} else {
			detail = "the refinery has no dock point: add one with building_add_point (the harvester backs in along its X axis)";
		}
		Add_Check (json, "dock_point", has_dock, detail, failed);

		if (base.DumpAnim != NULL) {
			Vector3 pos;
			base.DumpAnim->Get_Position (&pos);
			detail = "REF_TIB_DUMP unloading animation at " + Format_Vector (pos);
		} else {
			detail = "no REF_TIB_DUMP unloading animation in the level (it comes with the refinery terrain); the harvester still unloads, without the animation";
		}
		Add_Check (json, "unload_animation", base.DumpAnim != NULL, detail, failed);
	}

	if (base.Field != NULL) {
		OBBoxClass box = Zone_Box (base.Field);
		char text[160];
		::sprintf (text, "zone %u (%s), centre %.1f %.1f %.1f, size %.1f x %.1f m", base.Field->Get_ID (), ZONE_TYPE_NAMES[Zone_Type_Of (base.Field)],
					  box.Center.X, box.Center.Y, box.Center.Z, box.Extent.X * 2, box.Extent.Y * 2);
		detail = text;
		if (box.Extent.X < 2.5F || box.Extent.Y < 2.5F) {
			detail += "; too small: the harvester picks spots at least 5 m inside the zone";
		}
		Add_Check (json, "tiberium_field", box.Extent.X >= 2.5F && box.Extent.Y >= 2.5F, detail, failed);
	} else {
		Add_Check (json, "tiberium_field", false, std::string ("no ") + Team_Name (team) + " tiberium field zone (or plain tiberium field zone) near the refinery", failed);
	}

	if (base.Factory != NULL) {
		detail = "vehicle factory " + Format_Id (base.Factory) + " (" + std::string (base.Factory->Get_Name ()) + ")";
		Add_Check (json, "factory", true, detail, failed);

		bool has_creation = base.Factory->Get_Sub_Node_Count () > 0;
		detail = has_creation ? "creation point " + Format_Vector (base.Factory->Get_Sub_Node (0)->Get_Transform ().Get_Translation ()) :
										"the factory has no creation point: add one with building_add_point";
		Add_Check (json, "factory_creation_point", has_creation, detail, failed);

		detail = (base.Construction != NULL) ? "zone " + Format_Id (base.Construction) : "no vehicle construction zone near the factory";
		Add_Check (json, "construction_zone", base.Construction != NULL, detail, failed);

		if (base.Construction != NULL) {
			detail = (base.DeliveryPath != NULL) ? "waypath " + Format_Id (base.DeliveryPath) :
							 "no waypath starts inside the construction zone: new vehicles (the harvester too) would not drive out";
			Add_Check (json, "delivery_path", base.DeliveryPath != NULL, detail, failed);
		}
	} else {
		Add_Check (json, "factory", false, "no vehicle factory (war factory or airstrip) for this team; the harvester then needs a spawner that can spawn its preset", failed);
	}

	bool pathfind = Has_Pathfind_Data ();
	Add_Check (json, "pathfind_data", pathfind, pathfind ? "generated" : "no pathfind sectors: place a pathfind start point and run pathfind_generate", failed);

	if (test_paths && pathfind && has_dock && base.Field != NULL) {
		float length = 0;
		std::string state;
		Vector3 field = Zone_Box (base.Field).Center;
		bool ok = Test_Path (entrance, field, true, length, state);
		char text[160];
		::sprintf (text, "dock entrance to field: %s (%.0f m)", state.c_str (), length);
		Add_Check (json, "route_to_field", ok, text, failed);

		ok = Test_Path (field, entrance, true, length, state);
		::sprintf (text, "field to dock entrance: %s (%.0f m)", state.c_str (), length);
		Add_Check (json, "route_to_dock", ok, text, failed);

		if (base.Factory != NULL && base.DeliveryPath != NULL) {
			WaypathNodeClass *path = (WaypathNodeClass *)base.DeliveryPath;
			Vector3 last;
			path->Get_Point (path->Get_Point_Count () - 1, last);
			ok = Test_Path (last, entrance, true, length, state);
			::sprintf (text, "end of delivery path to dock entrance: %s", state.c_str ());
			Add_Check (json, "route_from_factory", ok, text, failed);
		}
	}

	json.End_Array ();
	json.Integer ("failed", failed);
	json.End_Object ();
	return failed;
}



struct MeshGroupStruct
{
	int		Count;
	Vector3	Min;
	Vector3	Max;
	Vector3	Center (void) const { return (Min + Max) * 0.5F; }
};


bool
Is_Building_Mesh (StaticPhysClass *obj, const char *prefix)
{
	if (obj == NULL || obj->Peek_Model () == NULL || prefix == NULL || prefix[0] == 0) {
		return false;
	}
	const char *name = obj->Peek_Model ()->Get_Name ();
	bool part = (obj->Get_Factory ().Chunk_ID () == PHYSICS_CHUNKID_BUILDINGAGGREGATE) ||
					(::strchr (name, '#') != NULL) || (::strchr (name, '^') != NULL);
	if (!part) {
		return false;
	}
	const char *mesh = ::strchr (name, '.');
	mesh = (mesh != NULL) ? mesh + 1 : name;
	return ::strnicmp (mesh, prefix, ::strlen (prefix)) == 0;
}


MeshGroupStruct
Find_Building_Meshes (const char *prefix, const Vector3 *near_point = NULL)
{
	MeshGroupStruct group;
	group.Count = 0;
	group.Min.Set (0, 0, 0);
	group.Max.Set (0, 0, 0);

	Vector3 first (0, 0, 0);
	bool have_first = false;
	float best2 = 0;
	RefPhysListIterator iterator = PhysicsSceneClass::Get_Instance ()->Get_Static_Object_Iterator ();
	for (iterator.First (); !iterator.Is_Done (); iterator.Next ()) {
		StaticPhysClass *obj = iterator.Peek_Obj ()->As_StaticPhysClass ();
		if (!Is_Building_Mesh (obj, prefix)) {
			continue;
		}
		const AABoxClass &box = obj->Peek_Model ()->Get_Bounding_Box ();
		float distance2 = (near_point != NULL) ? (box.Center - *near_point).Length2 () : 0.0F;
		if (!have_first || distance2 < best2) {
			first = box.Center;
			best2 = distance2;
			have_first = true;
			if (near_point == NULL) {
				break;
			}
		}
	}
	if (!have_first) {
		return group;
	}

	for (iterator.First (); !iterator.Is_Done (); iterator.Next ()) {
		StaticPhysClass *obj = iterator.Peek_Obj ()->As_StaticPhysClass ();
		if (!Is_Building_Mesh (obj, prefix)) {
			continue;
		}
		const AABoxClass &box = obj->Peek_Model ()->Get_Bounding_Box ();
		if ((box.Center - first).Length () > 60.0F) {
			continue;
		}
		if (group.Count == 0) {
			group.Min = box.Center - box.Extent;
			group.Max = box.Center + box.Extent;
		} else {
			group.Min.Update_Min (box.Center - box.Extent);
			group.Max.Update_Max (box.Center + box.Extent);
		}
		group.Count ++;
	}
	return group;
}


bool
Is_Factory_Class (uint32 class_id)
{
	return class_id == CLASSID_GAME_OBJECT_DEF_VEHICLE_FACTORY || class_id == CLASSID_GAME_OBJECT_DEF_AIRSTRIP ||
			 class_id == CLASSID_GAME_OBJECT_DEF_WARFACTORY;
}


PresetClass *
Find_Building_Preset (int team, bool refinery, MeshGroupStruct &group)
{
	PresetClass *best = NULL;
	group.Count = 0;
	for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
		DefinitionClass *definition = preset->Get_Definition ();
		if (definition == NULL) {
			continue;
		}
		uint32 class_id = definition->Get_Class_ID ();
		if (refinery ? (class_id != CLASSID_GAME_OBJECT_DEF_REFINERY) : !Is_Factory_Class (class_id)) {
			continue;
		}
		BuildingGameObjDef *building_def = (BuildingGameObjDef *)definition;
		if (building_def->Get_Default_Player_Type () != team) {
			continue;
		}
		MeshGroupStruct found = Find_Building_Meshes (building_def->Get_Mesh_Prefix ());
		if (found.Count == 0) {
			continue;
		}
		bool is_mp = ::strnicmp (preset->Get_Name (), "mp_", 3) == 0;
		bool best_mp = (best != NULL) && ::strnicmp (best->Get_Name (), "mp_", 3) == 0;
		if (best == NULL || found.Count > group.Count || (found.Count == group.Count && is_mp && !best_mp)) {
			best = preset;
			group = found;
		}
	}
	return best;
}


MeshGroupStruct
Building_Meshes_Of (BuildingNodeClass *node)
{
	MeshGroupStruct group;
	group.Count = 0;
	PresetClass *preset = (node != NULL) ? node->Get_Preset () : NULL;
	DefinitionClass *definition = (preset != NULL) ? preset->Get_Definition () : NULL;
	if (definition != NULL) {
		Vector3 position = node->Get_Transform ().Get_Translation ();
		group = Find_Building_Meshes (((BuildingGameObjDef *)definition)->Get_Mesh_Prefix (), &position);
	}
	if (group.Count == 0 && node != NULL) {
		group.Min = group.Max = node->Get_Transform ().Get_Translation ();
	}
	return group;
}


Vector3
Outward_Axis (const Vector3 &from, const Vector3 &point, const Matrix3D &tm)
{
	Vector3 out = point - from;
	out.Z = 0;
	Vector3 x = tm.Get_X_Vector ();
	Vector3 y = tm.Get_Y_Vector ();
	x.Z = 0;
	y.Z = 0;
	if (x.Length2 () < 0.01F || y.Length2 () < 0.01F) {
		x.Set (1, 0, 0);
		y.Set (0, 1, 0);
	}
	x.Normalize ();
	y.Normalize ();
	if (out.Length2 () < 0.25F) {
		return x;
	}
	Vector3 axes[4] = { x, -x, y, -y };
	int best = 0;
	for (int index = 1; index < 4; index ++) {
		if (Vector3::Dot_Product (axes[index], out) > Vector3::Dot_Product (axes[best], out)) {
			best = index;
		}
	}
	return axes[best];
}


float
Heading_Deg (const Vector3 &direction)
{
	return RAD_TO_DEGF (::atan2 (direction.Y, direction.X));
}


StaticAnimPhysClass *
Find_Bay_Animation (const Vector3 &position)
{
	StaticAnimPhysClass *best = NULL;
	float best2 = 0;
	RefPhysListIterator iterator = PhysicsSceneClass::Get_Instance ()->Get_Static_Object_Iterator ();
	for (iterator.First (); !iterator.Is_Done (); iterator.Next ()) {
		StaticAnimPhysClass *anim = iterator.Peek_Obj ()->As_StaticAnimPhysClass ();
		if (anim == NULL || anim->Peek_Model () == NULL) {
			continue;
		}
		StringClass name = anim->Peek_Model ()->Get_Name ();
		::strupr (name.Peek_Buffer ());
		if (::strstr (name, "WEP#CONSTRUCT") == NULL) {
			continue;
		}
		Vector3 anim_pos;
		anim->Get_Position (&anim_pos);
		float distance2 = (anim_pos - position).Length2 ();
		if (best == NULL || distance2 < best2) {
			best = anim;
			best2 = distance2;
		}
	}
	return (best != NULL && best2 < 80.0F * 80.0F) ? best : NULL;
}


bool
Is_Tiberium_Name (const char *text)
{
	if (text == NULL) {
		return false;
	}
	StringClass name = text;
	::strupr (name.Peek_Buffer ());
	return ::strstr (name, "TIB") != NULL && ::strstr (name, "REF") == NULL && ::strstr (name, "DUMP") == NULL &&
			 ::strchr (name, '#') == NULL &&
			 ::strchr (name, '^') == NULL;
}


void
Collect_Tiberium_Meshes (RenderObjClass *model, int depth, DynamicVectorClass<AABoxClass> &boxes, DynamicVectorClass<StringClass> *names)
{
	if (model == NULL) {
		return;
	}
	if (Is_Tiberium_Name (model->Get_Name ())) {
		const AABoxClass &box = model->Get_Bounding_Box ();
		if (box.Extent.X <= 40.0F && box.Extent.Y <= 40.0F) {
			boxes.Add (box);
			if (names != NULL) {
				names->Add (model->Get_Name ());
			}
		}
		return;
	}
	if (depth >= 3) {
		return;
	}
	for (int index = 0; index < model->Get_Num_Sub_Objects (); index ++) {
		RenderObjClass *sub = model->Get_Sub_Object (index);
		Collect_Tiberium_Meshes (sub, depth + 1, boxes, names);
		REF_PTR_RELEASE (sub);
	}
	return;
}


void
Collect_Tiberium (DynamicVectorClass<AABoxClass> &boxes, DynamicVectorClass<StringClass> *names = NULL)
{
	RefPhysListIterator iterator = PhysicsSceneClass::Get_Instance ()->Get_Static_Object_Iterator ();
	for (iterator.First (); !iterator.Is_Done (); iterator.Next ()) {
		PhysClass *obj = iterator.Peek_Obj ();
		if (obj != NULL) {
			Collect_Tiberium_Meshes (obj->Peek_Model (), 0, boxes, names);
		}
	}
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		PresetClass *preset = node->Get_Preset ();
		if (node->Get_Type () == NODE_TYPE_ZONE || preset == NULL) {
			continue;
		}
		StringClass name = preset->Get_Name ();
		::strupr (name.Peek_Buffer ());
		if (::strstr (name, "TIBERIUM") != NULL) {
			boxes.Add (AABoxClass (node->Get_Transform ().Get_Translation (), Vector3 (4.0F, 4.0F, 1.0F)));
			if (names != NULL) {
				names->Add (preset->Get_Name ());
			}
		}
	}
	return;
}


int
Find_Tiberium_Near (const Vector3 &point, float radius, Vector3 &min, Vector3 &max)
{
	DynamicVectorClass<AABoxClass> boxes;
	Collect_Tiberium (boxes);
	int nearest = -1;
	float best2 = radius * radius;
	for (int index = 0; index < boxes.Count (); index ++) {
		Vector3 offset = boxes[index].Center - point;
		offset.Z = 0;
		if (offset.Length2 () < best2) {
			best2 = offset.Length2 ();
			nearest = index;
		}
	}
	if (nearest < 0) {
		return 0;
	}
	int count = 0;
	for (int index = 0; index < boxes.Count (); index ++) {
		const AABoxClass &box = boxes[index];
		Vector3 offset = box.Center - boxes[nearest].Center;
		offset.Z = 0;
		if (offset.Length () > 25.0F) {
			continue;
		}
		if (count == 0) {
			min = box.Center - box.Extent;
			max = box.Center + box.Extent;
		} else {
			min.Update_Min (box.Center - box.Extent);
			max.Update_Max (box.Center + box.Extent);
		}
		count ++;
	}
	return count;
}


NodeClass *
Place_At (PresetClass *preset, const Vector3 &position, float heading, std::string &error)
{
	CString cerror;
	Matrix3D tm = Make_Transform (position, heading);
	NodeClass *node = EditorCommandsClass::Place_Preset (preset, &tm, cerror);
	if (node == NULL) {
		error = (LPCTSTR)cerror;
	}
	return node;
}

}



bool				Text_To_Parameter (ParameterClass *parameter, const std::string &text, std::string &error);
void				Parameter_Json (JsonWriterClass &json, int index, ParameterClass *parameter);
ParameterClass *	Find_Parameter (DefinitionClass *definition, const std::string &name_or_index, int &found_index);

namespace
{

bool
Contains_Text (const char *text, const std::string &wanted)
{
	if (text == NULL) {
		return false;
	}
	return Lower (text).find (wanted) != std::string::npos;
}


DefinitionClass *
Instance_Settings_Of (NodeClass *node)
{
	if (node == NULL) {
		return NULL;
	}
	if (node->Get_Type () == NODE_TYPE_LIGHT) {
		return ((LightNodeClass *)node)->Get_Instance_Settings ();
	}
	if (node->Get_Type () == NODE_TYPE_SOUND) {
		return ((SoundNodeClass *)node)->Get_Instance_Settings ();
	}
	return NULL;
}


void
Apply_Instance_Settings (NodeClass *node)
{
	if (node->Get_Type () == NODE_TYPE_LIGHT) {
		((LightNodeClass *)node)->Apply_Instance_Settings ();
		::Get_Scene_Editor ()->Update_Lighting ();
	} else if (node->Get_Type () == NODE_TYPE_SOUND) {
		((SoundNodeClass *)node)->Apply_Instance_Settings ();
	}
	return ;
}


const char * const AI_STATE_NAMES[] = { "idle", "secondary", "search", "combat" };


void
Conversation_Json (JsonWriterClass &json, ConversationClass *conversation, bool details)
{
	json.Begin_Object ();
	json.Integer ("id", conversation->Get_ID ());
	json.String ("name", conversation->Get_Name ());
	json.String ("category", conversation->Get_Category_ID () == ConversationMgrClass::CATEGORY_GLOBAL ? "global" : "level");
	if (details) {
		int state = (int)conversation->Get_AI_State ();
		json.String ("state", (state >= 0 && state < 4) ? AI_STATE_NAMES[state] : "unknown");
		json.Bool ("innate", conversation->Is_Innate ());
		json.Bool ("key", conversation->Is_Key ());
		json.Bool ("interruptable", conversation->Is_Interruptable ());
		json.Number ("probability", conversation->Get_Probability ());
		json.Integer ("priority", conversation->Get_Priority ());
		json.Number ("max_dist", conversation->Get_Max_Dist ());
		json.Integer ("look_at", conversation->Get_Look_At_Obj_ID ());
		json.Begin_Array ("orators");
		for (int index = 0; index < conversation->Get_Orator_Count (); index ++) {
			OratorClass *orator = conversation->Get_Orator (index);
			json.Begin_Object ();
			json.Integer ("slot", orator->Get_ID ());
			json.Integer ("type", orator->Get_Orator_Type ());
			json.Bool ("invisible", orator->Is_Invisible ());
			json.End_Object ();
		}
		json.End_Array ();
		json.Begin_Array ("remarks");
		for (int index = 0; index < conversation->Get_Remark_Count (); index ++) {
			ConversationRemarkClass remark;
			if (!conversation->Get_Remark_Info (index, remark)) {
				continue;
			}
			json.Begin_Object ();
			json.Integer ("orator", remark.Get_Orator_ID ());
			json.Integer ("text_id", remark.Get_Text_ID ());
			TDBObjClass *text = TranslateDBClass::Find_Object (remark.Get_Text_ID ());
			if (text != NULL) {
				json.String ("text_name", text->Get_ID_Desc ());
				json.String ("text", Narrow (text->Get_String ()).c_str ());
			}
			if (!remark.Get_Animation_Name ().Is_Empty ()) {
				json.String ("animation", remark.Get_Animation_Name ());
			}
			json.End_Object ();
		}
		json.End_Array ();
	}
	json.End_Object ();
	return ;
}


ConversationClass *
Find_Conversation (const std::string &token)
{
	int id = 0;
	if (Parse_Int (token, id)) {
		ConversationClass *conversation = ConversationMgrClass::Find_Conversation (id);
		if (conversation != NULL) {
			return conversation;
		}
	}
	return ConversationMgrClass::Find_Conversation (token.c_str ());
}


void
Refresh_Conversation_Page (void)
{
	ConversationPageClass *page = ConversationPageClass::Get_Instance ();
	if (page != NULL && ::IsWindow (page->m_hWnd)) {
		page->Reload_Data ();
	}
	return ;
}


bool
Apply_Conversation_Options (ConversationClass *conversation, const std::vector<std::string> &tokens, size_t first, std::string &error)
{
	bool cleared_orators = false;
	bool cleared_remarks = false;
	for (size_t index = first; index < tokens.size (); index ++) {
		std::string token = tokens[index];
		std::string key = token;
		std::string value;
		size_t equals = token.find ('=');
		if (equals != std::string::npos) {
			key = token.substr (0, equals);
			value = token.substr (equals + 1);
		}
		key = Lower (key);
		int int_value = 0;
		float float_value = 0;
		bool bool_value = true;

		if (key == "name") {
			conversation->Set_Name (value.c_str ());
		} else if (key == "state") {
			int state = -1;
			for (int name_index = 0; name_index < 4; name_index ++) {
				if (Is (value, AI_STATE_NAMES[name_index])) {
					state = name_index;
				}
			}
			if (state < 0) {
				error = "state must be idle, secondary, search or combat";
				return false;
			}
			conversation->Set_AI_State ((SoldierAIState)state);
		} else if (key == "innate" || key == "key" || key == "interruptable") {
			if (!value.empty () && !Parse_Bool (value, bool_value)) {
				error = key + " must be yes or no";
				return false;
			}
			if (key == "innate") {
				conversation->Set_Is_Innate (bool_value);
			} else if (key == "key") {
				conversation->Set_Is_Key (bool_value);
			} else {
				conversation->Set_Is_Interruptable (bool_value);
			}
		} else if (key == "probability" || key == "maxdist") {
			if (!Parse_Float (value, float_value)) {
				error = key + " must be a number";
				return false;
			}
			if (key == "probability") {
				conversation->Set_Probability (float_value);
			} else {
				conversation->Set_Max_Dist (float_value);
			}
		} else if (key == "priority" || key == "look") {
			if (!Parse_Int (value, int_value)) {
				error = key + " must be a whole number";
				return false;
			}
			if (key == "priority") {
				conversation->Set_Priority (int_value);
			} else {
				conversation->Set_Look_At_Obj_ID (int_value);
			}
		} else if (key == "orator") {

			if (!cleared_orators) {
				conversation->Clear_Orators ();
				cleared_orators = true;
			}
			std::vector<std::string> parts;
			size_t start = 0;
			while (start <= value.size ()) {
				size_t colon = value.find (':', start);
				if (colon == std::string::npos) {
					colon = value.size ();
				}
				parts.push_back (value.substr (start, colon - start));
				start = colon + 1;
			}
			int slot = 0;
			int type = 0;
			if (!Parse_Int (parts[0], slot) || slot < 0 || slot > 5) {
				error = "orator slot must be 0 to 5";
				return false;
			}
			OratorClass orator;
			orator.Set_ID (slot);
			for (size_t part = 1; part < parts.size (); part ++) {
				if (Is (parts[part], "invisible")) {
					orator.Set_Is_Invisible (true);
				} else if (Parse_Int (parts[part], type)) {
					orator.Set_Orator_Type (type);
				} else {
					error = "orator option " + parts[part] + " is not a type number or invisible";
					return false;
				}
			}
			conversation->Add_Orator (orator);
		} else if (key == "remark") {

			if (!cleared_remarks) {
				conversation->Clear_Remarks ();
				cleared_remarks = true;
			}
			size_t colon = value.find (':');
			if (colon == std::string::npos) {
				error = "a remark is <orator slot>:<string ID or name>[:<animation>]";
				return false;
			}
			int slot = 0;
			if (!Parse_Int (value.substr (0, colon), slot)) {
				error = "the remark's orator slot must be a number";
				return false;
			}
			std::string rest = value.substr (colon + 1);
			std::string animation;
			size_t colon2 = rest.find (':');
			if (colon2 != std::string::npos) {
				animation = rest.substr (colon2 + 1);
				rest = rest.substr (0, colon2);
			}
			TDBObjClass *text = NULL;
			int text_id = 0;
			if (Parse_Int (rest, text_id)) {
				text = TranslateDBClass::Find_Object ((uint32)text_id);
			} else {
				text = TranslateDBClass::Find_Object (rest.c_str ());
			}
			if (text == NULL) {
				error = "no string " + rest + " in the strings table";
				return false;
			}
			ConversationRemarkClass remark;
			remark.Set_Orator_ID (slot);
			remark.Set_Text_ID (text->Get_ID ());
			remark.Set_Animation_Name (animation.c_str ());
			conversation->Add_Remark (remark);
		} else {
			error = "unknown option " + token;
			return false;
		}
	}
	return true;
}

}


static bool
Run_More_Commands (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = true;
	std::string command = Lower (tokens[0]);
	size_t argc = tokens.size () - 1;
	SceneEditorClass *scene = ::Get_Scene_Editor ();


	if (command == "find") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: find <text in name, preset or ID> [limit] [in=scripts|models|comments|all]" : error;
			return false;
		}
		std::string wanted = Lower (tokens[1]);
		int limit = 100;
		int where = EditorFindClass::NAMES;
		if (!Editor_Find_Take_Where (tokens, argc, where, error)) {
			return false;
		}
		if (argc >= 2 && !Parse_Int (tokens[2], limit)) {
			error = "the limit must be a number";
			return false;
		}
		EditorFindClass finder (tokens[1].c_str (), where);
		std::vector<std::pair<uint32, std::string> > reasons;
		JsonWriterClass json;
		json.Begin_Object ();
		json.Begin_Array ("objects");
		int found = 0;
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			char id_text[32];
			::sprintf (id_text, "%u", node->Get_ID ());
			PresetClass *preset = node->Get_Preset ();
			std::string reason;
			if (	((where == EditorFindClass::NAMES || where == EditorFindClass::EVERYTHING) &&
						(Contains_Text (node->Get_Name (), wanted) ||
						 Contains_Text (id_text, wanted) ||
						 (preset != NULL && Contains_Text (preset->Get_Name (), wanted)))) ||
					(where != EditorFindClass::NAMES && finder.Matches (node, reason)))
			{
				if (found < limit) {
					EditorCommandsClass::Describe_Node (json, node, false);
					if (!reason.empty ()) {
						reasons.push_back (std::make_pair (node->Get_ID (), reason));
					}
				}
				found ++;
			}
		}
		json.End_Array ();
		Editor_Find_Reasons_Json (json, reasons);
		json.Integer ("found", found);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "goto") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: goto <id or name> | goto <x> <y> <z>" : error;
			return false;
		}
		Vector3 position;
		if (argc >= 3 && Parse_Vector (tokens, 1, position)) {
			::Get_Camera_Mgr ()->Set_Position (position);
		} else {
			NodeClass *node = Find_Node (tokens[1]);
			if (node == NULL) {
				error = "no object with ID or name " + tokens[1];
				return false;
			}
			::Get_Camera_Mgr ()->Goto_Node (node);
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Vector ("camera", ::Get_Camera_Mgr ()->Get_Camera ()->Get_Position ());
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}


	if (command == "sphere") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: sphere <id> [radius]" : error;
			return false;
		}
		NodeClass *node = Find_Node (tokens[1]);
		if (node == NULL || (node->Get_Type () != NODE_TYPE_LIGHT && node->Get_Type () != NODE_TYPE_SOUND)) {
			error = "object " + tokens[1] + " is not a light or a sound";
			return false;
		}
		if (argc >= 2) {
			float radius = 0;
			if (!Parse_Float (tokens[2], radius) || radius <= 0) {
				error = "the radius must be a positive number of metres";
				return false;
			}
			NODE_LIST undo_nodes;
			undo_nodes.Add (node);
			scene->Get_Undo_Mgr ().Begin_Operation (OPERATION_PROPERTIES, undo_nodes, "Sphere size");
			node->Set_Attenuation_Radius (radius);
			if (node->Get_Type () == NODE_TYPE_LIGHT) {
				scene->Update_Lighting ();
			}
			::Set_Modified (true);
		}
		char text[96];
		::sprintf (text, "{\"id\": %u, \"radius\": %.3f}", node->Get_ID (), node->Get_Attenuation_Radius ());
		result = text;
		return true;
	}

	if (command == "instance-settings") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: instance-settings <id> [<parameter name or index> <value>]" : error;
			return false;
		}
		NodeClass *node = Find_Node (tokens[1]);
		DefinitionClass *definition = Instance_Settings_Of (node);
		if (definition == NULL) {
			error = "object " + tokens[1] + " has no settings of its own (only lights and sounds do; use scripts, zone_set_size or preset_set for others)";
			return false;
		}
		if (argc >= 3) {
			int index = -1;
			ParameterClass *parameter = Find_Parameter (definition, tokens[2], index);
			if (parameter == NULL) {
				error = (index == -2) ? "more than one setting is called " + tokens[2] + "; use its index" : "no setting " + tokens[2];
				return false;
			}
			NODE_LIST undo_nodes;
			undo_nodes.Add (node);
			scene->Get_Undo_Mgr ().Begin_Operation (OPERATION_PROPERTIES, undo_nodes);
			bool ok = Text_To_Parameter (parameter, Join (tokens, 3), error);
			definition->Unlock_Parameter (index);
			if (!ok) {
				scene->Get_Undo_Mgr ().Discard_Last_If_No_Op ();
				return false;
			}
			Apply_Instance_Settings (node);
			scene->Get_Undo_Mgr ().Discard_Last_If_No_Op ();
			::Set_Modified (true);
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Unsigned ("id", node->Get_ID ());
		json.Begin_Array ("settings");
		for (int index = 0; index < definition->Get_Parameter_Count (); index ++) {
			ParameterClass *parameter = definition->Lock_Parameter (index);
			if (parameter != NULL) {
				Parameter_Json (json, index, parameter);
			}
			definition->Unlock_Parameter (index);
		}
		json.End_Array ();
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}


	if (command == "test-goto") {
		if (!Need_Level (error) || argc < 2) {
			error = error.empty () ? "usage: test-goto <from id> <to id> [vehicle] [animate]" : error;
			return false;
		}
		NodeClass *from = Find_Node (tokens[1]);
		NodeClass *to = Find_Node (tokens[2]);
		if (from == NULL || to == NULL) {
			error = "no object with ID or name " + std::string (from == NULL ? tokens[1] : tokens[2]);
			return false;
		}
		bool vehicle = false;
		bool animate = false;
		for (size_t index = 3; index < tokens.size (); index ++) {
			vehicle |= Is (tokens[index], "vehicle");
			animate |= Is (tokens[index], "animate");
		}
		if (!Has_Pathfind_Data ()) {
			error = "the level has no pathfind data (run pathfind first)";
			return false;
		}
		float length = 0;
		std::string state;
		bool solved = Test_Path (from->Get_Transform ().Get_Translation (), to->Get_Transform ().Get_Translation (), vehicle, length, state);
		bool started = false;
		if (animate && from->Get_Type () == NODE_TYPE_OBJECT) {

			scene->DoObjectGoto (from, to);
			started = true;
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Bool ("solved", solved);
		json.String ("state", state.c_str ());
		json.Number ("length", length);
		json.Bool ("animating", started);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}


	if (command == "vis-report") {
		if (!Need_Level (error)) {
			return false;
		}
		int limit = 25;
		if (argc >= 1 && !Parse_Int (tokens[1], limit)) {
			error = "the limit must be a number";
			return false;
		}
		VIS_SAMPLE_LIST &errors = scene->Get_Vis_Log ().Peek_Error_List ();
		int points = scene->Get_Total_Vis_Points ();
		int bad = 0;
		std::vector<int> order;
		for (int index = 0; index < errors.Count (); index ++) {
			VisSampleClass *sample = errors[index];
			if (sample->Sample_Status ((VisDirType)sample->Get_Biggest_Fraction_Index ()) != VIS_STATUS_OK) {
				bad ++;
			}
			order.push_back (index);
		}
		for (size_t i = 0; i < order.size (); i ++) {
			for (size_t j = i + 1; j < order.size (); j ++) {
				if (errors[order[j]]->Get_Biggest_Fraction () > errors[order[i]]->Get_Biggest_Fraction ()) {
					int swap = order[i];
					order[i] = order[j];
					order[j] = swap;
				}
			}
			if ((int)i >= limit) {
				break;
			}
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Integer ("vis_points", points);
		json.Integer ("logged_samples", errors.Count ());
		json.Integer ("bad_points", bad);
		json.Integer ("percent_bad", points > 0 ? (bad * 100) / points : 0);
		json.Begin_Array ("worst");
		for (size_t i = 0; i < order.size () && (int)i < limit; i ++) {
			VisSampleClass *sample = errors[order[i]];
			int direction = sample->Get_Biggest_Fraction_Index ();
			json.Begin_Object ();
			json.Vector ("position", sample->Get_Camera_Transform ((VisDirType)direction).Get_Translation ());
			json.Number ("fraction", sample->Get_Biggest_Fraction ());
			json.Integer ("direction", direction);
			json.Bool ("ok", sample->Sample_Status ((VisDirType)direction) == VIS_STATUS_OK);
			json.End_Object ();
		}
		json.End_Array ();
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "run-vis-job") {
		if (argc < 1) {
			error = "usage: run-vis-job <file.job>";
			return false;
		}
		std::string path = Join (tokens, 1);
		if (!File_Exists (path)) {
			error = "the file does not exist: " + path;
			return false;
		}
		::Perform_Job (path.c_str (), false);
		::Set_Modified (true);
		result = "true";
		return true;
	}

	if (command == "export-vis-remap" || command == "import-vis-remap") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: " + command + " <file.vrt>" : error;
			return false;
		}
		std::string path = Join (tokens, 1);
		if (command == "export-vis-remap") {
			RawFileClass file (path.c_str ());
			if (!file.Create () || !file.Open (RawFileClass::WRITE)) {
				error = "cannot write " + path;
				return false;
			}
			ChunkSaveClass csave (&file);
			VisMgrClass::Export_Remap_Data (csave);
			file.Close ();
			result = "true";
			return Wrote_File (path, error);
		}
		RawFileClass file (path.c_str ());
		if (!file.Open (RawFileClass::READ)) {
			error = "cannot read " + path;
			return false;
		}
		ChunkLoadClass cload (&file);
		VisMgrClass::Import_Remap_Data (cload);
		file.Close ();
		::Set_Modified (true);
		result = "true";
		return true;
	}


	if (command == "asset-tree") {
		FileMgrClass *file_mgr = ::Get_File_Mgr ();
		if (argc >= 1) {
			std::string path = Join (tokens, 1);
			DWORD attributes = ::GetFileAttributes (path.c_str ());
			if (attributes == 0xFFFFFFFF || (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
				error = "no such folder: " + path;
				return false;
			}
			file_mgr->Set_Base_Path (path.c_str ());
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.String ("asset_tree", file_mgr->Get_Base_Path ());
		if (argc >= 1) {
			json.String ("note", "saved; restart the editor so every asset folder is searched again");
		}
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "asset-database") {
		if (argc >= 1) {
			std::string path = Join (tokens, 1);
			if (!File_Exists (path)) {
				error = "the file does not exist: " + path;
				return false;
			}
			theApp.WriteProfileString (CONFIG_KEY, VSSDB_VALUE, path.c_str ());
		}
		CString current = theApp.GetProfileString (CONFIG_KEY, VSSDB_VALUE, DEF_VSS_DB);
		JsonWriterClass json;
		json.Begin_Object ();
		json.String ("asset_database", current);
		if (argc >= 1) {
			json.String ("note", "saved; takes effect when the editor restarts");
		}
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}


	if (command == "batch-export") {
		if (argc < 3) {
			error = "usage: batch-export <output folder> <subfolders yes|no> <level.lvl> [more levels]";
			return false;
		}
		std::string out_dir = tokens[1];
		bool subdirs = false;
		if (!Parse_Bool (tokens[2], subdirs)) {
			error = "the second value must be yes or no (a sub-folder per level)";
			return false;
		}
		for (size_t index = 3; index < tokens.size (); index ++) {
			if (!File_Exists (tokens[index])) {
				error = "the level does not exist: " + tokens[index];
				return false;
			}
		}

		JsonWriterClass json;
		json.Begin_Object ();
		json.Begin_Array ("exported");
		::Get_Main_View ()->Allow_Repaint (false);
		CLevelEditDoc::Set_Is_Batch_Export_Mode (true);
		std::string failed;
		for (size_t index = 3; index < tokens.size (); index ++) {
			::Get_Current_Document ()->OnNewDocument ();
			CString lvl_filename = tokens[index].c_str ();
			if (!EditorSaveLoadClass::Load_Level (lvl_filename)) {

				::Get_Current_Document ()->OnNewDocument ();
				::Get_Main_View ()->Allow_Repaint (false);
				json.Begin_Object ();
				json.String ("level", lvl_filename);
				json.String ("error", EditorLevelFileClass::Get_Last_Error ());
				json.Bool ("written", false);
				json.End_Object ();
				continue;
			}
			::Get_Current_Document ()->SetModifiedFlag (false);
			CString base = ::Asset_Name_From_Filename (::Get_Filename_From_Path (lvl_filename));
			CString export_path = out_dir.c_str ();
			if (subdirs) {
				export_path = Make_Path (export_path, base);
			}
			::Create_Dir_If_Necessary (export_path);
			CString full_path = Make_Path (export_path, base) + ".mix";
			ExporterClass exporter;
			bool written = exporter.Export_Level (full_path);
			json.Begin_Object ();
			json.String ("level", lvl_filename);
			json.String ("mix", full_path);
			json.Bool ("written", written);
			if (written) {
				json.Raw ("report", exporter.Get_Report ().To_Json ().c_str ());
			} else {
				json.String ("error", exporter.Get_Report ().Get_Error ().c_str ());
				failed += (failed.empty () ? "" : "; ") + std::string ((LPCTSTR)base) + ": " + exporter.Get_Report ().Get_Error ();
			}
			json.End_Object ();
		}
		CLevelEditDoc::Set_Is_Batch_Export_Mode (false);
		::Get_Main_View ()->Allow_Repaint (true);
		json.End_Array ();
		json.String ("note", "the last level stays open in the editor");
		json.End_Object ();
		result = json.Get_Text ();
		if (!failed.empty ()) {
			error = "not all levels were exported: " + failed;
			return false;
		}
		return true;
	}

	if (command == "export-language") {
		if (argc < 2) {
			error = "usage: export-language <output file> <english|french|german|spanish|chinese|japanese|korean> [installer]";
			return false;
		}
		const char * const names[] = { "english", "french", "german", "spanish", "chinese", "japanese", "korean" };
		int lang_id = -1;
		for (int index = 0; index < 7; index ++) {
			if (Is (tokens[2], names[index])) {
				lang_id = index;
			}
		}
		if (lang_id < 0 && !Parse_Int (tokens[2], lang_id)) {
			error = "unknown language " + tokens[2];
			return false;
		}
		bool installer = (argc >= 3 && Is (tokens[3], "installer"));
		std::string path = tokens[1];

		StringsMgrClass::Reload_Translation_Database ();
		TranslateDBClass::Set_Current_Language (lang_id);
		TranslateDBClass::Enable_Single_Language_Export (true);
		if (installer) {
			TDBCategoryClass *category = TranslateDBClass::Find_Category ("Installer");
			if (category != NULL) {
				TranslateDBClass::Set_Export_Filter (TranslateDBClass::FILTER_IF_NOT_EQUAL, category->Get_ID ());
				error = ::Export_Target_Problem (path.c_str ());
				if (error.empty ()) {
					StringsMgrClass::Save_Translation_Database (path.c_str ());
					error = ::Export_Target_Problem (path.c_str ());
				}
				if (!error.empty ()) {
					error = path + " cannot be written: " + error;
				} else {
					Wrote_File (path, error);
				}
			} else {
				error = "the strings table has no Installer category";
			}
		} else {
			ExporterClass exporter;
			exporter.Export_Database_Mix (::Strip_Filename_From_Path (path.c_str ()));
			error = exporter.Get_Report ().Get_Error ();
		}
		TranslateDBClass::Set_Export_Filter (TranslateDBClass::FILTER_DISABLED, 0);
		TranslateDBClass::Enable_Single_Language_Export (false);
		TranslateDBClass::Set_Current_Language (TranslateDBClass::LANGID_ENGLISH);
		if (!error.empty ()) {
			return false;
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Integer ("language", lang_id);
		json.String (installer ? "file" : "folder", installer ? path.c_str () : (LPCTSTR)::Strip_Filename_From_Path (path.c_str ()));
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}


	if (command == "conversations") {
		if (!Need_Level (error)) {
			return false;
		}
		int first = ConversationMgrClass::CATEGORY_GLOBAL;
		int last = ConversationMgrClass::CATEGORY_LEVEL;
		if (argc >= 1 && Is (tokens[1], "level")) {
			first = ConversationMgrClass::CATEGORY_LEVEL;
		} else if (argc >= 1 && Is (tokens[1], "global")) {
			last = ConversationMgrClass::CATEGORY_GLOBAL;
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Begin_Array ("conversations");
		for (int category = first; category <= last; category ++) {
			for (int index = 0; index < ConversationMgrClass::Get_Conversation_Count (category); index ++) {
				Conversation_Json (json, ConversationMgrClass::Peek_Conversation (category, index), false);
			}
		}
		json.End_Array ();
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "conversation") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: conversation <id or name>" : error;
			return false;
		}
		ConversationClass *conversation = Find_Conversation (Join (tokens, 1));
		if (conversation == NULL) {
			error = "no conversation " + Join (tokens, 1);
			return false;
		}
		JsonWriterClass json;
		Conversation_Json (json, conversation, true);
		result = json.Get_Text ();
		return true;
	}

	if (command == "conversation-add" || command == "conversation-set") {
		bool adding = (command == "conversation-add");
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: " + command + (adding ? " <name>" : " <id or name>") +
				" [state=idle|secondary|search|combat] [orator=<slot>[:<type>][:invisible]]... [remark=<slot>:<string>[:<anim>]]..." +
				" [look=<obj id>] [innate=yes] [key=yes] [interruptable=yes] [probability=<n>] [priority=<n>] [maxdist=<m>]" : error;
			return false;
		}
		EditorUndoScopeClass undo ("Conversation", EditorUndoScopeClass::CONVERSATIONS);
		ConversationClass *conversation = NULL;
		if (adding) {
			if (ConversationMgrClass::Find_Conversation (tokens[1].c_str ()) != NULL) {
				error = "a conversation called " + tokens[1] + " already exists";
				return false;
			}
			conversation = new ConversationClass;
			conversation->Set_Name (tokens[1].c_str ());
			conversation->Set_Category_ID (ConversationMgrClass::CATEGORY_LEVEL);
			OratorClass orator;
			conversation->Add_Orator (orator);
			if (!Apply_Conversation_Options (conversation, tokens, 2, error)) {
				REF_PTR_RELEASE (conversation);
				return false;
			}
			ConversationMgrClass::Add_Conversation (conversation);
			conversation->Release_Ref ();
		} else {
			conversation = Find_Conversation (tokens[1]);
			if (conversation == NULL) {
				error = "no conversation " + tokens[1];
				return false;
			}
			if (conversation->Get_Category_ID () != ConversationMgrClass::CATEGORY_LEVEL) {
				error = "global conversations live in the shared conversation database; edit them in the editor window";
				return false;
			}
			if (!Apply_Conversation_Options (conversation, tokens, 2, error)) {
				return false;
			}
		}
		::Set_Modified (true);
		Refresh_Conversation_Page ();
		JsonWriterClass json;
		Conversation_Json (json, conversation, true);
		result = json.Get_Text ();
		return true;
	}

	if (command == "conversation-delete") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: conversation-delete <id or name>" : error;
			return false;
		}
		ConversationClass *conversation = Find_Conversation (Join (tokens, 1));
		if (conversation == NULL) {
			error = "no conversation " + Join (tokens, 1);
			return false;
		}
		if (conversation->Get_Category_ID () != ConversationMgrClass::CATEGORY_LEVEL) {
			error = "global conversations live in the shared conversation database; delete them in the editor window";
			return false;
		}
		EditorUndoScopeClass undo ("Delete conversation", EditorUndoScopeClass::CONVERSATIONS);
		ConversationMgrClass::Remove_Conversation (conversation);
		::Set_Modified (true);
		Refresh_Conversation_Page ();
		result = "true";
		return true;
	}

	bool library_ok = EditorLibrary_Run_Command (tokens, result, error, handled);
	if (handled) {
		return library_ok;
	}
	bool import_ok = EditorMixImport_Run_Command (tokens, result, error, handled);
	if (handled) {
		return import_ok;
	}
	bool bulk_ok = EditorBulk_Run_Command (tokens, result, error, handled);
	if (handled) {
		return bulk_ok;
	}
	bool terrain_ok = EditorTerrain_Run_Command (tokens, result, error, handled);
	if (handled) {
		return terrain_ok;
	}
	bool lightmap_ok = EditorLightmap_Run_Command (tokens, result, error, handled);
	if (handled) {
		return lightmap_ok;
	}
	return EditorMesh_Run_Command (tokens, result, error, handled);
}



bool
EditorServeTools_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = true;
	if (tokens.empty ()) {
		handled = false;
		return false;
	}
	bool ok = EditorMission_Run_Command (tokens, result, error, handled);
	if (handled) {
		return ok;
	}
	handled = true;
	std::string command = Lower (tokens[0]);
	size_t argc = tokens.size () - 1;
	SceneEditorClass *scene = ::Get_Scene_Editor ();


	if (command == "duplicate") {
		Vector3 offset (0, 0, 0);
		if (!Need_Level (error) || argc < 4 || !Parse_Vector (tokens, 1, offset)) {
			error = error.empty () ? "usage: duplicate <dx> <dy> <dz> <id> [id...]" : error;
			return false;
		}
		NODE_LIST nodes;
		if (!Collect_Nodes (tokens, 4, nodes, error)) {
			return false;
		}
		NODE_LIST copies;
		{
			EditorAddTrackerClass add_tracker;
			for (int index = 0; index < nodes.Count (); index ++) {
				NodeClass *copy = scene->Clone_Node (nodes[index]);
				if (copy == NULL) {
					continue;
				}
				Matrix3D tm = copy->Get_Transform ();
				tm.Set_Translation (tm.Get_Translation () + offset);
				copy->Set_Transform (tm);
				copies.Add (copy);
				copy->Release_Ref ();
			}
		}
		::Set_Modified (true);
		JsonWriterClass json;
		json.Begin_Object ();
		Id_List_Json (json, "ids", copies);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "lock" || command == "unlock") {
		NODE_LIST nodes;
		if (!Need_Level (error) || !Collect_Nodes (tokens, 1, nodes, error)) {
			return false;
		}
		scene->Get_Undo_Mgr ().Begin_Operation (OPERATION_PROPERTIES, nodes, (command == "lock") ? "Lock" : "Unlock");
		for (int index = 0; index < nodes.Count (); index ++) {
			nodes[index]->Lock (command == "lock");
		}
		scene->Get_Undo_Mgr ().Discard_Last_If_No_Op ();
		::Set_Modified (true);
		JsonWriterClass json;
		json.Begin_Object ();
		Id_List_Json (json, command == "lock" ? "locked" : "unlocked", nodes);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "replace") {
		if (!Need_Level (error) || argc < 2) {
			error = error.empty () ? "usage: replace <preset> <id> [id...]" : error;
			return false;
		}
		PresetClass *preset = Find_Preset (tokens[1]);
		if (preset == NULL) {
			error = "no preset with name or ID " + tokens[1];
			return false;
		}
		NODE_LIST nodes;
		if (!Collect_Nodes (tokens, 2, nodes, error)) {
			return false;
		}
		NODE_LIST new_nodes;
		{
			EditorAddTrackerClass add_tracker;
			for (int index = 0; index < nodes.Count (); index ++) {
				NodeClass *node = nodes[index];
				CString cerror;
				Matrix3D tm = node->Get_Transform ();
				NodeClass *new_node = EditorCommandsClass::Place_Preset (preset, &tm, cerror);
				if (new_node == NULL) {
					error = (LPCTSTR)cerror;
					return false;
				}
				ObjectNodeClass *old_object = node->As_ObjectNodeClass ();
				ObjectNodeClass *new_object = new_node->As_ObjectNodeClass ();
				if (old_object != NULL && new_object != NULL) {
					new_object->Copy_Scripts (*old_object);
				}
				new_nodes.Add (new_node);
			}
		}
		CString cerror;
		if (!EditorCommandsClass::Delete_Nodes (nodes, cerror)) {
			error = (LPCTSTR)cerror;
			return false;
		}
		::Set_Modified (true);
		JsonWriterClass json;
		json.Begin_Object ();
		Id_List_Json (json, "ids", new_nodes);
		json.String ("note", "the new objects get new IDs; undo twice to go back");
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "select-same") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: select-same <id or preset>" : error;
			return false;
		}
		PresetClass *preset = NULL;
		NodeClass *node = Find_Node (tokens[1]);
		preset = (node != NULL) ? node->Get_Preset () : Find_Preset (tokens[1]);
		if (preset == NULL) {
			error = "no object or preset " + tokens[1];
			return false;
		}
		NODE_LIST nodes;
		for (NodeClass *each = NodeMgrClass::Get_First (preset); each != NULL; each = NodeMgrClass::Get_Next (each, preset)) {
			nodes.Add (each);
		}
		EditorCommandsClass::Select_Nodes (nodes);
		JsonWriterClass json;
		json.Begin_Object ();
		json.String ("preset", preset->Get_Name ());
		Id_List_Json (json, "ids", nodes);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "zone-size") {
		Vector3 size;
		if (!Need_Level (error) || argc < 4 || !Parse_Vector (tokens, 2, size)) {
			error = error.empty () ? "usage: zone-size <id> <size x> <size y> <size z>" : error;
			return false;
		}
		NodeClass *node = Find_Node (tokens[1]);
		bool damage_zone = (node != NULL && node->Get_Type () == NODE_TYPE_DAMAGE_ZONE);
		if (node == NULL || (node->Get_Type () != NODE_TYPE_ZONE && !damage_zone)) {
			error = "no script zone or damage zone with ID or name " + tokens[1];
			return false;
		}
		if (size.X <= 0 || size.Y <= 0 || size.Z <= 0) {
			error = "zone sizes must be above 0";
			return false;
		}
		NODE_LIST undo_nodes;
		undo_nodes.Add (node);
		scene->Get_Undo_Mgr ().Begin_Operation (OPERATION_RESIZE, undo_nodes);
		Box3DClass *box = NULL;
		if (damage_zone) {
			((DamageZoneNodeClass *)node)->Set_Size (size);
			box = ((DamageZoneNodeClass *)node)->Get_Box ();
		} else {
			((ZoneNodeClass *)node)->Set_Size (size);
			box = ((ZoneNodeClass *)node)->Get_Box ();
		}
		::Set_Modified (true);
		JsonWriterClass json;
		json.Begin_Object ();
		json.Unsigned ("id", node->Get_ID ());
		json.Vector ("size", (box != NULL) ? box->Get_Dimensions () : size);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "add-point" || command == "points") {
		bool add = (command == "add-point");
		Vector3 position (0, 0, 0);
		float heading = 0;
		if (!Need_Level (error) || argc < (add ? 4u : 1u) || (add && !Parse_Vector (tokens, 2, position)) ||
			 (add && argc >= 5 && !Parse_Float (tokens[5], heading)))
		{
			error = error.empty () ? (add ? "usage: add-point <building id> <x> <y> <z> [heading]" : "usage: points <building id>") : error;
			return false;
		}
		BuildingNodeClass *building = As_Building (Find_Node (tokens[1]));
		if (building == NULL) {
			error = "no building controller with ID or name " + tokens[1];
			return false;
		}
		if (add) {
			if (!building->Can_Add_Child_Nodes ()) {
				error = "this building takes no points (only refineries, war factories and airstrips do)";
				return false;
			}
			EditorUndoScopeClass undo ("Add point", EditorUndoScopeClass::OBJECTS);
			if (building->Add_Child_Node (Make_Transform (position, heading)) == NULL) {
				error = "the building did not take the point";
				return false;
			}
			building->Update_Lines ();
			::Set_Modified (true);
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Unsigned ("id", building->Get_ID ());
		Points_Json (json, building);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "move-point" || command == "remove-point") {
		bool move = (command == "move-point");
		Vector3 position (0, 0, 0);
		float heading = 0;
		if (!Need_Level (error) || argc < (move ? 5u : 2u) || (move && !Parse_Vector (tokens, 3, position)) ||
			 (move && argc >= 6 && !Parse_Float (tokens[6], heading)))
		{
			error = error.empty () ? (move ? "usage: move-point <building id> <point number, from 0> <x> <y> <z> [heading]" :
														"usage: remove-point <building id> <point number, from 0>") : error;
			return false;
		}
		BuildingNodeClass *building = As_Building (Find_Node (tokens[1]));
		int index = -1;
		if (building == NULL || !Parse_Int (tokens[2], index) || index < 0 || index >= building->Get_Sub_Node_Count ()) {
			error = "no such building or point (see points)";
			return false;
		}
		NodeClass *child = building->Get_Sub_Node (index);
		if (move) {
			NODE_LIST undo_nodes;
			undo_nodes.Add (child);
			scene->Get_Undo_Mgr ().Begin_Operation (OPERATION_MOVE, undo_nodes);
			child->Set_Transform (Make_Transform (position, heading));
			building->Update_Lines ();
		} else {
			EditorUndoScopeClass undo ("Delete point", EditorUndoScopeClass::OBJECTS);
			child->Remove_From_Scene ();
			building->Remove_Child_Node (child);
		}
		::Set_Modified (true);
		JsonWriterClass json;
		json.Begin_Object ();
		json.Unsigned ("id", building->Get_ID ());
		Points_Json (json, building);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}


	if (command == "check-ids" || command == "fix-ids" || command == "remap-unimportant-ids") {
		if (!Need_Level (error)) {
			return false;
		}
		NODE_LIST nodes;
		if (command == "remap-unimportant-ids") {
			NodeMgrClass::Build_Unimportant_ID_Collision_List (nodes);
		} else {
			NodeMgrClass::Build_ID_Collision_List (nodes);
		}
		EditorUndoScopeClass undo ("Change IDs", EditorUndoScopeClass::IDS);
		JsonWriterClass json;
		json.Begin_Object ();
		json.Begin_Array ("collisions");
		for (int index = 0; index < nodes.Count (); index ++) {
			NodeClass *node = nodes[index];
			json.Begin_Object ();
			json.Unsigned ("id", node->Get_ID ());
			json.String ("name", node->Get_Name ());
			if (command != "check-ids") {
				node->Set_ID (NodeMgrClass::Get_Node_ID (node->Get_Type ()));
				json.Unsigned ("new_id", node->Get_ID ());
			}
			json.End_Object ();
		}
		json.End_Array ();
		json.End_Object ();
		if (command != "check-ids" && nodes.Count () > 0) {
			::Set_Modified (true);
		}
		result = json.Get_Text ();
		return true;
	}

	if (command == "remap-ids") {
		NODE_LIST nodes;
		if (!Need_Level (error) || !Collect_Nodes (tokens, 1, nodes, error)) {
			return false;
		}
		EditorUndoScopeClass undo ("Change IDs", EditorUndoScopeClass::IDS);
		JsonWriterClass json;
		json.Begin_Object ();
		json.Begin_Array ("remapped");
		for (int index = 0; index < nodes.Count (); index ++) {
			NodeClass *node = nodes[index];
			json.Begin_Object ();
			json.Unsigned ("old_id", node->Get_ID ());
			node->Set_ID (NodeMgrClass::Get_Node_ID (node->Get_Type ()));
			json.Unsigned ("new_id", node->Get_ID ());
			json.End_Object ();
		}
		json.End_Array ();
		json.End_Object ();
		::Set_Modified (true);
		result = json.Get_Text ();
		return true;
	}

	if (command == "start-id") {
		if (argc >= 1) {
			int start_id = 0;
			if (!Parse_Int (tokens[1], start_id) || start_id < 0) {
				error = "usage: start-id [first ID for new objects]";
				return false;
			}
			theApp.WriteProfileInt (CONFIG_KEY, NODE_ID_START_VALUE, start_id);
			NodeMgrClass::Reset_New_ID ();
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Integer ("start_id", theApp.GetProfileInt (CONFIG_KEY, NODE_ID_START_VALUE, 0));
		json.Unsigned ("max_used_id", NodeMgrClass::Get_Max_Used_ID ());
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}


	if (command == "export-objects" || command == "import-objects") {
		bool export_file = (command == "export-objects");
		if (!Need_Level (error) || argc < 2 || !(Is (tokens[1], "dynamic") || Is (tokens[1], "static"))) {
			error = error.empty () ? "usage: " + command + " dynamic|static <file>" : error;
			return false;
		}
		std::string path = Join (tokens, 2);
		bool dynamic = Is (tokens[1], "dynamic");
		if (!export_file && !File_Exists (path)) {
			error = "the file does not exist: " + path;
			return false;
		}
		if (dynamic) {
			if (export_file) {
				EditorSaveLoadClass::Export_Dynamic_Objects (path.c_str ());
			} else {
				EditorSaveLoadClass::Import_Dynamic_Objects (path.c_str ());
			}
		} else if (export_file) {
			SafeSaveFileClass file_obj (path.c_str ());
			if (!file_obj.Is_Open ()) {
				error = "cannot write " + path;
				return false;
			}
			ChunkSaveClass csave (&file_obj);
			scene->Re_Partition_Static_Lights ();
			scene->Re_Partition_Audio_System ();
			SaveLoadSystemClass::Save (csave, _PhysStaticDataSaveSystem);
			NODE_LIST obj_list;
			NodeMgrClass::Remove_Dynamic_Objects (obj_list);
			SaveLoadSystemClass::Save (csave, _TheNodeMgr);
			NodeMgrClass::Put_Objects_Back (obj_list);
			file_obj.Commit ();
		} else {
			RawFileClass file_obj (path.c_str ());
			if (!file_obj.Open (RawFileClass::READ)) {
				error = "cannot read " + path;
				return false;
			}
			ChunkLoadClass cload (&file_obj);
			EditorUndoScopeClass undo ("Import static objects", EditorUndoScopeClass::OBJECTS | EditorUndoScopeClass::IDS | EditorUndoScopeClass::SETTINGS | EditorUndoScopeClass::STATIC_DATA);
			NODE_LIST obj_list;
			NodeMgrClass::Remove_Static_Objects (obj_list);
			for (int index = 0; index < obj_list.Count (); index ++) {
				NodeClass *node = obj_list[index];
				node->Remove_From_Scene ();
				MEMBER_RELEASE (node);
			}
			EditorSaveLoadClass::Set_Loaded_Vis_Valid (true);
			SaveLoadSystemClass::Load (cload);
			file_obj.Close ();
			scene->Re_Partition_Static_Lights ();
			scene->Re_Partition_Audio_System ();
			if (EditorSaveLoadClass::Is_Loaded_Vis_Valid ()) {
				scene->Validate_Vis ();
			}
			for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
				if (node->Is_Static ()) {
					node->Set_ID (NodeMgrClass::Get_Node_ID (node->Get_Type ()));
					NodeMgrClass::Setup_Node_Identity (*node);
				}
			}
		}
		if (export_file) {
			return Wrote_File (path, error);
		}
		::Set_Modified (true);
		result = "true";
		return true;
	}

	if (command == "export-tiles") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: export-tiles <file.txt>" : error;
			return false;
		}
		std::string path = Join (tokens, 1);
		TextFileClass text_file (path.c_str ());
		if (!text_file.Open (FileClass::WRITE)) {
			error = "cannot write " + path;
			return false;
		}
		int count = 0;
		for (NodeClass *node = NodeMgrClass::Get_First (NODE_TYPE_TILE); node != NULL; node = NodeMgrClass::Get_Next (node, NODE_TYPE_TILE)) {
			PresetClass *preset = node->Get_Preset ();
			StringClass line;
			const Vector3 &pos = node->Get_Transform ().Get_Translation ();
			line.Format ("%s\t%u\t%.3f\t%.3f\t%.3f", (preset != NULL) ? preset->Get_Name () : "", node->Get_ID (), pos.X, pos.Y, pos.Z);
			text_file.Write_Line (line);
			count ++;
		}
		text_file.Close ();
		char text[64];
		::sprintf (text, "{\"tiles\": %d}", count);
		result = text;
		return Wrote_File (path, error);
	}


	if (command == "presets-export" || command == "presets-import") {
		bool export_file = (command == "presets-export");
		if (argc < (export_file ? 2u : 1u)) {
			error = export_file ? "usage: presets-export <preset or class of presets> <file.txt>" : "usage: presets-import <file.txt>";
			return false;
		}
		std::string path = Join (tokens, export_file ? 2 : 1);
		if (export_file) {
			PresetClass *preset = Find_Preset (tokens[1]);
			uint32 class_id = (preset != NULL) ? preset->Get_Class_ID () : 0;
			if (class_id == 0) {
				int number = 0;
				if (Parse_Int (tokens[1], number)) {
					class_id = (uint32)number;
				}
			}
			if (class_id == 0 || DefinitionFactoryMgrClass::Find_Factory (class_id) == NULL) {
				error = "give a preset (its class is exported) or a class ID";
				return false;
			}
			PresetExportClass::Export (class_id, path.c_str ());
			return Wrote_File (path, error);
		}
		if (!File_Exists (path)) {
			error = "the file does not exist: " + path;
			return false;
		}
		PresetExportClass::Import (path.c_str ());
		result = "true";
		return true;
	}


	if (command == "level-settings") {
		if (!Need_Level (error)) {
			return false;
		}
		EditorUndoScopeClass undo ("Level settings", EditorUndoScopeClass::SETTINGS);
		for (size_t index = 1; index < tokens.size (); ) {
			std::string key = Lower (tokens[index]);
			size_t left = tokens.size () - index - 1;
			if ((key == "start_script" || key == "respawn_script") && left >= 1) {
				std::string name = Is (tokens[index + 1], "none") ? "" : tokens[index + 1];
				if (key == "start_script") {
					CombatManager::Set_Start_Script (name.c_str ());
				} else {
					CombatManager::Set_Respawn_Script (name.c_str ());
				}
				index += 2;
			} else if (key == "map_title" && left >= 1) {
				int string_id = 0;
				if (!Parse_Int (tokens[index + 1], string_id)) {
					TDBObjClass *object = TranslateDBClass::Find_Object (tokens[index + 1].c_str ());
					if (object == NULL) {
						error = "no string with ID or name " + tokens[index + 1];
						return false;
					}
					string_id = object->Get_ID ();
				}
				MapMgrClass::Set_Map_Title (string_id);
				index += 2;
			} else if (key == "map_texture" && left >= 1) {
				MapMgrClass::Set_Map_Texture (Is (tokens[index + 1], "none") ? "" : tokens[index + 1].c_str ());
				index += 2;
			} else if ((key == "map_scale" || key == "map_center") && left >= 2) {
				Vector2 value;
				if (!Parse_Float (tokens[index + 1], value.X) || !Parse_Float (tokens[index + 2], value.Y)) {
					error = key + " needs two numbers";
					return false;
				}
				if (key == "map_scale") {
					MapMgrClass::Set_Map_Scale (value);
				} else {
					MapMgrClass::Set_Map_Center (value);
				}
				index += 3;
			} else if (key == "vtol" && left >= 1) {
				bool on = false;
				if (!Parse_Bool (tokens[index + 1], on)) {
					error = "vtol needs on or off";
					return false;
				}
				MapMgrClass::Enable_VTOL_Vehicles (on);
				index += 2;
			} else {
				error = "unknown or incomplete setting " + tokens[index] +
						  " (use start_script, respawn_script, map_title, map_texture, map_scale x y, map_center x y, vtol on|off)";
				return false;
			}
			::Set_Modified (true);
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.String ("start_script", CombatManager::Get_Start_Script ());
		json.String ("respawn_script", CombatManager::Get_Respawn_Script ());
		json.Integer ("map_title", MapMgrClass::Get_Map_Title ());
		TDBObjClass *title = TranslateDBClass::Find_Object ((uint32)MapMgrClass::Get_Map_Title ());
		json.String ("map_title_name", (title != NULL) ? (const char *)title->Get_ID_Desc () : "");
		StringClass texture;
		MapMgrClass::Get_Map_Texture_Filename (texture);
		json.String ("map_texture", texture);
		json.Number ("map_scale_x", MapMgrClass::Get_Map_Scale ().X);
		json.Number ("map_scale_y", MapMgrClass::Get_Map_Scale ().Y);
		json.Number ("map_center_x", MapMgrClass::Get_Map_Center ().X);
		json.Number ("map_center_y", MapMgrClass::Get_Map_Center ().Y);
		json.Bool ("vtol", MapMgrClass::Are_VTOL_Vehicles_Enabled ());
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}


	if (command == "background") {
		if (!Need_Level (error)) {
			return false;
		}
		EditorUndoScopeClass undo ("Background settings", EditorUndoScopeClass::SETTINGS);
		for (size_t index = 1; index < tokens.size (); ) {
			std::string key = Lower (tokens[index]);
			size_t left = tokens.size () - index - 1;
			std::vector<float> numbers;
			for (size_t next = index + 1; next < tokens.size (); next ++) {
				float number = 0;
				if (!Parse_Float (tokens[next], number)) {
					break;
				}
				numbers.push_back (number);
			}

			if (key == "music" && left >= 1) {
				scene->Set_Background_Music (Is (tokens[index + 1], "none") ? "" : tokens[index + 1].c_str ());
				index += 2;
			} else if (key == "time" && left >= 1) {
				int hours = 0, minutes = 0;
				if (::sscanf (tokens[index + 1].c_str (), "%d:%d", &hours, &minutes) < 1 || hours < 0 || hours > 23 || minutes < 0 || minutes > 59) {
					error = "time needs hh:mm";
					return false;
				}
				BackgroundMgrClass::Set_Time_Of_Day (hours, minutes);
				index += 2;
			} else if (key == "light" && left >= 1 && (Is (tokens[index + 1], "sun") || Is (tokens[index + 1], "moon"))) {
				BackgroundMgrClass::Set_Light_Source_Type (Is (tokens[index + 1], "sun") ? BackgroundMgrClass::LIGHT_SOURCE_TYPE_SUN : BackgroundMgrClass::LIGHT_SOURCE_TYPE_MOON);
				index += 2;
			} else if (key == "moon" && left >= 1 && (Is (tokens[index + 1], "full") || Is (tokens[index + 1], "part"))) {
				BackgroundMgrClass::Set_Moon_Type (Is (tokens[index + 1], "full") ? SkyClass::MOON_TYPE_FULL : SkyClass::MOON_TYPE_PART);
				index += 2;
			} else if (key == "clouds" && numbers.size () >= 2) {
				BackgroundMgrClass::Set_Clouds (numbers[0], numbers[1]);
				index += 3;
			} else if (key == "fog" && left >= 1 && !Is (tokens[index + 1], "range")) {
				bool on = false;
				if (!Parse_Bool (tokens[index + 1], on)) {
					error = "fog needs on or off";
					return false;
				}
				WeatherMgrClass::Set_Fog_Enable (on);
				index += 2;
			} else if (key == "fog_range" && numbers.size () >= 2) {
				WeatherMgrClass::Set_Fog_Range (numbers[0], numbers[1]);
				index += 3;
			} else if (key == "fog_color" && numbers.size () >= 3) {
				scene->Set_Fog_Color (Vector3 (numbers[0], numbers[1], numbers[2]));
				index += 4;
			} else if (key == "wind" && numbers.size () >= 3) {
				WeatherMgrClass::Set_Wind (numbers[0], numbers[1], numbers[2]);
				index += 4;
			} else if (key == "precipitation" && left >= 1) {
				std::string kind = Lower (tokens[index + 1]);
				float density = 0;
				if (kind != "none" && (left < 2 || !Parse_Float (tokens[index + 2], density))) {
					error = "precipitation needs none, or rain|snow|ash and a density";
					return false;
				}
				WeatherMgrClass::Set_Precipitation (WeatherMgrClass::PRECIPITATION_RAIN, kind == "rain" ? density : 0.0F);
				WeatherMgrClass::Set_Precipitation (WeatherMgrClass::PRECIPITATION_SNOW, kind == "snow" ? density : 0.0F);
				WeatherMgrClass::Set_Precipitation (WeatherMgrClass::PRECIPITATION_ASH, kind == "ash" ? density : 0.0F);
				index += (kind == "none") ? 2 : 3;
			} else if (key == "lightning" && left >= 1) {
				std::string kind = Lower (tokens[index + 1]);
				std::vector<float> values;
				for (size_t next = index + 2; next < tokens.size () && values.size () < 5; next ++) {
					float number = 0;
					if (!Parse_Float (tokens[next], number)) {
						break;
					}
					values.push_back (number);
				}
				if (kind == "none") {
					BackgroundMgrClass::Set_Lightning_Intensity (0.0F);
					BackgroundMgrClass::Set_War_Blitz (0.0F);
					index += 2;
				} else if ((kind == "lightning" || kind == "war_blitz") && values.size () == 5) {
					if (kind == "lightning") {
						BackgroundMgrClass::Set_Lightning (values[0], values[1], values[2], values[3], values[4]);
						BackgroundMgrClass::Set_War_Blitz (0.0F);
					} else {
						BackgroundMgrClass::Set_Lightning_Intensity (0.0F);
						BackgroundMgrClass::Set_War_Blitz (values[0], values[1], values[2], values[3], values[4]);
					}
					index += 7;
				} else {
					error = "lightning needs none, or lightning|war_blitz with intensity, start distance, end distance, heading and distribution";
					return false;
				}
			} else {
				error = "unknown or incomplete setting " + tokens[index] + " (use music, time hh:mm, light sun|moon, moon full|part, "
						  "clouds cover gloom, fog on|off, fog_range start end, fog_color r g b, wind heading speed variability, "
						  "precipitation none|rain|snow|ash [density], lightning none|lightning|war_blitz ...)";
				return false;
			}
			::Set_Modified (true);
		}

		CameraClass *camera = (::Get_Camera_Mgr () != NULL) ? ::Get_Camera_Mgr ()->Get_Camera () : NULL;
		if (argc > 0 && camera != NULL) {
			BackgroundMgrClass::Update (PhysicsSceneClass::Get_Instance (), camera);
			WeatherMgrClass::Update (PhysicsSceneClass::Get_Instance (), camera);
		}

		JsonWriterClass json;
		json.Begin_Object ();
		json.String ("music", scene->Get_Background_Music_Filename ());
		unsigned hours = 0, minutes = 0;
		BackgroundMgrClass::Get_Time_Of_Day (hours, minutes);
		char time_text[16];
		::sprintf (time_text, "%02u:%02u", hours, minutes);
		json.String ("time", time_text);
		json.String ("light", BackgroundMgrClass::Get_Light_Source_Type () == BackgroundMgrClass::LIGHT_SOURCE_TYPE_SUN ? "sun" : "moon");
		json.String ("moon", BackgroundMgrClass::Get_Moon_Type () == SkyClass::MOON_TYPE_FULL ? "full" : "part");
		float cover = 0, gloom = 0;
		BackgroundMgrClass::Get_Clouds (cover, gloom);
		json.Number ("cloud_cover", cover);
		json.Number ("cloud_gloominess", gloom);
		json.Bool ("fog", WeatherMgrClass::Get_Fog_Enable ());
		float fog_start = 0, fog_end = 0;
		WeatherMgrClass::Get_Fog_Range (fog_start, fog_end);
		json.Number ("fog_start", fog_start);
		json.Number ("fog_end", fog_end);
		json.Vector ("fog_color", scene->Get_Fog_Color ());
		float heading = 0, speed = 0, variability = 0;
		WeatherMgrClass::Get_Wind (heading, speed, variability);
		json.Number ("wind_heading", heading);
		json.Number ("wind_speed", speed);
		json.Number ("wind_variability", variability);
		float rain = 0, snow = 0, ash = 0;
		WeatherMgrClass::Get_Precipitation (WeatherMgrClass::PRECIPITATION_RAIN, rain);
		WeatherMgrClass::Get_Precipitation (WeatherMgrClass::PRECIPITATION_SNOW, snow);
		WeatherMgrClass::Get_Precipitation (WeatherMgrClass::PRECIPITATION_ASH, ash);
		json.Number ("rain", rain);
		json.Number ("snow", snow);
		json.Number ("ash", ash);
		float values[5];
		BackgroundMgrClass::Get_Lightning (values[0], values[1], values[2], values[3], values[4]);
		json.Number ("lightning_intensity", values[0]);
		BackgroundMgrClass::Get_War_Blitz (values[0], values[1], values[2], values[3], values[4]);
		json.Number ("war_blitz_intensity", values[0]);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}


	if (command == "sunlight") {
		if (!Need_Level (error)) {
			return false;
		}
		LightClass *sun = scene->Get_Sun_Light ();
		float yaw = 0, pitch = 0;
		scene->Get_Sun_Light_Orientation (&yaw, &pitch);
		EditorUndoScopeClass undo ("Sunlight", EditorUndoScopeClass::SETTINGS);
		for (size_t index = 1; index < tokens.size (); ) {
			std::string key = Lower (tokens[index]);
			size_t left = tokens.size () - index - 1;
			float a = 0, b = 0, c = 0;
			if ((key == "on" || key == "off")) {
				scene->Enable_Sun_Light (key == "on");
				index += 1;
			} else if (key == "yaw" && left >= 1 && Parse_Float (tokens[index + 1], a)) {
				yaw = DEG_TO_RADF (a);
				scene->Set_Sun_Light_Orientation (yaw, pitch);
				index += 2;
			} else if (key == "pitch" && left >= 1 && Parse_Float (tokens[index + 1], a)) {
				pitch = DEG_TO_RADF (a);
				scene->Set_Sun_Light_Orientation (yaw, pitch);
				index += 2;
			} else if (key == "intensity" && left >= 1 && Parse_Float (tokens[index + 1], a) && sun != NULL) {
				sun->Set_Intensity (a);
				index += 2;
			} else if (key == "color" && left >= 3 && Parse_Float (tokens[index + 1], a) && Parse_Float (tokens[index + 2], b) &&
						  Parse_Float (tokens[index + 3], c) && sun != NULL)
			{
				sun->Set_Diffuse (Vector3 (a, b, c));
				index += 4;
			} else {
				error = "unknown or incomplete setting " + tokens[index] + " (use on|off, yaw degrees, pitch degrees, intensity n, color r g b)";
				return false;
			}
			::Set_Modified (true);
		}
		if (argc > 0) {
			scene->Update_Lighting ();
		}
		scene->Get_Sun_Light_Orientation (&yaw, &pitch);
		JsonWriterClass json;
		json.Begin_Object ();
		json.Bool ("on", scene->Is_Sun_Light_Enabled ());
		json.Number ("yaw", RAD_TO_DEGF (yaw));
		json.Number ("pitch", RAD_TO_DEGF (pitch));
		if (sun != NULL) {
			Vector3 color;
			sun->Get_Diffuse (&color);
			json.Number ("intensity", sun->Get_Intensity ());
			json.Vector ("color", color);
		}
		json.Vector ("ambient", scene->Get_Ambient_Light ());
		json.Bool ("building_power", scene->Is_Building_Power_Enabled ());
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "ambient") {
		Vector3 color;
		if (!Need_Level (error) || (argc > 0 && !Parse_Vector (tokens, 1, color))) {
			error = error.empty () ? "usage: ambient [r g b]  (0 to 1)" : error;
			return false;
		}
		if (argc > 0) {
			EditorUndoScopeClass undo ("Ambient light", EditorUndoScopeClass::SETTINGS);
			scene->Set_Ambient_Light (color);
			scene->Update_Lighting ();
			::Set_Modified (true);
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Vector ("ambient", scene->Get_Ambient_Light ());
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "building-power") {
		bool on = false;
		if (!Need_Level (error) || (argc > 0 && !Parse_Bool (tokens[1], on))) {
			error = error.empty () ? "usage: building-power [on|off]" : error;
			return false;
		}
		if (argc > 0) {
			scene->Enable_Building_Power (on);
		}
		result = scene->Is_Building_Power_Enabled () ? "true" : "false";
		return true;
	}

	if (command == "light-solve-hash") {
		if (!Need_Level (error)) {
			return false;
		}
		unsigned int hash = 2166136261u;
		int meshes = 0;
		int vertices = 0;
		RefPhysListIterator iterator = PhysicsSceneClass::Get_Instance ()->Get_Static_Object_Iterator ();
		for (iterator.First (); !iterator.Is_Done (); iterator.Next ()) {
			Hash_Light_Solve (iterator.Peek_Obj ()->Peek_Model (), hash, meshes, vertices);
		}
		char text[160];
		::sprintf (text, "hash=%08X meshes=%d vertices=%d last_solve_ms=%.0f", hash, meshes, vertices, _LastLightSolveMs);
		result = text;
		return true;
	}

	if (command == "light-solve") {
		if (!Need_Level (error)) {
			return false;
		}
		LightSolveContextClass context;
		context.Enable_Occlusion (false);
		context.Enable_Filtering (false);
		for (size_t index = 1; index < tokens.size (); index ++) {
			if (Is (tokens[index], "occlusion")) {
				context.Enable_Occlusion (true);
			} else if (Is (tokens[index], "filtering")) {
				context.Enable_Filtering (true);
			} else {
				error = "usage: light-solve [occlusion] [filtering]";
				return false;
			}
		}
		EditorJobsClass::Progress ("light solve", -1);
		DWORD solve_start = ::GetTickCount ();
		LightSolveClass::Generate_Static_Light_Solve (context);
		_LastLightSolveMs = (double)(::GetTickCount () - solve_start);
		scene->Update_Lighting ();
		::Set_Modified (true);
		result = "true";
		return true;
	}

	if (command == "export-lights" || command == "import-lights" || command == "import-sunlight") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: " + command + " <file.wlt>" : error;
			return false;
		}
		std::string path = Join (tokens, 1);
		if (command == "export-lights") {

			RawFileClass file (path.c_str ());
			if (!file.Create () || !file.Open (RawFileClass::WRITE)) {
				error = "cannot write " + path;
				return false;
			}
			int count = 0;
			ChunkSaveClass csave (&file);
			csave.Begin_Chunk (W3D_CHUNK_LIGHTSCAPE);
			for (NodeClass *node = NodeMgrClass::Get_First (NODE_TYPE_LIGHT); node != NULL; node = NodeMgrClass::Get_Next (node, NODE_TYPE_LIGHT)) {
				LightClass *light = ((LightNodeClass *)node)->Peek_Light ();
				if (light == NULL) {
					continue;
				}
				csave.Begin_Chunk (W3D_CHUNK_LIGHTSCAPE_LIGHT);
				light->Save_W3D (csave);
				csave.Begin_Chunk (W3D_CHUNK_LIGHT_TRANSFORM);
				Matrix3D tm = light->Get_Transform ();
				W3dLightTransformStruct w3d_tm = {	tm[0][0], tm[0][1], tm[0][2], tm[0][3],
																tm[1][0], tm[1][1], tm[1][2], tm[1][3],
																tm[2][0], tm[2][1], tm[2][2], tm[2][3] };
				csave.Write (&w3d_tm, sizeof (w3d_tm));
				csave.End_Chunk ();
				csave.End_Chunk ();
				count ++;
			}
			csave.End_Chunk ();
			file.Close ();
			char text[64];
			::sprintf (text, "{\"lights\": %d}", count);
			result = text;
			return Wrote_File (path, error);
		}
		if (!File_Exists (path)) {
			error = "the file does not exist: " + path;
			return false;
		}
		if (command == "import-sunlight") {
			scene->Import_Sunlight (path.c_str ());
		} else {
			DynamicVectorClass<StringClass> files;
			files.Add (path.c_str ());
			EditorUndoScopeClass undo ("Import lights", EditorUndoScopeClass::OBJECTS);
			scene->Import_Lights (files);
		}
		::Set_Modified (true);
		result = "true";
		return true;
	}


	if (command == "vis-hash") {
		if (!Need_Level (error)) {
			return false;
		}
		int tables = 0;
		int bits = 0;
		unsigned int hash = scene->Hash_Vis_State (&tables, &bits);
		char text[160];
		::sprintf (text, "{\"hash\":\"%08X\",\"tables\":%d,\"true_bits\":%d,\"vis_points\":%d}", hash, tables, bits, ::Get_Scene_Editor ()->Get_Total_Vis_Points ());
		result = text;
		return true;
	}

	if (command == "vis-discard") {
		if (!Need_Level (error)) {
			return false;
		}
		scene->Reset_Vis (true);
		::Set_Modified (true);
		result = "true";
		return true;
	}

	if (command == "vis-optimize") {
		if (!Need_Level (error)) {
			return false;
		}
		VisOptProgressClass stats;
		EditorJobsClass::Progress ("vis optimize", -1);
		scene->Optimize_Visibility_Data (stats);
		scene->Reset_Dynamic_Object_Visibility_Status ();
		::Set_Modified (true);
		JsonWriterClass json;
		json.Begin_Object ();
		json.Integer ("initial_bits", stats.Get_Initial_Bit_Count ());
		json.Integer ("final_bits", stats.Get_Final_Bit_Count ());
		json.Integer ("initial_sectors", stats.Get_Initial_Sector_Count ());
		json.Integer ("final_sectors", stats.Get_Final_Sector_Count ());
		json.Integer ("initial_objects", stats.Get_Initial_Object_Count ());
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "vis-stats") {
		if (!Need_Level (error)) {
			return false;
		}
		int limit = 30;
		if (argc >= 1 && (!Parse_Int (tokens[1], limit) || limit < 0)) {
			error = "usage: vis-stats [how many of the heaviest sectors to list, default 30]";
			return false;
		}
		DynamicVectorClass<VisSectorStatsClass> stats;
		PhysicsSceneClass::Get_Instance ()->Generate_Vis_Statistics_Report (stats);
		std::vector<int> order;
		for (int index = 0; index < stats.Count (); index ++) {
			order.push_back (index);
		}
		for (size_t i = 1; i < order.size (); i ++) {
			for (size_t j = i; j > 0 && stats[order[j]].Get_Polygon_Count () > stats[order[j - 1]].Get_Polygon_Count (); j --) {
				std::swap (order[j], order[j - 1]);
			}
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Integer ("sectors", stats.Count ());
		json.Begin_Array ("heaviest");
		for (int index = 0; index < (int)order.size () && index < limit; index ++) {
			VisSectorStatsClass &sector = stats[order[index]];
			json.Begin_Object ();
			json.String ("name", sector.Get_Name () != NULL ? sector.Get_Name () : "");
			json.Integer ("vis_id", sector.Get_Vis_Id ());
			json.Integer ("polygons", sector.Get_Polygon_Count ());
			json.Integer ("textures", sector.Get_Texture_Count ());
			json.Integer ("texture_kb", sector.Get_Texture_Bytes () / 1024);
			json.Vector ("position", sector.Get_Position ());
			json.End_Object ();
		}
		json.End_Array ();
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "collision-ray") {
		Vector3 start, end;
		if (!Need_Level (error) || argc != 7 || !Parse_Vector (tokens, 1, start) || !Parse_Vector (tokens, 4, end) ||
			(!Is (tokens[7], "vehicle") && !Is (tokens[7], "infantry"))) {
			error = error.empty () ? "usage: collision-ray <start x y z> <end x y z> <vehicle|infantry>" : error;
			return false;
		}
		int type = COLLISION_TYPE_PHYSICAL | (Is (tokens[7], "vehicle") ? COLLISION_TYPE_VEHICLE : 0);
		CastResultStruct hit;
		LineSegClass ray (start, end);
		PhysRayCollisionTestClass test (ray, &hit, GAME_COLLISION_GROUP, type);
		test.CheckDynamicObjs = false;
		scene->Cast_Ray (test);
		RenderObjClass *model = (test.CollidedPhysObj != NULL) ? test.CollidedPhysObj->Peek_Model () : NULL;
		JsonWriterClass json;
		json.Begin_Object ();
		json.Bool ("hit", hit.Fraction < 1.0F);
		json.Bool ("start_bad", hit.StartBad);
		json.Number ("fraction", hit.Fraction);
		json.String ("model", model != NULL ? model->Get_Name () : "");
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "vis-force-model" || command == "vis-check-model") {
		if (!Need_Level (error) || argc != 1 || tokens[1].empty ()) {
			error = error.empty () ? ("usage: " + command + " <model name prefix>") : error;
			return false;
		}
		std::vector<int> ids;
		RefPhysListIterator iterator = scene->Get_Static_Object_Iterator ();
		for (iterator.First (); !iterator.Is_Done (); iterator.Next ()) {
			PhysClass *object = iterator.Peek_Obj ();
			RenderObjClass *model = object->Peek_Model ();
			if (model != NULL && ::_strnicmp (model->Get_Name (), tokens[1].c_str (), tokens[1].length ()) == 0) {
				int id = object->Get_Vis_Object_ID ();
				if (id > 0 && id < scene->Get_Vis_Table_Size ()) ids.push_back (id);
			}
		}
		if (ids.empty ()) {
			error = "no static visibility objects matched that prefix";
			return false;
		}
		if (command == "vis-force-model") {
			if (scene->Force_Vis_Object_IDs (&ids[0], (int)ids.size ()) == 0) { error = "no visibility tables exist"; return false; }
			::Set_Modified (true);
		}
		int sectors = 0;
		int missing = 0;
		for (int sector = 0; sector < scene->Get_Vis_Table_Count (); sector ++) {
			VisTableClass *table = scene->Get_Vis_Table (sector);
			if (table == NULL) continue;
			sectors ++;
			for (size_t index = 0; index < ids.size (); index ++) {
				if (!table->Get_Bit (ids[index])) missing ++;
			}
			table->Release_Ref ();
		}
		if (sectors == 0) { error = "no visibility tables exist"; return false; }
		char result_text[160];
		::sprintf (result_text, "{\"objects\":%d,\"sectors\":%d,\"missing_bits\":%d}", (int)ids.size (), sectors, missing);
		result = result_text;
		return true;
	}

	if (command == "vis-point") {
		Vector3 position;
		Vector3 target;
		if (!Need_Level (error) || argc < 6 || !Parse_Vector (tokens, 1, position) || !Parse_Vector (tokens, 4, target)) {
			error = error.empty () ? "usage: vis-point <camera x y z> <look-at x y z>  (records a manual VIS sample there)" : error;
			return false;
		}
		Matrix3D tm (1);
		tm.Look_At (position, target, 0);
		scene->Record_Vis_Info (tm, position);
		::Set_Modified (true);
		result = "true";
		return true;
	}

	if (command == "import-vis") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: import-vis <file.vis> [more .vis files from a VIS farm, merged]" : error;
			return false;
		}
		int loaded = 0;
		int rejected = 0;
		for (size_t index = 1; index < tokens.size (); index ++) {
			RawFileClass file_obj (tokens[index].c_str ());
			if (!file_obj.Open (RawFileClass::READ)) {
				error = "cannot read " + tokens[index];
				return false;
			}
			ChunkLoadClass chunk_load (&file_obj);
			if (loaded == 0) {
				scene->Import_Vis_Data (chunk_load);
				loaded ++;
			} else if (scene->Merge_Vis_Data (chunk_load)) {
				loaded ++;
			} else {
				rejected ++;
			}
			file_obj.Close ();
		}
		::Set_Modified (true);
		char text[96];
		::sprintf (text, "{\"loaded\": %d, \"rejected\": %d}", loaded, rejected);
		result = text;
		return true;
	}

	if (command == "repartition") {
		if (!Need_Level (error)) {
			return false;
		}
		scene->Re_Partition_Static_Objects ();
		scene->Re_Partition_Static_Lights ();
		scene->Re_Partition_Audio_System ();
		::Set_Modified (true);
		result = "true";
		return true;
	}

	if (command == "verify-culling") {
		if (!Need_Level (error)) {
			return false;
		}
		StringClass errors;
		bool ok = scene->Verify_Culling_Systems (errors);
		JsonWriterClass json;
		json.Begin_Object ();
		json.Bool ("ok", ok);
		json.String ("errors", ok ? "" : (const char *)errors);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "build-dynamic-culling") {
		if (!Need_Level (error)) {
			return false;
		}
		PathfindSectorBuilderClass builder;
		builder.Initialize ();
		int starts = 0;
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			if (node->Get_Type () == NODE_TYPE_PATHFIND_START) {
				builder.Add_Start_Point (node->Get_Transform ().Get_Translation ());
				starts ++;
			}
		}
		if (starts == 0) {
			builder.Shutdown ();
			error = "place a pathfind start point first";
			return false;
		}
		builder.Generate_Sectors ();
		builder.Compress_Sectors_For_Dyna_Culling ();
		builder.Shutdown ();
		scene->Reset_Dynamic_Object_Visibility_Status ();
		::Set_Modified (true);
		result = "true";
		return true;
	}


	if (command == "flight-data") {
		if (!Need_Level (error)) {
			return false;
		}
		EditorJobsClass::Progress ("flight data", -1);
		HeightDBClass::Generate ();
		::Set_Modified (true);
		result = "true";
		return true;
	}

	if (command == "pathfind-discard") {
		if (!Need_Level (error)) {
			return false;
		}
		PathfindClass::Get_Instance ()->Reset_Sectors ();
		PathfindClass::Get_Instance ()->Reset_Portals ();
		::Set_Modified (true);
		result = "true";
		return true;
	}

	if (command == "import-pathfind") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: import-pathfind <file.pth>" : error;
			return false;
		}
		std::string path = Join (tokens, 1);
		if (!File_Exists (path)) {
			error = "the file does not exist: " + path;
			return false;
		}
		PathfindImportExportSaveLoadClass::Import_Pathfind (path.c_str ());
		::Set_Modified (true);
		result = "true";
		return true;
	}

	if (command == "path-test") {
		Vector3 start;
		Vector3 end;
		if (!Need_Level (error) || argc < 6 || !Parse_Vector (tokens, 1, start) || !Parse_Vector (tokens, 4, end) ||
			 (argc >= 7 && !(Is (tokens[7], "human") || Is (tokens[7], "vehicle"))))
		{
			error = error.empty () ? "usage: path-test <from x y z> <to x y z> [human|vehicle]" : error;
			return false;
		}
		if (!Has_Pathfind_Data ()) {
			error = "there is no pathfind data (run pathfind first)";
			return false;
		}
		float length = 0;
		std::string state;
		bool solved = Test_Path (start, end, argc >= 7 && Is (tokens[7], "vehicle"), length, state);
		JsonWriterClass json;
		json.Begin_Object ();
		json.Bool ("solved", solved);
		json.String ("state", state.c_str ());
		json.Number ("length", length);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}


	if (command == "strings") {
		std::string filter = Lower (Join (tokens, 1));
		int limit = 200;
		JsonWriterClass json;
		json.Begin_Object ();
		json.Begin_Array ("categories");
		for (int index = 0; index < TranslateDBClass::Get_Category_Count (); index ++) {
			TDBCategoryClass *category = TranslateDBClass::Get_Category (index);
			if (category != NULL) {
				json.Begin_Object ();
				json.Unsigned ("id", category->Get_ID ());
				json.String ("name", category->Get_Name ());
				json.End_Object ();
			}
		}
		json.End_Array ();
		int count = 0;
		int matched = 0;
		json.Begin_Array ("strings");
		for (int index = 0; index < TranslateDBClass::Get_Object_Count (); index ++) {
			TDBObjClass *object = TranslateDBClass::Get_Object (index);
			if (object == NULL) {
				continue;
			}
			count ++;
			std::string name = object->Get_ID_Desc ();
			std::string english = object->Get_English_String ();
			if (!filter.empty () && Lower (name).find (filter) == std::string::npos && Lower (english).find (filter) == std::string::npos) {
				continue;
			}
			matched ++;
			if (matched > limit) {
				continue;
			}
			TDBCategoryClass *category = TranslateDBClass::Find_Category (object->Get_Category_ID ());
			json.Begin_Object ();
			json.Unsigned ("id", object->Get_ID ());
			json.String ("name", name.c_str ());
			json.String ("english", english.c_str ());
			json.String ("category", (category != NULL) ? (const char *)category->Get_Name () : "");
			json.End_Object ();
		}
		json.End_Array ();
		json.Integer ("total", count);
		json.Integer ("matched", matched);
		json.Bool ("truncated", matched > limit);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "string-set" || command == "string-add" || command == "string-delete" || command == "string-category") {
		if (argc < 1 || (command != "string-delete" && command != "string-category" && argc < 2)) {
			error = (command == "string-add") ? "usage: string-add <name> <category or -> <english text>" :
					  (command == "string-set") ? "usage: string-set <name or id> <english text>" :
					  (command == "string-category") ? "usage: string-category <new category name>" : "usage: string-delete <name or id>";
			return false;
		}
		if (!StringsMgrClass::Check_Out ()) {
			error = "could not check out the strings database";
			return false;
		}
		JsonWriterClass json;
		if (command == "string-category") {
			std::string name = Join (tokens, 1);
			TDBCategoryClass *category = TranslateDBClass::Find_Category (name.c_str ());
			if (category == NULL) {
				category = TranslateDBClass::Add_Category (name.c_str ());
			}
			json.Begin_Object ();
			json.Unsigned ("id", category->Get_ID ());
			json.String ("name", category->Get_Name ());
			json.End_Object ();
		} else if (command == "string-add") {
			if (argc < 3) {
				StringsMgrClass::Undo_Check_Out ();
				error = "usage: string-add <name> <category or -> <english text>";
				return false;
			}
			if (TranslateDBClass::Find_Object (tokens[1].c_str ()) != NULL) {
				StringsMgrClass::Undo_Check_Out ();
				error = "there is already a string called " + tokens[1];
				return false;
			}
			uint32 category_id = 0;
			if (tokens[2] != "-") {
				TDBCategoryClass *category = TranslateDBClass::Find_Category (tokens[2].c_str ());
				if (category == NULL) {
					StringsMgrClass::Undo_Check_Out ();
					error = "no string category " + tokens[2] + " (string-category makes one)";
					return false;
				}
				category_id = category->Get_ID ();
			}
			TDBObjClass *object = new TDBObjClass;
			object->Set_ID_Desc (tokens[1].c_str ());
			object->Set_English_String (Join (tokens, 3).c_str ());
			object->Set_String (TranslateDBClass::Get_Current_Language (), Widen (Join (tokens, 3)));
			object->Set_Category_ID (category_id);
			TranslateDBClass::Add_Object (object);
			json.Begin_Object ();
			json.Unsigned ("id", object->Get_ID ());
			json.String ("name", object->Get_ID_Desc ());
			json.End_Object ();
		} else {
			TDBObjClass *object = NULL;
			int number = 0;
			object = Parse_Int (tokens[1], number) ? TranslateDBClass::Find_Object ((uint32)number) : TranslateDBClass::Find_Object (tokens[1].c_str ());
			if (object == NULL) {
				StringsMgrClass::Undo_Check_Out ();
				error = "no string with name or ID " + tokens[1];
				return false;
			}
			json.Begin_Object ();
			json.Unsigned ("id", object->Get_ID ());
			json.String ("name", object->Get_ID_Desc ());
			if (command == "string-set") {
				std::string text = Join (tokens, 2);
				object->Set_English_String (text.c_str ());
				object->Set_String (TranslateDBClass::Get_Current_Language (), Widen (text));
				json.String ("english", text.c_str ());
			} else {
				int found = -1;
				for (int index = 0; index < TranslateDBClass::Get_Object_Count (); index ++) {
					if (TranslateDBClass::Get_Object (index) == object) {
						found = index;
						break;
					}
				}
				json.Bool ("deleted", found >= 0 && TranslateDBClass::Remove_Object (found));
			}
			json.End_Object ();
		}
		StringsMgrClass::Save_Translation_Database ();
		StringsMgrClass::Check_In ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "export-string-ids" || command == "import-string-ids") {
		if (argc < 1) {
			error = "usage: " + command + " <string_ids.h>";
			return false;
		}
		std::string path = Join (tokens, 1);
		if (command == "export-string-ids") {
			TranslateDBClass::Export_C_Header (path.c_str ());
			return Wrote_File (path, error);
		}
		if (!File_Exists (path)) {
			error = "the file does not exist: " + path;
			return false;
		}
		if (!StringsMgrClass::Check_Out ()) {
			error = "could not check out the strings database";
			return false;
		}
		TranslateDBClass::Import_C_Header (path.c_str ());
		StringsMgrClass::Save_Translation_Database ();
		StringsMgrClass::Check_In ();
		result = "true";
		return true;
	}

	if (command == "missing-translations") {
		int lang_id = 1;
		if (argc < 1 || (argc >= 2 && !Parse_Int (tokens[2], lang_id))) {
			error = "usage: missing-translations <file.txt> [language number, 1 = French]";
			return false;
		}
		ReportMgrClass::Export_Missing_Translation_Report (tokens[1].c_str (), lang_id);
		return Wrote_File (tokens[1], error);
	}


	if (command == "file-usage") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: file-usage <file.txt>" : error;
			return false;
		}
		std::string path = Join (tokens, 1);
		ReportMgrClass::Export_File_Usage_Report (path.c_str ());
		return Wrote_File (path, error);
	}

	if (command == "export-package") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: export-package <file.pkg>" : error;
			return false;
		}
		std::string path = Join (tokens, 1);
		EditorJobsClass::Progress ("export package", -1);
		ExporterClass exporter;
		exporter.Export_Package (path.c_str ());
		error = exporter.Get_Report ().Get_Error ();
		result = exporter.Get_Report ().To_Json ();
		return error.empty ();
	}

	if (command == "export-always") {
		if (argc < 1) {
			error = "usage: export-always <folder> [local]  (local: skip getting the latest asset versions)";
			return false;
		}
		bool local = (argc >= 2 && Is (tokens[argc], "local"));
		std::string path = local ? Join (std::vector<std::string> (tokens.begin (), tokens.end () - 1), 1) : Join (tokens, 1);
		::CreateDirectory (path.c_str (), NULL);
		EditorJobsClass::Progress ("export always", -1);
		ExporterClass exporter;
		exporter.Dont_Get_Latest_Versions (local);
		exporter.Export_Always_Files (path.c_str ());
		error = exporter.Get_Report ().Get_Error ();
		result = exporter.Get_Report ().To_Json ();
		return error.empty ();
	}


	if (command == "tiberium-signs") {
		if (!Need_Level (error)) {
			return false;
		}
		DynamicVectorClass<AABoxClass> boxes;
		DynamicVectorClass<StringClass> names;
		Collect_Tiberium (boxes, &names);
		JsonWriterClass json;
		json.Begin_Array ();
		for (int index = 0; index < boxes.Count (); index ++) {
			json.Begin_Object ();
			json.String ("name", names[index]);
			json.Vector ("center", boxes[index].Center);
			json.Vector ("extent", boxes[index].Extent);
			json.End_Object ();
		}
		json.End_Array ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "harvester-check") {
		if (!Need_Level (error)) {
			return false;
		}
		bool paths = true;
		std::vector<int> teams;
		for (size_t index = 1; index < tokens.size (); index ++) {
			int team = 0;
			if (Is (tokens[index], "nopaths")) {
				paths = false;
			} else if (Parse_Team (tokens[index], team)) {
				teams.push_back (team);
			} else {
				error = "usage: harvester-check [gdi|nod] [nopaths]";
				return false;
			}
		}
		if (teams.empty ()) {
			teams.push_back (PLAYERTYPE_GDI);
			teams.push_back (PLAYERTYPE_NOD);
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Begin_Array ("teams");
		int failed = 0;
		for (size_t index = 0; index < teams.size (); index ++) {
			failed += Harvester_Check (teams[index], paths, json);
		}
		json.End_Array ();
		json.Integer ("failed", failed);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "harvester-setup") {
		int team = 0;
		if (!Need_Level (error) || argc < 1 || !Parse_Team (tokens[1], team)) {
			error = error.empty () ? "usage: harvester-setup gdi|nod [dock x y z heading] [field x y z size_x size_y] "
											 "[creation x y z heading] [construction x y z size_x size_y] [path x y z ...]" : error;
			return false;
		}
		bool have_dock = false, have_field = false, have_creation = false, have_construction = false;
		Vector3 dock_pos, field_pos, creation_pos, construction_pos;
		float dock_heading = 0, creation_heading = 0;
		Vector2 field_size (30, 30), construction_size (12, 12);
		DynamicVectorClass<Vector3> path_points;
		for (size_t index = 2; index < tokens.size (); ) {
			std::string key = Lower (tokens[index]);
			if ((key == "dock" || key == "creation") && Parse_Vector (tokens, index + 1, (key == "dock") ? dock_pos : creation_pos) &&
				 tokens.size () > index + 4 && Parse_Float (tokens[index + 4], (key == "dock") ? dock_heading : creation_heading))
			{
				((key == "dock") ? have_dock : have_creation) = true;
				index += 5;
			} else if ((key == "field" || key == "construction") && Parse_Vector (tokens, index + 1, (key == "field") ? field_pos : construction_pos) &&
						  tokens.size () > index + 5 && Parse_Float (tokens[index + 4], ((key == "field") ? field_size : construction_size).X) &&
						  Parse_Float (tokens[index + 5], ((key == "field") ? field_size : construction_size).Y))
			{
				((key == "field") ? have_field : have_construction) = true;
				index += 6;
			} else if (key == "path") {
				index ++;
				Vector3 point;
				while (Parse_Vector (tokens, index, point)) {
					path_points.Add (point);
					index += 3;
				}
			} else {
				error = "cannot read " + tokens[index] + " (use dock x y z heading, field x y z size_x size_y, creation x y z heading, "
						  "construction x y z size_x size_y, path x y z ...)";
				return false;
			}
		}

		JsonWriterClass json;
		json.Begin_Object ();
		json.String ("team", Team_Name (team));
		json.Begin_Array ("changes");

		TeamBaseStruct base;
		Find_Team_Base (team, base);
		for (int pass = 0; pass < 2; pass ++) {
			bool refinery = (pass == 0);
			if ((refinery ? (NodeClass *)base.Refinery : (NodeClass *)base.Factory) != NULL) {
				continue;
			}
			MeshGroupStruct group;
			PresetClass *preset = Find_Building_Preset (team, refinery, group);
			if (preset == NULL) {
				if (refinery) {
					error = std::string ("there is no ") + Team_Name (team) + " refinery in the level (no refinery controller, and no "
							  "refinery building meshes for this team's refinery presets)";
					return false;
				}
				json.String (NULL, "no vehicle factory meshes for this team: the harvester then needs a spawner for its preset");
				continue;
			}
			Vector3 center = group.Center ();
			center.Z = group.Min.Z;
			if (Place_At (preset, center, 0, error) == NULL) {
				return false;
			}
			json.String (NULL, (std::string ("placed building controller ") + preset->Get_Name () + " on its " +
									  std::string (Format_Vector (center)) + " meshes").c_str ());
			Find_Team_Base (team, base);
		}
		MeshGroupStruct refinery_meshes = Building_Meshes_Of (base.Refinery);

		if (!have_dock && base.Refinery->Get_Sub_Node_Count () == 0) {
			if (base.DumpAnim == NULL) {
				error = "the refinery has no dock point and the level has no REF_TIB_DUMP animation to put one by: give dock x y z heading";
				return false;
			}
			Vector3 anim_pos;
			base.DumpAnim->Get_Position (&anim_pos);
			Vector3 out = Outward_Axis (refinery_meshes.Center (), anim_pos, base.DumpAnim->Get_Transform ());
			dock_pos = anim_pos + out * 7.0F;
			dock_heading = Heading_Deg (out);
			have_dock = true;
		}
		if (have_dock) {
			Matrix3D tm = Make_Transform (dock_pos, dock_heading);
			if (base.Refinery->Get_Sub_Node_Count () > 0) {
				NODE_LIST undo_nodes;
				undo_nodes.Add (base.Refinery->Get_Sub_Node (0));
				scene->Get_Undo_Mgr ().Begin_Operation (OPERATION_MOVE, undo_nodes);
				base.Refinery->Get_Sub_Node (0)->Set_Transform (tm);
				json.String (NULL, ("moved the refinery dock point to " + Format_Vector (dock_pos)).c_str ());
			} else {
				EditorUndoScopeClass undo ("Add point", EditorUndoScopeClass::OBJECTS);
				base.Refinery->Add_Child_Node (tm);
				json.String (NULL, ("added the refinery dock point at " + Format_Vector (dock_pos)).c_str ());
			}
			base.Refinery->Update_Lines ();
		}
		Vector3 dock, entrance;
		Dock_Points (base, dock, entrance);

		if (!have_field && base.Field == NULL) {
			Vector3 min, max;
			if (Find_Tiberium_Near (entrance, 300.0F, min, max) > 0) {
				field_pos = (min + max) * 0.5F;
				field_size.Set (WWMath::Max (max.X - min.X + 6.0F, 15.0F), WWMath::Max (max.Y - min.Y + 6.0F, 15.0F));
				json.String (NULL, "put the field over the tiberium nearest the refinery");
			} else {
				Vector3 out = entrance - dock;
				out.Z = 0;
				out.Normalize ();
				field_pos = entrance + out * 20.0F;
				field_size.Set (20, 20);
				json.String (NULL, "no tiberium meshes found: the field goes 20 m beyond the dock entrance");
			}
			have_field = true;
		}
		if (have_field) {
			NodeClass *field = base.Field;
			int wanted = (team == PLAYERTYPE_GDI) ? ZoneConstants::TYPE_GDI_TIB_FIELD : ZoneConstants::TYPE_NOD_TIB_FIELD;
			if (field == NULL || Zone_Type_Of (field) != wanted) {
				PresetClass *preset = Find_Zone_Preset (wanted);
				if (preset == NULL) {
					preset = Find_Zone_Preset (ZoneConstants::TYPE_TIBERIUM_FIELD);
				}
				if (preset == NULL) {
					error = "no script zone preset of type tiberium field was found";
					return false;
				}
				field = Place_At (preset, field_pos, 0, error);
				if (field == NULL) {
					return false;
				}
				json.String (NULL, ("placed tiberium field zone " + std::string (preset->Get_Name ()) + " at " + Format_Vector (field_pos)).c_str ());
			} else {
				NODE_LIST undo_nodes;
				undo_nodes.Add (field);
				scene->Get_Undo_Mgr ().Begin_Operation (OPERATION_RESIZE, undo_nodes);
				field->Set_Transform (Make_Transform (field_pos, 0));
				json.String (NULL, ("moved the tiberium field zone to " + Format_Vector (field_pos)).c_str ());
			}
			((ZoneNodeClass *)field)->Set_Size (Vector3 (field_size.X, field_size.Y, 10.0F));
		}

		if (base.Factory != NULL) {
			MeshGroupStruct factory_meshes = Building_Meshes_Of (base.Factory);
			Vector3 factory_center = factory_meshes.Center ();

			if (!have_creation && base.Factory->Get_Sub_Node_Count () == 0) {

				Matrix3D axes (1);
				if (base.Construction != NULL) {
					creation_pos = Zone_Box (base.Construction).Center;
					axes = base.Construction->Get_Transform ();
				} else {
					StaticAnimPhysClass *bay = Find_Bay_Animation (factory_center);
					if (bay != NULL) {
						bay->Get_Position (&creation_pos);
						axes = bay->Get_Transform ();
					} else {
						creation_pos = factory_center;
						creation_pos.Z = factory_meshes.Min.Z;
						axes = base.Factory->Get_Transform ();
					}
				}
				Vector3 out = Outward_Axis (factory_center, creation_pos, axes);
				creation_heading = Heading_Deg (out);
				have_creation = true;
			}
			if (have_creation) {
				Matrix3D tm = Make_Transform (creation_pos, creation_heading);
				if (base.Factory->Get_Sub_Node_Count () > 0) {
					NODE_LIST undo_nodes;
					undo_nodes.Add (base.Factory->Get_Sub_Node (0));
					scene->Get_Undo_Mgr ().Begin_Operation (OPERATION_MOVE, undo_nodes);
					base.Factory->Get_Sub_Node (0)->Set_Transform (tm);
					json.String (NULL, ("moved the factory creation point to " + Format_Vector (creation_pos)).c_str ());
				} else {
					EditorUndoScopeClass undo ("Add point", EditorUndoScopeClass::OBJECTS);
					base.Factory->Add_Child_Node (tm);
					json.String (NULL, ("added the factory creation point at " + Format_Vector (creation_pos)).c_str ());
				}
				base.Factory->Update_Lines ();
			}
			const Matrix3D &creation_tm = base.Factory->Get_Sub_Node (0)->Get_Transform ();

			if (have_construction || base.Construction == NULL) {
				Vector3 position = have_construction ? construction_pos : creation_tm.Get_Translation ();
				NodeClass *zone = base.Construction;
				if (zone == NULL) {
					PresetClass *preset = Find_Zone_Preset (ZoneConstants::TYPE_VEHICLE_CONSTRUCTION);
					if (preset == NULL) {
						error = "no script zone preset of type vehicle construction was found";
						return false;
					}
					zone = Place_At (preset, position, 0, error);
					if (zone == NULL) {
						return false;
					}
					json.String (NULL, ("placed construction zone " + std::string (preset->Get_Name ()) + " at " + Format_Vector (position)).c_str ());
				} else {
					NODE_LIST undo_nodes;
					undo_nodes.Add (zone);
					scene->Get_Undo_Mgr ().Begin_Operation (OPERATION_RESIZE, undo_nodes);
					zone->Set_Transform (Make_Transform (position, 0));
					json.String (NULL, "moved the construction zone");
				}
				((ZoneNodeClass *)zone)->Set_Size (Vector3 (construction_size.X, construction_size.Y, 10.0F));
				base.Construction = zone;
			}

			if (path_points.Count () > 0 || base.DeliveryPath == NULL) {

				Vector3 start = Zone_Box (base.Construction).Center;
				DynamicVectorClass<Vector3> points;
				points.Add (start);
				for (int index = 0; index < path_points.Count (); index ++) {
					points.Add (path_points[index]);
				}
				if (path_points.Count () == 0) {
					Vector3 out = creation_tm.Get_X_Vector ();
					out.Z = 0;
					out.Normalize ();
					points.Add (start + out * 20.0F);
				}
				PresetClass *preset = NULL;
				for (PresetClass *each = PresetMgrClass::Get_First (); each != NULL && preset == NULL; each = PresetMgrClass::Get_Next (each)) {
					if (each->Get_Class_ID () == CLASSID_WAYPATH) {
						preset = each;
					}
				}
				if (preset == NULL) {
					error = "no waypath preset was found";
					return false;
				}
				int flags = 0;
				for (int index = 0; EditorCommandsClass::WaypathFlagNames[index].Name != NULL; index ++) {
					if (::lstrcmpi (EditorCommandsClass::WaypathFlagNames[index].Name, "ground_vehicle") == 0) {
						flags |= EditorCommandsClass::WaypathFlagNames[index].Flag;
					}
				}
				CString cerror;
				NodeClass *path = EditorCommandsClass::Create_Waypath (preset, points, flags, cerror);
				if (path == NULL) {
					error = (LPCTSTR)cerror;
					return false;
				}
				json.String (NULL, ("added delivery waypath " + Format_Id (path) + " (ground vehicle) out of the factory").c_str ());
			}
		}
		json.End_Array ();
		::Set_Modified (true);

		json.Begin_Array ("check");
		Harvester_Check (team, true, json);
		json.End_Array ();
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	return Run_More_Commands (tokens, result, error, handled);
}
