// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorlevelcheck.h"
#include "editorextensions.h"
#include "editorlightmap.h"
#include "editorpresetcommands.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "resource.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "nodetypes.h"
#include "objectnode.h"
#include "spawnernode.h"
#include "buildingnode.h"
#include "preset.h"
#include "presetmgr.h"
#include "definition.h"
#include "definitionmgr.h"
#include "definitionclassids.h"
#include "combatchunkid.h"
#include "editscript.h"
#include "scriptmgr.h"
#include "spawn.h"
#include "building.h"
#include "simplegameobj.h"
#include "playertype.h"
#include "mapmgr.h"
#include "combat.h"
#include "translatedb.h"
#include "translateobj.h"
#include "mixfiledatabase.h"
#include "collisiongroups.h"
#include "castres.h"
#include "mover.h"
#include "phys.h"
#include "persistfactory.h"
#include "staticphys.h"
#include "physinttest.h"
#include "wwphysids.h"
#include "vistable.h"
#include "rendobj.h"
#include "filemgr.h"
#include "utils.h"
#include <algorithm>
#include <map>
#include <set>

namespace
{

typedef std::vector<LevelProblemStruct>	Problems;

enum LevelKind { KIND_UNKNOWN = 0, KIND_SINGLE_PLAYER, KIND_MULTIPLAYER };

const int LIST_LIMIT = 6;


std::string
Lower (const std::string &text)
{
	std::string out = text;
	for (size_t index = 0; index < out.size (); index ++) {
		out[index] = (char)::tolower ((unsigned char)out[index]);
	}
	return out;
}


std::string
Text (const char *text)
{
	return (text != NULL) ? text : "";
}


std::string
Number (int number)
{
	char text[32];
	::sprintf (text, "%d", number);
	return text;
}


void
Add (Problems &problems, int severity, NodeClass *node, const char *check, const std::string &message)
{
	LevelProblemStruct problem;
	problem.severity	= severity;
	problem.node_id	= (node != NULL) ? node->Get_ID () : 0;
	problem.node_name	= (node != NULL) ? Text (node->Get_Name ()).c_str () : "";
	problem.check		= check;
	problem.message	= message.c_str ();
	problems.push_back (problem);
	return ;
}


std::string
Short_List (const std::vector<std::string> &names, size_t limit = LIST_LIMIT)
{
	std::string text;
	size_t shown = min (names.size (), limit);
	for (size_t index = 0; index < shown; index ++) {
		text += ((index == 0) ? "" : ", ") + names[index];
	}
	if (names.size () > shown) {
		text += " and " + Number ((int)(names.size () - shown)) + " more";
	}
	return text;
}


bool
Find_Command_Path (HMENU menu, UINT id, std::string &path)
{
	int count = (menu != NULL) ? ::GetMenuItemCount (menu) : 0;
	for (int index = 0; index < count; index ++) {
		char text[128] = { 0 };
		::GetMenuString (menu, index, text, sizeof (text), MF_BYPOSITION);
		std::string name;
		for (const char *letter = text; *letter != 0 && *letter != '\t'; letter ++) {
			if (*letter != '&') {
				name += *letter;
			}
		}
		while (!name.empty () && name[name.size () - 1] == '.') {
			name.erase (name.size () - 1);
		}
		HMENU sub_menu = ::GetSubMenu (menu, index);
		if (sub_menu != NULL) {
			std::string below;
			if (Find_Command_Path (sub_menu, id, below)) {
				path = name + " > " + below;
				return true;
			}
		} else if (::GetMenuItemID (menu, index) == id) {
			path = name;
			return true;
		}
	}
	return false;
}


struct ScriptUseStruct
{
	NodeClass *			Node;
	EditScriptClass *	Script;
};

struct PresetUseStruct
{
	NodeClass *	First;
	int			Count;

