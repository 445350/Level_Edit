// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __ASSISTANT_MORE_TOOLS_H
#define __ASSISTANT_MORE_TOOLS_H

#include <string>
#include <vector>

class AJson;

#define ASSISTANT_TOOL_MORE	0x20

bool	AssistantMore_Is_Tool (const std::string &name);
bool	AssistantMore_Run (const std::string &name, const AJson &args, std::string &result, std::string &error);

std::string	AssistantMore_Describe (const std::string &name, const AJson &args, bool &by_arguments);

bool	AssistantMore_Check_Arguments (const AJson &schema, const AJson &args, std::string &error);

void	AssistantMore_Words (const std::string &line, std::vector<std::string> &words);

bool	AssistantMore_Only_Reads (const std::string &line);

bool	AssistantMore_Only_Undoable (const std::string &line);

bool	AssistantMore_Is_Incomplete (const std::string &line, std::string &usage);

bool	EditorAssistant_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);

#define MORE_PAIR		"{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":2,\"maxItems\":2}"
#define MORE_TEXT		"{\"type\":\"string\"}"
#define MORE_BOOL		"{\"type\":\"boolean\"}"
#define MORE_COUNT	"{\"type\":\"integer\",\"minimum\":0}"

#define MORE_AREA		"\"box\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":4,\"maxItems\":4,\"description\":\"[x1,y1,x2,y2]\"}," \
	"\"circle\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3,\"description\":\"[x,y,radius]\"}," \
	"\"polygon\":{\"type\":\"array\",\"items\":" MORE_PAIR ",\"minItems\":3,\"description\":\"[[x,y],...]\"}," \
	"\"z\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":2,\"maxItems\":2,\"description\":\"[lowest,highest]\"}"
#define MORE_NAMES	"{\"type\":\"array\",\"items\":{\"type\":[\"string\",\"integer\"]},\"minItems\":1}"
#define MORE_LIST		"{\"type\":\"array\",\"items\":{\"type\":\"string\"},\"minItems\":1}"
#define MORE_WHICH	"\"presets\":" MORE_NAMES ",\"types\":" MORE_LIST "," MORE_AREA ",\"ids\":" MORE_NAMES ",\"selected\":" MORE_BOOL ",\"all\":" MORE_BOOL

