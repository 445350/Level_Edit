// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __ASSISTANT_MISSION_TOOLS_H
#define __ASSISTANT_MISSION_TOOLS_H

#include <string>

class AJson;

bool	AssistantMission_Is_Tool (const std::string &name);
bool	AssistantMission_Run (const std::string &name, const AJson &args, std::string &result, std::string &error);

std::string	AssistantMission_Runs_Code (const std::string &name, const AJson &args);
bool			AssistantMission_Code_Allowed (void);
void			AssistantMission_Allow_Code (void);

void	AssistantMission_Wait (const std::string &name, const AJson &args, const volatile long &stop);

const char *	AssistantMission_Prompt (void);

#define MISSION_OBJ(props, req)	"{\"type\":\"object\",\"properties\":{" props "},\"required\":[" req "],\"additionalProperties\":false}"
#define MISSION_ID		"{\"type\":[\"integer\",\"string\"],\"description\":\"ID or name\"}"
#define MISSION_TEXT		"{\"type\":\"string\"}"
#define MISSION_NUM		"{\"type\":\"number\"}"
#define MISSION_BOOL		"{\"type\":\"boolean\"}"
#define MISSION_VEC		"{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3}"
#define MISSION_TIME		"{\"type\":[\"number\",\"string\"]}"
#define MISSION_PAIR		"{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":2,\"maxItems\":2}"

#define MISSION_CONVERSATION \
	"\"name\":" MISSION_TEXT ",\"state\":{\"type\":\"string\",\"enum\":[\"idle\",\"secondary\",\"search\",\"combat\"]}," \
	"\"orators\":{\"type\":\"array\",\"description\":\"the speakers\",\"items\":" MISSION_OBJ ("\"slot\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":5}," \
		"\"type\":{\"type\":\"integer\"},\"invisible\":" MISSION_BOOL, "\"slot\"") "}," \
	"\"remarks\":{\"type\":\"array\",\"description\":\"the lines, in order\",\"items\":" MISSION_OBJ ("\"orator\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":5}," \
		"\"string\":{\"type\":[\"string\",\"integer\"],\"description\":\"string name or ID\"},\"animation\":" MISSION_TEXT, "\"orator\",\"string\"") "}," \
	"\"look_at\":{\"type\":\"integer\"},\"innate\":" MISSION_BOOL ",\"key\":" MISSION_BOOL ",\"interruptable\":" MISSION_BOOL "," \
	"\"probability\":" MISSION_NUM ",\"priority\":{\"type\":\"integer\"},\"max_dist\":" MISSION_NUM