	PresetUseStruct (void) : First (NULL), Count (0) {}
};

struct LevelStruct
{
	std::string											Name;
	LevelKind											Kind;
	NODE_LIST											Nodes;
	std::set<uint32>									Ids;
	uint32												LowestId;
	std::map<PresetClass *, PresetUseStruct>	PresetUses;
	std::vector<PresetClass *>						Presets;
	std::vector<ScriptUseStruct>					Scripts;
	std::vector<NodeClass *>						Buildings;
	std::vector<NodeClass *>						Starts[2];
	std::vector<NodeClass *>						SoloStarts;
	int													Terminals[2];
	int													TeamBuildings[2];
};


DefinitionClass *
Definition_Of (NodeClass *node)
{
	PresetClass *preset = node->Get_Preset ();
	return (preset != NULL) ? preset->Get_Definition () : NULL;
}


const BuildingGameObjDef *
Building_Definition (DefinitionClass *definition)
{
	return (definition != NULL && ::SuperClassID_From_ClassID (definition->Get_Class_ID ()) == CLASSID_BUILDINGS) ?
		(const BuildingGameObjDef *)definition : NULL;
}


void
Collect (LevelStruct &level)
{
	CLevelEditDoc *doc = ::Get_Current_Document ();
	std::string path = (doc != NULL) ? (LPCTSTR)doc->GetPathName () : "";
	size_t slash = path.find_last_of ("\\/");
	path = Lower ((slash == std::string::npos) ? path : path.substr (slash + 1));
	level.Name = path.substr (0, path.find_last_of ('.'));
	level.LowestId = 0xFFFFFFFF;
	level.Terminals[0] = level.Terminals[1] = 0;
	level.TeamBuildings[0] = level.TeamBuildings[1] = 0;

	level.Nodes.Set_Growth_Step (1000);
	NodeMgrClass::Build_Full_Node_List (level.Nodes);
	for (int index = 0; index < level.Nodes.Count (); index ++) {
		NodeClass *node = level.Nodes[index];
		uint32 id = node->Get_ID ();
		level.Ids.insert (id);
		if (node->Get_Type () == NODE_TYPE_OBJECT && id != 0) {
			level.LowestId = min (level.LowestId, id);
		}

		PresetClass *preset = node->Get_Preset ();
		DefinitionClass *definition = Definition_Of (node);
		if (definition != NULL) {
			PresetUseStruct &use = level.PresetUses[preset];
			if (use.Count ++ == 0) {
				use.First = node;
				level.Presets.push_back (preset);
			} else if (use.First->Is_Proxied () && !node->Is_Proxied ()) {
				use.First = node;
			}
		}

		SCRIPT_LIST *scripts = NULL;
		if (node->Get_Type () == NODE_TYPE_SPAWNER) {
			scripts = &((SpawnerNodeClass *)node)->Get_Scripts ();
		} else if (node->As_ObjectNodeClass () != NULL) {
			scripts = &node->As_ObjectNodeClass ()->Get_Scripts ();
		}
		for (int entry = 0; scripts != NULL && entry < scripts->Count (); entry ++) {
			ScriptUseStruct use = { node, (*scripts)[entry] };
			level.Scripts.push_back (use);
		}

		if (definition != NULL && definition->Get_Class_ID () == CLASSID_SPAWNER_DEF) {
			const SpawnerDefClass *spawner = (const SpawnerDefClass *)definition;
			int team = spawner->Get_Player_Type ();
			if (spawner->Is_Soldier_Startup () && spawner->Is_Primary ()) {
				level.SoloStarts.push_back (node);
			} else if (spawner->Is_Soldier_Startup () && (team == PLAYERTYPE_NOD || team == PLAYERTYPE_GDI)) {
				level.Starts[team].push_back (node);
			}
		}

		if (node->Get_Type () == NODE_TYPE_BUILDING) {
			level.Buildings.push_back (node);
			const BuildingGameObjDef *building = Building_Definition (definition);
			int team = (building != NULL) ? building->Get_Default_Player_Type () : PLAYERTYPE_NEUTRAL;
			if (team == PLAYERTYPE_NOD || team == PLAYERTYPE_GDI) {
				level.TeamBuildings[team] ++;
			}
		} else if (definition != NULL && definition->Get_Class_ID () == CLASSID_GAME_OBJECT_DEF_SIMPLE) {
			PlayerTerminalClass::TYPE type = ((SimpleGameObjDef *)definition)->Get_Player_Terminal_Type ();
			if (type == PlayerTerminalClass::TYPE_NOD) {
				level.Terminals[PLAYERTYPE_NOD] ++;
			} else if (type == PlayerTerminalClass::TYPE_GDI) {
				level.Terminals[PLAYERTYPE_GDI] ++;
			}
		}
	}

	if (level.Name.compare (0, 4, "c&c_") == 0) {
		level.Kind = KIND_MULTIPLAYER;
	} else if (!level.SoloStarts.empty () ||
				  (level.Name.size () >= 3 && level.Name[0] == 'm' && ::isdigit ((unsigned char)level.Name[1]) && ::isdigit ((unsigned char)level.Name[2]))) {
		level.Kind = KIND_SINGLE_PLAYER;
	} else if (!level.Starts[0].empty () || !level.Starts[1].empty ()) {
		level.Kind = KIND_MULTIPLAYER;
	} else {
		level.Kind = KIND_UNKNOWN;
	}
	return ;
}


void
Check_Vis (Problems &problems)
{
	SceneEditorClass *scene = ::Get_Scene_Editor ();
	std::string menu = Editor_Menu_Path (IDM_AUTO_GEN_VIS, "Vis > Auto Generate Vis");
	int tables = 0;
	int count = scene->Get_Vis_Table_Count ();
	for (int sector = 0; sector < count; sector ++) {
		VisTableClass *table = scene->Get_Vis_Table (sector);
		if (table != NULL) {
			tables ++;
			table->Release_Ref ();
		}
	}
	if (tables == 0) {
		Add (problems, LevelProblemStruct::INFO_LEVEL, NULL, "no_vis",
			"The level has no VIS data, so the game also draws what is out of sight. Make it with " + menu + ".");
		return ;
	}

	int unknown = 0;
	int sectors = 0;
	RefPhysListIterator iterator = scene->Get_Static_Object_Iterator ();
	for (iterator.First (); !iterator.Is_Done (); iterator.Next ()) {
		StaticPhysClass *object = iterator.Peek_Obj ()->As_StaticPhysClass ();
		if (object == NULL || object->Peek_Model () == NULL) {
			continue;
		}
		unknown += (object->Get_Vis_Object_ID () == 0) ? 1 : 0;
		sectors += (object->Is_Vis_Sector () && object->Get_Vis_Sector_ID () < 0) ? 1 : 0;
	}
	if (sectors > 0 || unknown > 2) {
		Add (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "old_vis", "The VIS data is older than the level: " + ((unknown == 1) ?
			std::string ("1 terrain or building piece was") : Number (unknown) + " terrain or building pieces were") + " added since it was made. "
			"Those are always drawn, and things can disappear when you stand on them. Make it again with " + menu + ".");
	} else {
		Add (problems, LevelProblemStruct::INFO_LEVEL, NULL, "vis", "The level has VIS data for " + Number (tables) +
			" areas. If you moved terrain or buildings after it was made, make it again with " + menu + ".");
	}
	return ;
}


struct MissingFilesStruct
{
	std::string							Kind;
	std::string							NeededBy;
	bool									Misplaced;
	std::string							Where;
	std::vector<std::string>		Names;
	std::vector<PresetClass *>		Users;
};


void
Check_Files (LevelStruct &level, Problems &problems, LevelFilesStruct &files)
{
	std::vector<LevelScriptStruct> scripts;
	for (size_t index = 0; index < level.Scripts.size (); index ++) {
		LevelScriptStruct entry;
		entry.Owner = Text (level.Scripts[index].Node->Get_Name ());
		entry.Name = Text (level.Scripts[index].Script->Get_Name ());
		entry.Params = Text (level.Scripts[index].Script->Get_Composite_String ());
		scripts.push_back (entry);
	}
	EditorPresetFiles_Of_Level (level.Presets, scripts, files);

	MixFileDatabaseClass *database = MixFileDatabaseClass::Get_Instance ();
	std::string own = level.Name + ".mix";
	std::map<std::string, std::vector<std::string> > elsewhere;
	std::vector<MissingFilesStruct> missing;
	std::vector<std::string> listed;
	std::vector<std::string> indirect;
	NodeClass *indirect_node = NULL;
	for (size_t index = 0; index < files.Files.size (); index ++) {
		const NeededFileStruct &file = files.Files[index];
		if (!file.Missing && !file.Misplaced) {
			std::string archive = Lower (file.Where);
			if (archive.compare (0, 6, "always") != 0 && (database == NULL || !database->Is_In_Archive (file.FoundAs.c_str (), own.c_str ()))) {
				elsewhere[file.Where].push_back (file.Name);
			}
			continue;
		}

		bool icon = (file.NeededBy.find ("InfoIconTexture") != std::string::npos || file.NeededBy.find ("HUDIconTexture") != std::string::npos);
		if (file.NeededBy.find ("(dependencies)") != std::string::npos) {
			listed.push_back (file.Name);
			continue;
		}
		if (!file.Direct || icon) {
			if (indirect.empty () && !file.Users.empty ()) {
				indirect_node = level.PresetUses[file.Users[0]].First;
			}
			std::string by = file.NeededBy;
			size_t bracket = by.find (" (");
			if (bracket != std::string::npos) {
				by = by.substr (0, bracket) + ", " + by.substr (bracket + 2, by.size () - bracket - 3);
			}
			if (by.compare (0, file.Preset.size (), file.Preset) != 0) {
				by += " of " + file.Preset;
			}
			indirect.push_back (file.Name + " (" + by + ")" + (file.Misplaced ? " is only in " + file.Where : ""));
			continue;
		}

		size_t entry = 0;
		while (entry < missing.size () && (missing[entry].NeededBy != file.NeededBy || missing[entry].Kind != file.Kind || file.Misplaced || missing[entry].Misplaced)) {
			entry ++;
		}
		if (entry == missing.size ()) {
			MissingFilesStruct fresh;
			fresh.Kind = file.Kind;
			fresh.NeededBy = file.NeededBy;
			fresh.Misplaced = file.Misplaced;
			fresh.Where = file.Where;
			missing.push_back (fresh);
		}
		missing[entry].Names.push_back (file.Name);
		missing[entry].Users.insert (missing[entry].Users.end (), file.Users.begin (), file.Users.end ());
	}

	for (size_t index = 0; index < missing.size (); index ++) {
		const MissingFilesStruct &entry = missing[index];
		NodeClass *node = NULL;
		int objects = 0;
		std::set<PresetClass *> counted;
		for (size_t user = 0; user < entry.Users.size (); user ++) {
			if (counted.insert (entry.Users[user]).second) {
				PresetUseStruct &use = level.PresetUses[entry.Users[user]];
				node = (node == NULL) ? use.First : node;
				objects += use.Count;
			}
		}
		bool nested = (Lower (entry.NeededBy).find (".w3d") != std::string::npos);
		bool one = (entry.Names.size () == 1);
		int severity = (entry.Kind == "model" && !nested) ? LevelProblemStruct::ERROR_LEVEL : LevelProblemStruct::WARNING_LEVEL;
		std::string message = "The " + entry.Kind + (one ? " " : "s ") + Short_List (entry.Names) +
			(entry.Misplaced ? " is in the mod as " + entry.Where + ", where the editor does not look for it." :
			 (one ? std::string (" does") : std::string (" do")) + " not exist in the mod or in the game.");
		message += " Needed by " + entry.NeededBy + ((objects > 1) ? "; " + Number (objects) + " objects use it." : ".");
		Add (problems, severity, node, (entry.Misplaced ? std::string ("misplaced_file") : "missing_" + entry.Kind).c_str (), message);
	}
	if (!indirect.empty ()) {
		Add (problems, LevelProblemStruct::INFO_LEVEL, indirect_node, "missing_file", ((indirect.size () == 1) ? std::string ("1 file") :
			Number ((int)indirect.size ()) + " files") + " for icons, weapons and effects of the presets used here could not be found: " +
			Short_List (indirect, 20) + ".");
	}
	if (!listed.empty ()) {
		Add (problems, LevelProblemStruct::INFO_LEVEL, NULL, "missing_dependency", ((listed.size () == 1) ? std::string ("1 file") :
			Number ((int)listed.size ()) + " files") + " in the dependency lists of the presets used here could not be found: " + Short_List (listed) + ".");
	}
	for (size_t index = 0; index < files.BadTextures.size (); index ++) {
		Add (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "unreadable_texture", files.BadTextures[index] + ".");
	}
	for (size_t index = 0; index < files.Broken.size (); index ++) {
		if (files.Broken[index].find (" could not be read") != std::string::npos) {
			Add (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "unreadable_model", "The model " + files.Broken[index] + ".");
		}
	}

	for (std::map<std::string, std::vector<std::string> >::iterator each = elsewhere.begin (); each != elsewhere.end (); ++ each) {
		std::vector<std::string> &names = each->second;
		Add (problems, LevelProblemStruct::INFO_LEVEL, NULL, "file_in_other_map",
			((names.size () == 1) ? std::string ("1 file that the level needs is") : Number ((int)names.size ()) + " files that the level needs are") +
			" only in " + each->first + ", which the game does not read for this level: " + Short_List (names) +
			". The exported level needs its own copy.");
	}
	return ;
}



bool
Is_Object_Id_Parameter (const std::string &given)
{
	std::string name = given;
	while (!name.empty () && ::isdigit ((unsigned char)name[name.size () - 1])) {
		name.erase (name.size () - 1);
	}
	if (name.size () < 2 || ::_stricmp (name.c_str () + name.size () - 2, "id") != 0) {
		return false;
	}
	if (name.size () > 2 && name[name.size () - 3] != '_' && name[name.size () - 2] != 'I') {
		return false;
	}
	static const char *other[] = { "objective", "string", "text", "timer", "action", "group", "team", "conv", "message", "msg",
		"sound", "key", "preset", "def", "custom", "param", "type", "weapon", "disk", "speech", "description" };
	std::string low = Lower (name);
	for (int index = 0; index < sizeof (other) / sizeof (other[0]); index ++) {
		if (low.find (other[index]) != std::string::npos) {
			return false;
		}
	}
	return true;
}


void
Check_Scripts (LevelStruct &level, Problems &problems, const LevelFilesStruct &files)
{
	std::set<std::string> known;
	for (int index = 0; index < ScriptMgrClass::Get_Count (); index ++) {
		known.insert (Lower (Text (ScriptMgrClass::Get_Script (index)->Get_Name ())));
	}
	if (known.empty () && !level.Scripts.empty ()) {
		Add (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "no_script_dll",
			"The editor has no Scripts.dll, so the scripts in this level could not be checked.");
	}

	struct MissingStruct { std::string Name; NodeClass *Node; int Count; };
	std::map<std::string, MissingStruct> missing;
	for (size_t index = 0; index < level.Scripts.size () && !known.empty (); index ++) {
		std::string name = Text (level.Scripts[index].Script->Get_Name ());
		if (known.count (Lower (name)) == 0) {
			MissingStruct first = { name, level.Scripts[index].Node, 0 };
			missing.insert (std::make_pair (Lower (name), first)).first->second.Count ++;
		}
	}
	for (std::map<std::string, MissingStruct>::iterator each = missing.begin (); each != missing.end (); ++ each) {
		Add (problems, LevelProblemStruct::WARNING_LEVEL, each->second.Node, "missing_script",
			"Its script " + each->second.Name + " is not in the loaded Scripts.dll, so the game ignores it." +
			((each->second.Count > 1) ? " " + Number (each->second.Count) + " objects have it." : ""));
	}

	for (size_t index = 0; index < level.Scripts.size (); index ++) {
		EditScriptClass *script = level.Scripts[index].Script;
		int length = script->Get_Composite_String ().GetLength ();
		if (length > 254) {
			Add (problems, LevelProblemStruct::WARNING_LEVEL, level.Scripts[index].Node, "long_script_settings",
				"The settings of its script " + Text (script->Get_Name ()) + " have " + Number (length) +
				" letters. The game's level file has room for 254, so the last settings are left out.");
		}
	}

	std::map<std::string, std::vector<std::string> > by_script;
	std::map<std::string, std::string> names;
	for (size_t index = 0; index < files.PresetScripts.size () && !known.empty (); index ++) {
		std::string key = Lower (files.PresetScripts[index].first);
		if (known.count (key) == 0 && missing.count (key) == 0) {
			names[key] = files.PresetScripts[index].first;
			std::vector<std::string> &list = by_script[key];
			if (std::find (list.begin (), list.end (), files.PresetScripts[index].second) == list.end ()) {
				list.push_back (files.PresetScripts[index].second);
			}
		}
	}
	for (std::map<std::string, std::vector<std::string> >::iterator each = by_script.begin (); each != by_script.end (); ++ each) {
		PresetClass *preset = PresetMgrClass::Find_Preset (each->second[0].c_str ());
		NodeClass *node = (preset != NULL && level.PresetUses.count (preset) != 0) ? level.PresetUses[preset].First : NULL;
		Add (problems, LevelProblemStruct::WARNING_LEVEL, node, "missing_script",
			"The script " + names[each->first] + " is not in the loaded Scripts.dll, so the game ignores it. It is on " +
			((each->second.size () == 1) ? "the preset " : "the presets ") + Short_List (each->second) + ".");
	}

	const char *level_scripts[2] = { CombatManager::Get_Start_Script (), CombatManager::Get_Respawn_Script () };
	for (int index = 0; index < 2 && !known.empty (); index ++) {
		std::string name = Text (level_scripts[index]);
		if (!name.empty () && known.count (Lower (name)) == 0) {
			Add (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "missing_script", std::string ("The level's ") +
				((index == 0) ? "start" : "respawn") + " script " + name + " is not in the loaded Scripts.dll (" +
				Editor_Menu_Path (IDM_EDIT_LEVEL_SETTINGS, "Edit > Level Settings") + ").");
		}
	}

	uint32 lowest = min (level.LowestId, (uint32)100000);
	for (size_t index = 0; index < level.Scripts.size (); index ++) {
		EditScriptClass *script = level.Scripts[index].Script;
		std::vector<std::string> gone;
		for (int param = 0; param < script->Get_Param_Count (); param ++) {
			PARAM_TYPES type = script->Get_Param_Type (param);
			std::string value = Text (script->Get_Param_Value (param));
			std::string name = Text (script->Get_Param_Name (param));
			char *end = NULL;
			unsigned long id = ::strtoul (value.c_str (), &end, 10);
			if (value.empty () || *end != 0 || value[0] == '-' || id < lowest) {
				continue;
			}
			if ((type != PARAM_TYPE_ID && (type != PARAM_TYPE_INT || !Is_Object_Id_Parameter (name))) || level.Ids.count (id) != 0) {
				continue;
			}
			if (DefinitionMgrClass::Find_Definition (id, false) != NULL || TranslateDBClass::Find_Object (id) != NULL) {
				continue;
			}
			name.erase (0, name.find_first_not_of (' '));
			gone.push_back (value + " (" + name + ")");
		}
		if (!gone.empty ()) {
			Add (problems, LevelProblemStruct::WARNING_LEVEL, level.Scripts[index].Node, "script_id",
				"Its script " + Text (script->Get_Name ()) + ((gone.size () == 1) ? " refers to object " : " refers to objects ") + Short_List (gone) +
				((gone.size () == 1) ? ", which is not in the level." : ", which are not in the level."));
		}
	}
	return ;
}


enum StartState { START_GOOD = 0, START_NO_GROUND, START_BLOCKED };

StartState
Get_Start_State (NodeClass *node)
{
	Vector3 pos = node->Get_Transform ().Get_Translation ();
	PhysClass *own = node->Peek_Physics_Obj ();
	if (own != NULL) {
		own->Inc_Ignore_Counter ();
	}
	CastResultStruct result;
	PhysClass *ground = MoverClass::Cast_Ray (result, pos + Vector3 (0, 0, 1.0F), pos - Vector3 (0, 0, 10.0F), GAME_COLLISION_GROUP);
	AABoxClass box (pos + Vector3 (0, 0, 1.0F), Vector3 (0.1F, 0.1F, 0.3F));
	bool solid = ::Get_Scene_Editor ()->Intersection_Test (box, GAME_COLLISION_GROUP, COLLISION_TYPE_PHYSICAL);
	if (own != NULL) {
		own->Dec_Ignore_Counter ();
	}
	return solid ? START_BLOCKED : ((ground == NULL) ? START_NO_GROUND : START_GOOD);
}


void
Add_No_Ground (Problems &problems, NodeClass *node)
{
	Add (problems, LevelProblemStruct::WARNING_LEVEL, node, "start_point", "There is no ground below this start point, so players who start here fall.");
	return ;
}


void
Check_Starts (LevelStruct &level, Problems &problems)
{
	if (level.Kind == KIND_MULTIPLAYER) {
		static const char *teams[2] = { "Nod", "GDI" };
		for (int team = 1; team >= 0; team --) {
			if (level.Starts[team].empty ()) {
				Add (problems, LevelProblemStruct::ERROR_LEVEL, NULL, "no_start_point", std::string (teams[team]) +
					" has no start points, so its players appear at position 0,0,0. Place some soldier start-up spawners of that team.");
			}
			std::vector<NodeClass *> blocked;
			for (size_t index = 0; index < level.Starts[team].size (); index ++) {
				StartState state = Get_Start_State (level.Starts[team][index]);
				if (state == START_NO_GROUND) {
					Add_No_Ground (problems, level.Starts[team][index]);
				} else if (state == START_BLOCKED) {
					blocked.push_back (level.Starts[team][index]);
				}
			}
			if (!blocked.empty () && blocked.size () == level.Starts[team].size ()) {
				Add (problems, LevelProblemStruct::WARNING_LEVEL, blocked[0], "start_point", std::string ("All start points of ") + teams[team] +
					" are inside something solid, so its players are stuck.");
				blocked.clear ();
			}
			for (size_t index = 0; index < blocked.size (); index ++) {
				Add (problems, LevelProblemStruct::INFO_LEVEL, blocked[index], "start_point", "This start point is inside something solid, so the game does not use it.");
			}
		}
	} else if (level.SoloStarts.empty ()) {
		Add (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "no_start_point", "The level has no start point for the player "
			"(a spawner preset with IsPrimary and IsSoldierStartup), so the player appears at position 0,0,0.");
	} else {
		StartState state = Get_Start_State (level.SoloStarts[0]);
		if (state == START_NO_GROUND) {
			Add_No_Ground (problems, level.SoloStarts[0]);
		} else if (state == START_BLOCKED) {
			Add (problems, LevelProblemStruct::WARNING_LEVEL, level.SoloStarts[0], "start_point", "The player's start point is inside something solid, so the player is stuck there.");
		}
	}
	return ;
}



bool
Has_Prefix (const char *name, const std::string &prefix)
{
	const char *dot = ::strchr (name, '.');
	return ::_strnicmp ((dot != NULL) ? dot + 1 : name, prefix.c_str (), prefix.size ()) == 0;
}


struct ControllerStruct
{
	NodeClass *	Node;
	std::string	Prefix;
	Vector3		Position;
	float			Radius;
	int			Meshes;
};

struct LooseStruct
{
	int			Meshes;
	Vector3		Position;
	std::string	Example;

