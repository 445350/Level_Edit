// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "AssistantMissionTools.h"
#include "AssistantJson.h"
#include "AssistantNet.h"
#include "editormissioncommands.h"
#include "editorbatch.h"
#include <stdio.h>
#include <vector>

using namespace AssistantNet;

namespace
{

class MissionErrorClass
{
public:
	MissionErrorClass (const std::string &text) : Text (text) {}
	std::string Text;
};


std::string
Quote (const std::string &text)
{
	if (text.find_first_of ("\"\r\n") != std::string::npos) {
		throw MissionErrorClass ("text cannot contain double quotes or line breaks here; use ' or \\n written as two characters");
	}
	return (text.empty () || text.find_first_of (" \t#") != std::string::npos) ? "\"" + text + "\"" : text;
}


std::string
Plain (const AJson &args, const char *name)
{
	const AJson *value = args.Get (name);
	if (value == NULL) {
		throw MissionErrorClass (std::string (name) + " is missing");
	}
	return value->Is_String () ? Utf8_To_Ansi (value->String) : value->Dump ();
}


std::string
Token (const AJson &args, const char *name)
{
	return Quote (Plain (args, name));
}


std::string
Number (double value)
{
	char text[64];
	::sprintf (text, "%.9g", value);
	return text;
}


std::string
Numbers (const AJson &args, const char *name, size_t count)
{
	const AJson *value = args.Get (name);
	if (value == NULL || !value->Is_Array () || value->Items.size () != count) {
		throw MissionErrorClass (std::string (name) + ((count == 3) ? " must be [x,y,z]" : " must be two numbers"));
	}
	std::string text;
	for (size_t index = 0; index < count; index ++) {
		if (!value->Items[index].Is_Number ()) {
			throw MissionErrorClass (std::string (name) + " must hold numbers");
		}
		text += " " + Number (value->Items[index].Number);
	}
	return text;
}


std::string
Run_Line (const std::string &line)
{
	std::string result;
	std::string error;
	if (!EditorBatchClass::Run_Command (line.c_str (), result, error)) {
		throw MissionErrorClass (error.empty () ? "the command failed" : error);
	}
	return result.empty () ? "true" : result;
}


std::string
Checked (bool ok, const std::string &result, const std::string &error)
{
	if (!ok) {
		throw MissionErrorClass (error);
	}
	return result;
}



std::string
Conversation_Options (const AJson &args)
{
	std::vector<std::string> parts;
	if (args.Has ("name") && args.Has ("id")) {
		parts.push_back ("name=" + Plain (args, "name"));
	}
	if (args.Has ("state")) {
		parts.push_back ("state=" + Plain (args, "state"));
	}
	const AJson *orators = args.Get ("orators");
	for (size_t index = 0; orators != NULL && index < orators->Items.size (); index ++) {
		const AJson &orator = orators->Items[index];
		std::string text = "orator=" + Plain (orator, "slot");
		text += orator.Has ("type") ? ":" + Plain (orator, "type") : "";
		text += orator.Get_Bool ("invisible") ? ":invisible" : "";
		parts.push_back (text);
	}
	const AJson *remarks = args.Get ("remarks");
	for (size_t index = 0; remarks != NULL && index < remarks->Items.size (); index ++) {
		const AJson &remark = remarks->Items[index];
		std::string text = "remark=" + Plain (remark, "orator") + ":" + Plain (remark, "string");
		text += !remark.Get_String ("animation").empty () ? ":" + Plain (remark, "animation") : "";
		parts.push_back (text);
	}
	static const char *keys[][2] = { { "look_at", "look" }, { "probability", "probability" }, { "priority", "priority" }, { "max_dist", "maxdist" } };
	for (int index = 0; index < 4; index ++) {
		if (args.Has (keys[index][0])) {
			parts.push_back (std::string (keys[index][1]) + "=" + Plain (args, keys[index][0]));
		}
	}
	static const char *switches[] = { "innate", "key", "interruptable" };
	for (int index = 0; index < 3; index ++) {
		if (args.Has (switches[index])) {
			parts.push_back (std::string (switches[index]) + (args.Get_Bool (switches[index]) ? "=yes" : "=no"));
		}
	}
	std::string line;
	for (size_t index = 0; index < parts.size (); index ++) {
		line += " " + Quote (parts[index]);
	}
	return line;
}


void
Set_Voice (const std::string &string_name, const AJson &args)
{
	if (args.Has ("sound") || args.Has ("animation")) {
		Run_Line ("string-voice " + string_name + " " + (args.Has ("sound") ? Token (args, "sound") : std::string ("-")) +
			(args.Has ("animation") ? " " + Token (args, "animation") : std::string ()));
	}
	return ;
}


std::string
Strings_Add (const AJson &args)
{
	const AJson *strings = args.Get ("strings");
	std::string done = "[";
	std::string problems = "[";
	for (size_t index = 0; strings != NULL && index < strings->Items.size (); index ++) {
		const AJson &entry = strings->Items[index];
		std::string name = entry.Get_String ("name");
		try {
			if (entry.Has ("category") && entry.Get_String ("category") != "-") {
				Run_Line ("string-category " + Token (entry, "category"));
			}
			Run_Line ("string-add " + Token (entry, "name") + " " + (entry.Has ("category") ? Token (entry, "category") : std::string ("-")) +
				" " + Token (entry, "text"));
			done += (done.size () > 1 ? "," : "") + AJson::Make_String (name).Dump ();
			Set_Voice (Token (entry, "name"), entry);
		} catch (const MissionErrorClass &error) {
			problems += (problems.size () > 1 ? "," : "") + AJson::Make_String (name + ": " + Ansi_To_Utf8 (error.Text)).Dump ();
		}
	}
	return Utf8_To_Ansi ("{\"added\":" + done + "],\"problems\":" + problems + "]}");
}


std::string
Spawn_Points (const AJson &args)
{
	std::string action = args.Get_String ("action");
	std::string spawner = " " + Token (args, "spawner");
	if (action == "list") {
		return Run_Line ("spawn-points" + spawner);
	}
	if (action == "remove") {
		return Run_Line ("spawn-point-remove" + spawner + " " + Token (args, "index"));
	}
	const AJson *points = args.Get ("points");
	if (args.Has ("position")) {
		std::string place = Numbers (args, "position", 3) + " " + Number (args.Get_Number ("heading_deg", 0));
		return Run_Line ((action == "move") ? "spawn-point-move" + spawner + " " + Token (args, "index") + place : "spawn-point-add" + spawner + place);
	}
	if (points == NULL || points->Items.empty ()) {
		throw MissionErrorClass ("position is missing");
	}
	std::string result;
	for (size_t index = 0; index < points->Items.size (); index ++) {
		const AJson &point = points->Items[index];
		std::string place = Numbers (point, "position", 3) + " " + Number (point.Get_Number ("heading", 0));
		if (action == "move") {
			return Run_Line ("spawn-point-move" + spawner + " " + Token (args, "index") + place);
		}
		result = Run_Line ("spawn-point-add" + spawner + place);
	}
	return result;
}


std::string
Mission_File (const AJson &args)
{
	std::string action = args.Get_String ("action");
	std::string result;
	std::string error;
	bool ok = false;
	if (action == "list") {
		ok = EditorMission_List_Files (result, error);
	} else if (action == "search") {
		ok = EditorMission_Search_Files (Plain (args, "text"), args.Get_Bool ("kit"), result, error);
	} else if (action == "read") {
		ok = EditorMission_Read_File (Plain (args, "name"), (int)args.Get_Number ("first_line", 1), (int)args.Get_Number ("line_count", 0), result, error);
	} else if (action == "write") {
		ok = EditorMission_Write_File (Plain (args, "name"), Plain (args, "text"), result, error);
	} else if (action == "edit") {
		ok = EditorMission_Edit_File (Plain (args, "name"), Plain (args, "old_text"), Plain (args, "new_text"), result, error);
	} else {
		error = "unknown action " + action;
	}
	return Checked (ok, result, error);
}


std::string
Fixed_Camera (const AJson &args)
{
	std::string line = "fixed-camera " + Token (args, "name") + (args.Has ("position") ? Numbers (args, "position", 3) : std::string (" - - -"));
	static const char *keys[] = { "heading_deg", "tilt_deg", "start", "length" };
	for (int index = 0; index < 4; index ++) {
		line += args.Has (keys[index]) ? " " + Token (args, keys[index]) : std::string (" -");
	}
	return Run_Line (line);
}


std::string
Cinematic_Music (const AJson &args)
{
	std::string line = "cinematic-music " + Token (args, "name");
	const AJson *parts = args.Get ("parts");
	if (parts != NULL && parts->Items.empty ()) {
		line += " none";
	}
	for (size_t index = 0; parts != NULL && index < parts->Items.size (); index ++) {
		const AJson &part = parts->Items[index];
		line += " " + Token (part, "at") + " " + Token (part, "from") + " " + Token (part, "to") + " " +
			(part.Has ("fade_in") ? Token (part, "fade_in") : std::string ("0")) + " " + Token (part, "file");
	}
	return Run_Line (line);
}


std::string
Game_Test (const AJson &args)
{
	std::string plan = args.Get_Bool ("immortal") ? "immortal\r\n" : "";
	const AJson *steps = args.Get ("steps");
	for (size_t index = 0; steps != NULL && index < steps->Items.size (); index ++) {
		const AJson &step = steps->Items[index];
		std::string kind = step.Get_String ("do");
		std::string line = kind;
		if (kind == "visit") {
			line += Numbers (step, "position", 3);
		} else if (kind == "custom") {
			line += " " + Number (step.Get_Number ("id", 0)) + " " + Number (step.Get_Number ("type", 0)) + " " + Number (step.Get_Number ("param", 0));
		} else if (kind == "go" || kind == "poke" || kind == "kill") {
			line += " " + Plain (step, "id");
		} else if (kind != "wait") {
			throw MissionErrorClass ("unknown step " + kind);
		}
		plan += line + " " + Number (step.Get_Number ("wait", 2)) + "\r\n";
	}
	std::string path = MissionFiles::Own_Folder ("game-test") + "\\plan.txt";
	if (!MissionFiles::Write_Whole (path, plan)) {
		throw MissionErrorClass ("could not write " + path);
	}
	return Run_Line ("game-test " + Number (args.Get_Number ("seconds", 60)) + " " + Quote (path));
}


std::string
Level_Settings (const AJson &args)
{
	std::string line = "level-settings";
	static const char *texts[] = { "start_script", "respawn_script", "map_title", "map_texture" };
	for (int index = 0; index < 4; index ++) {
		if (args.Has (texts[index])) {
			std::string value = Plain (args, texts[index]);
			line += std::string (" ") + texts[index] + " " + (value.empty () ? "none" : Quote (value));
		}
	}
	line += args.Has ("map_scale") ? " map_scale" + Numbers (args, "map_scale", 2) : "";
	line += args.Has ("map_center") ? " map_center" + Numbers (args, "map_center", 2) : "";
	line += args.Has ("vtol") ? (args.Get_Bool ("vtol") ? " vtol on" : " vtol off") : "";
	return Run_Line (line);
}


std::string
Run_Tool (const std::string &name, const AJson &args)
{
	if (name == "object_scripts") {
		return Run_Line ("scripts " + Token (args, "id"));
	}
	if (name == "object_set_script") {
		return Run_Line ("set-script " + Token (args, "id") + " " + Token (args, "script") + " " + Token (args, "params"));
	}
	if (name == "object_remove_script") {
		return Run_Line ("remove-script " + Token (args, "id") + " " + Token (args, "script"));
	}
	if (name == "scripts_list") {
		return Run_Line ("script-list" + (args.Has ("filter") ? " " + Token (args, "filter") : std::string ()));
	}
	if (name == "zone_set_size") {
		return Run_Line ("zone-size " + Token (args, "id") + Numbers (args, "size", 3));
	}
	if (name == "path_test") {
		return Run_Line ("path-test" + Numbers (args, "start", 3) + Numbers (args, "end", 3) + (args.Get_Bool ("vehicle") ? " vehicle" : " human"));
	}
	if (name == "level_settings") {
		return Level_Settings (args);
	}
	if (name == "spawn_points") {
		return Spawn_Points (args);
	}
	if (name == "strings_list") {
		return Run_Line ("strings" + (args.Has ("filter") ? " " + Token (args, "filter") : std::string ()));
	}
	if (name == "strings_add") {
		return Strings_Add (args);
	}
	if (name == "string_set") {
		if (args.Has ("text")) {
			Run_Line ("string-set " + Token (args, "string") + " " + Token (args, "text"));
		}
		Set_Voice (Token (args, "string"), args);
		return Run_Line ("string-voice " + Token (args, "string"));
	}
	if (name == "string_get") {
		return Run_Line ("string-voice " + Token (args, "string"));
	}
	if (name == "string_delete") {
		return Run_Line ("string-delete " + Token (args, "string"));
	}
	if (name == "conversations_list") {
		return Run_Line ("conversations " + args.Get_String ("category", "all"));
	}
	if (name == "conversation_get") {
		return Run_Line ("conversation " + Token (args, "id"));
	}
	if (name == "conversation_create") {
		return Run_Line ("conversation-add " + Token (args, "name") + Conversation_Options (args));
	}
	if (name == "conversation_update") {
		return Run_Line ("conversation-set " + Token (args, "id") + Conversation_Options (args));
	}
	if (name == "conversation_delete") {
		return Run_Line ("conversation-delete " + Token (args, "id"));
	}
	if (name == "mission_file") {
		return Mission_File (args);
	}
	if (name == "fixed_camera_create") {
		return Fixed_Camera (args);
	}
	if (name == "cinematic_music") {
		return Cinematic_Music (args);
	}
	if (name == "scripts_build") {
		return Run_Line (args.Get_Bool ("check_only") ? "script-build check" : "script-build");
	}
	if (name == "package_export") {
		return Run_Line ("export-package " + Token (args, "path"));
	}
	if (name == "game_test") {
		return Game_Test (args);
	}
	if (name == "game_test_report") {
		return Run_Line ("game-test-report");
	}
	if (name == "game_test_stop") {
		return Run_Line ("game-test-stop");
	}
	if (name == "game_test_setup") {
		return Run_Line ("game-test-setup" + (args.Has ("exe") ? " " + Token (args, "exe") +
			(args.Has ("arguments") ? " " + Token (args, "arguments") : std::string ()) : std::string ()));
	}
	throw MissionErrorClass ("unknown tool " + name);
}


bool	CodeAllowed = false;

}