#define ASSISTANT_MORE_TOOLS \
	{ "objects_scatter", "Place many objects on the ground at once: trees, rocks, props. presets are taken in turn at random (weights: one number " \
		"for each), count of them inside box, circle or polygon, at random headings (or heading), at least spacing metres apart (default 2) and " \
		"clear metres from the boxes of other objects (default 0.5). They go on the first ground from above; what stands on it is not ground, " \
		"but buildings that are part of the terrain model are: leave those out with avoid, or name the ground with on. Both take names of " \
		"terrain meshes, * for any text (on_parts in the answer shows the names). z keeps them between two heights, for example above the water; " \
		"max_slope in degrees (default 45); offset lowers (below 0) or lifts them; align tilts them with the ground. The same seed gives the " \
		"same places. One undo step for all.", \
		OBJ ("\"presets\":" MORE_NAMES ",\"count\":{\"type\":\"integer\",\"minimum\":1}," MORE_AREA ",\"weights\":{\"type\":\"array\",\"items\":" NUM "}," \
			"\"spacing\":" NUM ",\"clear\":" NUM ",\"max_slope\":" NUM ",\"on\":" MORE_LIST ",\"avoid\":" MORE_LIST ",\"heading\":" NUM "," \
			"\"offset\":" NUM ",\"align\":" MORE_BOOL ",\"seed\":" MORE_COUNT, "\"presets\",\"count\""), 0x08 }, \
	{ "objects_batch", "Do one thing to many objects without listing them. Which ones: presets (names, or masks such as palm*), types (tile, object, " \
		"spawner, ...), box, circle, polygon or z (where they stand), ids (also ranges such as \\\"1200-1450\\\"), selected, or all=true; an object has " \
		"to fit everything you give. action: list (how many, of which presets, IDs; limit adds that many positions), select, delete, move " \
		"(dx, dy, dz; drop=true puts them on the ground after it), drop (onto the ground, up or down; other objects are not ground unless " \
		"onto=anything), turn (heading, or a random one each). For drop: offset lowers or lifts, align tilts with the ground, and the ground is " \
		"looked for from up metres above each object (default 50; use 1 under a roof or in a tunnel). One undo step for each call.", \
		OBJ ("\"action\":{\"type\":\"string\",\"enum\":[\"list\",\"select\",\"delete\",\"move\",\"drop\",\"turn\"]}," MORE_WHICH "," \
			"\"dx\":" NUM ",\"dy\":" NUM ",\"dz\":" NUM ",\"drop\":" MORE_BOOL ",\"offset\":" NUM ",\"align\":" MORE_BOOL ",\"up\":" NUM "," \
			"\"onto\":{\"type\":\"string\",\"enum\":[\"ground\",\"anything\"]},\"heading\":" NUM ",\"seed\":" MORE_COUNT ",\"limit\":" MORE_COUNT, "\"action\""), 0x08 }, \
	{ "objects_check", "Check whether objects stand on the ground: how many float, are buried or have no ground below, and the worst ones. Which " \
		"objects: as in objects_batch. tolerance in metres (default 0.5); spacing also lists pairs closer than that; fix=true puts the wrong ones " \
		"on the ground (one undo step). Use it after terrain edits, instead of pictures.", \
		OBJ (MORE_WHICH ",\"tolerance\":" NUM ",\"spacing\":" NUM ",\"offset\":" NUM ",\"up\":" NUM ",\"onto\":{\"type\":\"string\",\"enum\":[\"ground\",\"anything\"]}," \
			"\"fix\":" MORE_BOOL ",\"limit\":" MORE_COUNT, ""), 0x08 }, \
	{ "objects_duplicate", "Copy objects (with their scripts and settings), offset by dx dy dz. Returns the new IDs. Undoable.", \
		OBJ ("\"ids\":" IDS ",\"dx\":" NUM ",\"dy\":" NUM ",\"dz\":" NUM, "\"ids\",\"dx\",\"dy\",\"dz\""), 0x00 }, \
	{ "objects_lock", "Lock or unlock objects (locked objects cannot be moved in the 3D view).", \
		OBJ ("\"ids\":" IDS ",\"locked\":" MORE_BOOL, "\"ids\",\"locked\""), 0x20 }, \
	{ "objects_replace", "Replace objects with another preset at the same positions, keeping their scripts. The new objects get new IDs (returned).", \
		OBJ ("\"ids\":" IDS ",\"preset\":" ID_OR_NAME, "\"ids\",\"preset\""), 0x00 }, \
	{ "objects_select_same", "Select every object made from the same preset as an object (or from a preset given by name). Returns the IDs.", \
		OBJ ("\"id_or_preset\":" ID_OR_NAME, "\"id_or_preset\""), 0x20 }, \
	{ "building_points", "List a building controller's points: a refinery's dock point (where the harvester unloads, backing in along the point's X " \
		"axis), or a war factory's or airstrip's vehicle creation point.", \
		OBJ ("\"id\":" ID_OR_NAME, "\"id\""), 0x21 }, \
	{ "building_add_point", "Add a point to a refinery, war factory or airstrip controller at x y z with a heading in degrees.", \
		OBJ ("\"id\":" ID_OR_NAME ",\"position\":" VEC ",\"heading_deg\":" NUM, "\"id\",\"position\""), 0x20 }, \
	{ "building_move_point", "Move a building controller's point (number from building_points, from 0).", \
		OBJ ("\"id\":" ID_OR_NAME ",\"point\":" MORE_COUNT ",\"position\":" VEC ",\"heading_deg\":" NUM, "\"id\",\"point\",\"position\""), 0x20 }, \
	{ "building_remove_point", "Remove a building controller's point (number from building_points).", \
		OBJ ("\"id\":" ID_OR_NAME ",\"point\":" MORE_COUNT, "\"id\",\"point\""), 0x20 }, \
	{ "ids_check", "List objects whose IDs collide with another object's.", \
		OBJ ("", ""), 0x21 }, \
	{ "ids_fix", "Give new IDs to objects whose IDs collide (unimportant: Remap Unimportant IDs, only objects nothing refers to).", \
		OBJ ("\"unimportant\":" MORE_BOOL, ""), 0x22 }, \
	{ "ids_remap", "Give new IDs to the given objects. Scripts that refer to the old IDs are not changed.", \
		OBJ ("\"ids\":" IDS, "\"ids\""), 0x22 }, \
	{ "ids_start", "Get, or set, the first ID the editor uses for new objects (a range per mapper keeps IDs apart when several people work on one " \
		"map).", \
		OBJ ("\"start_id\":" MORE_COUNT, ""), 0x20 }, \
	{ "objects_export", "Export the level's dynamic objects (spawners, zones, waypaths, ...) or static objects (terrain, tiles, lights) to a file, as " \
		"the File menu does.", \
		OBJ ("\"kind\":{\"type\":\"string\",\"enum\":[\"dynamic\",\"static\"]},\"path\":" PATH, "\"kind\",\"path\""), 0x22 }, \
	{ "objects_import", "Import dynamic or static objects from a file made by objects_export. A static import replaces the level's static objects.", \
		OBJ ("\"kind\":{\"type\":\"string\",\"enum\":[\"dynamic\",\"static\"]},\"path\":" PATH, "\"kind\",\"path\""), 0x22 }, \
	{ "tiles_export", "Write a text list of the level's tiles (preset, ID, position).", \
		OBJ ("\"path\":" PATH, "\"path\""), 0x22 }, \
	{ "level_background", "Get or set background music, time of day (hh:mm), sun or moon light, moon shape, clouds [cover, gloominess 0-1], fog on/off, " \
		"fog_range [start, end], fog_color [r g b 0-1], wind [heading, speed, variability], precipitation (none, rain, snow, ash with " \
		"a density) and lightning. Returns all settings.", \
		OBJ ("\"music\":" MORE_TEXT \
			",\"time\":{\"type\":\"string\",\"pattern\":\"^\\\\d{1,2}:\\\\d{2}$\"},\"light\":{\"type\":\"string\",\"enum\":[\"sun\",\"moon\"]},\"moon\":{\"type\":\"string\",\"enum\":[\"full\",\"part\"]},\"clouds\":" \
			MORE_PAIR ",\"fog\":" MORE_BOOL ",\"fog_range\":" MORE_PAIR ",\"fog_color\":" VEC ",\"wind\":" VEC \
			",\"precipitation\":{\"type\":\"string\",\"enum\":[\"none\",\"rain\",\"snow\",\"ash\"]},\"precipitation_density\":" NUM \
			",\"lightning\":{\"type\":\"string\",\"enum\":[\"none\",\"lightning\",\"war_blitz\"]},\"lightning_values\":{\"type\":\"array\",\"items\":" NUM \
			",\"minItems\":5,\"maxItems\":5,\"description\":\"intensity, start distance, end distance, heading, distribution\"}", ""), 0x20 }, \
	{ "level_lighting", "Get or set the sun (on, yaw and pitch in degrees, intensity, colour), the ambient light colour and whether buildings are " \
		"powered (lights on). Returns all values.", \
		OBJ ("\"sun\":" MORE_BOOL ",\"yaw\":" NUM ",\"pitch\":" NUM ",\"intensity\":" NUM ",\"color\":" VEC ",\"ambient\":" VEC ",\"building_power\":" \
			MORE_BOOL, ""), 0x20 }, \
	{ "light_solve", "Compute static vertex lighting (Lighting > Compute Vertex Solve). occlusion casts shadows; filtering smooths. Long on big " \
		"maps.", \
		OBJ ("\"occlusion\":" MORE_BOOL ",\"filtering\":" MORE_BOOL, ""), 0x24 }, \
	{ "lightmaps", "The terrain models' lightmaps (Lighting > Bake Lightmaps): soft shadows and light pools in textures, better than light_solve. " \
		"status lists every terrain model and whether its bake is out of date; bake makes them from the level's lights, sun and ambient light and saves the " \
		"models; remove takes them off again. replace: also those that came with a terrain. Not for heightfields. Bake after the lights are final.", \
		OBJ ("\"action\":{\"type\":\"string\",\"enum\":[\"status\",\"bake\",\"remove\"]},\"quality\":{\"type\":\"string\",\"enum\":[\"draft\",\"normal\",\"high\"]},\"replace\":" MORE_BOOL, ""), 0x24 }, \
	{ "lights_export", "Export the level's lights to a .wlt file.", \
		OBJ ("\"path\":" PATH, "\"path\""), 0x22 }, \
	{ "lights_import", "Import lights from a .wlt file (sun_only: take only its sun settings).", \
		OBJ ("\"path\":" PATH ",\"sun_only\":" MORE_BOOL, "\"path\""), 0x22 }, \
	{ "vis_discard", "Throw away the level's VIS data.", \
		OBJ ("", ""), 0x22 }, \
	{ "vis_optimize", "Optimize VIS data (merge identical sectors and objects). Returns before and after counts.", \
		OBJ ("", ""), 0x24 }, \
	{ "vis_stats", "VIS statistics: the heaviest VIS sectors by visible polygons, with textures.", \
		OBJ ("\"limit\":" MORE_COUNT, ""), 0x21 }, \
	{ "vis_point", "Record a manual VIS sample from a camera position looking at a target.", \
		OBJ ("\"camera\":" VEC ",\"target\":" VEC, "\"camera\",\"target\""), 0x20 }, \
	{ "vis_import", "Import VIS data from .vis files (several files, for example from a VIS farm, are merged).", \
		OBJ ("\"paths\":{\"type\":\"array\",\"items\":" PATH ",\"minItems\":1}", "\"paths\""), 0x22 }, \
	{ "culling_rebuild", "Repartition static objects, lights and sounds; optionally build the dynamic-object culling system from pathfind start points; " \
		"then verify the culling systems.", \
		OBJ ("\"dynamic\":" MORE_BOOL, ""), 0x24 }, \
	{ "pathfind_raw_sectors", "Build the raw pathfind sectors only (no portals), to check coverage.", \
		OBJ ("", ""), 0x24 }, \
	{ "flight_data_generate", "Generate flight data (the height map flying vehicles use).", \
		OBJ ("", ""), 0x24 }, \
	{ "pathfind_discard", "Throw away the level's pathfind data.", \
		OBJ ("", ""), 0x22 }, \
	{ "pathfind_import", "Import pathfind data from a file.", \
		OBJ ("\"path\":" PATH, "\"path\""), 0x22 }, \
	{ "pathfind_show_sectors", "Show or hide pathfind sectors in the 3D view (for render_view).", \
		OBJ ("\"show\":" MORE_BOOL, "\"show\""), 0x20 }, \
	{ "string_add", "Add a string to the strings database (category name, or none). Like strings_add, for one string.", \
		OBJ ("\"name\":" MORE_TEXT ",\"text\":" MORE_TEXT ",\"category\":" MORE_TEXT, "\"name\",\"text\""), 0x22 }, \
	{ "string_category_add", "Add a string category.", \
		OBJ ("\"name\":" MORE_TEXT, "\"name\""), 0x22 }, \
	{ "string_ids_export", "Write the string IDs as a C header (string_ids.h) for scripts.", \
		OBJ ("\"path\":" PATH, "\"path\""), 0x22 }, \
	{ "string_ids_import", "Read string IDs from a C header into the strings database.", \
		OBJ ("\"path\":" PATH, "\"path\""), 0x22 }, \
	{ "strings_missing_translations", "Write a report of strings with no translation in a language (1 = French, 2 = German, ...).", \
		OBJ ("\"path\":" PATH ",\"language\":{\"type\":\"integer\",\"minimum\":1}", "\"path\""), 0x22 }, \
	{ "report_file_usage", "Write a report of which asset files the level uses.", \
		OBJ ("\"path\":" PATH, "\"path\""), 0x22 }, \
	{ "always_export", "Export the always files (always.dat and friends) to a folder.", \
		OBJ ("\"folder\":" PATH, "\"folder\""), 0x26 }, \
	{ "package_include", "List the extra files packed into an exported .mix, or add one (file name or mask). Same as level_include.", \
		OBJ ("\"file\":" MORE_TEXT, ""), 0x20 }, \
	{ "asset_checkin", "Check a changed file of the mod package into the asset database, with a comment.", \
		OBJ ("\"file\":" MORE_TEXT ",\"comment\":" MORE_TEXT, "\"file\""), 0x22 }, \
	{ "level_autosave", "Write a recovery copy of the open level now. Returns its path.", \
		OBJ ("", ""), 0x22 }, \
	{ "git_remote", "Test, pull from or push to the asset database's Git remote. Push only when the user has asked for that push in this " \
		"conversation.", \
		OBJ ("\"action\":{\"type\":\"string\",\"enum\":[\"test\",\"pull\",\"push\"]}", "\"action\""), 0x26 }, \
	{ "groups_list", "List object groups and their members.", \
		OBJ ("", ""), 0x21 }, \
	{ "group_create", "Make a group from objects (selects them, then adds them to the group).", \
		OBJ ("\"name\":" MORE_TEXT ",\"ids\":" IDS, "\"name\",\"ids\""), 0x20 }, \
	{ "group_select", "Select a group's objects.", \
		OBJ ("\"name\":" MORE_TEXT, "\"name\""), 0x20 }, \
	{ "group_delete", "Delete a group (its objects stay).", \
		OBJ ("\"name\":" MORE_TEXT, "\"name\""), 0x20 }, \
	{ "camera_settings", "Camera: mode (default, fly, orbit), automatic view distance on or off, level the camera, and move it to the VIS camera.", \
		OBJ ("\"mode\":{\"type\":\"string\",\"enum\":[\"default\",\"fly\",\"orbit\"]},\"auto_view_distance\":" MORE_BOOL ",\"level\":" MORE_BOOL \
			",\"vis_camera\":" MORE_BOOL, ""), 0x20 }, \
	{ "harvester_check", "Check everything a team's harvester needs for its loop: the refinery controller and its harvester preset, dock point, unload " \
		"animation, tiberium field zone, war factory or airstrip with creation point, construction zone and delivery waypath, pathfind " \
		"data, and vehicle routes dock to field, field to dock and factory to dock. Each check says how to fix it.", \
		OBJ ("\"team\":{\"type\":\"string\",\"enum\":[\"gdi\",\"nod\",\"both\"]},\"test_routes\":" MORE_BOOL, ""), 0x21 }, \
	{ "harvester_setup", "Set up a team's whole harvester loop with nothing placed by hand. Places what is missing: the refinery and factory building " \
		"controllers (on the team's building meshes), the refinery dock point (7 m out from the REF_TIB_DUMP animation; the harvester " \
		"backs in along heading_deg), the tiberium field zone (over the nearest tiberium, else 20 m beyond the dock), the factory " \
		"creation point, the construction zone and a ground-vehicle delivery waypath out of the factory. Give dock, field, creation, " \
		"construction or path to override a part. generate_pathfind regenerates pathfind afterwards so the route checks can run. Ends " \
		"with harvester_check.", \
		OBJ ("\"team\":{\"type\":\"string\",\"enum\":[\"gdi\",\"nod\"]},\"dock\":{\"type\":\"object\",\"properties\":{\"position\":" VEC ",\"heading_deg\":" \
			NUM "},\"required\":[\"position\",\"heading_deg\"],\"additionalProperties\":false},\"field\":{\"type\":\"object\",\"properties\":{\"center\":" VEC \
			",\"size\":" MORE_PAIR "},\"required\":[\"center\"],\"additionalProperties\":false},\"creation\":{\"type\":\"object\",\"properties\":{\"position\":" \
			VEC ",\"heading_deg\":" NUM \
			"},\"required\":[\"position\",\"heading_deg\"],\"additionalProperties\":false},\"construction\":{\"type\":\"object\",\"properties\":{\"center\":" \
			VEC ",\"size\":" MORE_PAIR "},\"required\":[\"center\"],\"additionalProperties\":false},\"path\":{\"type\":\"array\",\"items\":" VEC \
			"},\"generate_pathfind\":" MORE_BOOL, "\"team\""), 0x20 }, \
	{ "camera_goto", "Move the editor camera to an object (Goto Object) or to a position (Goto Location). Give id or position.", \
		OBJ ("\"id\":" ID_OR_NAME ",\"position\":" VEC, ""), 0x20 }, \
	{ "object_sphere", "Read or set the attenuation sphere radius (metres) of a light or a sound (Increase/Decrease Sphere).", \
		OBJ ("\"id\":" ID_OR_NAME ",\"radius\":" NUM, "\"id\""), 0x20 }, \
	{ "object_settings", "Read or change the settings a placed light or sound keeps for itself, apart from its preset (the third tab of its settings " \
		"dialog). Without parameter, lists the settings. Other objects: use object_set_script, zone_set_size, " \
		"object_rename/comment/set_position or preset_set.", \
		OBJ ("\"id\":" ID_OR_NAME \
			",\"parameter\":{\"type\":[\"string\",\"integer\"],\"description\":\"Name or index\"},\"value\":{\"type\":[\"string\",\"number\",\"boolean\"]}", \
			"\"id\""), 0x20 }, \
	{ "path_test_objects", "Test Goto: can a soldier (or a vehicle) get from one object to another on the pathfind data? animate also walks the object " \
		"there in the editor, as the menu command does (that moves it in the level; undo afterwards).", \
		OBJ ("\"from\":" ID_OR_NAME ",\"to\":" ID_OR_NAME ",\"vehicle\":" MORE_BOOL ",\"animate\":" MORE_BOOL, "\"from\",\"to\""), 0x21 }, \
	{ "vis_report", "VIS debug report: VIS points, bad points and the worst samples with their positions.", \
		OBJ ("\"limit\":" MORE_COUNT, ""), 0x21 }, \
	{ "vis_run_job", "Run a VIS farm job file (.job), as VIS > Run Job File. It loads the job's level.", \
		OBJ ("\"path\":" PATH, "\"path\""), 0x34 }, \
	{ "vis_remap_export", "Export the VIS remap table (.vrt).", \
		OBJ ("\"path\":" PATH, "\"path\""), 0x22 }, \
	{ "vis_remap_import", "Import a VIS remap table (.vrt).", \
		OBJ ("\"path\":" PATH, "\"path\""), 0x22 }, \
	{ "asset_tree", "Read, or set, the editor's asset folder (File > Change Asset Tree). Setting it is saved for every later editor session; " \
		"restart the editor afterwards.", \
		OBJ ("\"path\":{\"type\":\"string\",\"description\":\"Absolute folder path\"}", ""), 0x20 }, \
	{ "asset_database", "Read, or set, the editor's asset database file (Select Asset Database). Setting it is saved and takes effect when the editor " \
		"restarts.", \
		OBJ ("\"path\":{\"type\":\"string\",\"description\":\"Absolute file path\"}", ""), 0x20 }, \
	{ "levels_batch_export", "Export several levels to .mix files (File > Batch Export). Each level is opened in turn, so save the open level first; the " \
		"last one stays open.", \
		OBJ ("\"levels\":{\"type\":\"array\",\"items\":" PATH ",\"minItems\":1},\"output_dir\":" PATH ",\"subfolders\":" MORE_BOOL, \
			"\"levels\",\"output_dir\""), 0x36 }, \
	{ "strings_export_language", "Export one language version of the strings (File > Export Language Version): game strings go into a strings database in the " \
		"given file's folder; installer: true writes the installer strings to the file itself.", \
		OBJ ("\"path\":" PATH \
			",\"language\":{\"type\":\"string\",\"enum\":[\"english\",\"french\",\"german\",\"spanish\",\"chinese\",\"japanese\",\"korean\"]},\"installer\":" \
			MORE_BOOL, "\"path\",\"language\""), 0x22 }, \
	{ "string_voice", "The voice sound (a sound preset) and animation played with a string. Without sound and animation it only shows them; sound " \
		"\"none\" takes the voice off.", \
		OBJ ("\"string\":{\"type\":[\"integer\",\"string\"]},\"sound\":" MORE_TEXT ",\"animation\":" MORE_TEXT, "\"string\""), 0x20 }, \
	{ "more_tools", "Further editor tools that are not in this list. Call any of them by its own name, or with tool and args here. Get the " \
		"arguments first with describe: a list of names. " \
		"Objects: objects_lock, objects_select_same, objects_export, objects_import, tiles_export, object_sphere (of a light or sound), " \
		"object_settings (a light's or sound's own), groups_list, group_create, group_select, group_delete. " \
		"Buildings: building_points, building_add_point, building_move_point, building_remove_point, harvester_check, harvester_setup (a team's " \
		"whole harvester loop). " \
		"Sky and light: level_background (music, time, clouds, fog, wind, rain), level_lighting (sun, ambient), light_solve, lightmaps, lights_export, lights_import. " \
		"VIS and pathfind: vis_discard, vis_optimize, vis_stats, vis_report, vis_point, vis_import, vis_run_job, vis_remap_export, vis_remap_import, " \
		"culling_rebuild, pathfind_raw_sectors, pathfind_discard, pathfind_import, pathfind_show_sectors, path_test_objects, flight_data_generate. " \
		"IDs: ids_check, ids_fix, ids_remap, ids_start. " \
		"Camera: camera_goto, camera_settings. " \
		"Strings: string_add, string_voice, string_category_add, string_ids_export, string_ids_import, strings_missing_translations, strings_export_language. " \
		"Mod and files: package_include, always_export, levels_batch_export, report_file_usage, level_autosave, asset_checkin, git_remote, asset_tree, asset_database.", \
		OBJ ("\"describe\":{\"type\":\"array\",\"items\":" MORE_TEXT "},\"tool\":" MORE_TEXT ",\"args\":{\"type\":\"object\"}", ""), 0x01 }

#endif