	LooseStruct (void) : Meshes (0), Position (0, 0, 0) {}
};


void
Check_Buildings (LevelStruct &level, Problems &problems)
{
	std::vector<ControllerStruct> controllers;
	for (size_t index = 0; index < level.Buildings.size (); index ++) {
		const BuildingGameObjDef *definition = Building_Definition (Definition_Of (level.Buildings[index]));
		if (definition != NULL && definition->Get_Mesh_Prefix ().Get_Length () > 0) {
			ControllerStruct entry = { level.Buildings[index], (const char *)definition->Get_Mesh_Prefix (),
				level.Buildings[index]->Get_Transform ().Get_Translation (), 50.0F, 0 };
			controllers.push_back (entry);
		}
	}

	for (size_t index = 0; index < controllers.size (); index ++) {
		for (size_t other = 0; other < controllers.size (); other ++) {
			if (other != index && ::_stricmp (controllers[index].Prefix.c_str (), controllers[other].Prefix.c_str ()) == 0) {
				controllers[index].Radius = min (controllers[index].Radius, (controllers[index].Position - controllers[other].Position).Length ());
			}
		}
	}

	std::map<std::string, std::string> prefixes;
	for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
		const BuildingGameObjDef *definition = Building_Definition (preset->Get_Definition ());
		if (definition != NULL && definition->Get_Mesh_Prefix ().Get_Length () >= 3) {
			std::string &name = prefixes[Lower ((const char *)definition->Get_Mesh_Prefix ())];
			name = name.empty () ? Text (preset->Get_Name ()) : name;
		}
	}