bool
AssistantMission_Is_Tool (const std::string &name)
{
	static const char *names[] = { "object_scripts", "object_set_script", "object_remove_script", "scripts_list", "zone_set_size", "path_test",
		"level_settings", "spawn_points", "strings_list", "strings_add", "string_set", "string_get", "string_delete", "conversations_list",
		"conversation_get", "conversation_create", "conversation_update", "conversation_delete", "mission_file", "scripts_build",
		"fixed_camera_create", "cinematic_music",
		"package_export", "game_test", "game_test_report", "game_test_stop", "game_test_setup" };
	for (int index = 0; index < (int)(sizeof (names) / sizeof (names[0])); index ++) {
		if (name == names[index]) {
			return true;
		}
	}
	return false;
}


bool
AssistantMission_Run (const std::string &name, const AJson &args, std::string &result, std::string &error)
{
	try {
		result = Run_Tool (name, args);
		return true;
	} catch (const MissionErrorClass &problem) {
		error = problem.Text;
		return false;
	}
}


std::string
AssistantMission_Runs_Code (const std::string &name, const AJson &args)
{
	if (name == "scripts_build") {
		return "compile the mission's scripts" + std::string (args.Get_Bool ("check_only") ? "" : " and load them into the editor");
	}
	if (name == "game_test") {
		return "run this level in the test game (minimised and muted)";
	}
	if (name == "game_test_setup" && args.Has ("exe")) {
		return "use this game for tests: " + args.Get_String ("exe") + " " + args.Get_String ("arguments") +
			"\n(a test puts files in its folder and puts the old ones back afterwards)";
	}
	if (name == "editor_command") {
		std::string line = args.Get_String ("line");
		std::string word;
		for (size_t index = 0; index < line.size (); index ++) {
			char letter = line[index];
			if (letter == ' ' || letter == '\t') {
				if (!word.empty ()) {
					break;
				}
			} else if (letter != '"') {
				word += letter;
			}
		}
		if (EditorMission_Runs_Code (word)) {
			return "run the editor command: " + line;
		}
	}
	return std::string ();
}