#define ASSISTANT_MISSION_TOOLS \
	{ "object_scripts", "The scripts on an object or spawner, with their parameters.", \
		MISSION_OBJ ("\"id\":" MISSION_ID, "\"id\""), 0x01 }, \
	{ "object_set_script", "Change the parameters of a script on an object or spawner. params: one comma-separated string in the script's order.", \
		MISSION_OBJ ("\"id\":" MISSION_ID ",\"script\":{\"type\":[\"integer\",\"string\"],\"description\":\"index or name\"},\"params\":" MISSION_TEXT, \
			"\"id\",\"script\",\"params\""), 0 }, \
	{ "object_remove_script", "Take a script (index or name) off an object or spawner.", \
		MISSION_OBJ ("\"id\":" MISSION_ID ",\"script\":{\"type\":[\"integer\",\"string\"]}", "\"id\",\"script\""), 0 }, \
	{ "scripts_list", "The scripts in the mod's script DLL whose name contains filter, with their parameters and defaults (first 150).", \
		MISSION_OBJ ("\"filter\":" MISSION_TEXT, ""), 0x01 }, \
	{ "zone_set_size", "Set a zone's size in metres (full width, depth and height).", \
		MISSION_OBJ ("\"id\":" MISSION_ID ",\"size\":" MISSION_VEC, "\"id\",\"size\""), 0 }, \
	{ "path_test", "Ask the pathfinder for a route between two points for a soldier or a vehicle. Needs pathfind data.", \
		MISSION_OBJ ("\"start\":" MISSION_VEC ",\"end\":" MISSION_VEC ",\"vehicle\":" MISSION_BOOL, "\"start\",\"end\""), 0x01 }, \
	{ "level_settings", "Get or set the level's start and respawn scripts, map screen title (string), texture, scale and centre, and VTOL. " \
		"Empty text clears a setting.", \
		MISSION_OBJ ("\"start_script\":" MISSION_TEXT ",\"respawn_script\":" MISSION_TEXT ",\"map_title\":{\"type\":[\"integer\",\"string\"]}," \
			"\"map_texture\":" MISSION_TEXT ",\"map_scale\":" MISSION_PAIR ",\"map_center\":" MISSION_PAIR ",\"vtol\":" MISSION_BOOL, ""), 0 }, \
	{ "spawn_points", "A spawner's extra spawn points: list, add, move or remove. Each spawn uses one of them. All return the points. " \
		"Give position and heading_deg, or points to add several.", \
		MISSION_OBJ ("\"action\":{\"type\":\"string\",\"enum\":[\"list\",\"add\",\"move\",\"remove\"]},\"spawner\":" MISSION_ID "," \
			"\"index\":{\"type\":\"integer\",\"minimum\":0,\"description\":\"for move and remove\"},\"position\":" MISSION_VEC ",\"heading_deg\":" MISSION_NUM "," \
			"\"points\":{\"type\":\"array\",\"description\":\"for add\",\"items\":" \
			MISSION_OBJ ("\"position\":" MISSION_VEC ",\"heading\":" MISSION_NUM, "\"position\"") "}", "\"action\",\"spawner\""), 0 }, \
	{ "strings_list", "Strings (ID, name, English text, category) whose name or text contains filter (first 200), and the categories.", \
		MISSION_OBJ ("\"filter\":" MISSION_TEXT, ""), 0x01 }, \
	{ "strings_add", "Add strings to the mod's strings database: dialogue, objectives, names. Names look like IDS_M99_LOGAN_01. sound is a sound " \
		"preset that speaks the line, animation the speaker's gesture. Saved at once.", \
		MISSION_OBJ ("\"strings\":{\"type\":\"array\",\"minItems\":1,\"maxItems\":200,\"items\":" MISSION_OBJ ("\"name\":" MISSION_TEXT "," \
			"\"text\":" MISSION_TEXT ",\"category\":" MISSION_TEXT ",\"sound\":" MISSION_TEXT ",\"animation\":" MISSION_TEXT, "\"name\",\"text\"") "}", \
			"\"strings\""), 0x02 }, \
	{ "string_set", "Change a string: its English text, the sound preset that speaks it, or the speaker's animation (none clears). Saved at once.", \
		MISSION_OBJ ("\"string\":{\"type\":[\"integer\",\"string\"]},\"text\":" MISSION_TEXT ",\"sound\":" MISSION_TEXT ",\"animation\":" MISSION_TEXT, \
			"\"string\""), 0x02 }, \
	{ "string_get", "One string with its sound preset and animation.", \
		MISSION_OBJ ("\"string\":{\"type\":[\"integer\",\"string\"]}", "\"string\""), 0x01 }, \
	{ "string_delete", "Delete a string. Saved at once.", \
		MISSION_OBJ ("\"string\":{\"type\":[\"integer\",\"string\"]}", "\"string\""), 0x02 }, \
	{ "conversations_list", "The conversations: global ones and this level's own.", \
		MISSION_OBJ ("\"category\":{\"type\":\"string\",\"enum\":[\"all\",\"global\",\"level\"]}", ""), 0x01 }, \
	{ "conversation_get", "One conversation in full: speakers, lines with their text, options.", \
		MISSION_OBJ ("\"id\":" MISSION_ID, "\"id\""), 0x01 }, \
	{ "conversation_create", "Add a conversation to this level. Scripts start it by name; speakers are orator slots 0 to 5. invisible is a speaker " \
		"on the radio.", MISSION_OBJ (MISSION_CONVERSATION, "\"name\""), 0 }, \
	{ "conversation_update", "Change one of this level's conversations. Orators or remarks, when given, replace the whole list.", \
		MISSION_OBJ ("\"id\":" MISSION_ID "," MISSION_CONVERSATION, "\"id\""), 0 }, \
	{ "conversation_delete", "Delete one of this level's conversations.", \
		MISSION_OBJ ("\"id\":" MISSION_ID, "\"id\""), 0 }, \
	{ "mission_file", "The mission's source files in the mod: scripts (.cpp, .h) and cinematics (.txt), by plain name. list; read (first_line, " \
		"line_count); search (text, in the mod or with kit=true in Westwood's source); write (text = the whole file); edit (old_text, found " \
		"once, becomes new_text); delete is not possible. Names starting with kit: read Westwood's script source, for example kit:Mission01.cpp.", \
		MISSION_OBJ ("\"action\":{\"type\":\"string\",\"enum\":[\"list\",\"read\",\"search\",\"write\",\"edit\"]},\"name\":" MISSION_TEXT "," \
			"\"text\":" MISSION_TEXT ",\"old_text\":" MISSION_TEXT ",\"new_text\":" MISSION_TEXT ",\"kit\":" MISSION_BOOL "," \
			"\"first_line\":{\"type\":\"integer\",\"minimum\":1},\"line_count\":{\"type\":\"integer\",\"minimum\":1}", "\"action\""), 0 }, \
	{ "fixed_camera_create", "Make a cinematic with a camera that stands still, for every player who is in the game: makes the camera, its cinematic " \
		"<name>.txt and the object that starts it at the start of the map, and puts the files on the include list. Without position, heading_deg or " \
		"tilt_deg (down is positive) it takes them from the editor's own view. start (default 5) and length (default 10): seconds after the start of " \
		"the map. The same name again changes the camera. Needs TT 4.x scripts in the game.", \
		MISSION_OBJ ("\"name\":{\"type\":\"string\",\"description\":\"at most 11 letters, digits, _ and -\"},\"position\":" MISSION_VEC "," \
			"\"heading_deg\":" MISSION_NUM ",\"tilt_deg\":{\"type\":\"number\",\"minimum\":-89,\"maximum\":89}," \
			"\"start\":{\"type\":\"number\",\"minimum\":0},\"length\":{\"type\":\"number\",\"minimum\":0.5}", "\"name\""), 0 }, \
	{ "cinematic_music", "Play chosen parts of music during a cinematic (a .txt, for example one from fixed_camera_create), for every player. Each part " \
		"plays from..to of file, starting at 'at'. 'at' counts from the start of the cinematic (the start of the map for one from " \
		"fixed_camera_create), NOT from when its camera comes on: never add the camera's start to it. Times are seconds or \"m:ss\". The parts " \
		"are cut out of the .mp3 or .wav into the mod. file: a full path, a path in the mod, or the name of one of the game's own tracks. parts " \
		"replaces all of the cinematic's earlier parts; [] takes the music off; without parts it shows them. The map's own music does not come back by itself.", \
		MISSION_OBJ ("\"name\":" MISSION_TEXT ",\"parts\":{\"type\":\"array\",\"maxItems\":20,\"items\":" \
			MISSION_OBJ ("\"file\":" MISSION_TEXT ",\"at\":" MISSION_TIME ",\"from\":" MISSION_TIME ",\"to\":" MISSION_TIME ",\"fade_in\":" MISSION_TIME, \
			"\"file\",\"at\",\"from\",\"to\"") "}", "\"name\""), 0 }, \
	{ "scripts_build", "Compile the mod's script source together with Westwood's into the mod's Scripts\\\\scripts2.dll (on a TT game it goes beside TT's scripts.dll) and load it, so its scripts can " \
		"be put on objects. Returns compiler errors to fix. check_only compiles without loading. Takes up to a minute.", \
		MISSION_OBJ ("\"check_only\":" MISSION_BOOL, ""), 0x02 | 0x04 }, \
	{ "package_export", "Export the whole mod package (.pkg), with its scripts and strings.", \
		MISSION_OBJ ("\"path\":" MISSION_TEXT, "\"path\""), 0x02 | 0x04 }, \
	{ "game_test", "Run the open level in a separate test copy of the game, minimised and muted, and watch for faults: missing objects, scripts, " \
		"presets, conversations and files, objects that fall through the ground, crashes. Only when the user asked for a test. steps play the " \
		"mission: go (to an object or zone), visit (a position), poke, kill, custom (a custom event), wait. It returns at once; then call " \
		"game_test_report with wait.", \
		MISSION_OBJ ("\"seconds\":{\"type\":\"integer\",\"minimum\":10,\"maximum\":1800},\"immortal\":" MISSION_BOOL "," \
			"\"steps\":{\"type\":\"array\",\"maxItems\":200,\"items\":" MISSION_OBJ ("\"do\":{\"type\":\"string\"," \
			"\"enum\":[\"go\",\"visit\",\"poke\",\"kill\",\"custom\",\"wait\"]},\"id\":{\"type\":\"integer\"},\"position\":" MISSION_VEC "," \
			"\"type\":{\"type\":\"integer\"},\"param\":{\"type\":\"integer\"},\"wait\":{\"type\":\"number\",\"description\":\"seconds before the next step (default 2)\"}", \
			"\"do\"") "}", ""), 0x02 | 0x04 }, \
	{ "game_test_report", "The faults and events of the running or last game test. wait: seconds to wait for its end (up to 300).", \
		MISSION_OBJ ("\"wait\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":300}", ""), 0x01 }, \
	{ "game_test_stop", "Stop the running game test.", MISSION_OBJ ("", ""), 0 }, \
	{ "game_test_setup", "Get or set the test game: the .exe of a separate copy of the game (never the installed one), and its arguments with {map}. " \
		"Ask the user for the path.", \
		MISSION_OBJ ("\"exe\":" MISSION_TEXT ",\"arguments\":" MISSION_TEXT, ""), 0 }

#endif