	std::map<std::string, LooseStruct> loose;
	RefPhysListIterator iterator = ::Get_Scene_Editor ()->Get_Static_Object_Iterator ();
	for (iterator.First (); !iterator.Is_Done (); iterator.Next ()) {
		PhysClass *object = iterator.Peek_Obj ();
		RenderObjClass *model = object->Peek_Model ();
		const char *name = (model != NULL) ? model->Get_Name () : NULL;
		if (name == NULL) {
			continue;
		}
		bool aggregate = (object->Get_Factory ().Chunk_ID () == PHYSICS_CHUNKID_BUILDINGAGGREGATE);
		if (!aggregate && ::strchr (name, '#') == NULL && ::strchr (name, '^') == NULL) {
			continue;
		}
		Vector3 centre = model->Get_Bounding_Box ().Center;
		bool taken = false;
		for (size_t index = 0; index < controllers.size (); index ++) {
			if (Has_Prefix (name, controllers[index].Prefix) && (controllers[index].Position - centre).Length () <= controllers[index].Radius) {
				controllers[index].Meshes ++;
				taken = true;
			}
		}
		for (std::map<std::string, std::string>::iterator each = prefixes.begin (); !taken && !aggregate && each != prefixes.end (); ++ each) {
			bool part = false;
			for (size_t index = 0; index < controllers.size () && !part; index ++) {
				part = (Lower (controllers[index].Prefix).find (each->first) != std::string::npos && (controllers[index].Position - centre).Length () <= 60.0F);
			}
			if (Has_Prefix (name, each->first) && !part) {
				LooseStruct &entry = loose[each->first];
				if (entry.Meshes ++ == 0) {
					entry.Position = centre;
					entry.Example = name;
				}
				taken = true;
			}
		}
	}