bool
AssistantMission_Code_Allowed (void)
{
	return CodeAllowed;
}


void
AssistantMission_Allow_Code (void)
{
	CodeAllowed = true;
	return ;
}


void
AssistantMission_Wait (const std::string &name, const AJson &args, const volatile long &stop)
{
	if (name != "game_test_report" || !args.Is_Object ()) {
		return ;
	}
	double seconds = args.Get_Number ("wait", 0);
	DWORD limit = (seconds > 0) ? (DWORD)(((seconds < 300) ? seconds : 300) * 1000) : 0;
	DWORD start = ::GetTickCount ();
	while (stop == 0 && EditorGameTest_Is_Running () && ::GetTickCount () - start < limit) {
		::Sleep (200);
	}
	return ;
}


const char *
AssistantMission_Prompt (void)
{
	return
		"Building a campaign mission (scripts, objectives, dialogue):\n"
		"- Learn from Westwood's missions first: mission_file reads and searches their script source (kit:Mission01.cpp, kit:Mission02.cpp and "
		"so on, and the ready-made ones in kit:Toolkit.cpp and kit:Test_*.cpp). Use a ready-made script (scripts_list) where one does the job, and "
		"write your own for the rest.\n"
		"- Order of work: terrain and pathfind; objects, zones (place a script zone, then zone_set_size) and spawners (spawn_points gives a spawner "
		"more places); strings_add for every line and objective text; conversations; the scripts; then object_add_script. Keep a list of the "
		"object IDs, scripts need them.\n"
		"- Your scripts go in the mod with mission_file (one or more .cpp files). Start each with #include \"scripts.h\" and what else the kit's "
		"missions include. Declare scripts with DECLARE_SCRIPT (M99_Name, \"Param:type,Param2:type\"), prefix every name with the mission's, and "
		"register saved variables. String IDs from this mod are defined for you. C++98 style, no STL needed. scripts_build compiles and loads them; fix "
		"the errors it returns and build again. The script parameters of one script are at most 250 characters together.\n"
		"- A mission's file name starts with M and a number (M99.lvl), otherwise the game starts it as a multiplayer map. A script on an object in the "
		"level adds the objectives; Mission_Complete ends it.\n"
		"- Make a mission from a campaign level or a new one; a renamed multiplayer map is not known to work.\n"
		"- The map's models and textures have to be files in the mod. Ones that are only in another map's .mix are not exported, so the game "
		"has no ground there and the player falls through. Tell the user when that is the case.\n"
		"- Cinematics are .txt files (mission_file), started with the script Test_Cinematic. fixed_camera_create makes one with a camera that stands "
		"still, and cinematic_music puts parts of a piece of music in one. Leave the blocks that they mark in the file alone.\n"
		"- To test, and only when the user asks for it: game_test, then game_test_report with wait. Give steps that play the mission from start to "
		"end. Fix each fault and test again. Say plainly what the test did not cover: it does not judge looks, balance or fun.\n\n";
}