	for (size_t index = 0; index < controllers.size (); index ++) {
		if (controllers[index].Meshes == 0) {
			Add (problems, LevelProblemStruct::WARNING_LEVEL, controllers[index].Node, "building_without_meshes",
				"This building controller found no building meshes (names that start with " + controllers[index].Prefix + ") within " +
				Number ((int)controllers[index].Radius) + " m, so the building cannot be damaged or destroyed. Place it in the middle of its building.");
		}
	}
	for (std::map<std::string, LooseStruct>::iterator each = loose.begin (); each != loose.end () && level.Kind == KIND_MULTIPLAYER; ++ each) {
		std::string preset = prefixes[each->first];
		for (std::map<std::string, std::string>::iterator other = prefixes.begin (); other != prefixes.end (); ++ other) {
			if (Has_Prefix (each->second.Example.c_str (), other->first) && Lower (other->second).compare (0, 3, "mp_") == 0) {
				preset = other->second;
			}
		}
		char text[400];
		::sprintf (text, "%d building meshes at about %.0f, %.0f, %.0f (%.60s) belong to no building controller, so that building cannot be damaged. "
			"Place a controller such as %.60s in the middle of it.", each->second.Meshes, each->second.Position.X, each->second.Position.Y,
			each->second.Position.Z, each->second.Example.c_str (), preset.c_str ());
		Add (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "building_without_controller", text);
	}

	static const char *teams[2] = { "Nod", "GDI" };
	for (int team = 1; team >= 0 && level.Kind == KIND_MULTIPLAYER; team --) {
		if (level.TeamBuildings[team] > 0 && level.Terminals[team] == 0) {
			Add (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "no_purchase_terminal", std::string (teams[team]) +
				" has buildings but no purchase terminal, so its players cannot buy anything.");
		}
	}
	return ;
}


void
Check_Map_Settings (LevelStruct &level, Problems &problems)
{
	std::string menu = " (" + Editor_Menu_Path (IDM_EDIT_LEVEL_SETTINGS, "Edit > Level Settings") + ")";
	int title = MapMgrClass::Get_Map_Title ();
	if (title == 0) {
		if (level.Kind == KIND_SINGLE_PLAYER) {
			Add (problems, LevelProblemStruct::INFO_LEVEL, NULL, "map_title", "The map screen has no title" + menu + ".");
		}
	} else if (TranslateDBClass::Find_Object ((uint32)title) == NULL) {
		Add (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "map_title", "The title of the map screen is text " + Number (title) +
			", which is not in the strings table" + menu + ".");
	}

	StringClass texture;
	MapMgrClass::Get_Map_Texture_Filename (texture);
	if (texture.Get_Length () == 0) {
		if (level.Kind == KIND_SINGLE_PLAYER) {
			Add (problems, LevelProblemStruct::INFO_LEVEL, NULL, "map_texture", "The map screen has no picture of the level" + menu + ".");
		}
		return ;
	}
	std::string name = (const char *)texture;
	if (!EditorPresetFiles_Exists (name)) {
		Add (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "map_texture", "The picture for the map screen, " + name +
			", does not exist in the mod or in the game" + menu + ".");
	}
	const Vector2 &scale = MapMgrClass::Get_Map_Scale ();
	if (scale.X == 0 || scale.Y == 0) {
		Add (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "map_scale", "The map screen has a picture but its scale is 0, so everybody is shown in one spot" + menu + ".");
	}
	return ;
}


bool
Any_File (const std::string &folder, const std::string &mask, int depth)
{
	WIN32_FIND_DATA info = { 0 };
	HANDLE find = ::FindFirstFile ((folder + "\\" + mask).c_str (), &info);
	bool found = false;
	if (find != INVALID_HANDLE_VALUE) {
		do {
			found = (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
		} while (!found && ::FindNextFile (find, &info));
		::FindClose (find);
	}
	if (found || depth > 12) {
		return found;
	}
	find = ::FindFirstFile ((folder + "\\*.*").c_str (), &info);
	if (find != INVALID_HANDLE_VALUE) {
		do {
			if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 && info.cFileName[0] != '.') {
				found = Any_File (folder + "\\" + info.cFileName, mask, depth + 1);
			}
		} while (!found && ::FindNextFile (find, &info));
		::FindClose (find);
	}
	return found;
}


void
Check_Include_Files (Problems &problems)
{
	std::vector<std::string> gone;
	MixFileDatabaseClass *database = MixFileDatabaseClass::Get_Instance ();
	STRING_LIST &list = ::Get_File_Mgr ()->Get_Include_File_List ();
	for (int index = 0; index < list.Count (); index ++) {
		std::string name = (LPCTSTR)list[index];
		CString clean;
		CString why;
		if (!FileMgrClass::Is_Safe_Include (list[index], clean, why)) {
			gone.push_back (name);
			continue;
		}
		std::string path = (LPCTSTR)::Get_File_Mgr ()->Make_Full_Path (clean);
		size_t slash = path.find_last_of ("\\/");
		if (slash == std::string::npos || Any_File (path.substr (0, slash), path.substr (slash + 1), 0)) {
			continue;
		}
		StringClass archive;
		StringClass found_name;
		if (database == NULL || !database->Find_In_Archives (path.substr (slash + 1).c_str (), archive, found_name)) {
			gone.push_back (name);
		}
	}
	if (!gone.empty ()) {
		std::string menu = Editor_Menu_Path (IDM_EDIT_INCLUDES, "Edit > Include Files");
		Add (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "missing_include", ((gone.size () == 1) ? "The include file " + gone[0] + " does" :
			Number ((int)gone.size ()) + " include files do") + " not exist in the mod, so the exported level goes without " + ((gone.size () == 1) ? "it" :
			"them: " + Short_List (gone, 12)) + " (" + menu + ").");
	}
	return ;
}

}


std::string
Editor_Menu_Path (unsigned int command_id, const char *if_not_found)
{
	std::string path;
	CWnd *frame = ::AfxGetMainWnd ();
	if (frame == NULL || !Find_Command_Path (::GetMenu (frame->m_hWnd), command_id, path)) {
		path = if_not_found;
	}
	return path;
}


void
Editor_Level_Check_For_Game (std::vector<LevelProblemStruct> &problems)
{
	LevelStruct level;
	LevelFilesStruct files;
	Collect (level);
	Check_Vis (problems);
	std::string old_lightmaps = EditorLightmap_Out_Of_Date ();
	if (!old_lightmaps.empty ()) {
		Add (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "old_lightmaps", old_lightmaps);
	}
	Check_Files (level, problems, files);
	Check_Scripts (level, problems, files);
	Check_Starts (level, problems);
	Check_Buildings (level, problems);
	Check_Map_Settings (level, problems);
	Check_Include_Files (problems);
	return ;
}
