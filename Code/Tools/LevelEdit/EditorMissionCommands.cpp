// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorundosteps.h"
#include "editormissioncommands.h"
#include "EditorCinematics.h"
#include "editorbatch.h"
#include "editorcommands.h"
#include "AssistantNet.h"
#include "assetpackagemgr.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "objectnode.h"
#include "spawnernode.h"
#include "spawnpointnode.h"
#include "preset.h"
#include "presetmgr.h"
#include "definition.h"
#include "editscript.h"
#include "scriptmgr.h"
#include "scripts.h"
#include "scriptablegameobj.h"
#include "gameobjobserver.h"
#include "networkobjectmgr.h"
#include "stringsmgr.h"
#include "translatedb.h"
#include "translateobj.h"
#include "wwaudio.h"
#include "filemgr.h"
#include "filelocations.h"
#include "utils.h"
#include <stdio.h>
#include <math.h>
#include <algorithm>
#include <map>

namespace MissionFiles
{

std::string
Lower (std::string text)
{
	for (size_t index = 0; index < text.size (); index ++) {
		text[index] = (char)::tolower ((unsigned char)text[index]);
	}
	return text;
}


bool
Parse_Int (const std::string &text, int &value)
{
	char *end = NULL;
	value = (int)::strtol (text.c_str (), &end, 10);
	return !text.empty () && end != NULL && *end == 0;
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


bool
Exists (const std::string &path)
{
	return ::GetFileAttributes (path.c_str ()) != INVALID_FILE_ATTRIBUTES;
}


std::string
File_Name (const std::string &path)
{
	size_t slash = path.find_last_of ("\\/");
	return (slash == std::string::npos) ? path : path.substr (slash + 1);
}


std::string
Folder_Of (const std::string &path)
{
	size_t slash = path.find_last_of ("\\/");
	return (slash == std::string::npos) ? std::string () : path.substr (0, slash);
}


bool
Read_Whole (const std::string &path, std::string &text)
{
	text.erase ();
	HANDLE file = ::CreateFile (path.c_str (), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return false;
	}
	char buffer[16384];
	DWORD got = 0;
	while (::ReadFile (file, buffer, sizeof (buffer), &got, NULL) && got > 0) {
		text.append (buffer, got);
	}
	::CloseHandle (file);
	return true;
}


bool
Write_Whole (const std::string &path, const std::string &text)
{
	HANDLE file = ::CreateFile (path.c_str (), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return false;
	}
	DWORD written = 0;
	bool ok = (::WriteFile (file, text.data (), (DWORD)text.size (), &written, NULL) != FALSE) && written == text.size ();
	::CloseHandle (file);
	return ok;
}


void
Split_Lines (const std::string &text, std::vector<std::string> &lines)
{
	size_t start = 0;
	while (start < text.size ()) {
		size_t end = text.find ('\n', start);
		if (end == std::string::npos) {
			end = text.size ();
		}
		size_t stop = (end > start && text[end - 1] == '\r') ? end - 1 : end;
		lines.push_back (text.substr (start, stop - start));
		start = end + 1;
	}
	return ;
}


std::string
Own_Folder (const char *name)
{
	std::string folder = AssistantNet::Settings_Folder () + "\\" + name;
	::CreateDirectory (folder.c_str (), NULL);
	return folder;
}


void *
Make_Job (void)
{
	HANDLE job = ::CreateJobObject (NULL, NULL);
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
	::memset (&limits, 0, sizeof (limits));
	limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
	::SetInformationJobObject (job, JobObjectExtendedLimitInformation, &limits, sizeof (limits));
	return job;
}

}

using namespace MissionFiles;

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


void
List_Files (const std::string &folder, const char *mask, std::vector<std::string> &names)
{
	WIN32_FIND_DATA info = { 0 };
	HANDLE find = ::FindFirstFile ((folder + "\\" + mask).c_str (), &info);
	if (find == INVALID_HANDLE_VALUE) {
		return ;
	}
	do {
		if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
			names.push_back (info.cFileName);
		}
	} while (::FindNextFile (find, &info));
	::FindClose (find);
	return ;
}


ULONGLONG
File_Time (const std::string &path)
{
	WIN32_FILE_ATTRIBUTE_DATA data = { 0 };
	if (!::GetFileAttributesEx (path.c_str (), GetFileExInfoStandard, &data)) {
		return 0;
	}
	return ((ULONGLONG)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime;
}


ULONGLONG
Newest_Source (const std::string &folder, size_t &count)
{
	std::vector<std::string> names;
	List_Files (folder, "*.cpp", names);
	List_Files (folder, "*.h", names);
	ULONGLONG newest = 0;
	for (size_t index = 0; index < names.size (); index ++) {
		newest = std::max (newest, File_Time (folder + "\\" + names[index]));
	}
	count = names.size ();
	return newest;
}


std::string
Package_Path (const char *relative)
{
	return std::string ((LPCTSTR)::Get_File_Mgr ()->Make_Full_Path (relative));
}



SCRIPT_LIST *
Script_List (NodeClass *node)
{
	if (node == NULL) {
		return NULL;
	}
	if (node->Get_Type () == NODE_TYPE_SPAWNER) {
		return &((SpawnerNodeClass *)node)->Get_Scripts ();
	}
	ObjectNodeClass *object = node->As_ObjectNodeClass ();
	return (object != NULL) ? &object->Get_Scripts () : NULL;
}


void
Detach_Scripts (NodeClass *node)
{
	ScriptableGameObj *game_obj = EditorMission_Game_Object (node);
	SCRIPT_LIST *scripts = Script_List (node);
	if (game_obj == NULL || scripts == NULL) {
		return ;
	}
	for (int index = scripts->Count () - 1; index >= 0; index --) {
		const GameObjObserverList &observers = game_obj->Get_Observers ();
		for (int observer = observers.Count () - 1; observer >= 0; observer --) {
			if (::lstrcmpi (observers[observer]->Get_Name (), (*scripts)[index]->Get_Name ()) == 0) {
				game_obj->Remove_Observer (observers[observer]);
				break;
			}
		}
	}
	ScriptManager::Destroy_Pending ();
	return ;
}


void
Attach_Scripts (NodeClass *node)
{
	if (node->Get_Type () == NODE_TYPE_SPAWNER) {
		node->Reload ();
		return ;
	}
	ScriptableGameObj *game_obj = EditorMission_Game_Object (node);
	SCRIPT_LIST *scripts = Script_List (node);
	for (int index = 0; game_obj != NULL && index < scripts->Count (); index ++) {
		ScriptClass *game_script = (*scripts)[index]->Create_Script ();
		if (game_script != NULL) {
			game_obj->Add_Observer (game_script);
		}
	}
	return ;
}


void
Begin_Script_Change (NodeClass *node)
{
	NODE_LIST nodes;
	nodes.Add (node);
	::Get_Scene_Editor ()->Get_Undo_Mgr ().Begin_Operation (OPERATION_PROPERTIES, nodes);
	Detach_Scripts (node);
	return ;
}


std::string
Scripts_Json (NodeClass *node)
{
	SCRIPT_LIST &scripts = *Script_List (node);
	JsonWriterClass json;
	json.Begin_Object ();
	json.Unsigned ("id", node->Get_ID ());
	json.Begin_Array ("scripts");
	for (int index = 0; index < scripts.Count (); index ++) {
		EditScriptClass *script = scripts[index];
		json.Begin_Object ();
		json.Integer ("index", index);
		json.String ("name", script->Get_Name ());
		json.String ("params", script->Get_Composite_String ());
		json.Begin_Array ("parameters");
		for (int param = 0; param < script->Get_Param_Count (); param ++) {
			json.Begin_Object ();
			json.String ("name", script->Get_Param_Name (param));
			json.String ("value", script->Get_Param_Value (param));
			json.End_Object ();
		}
		json.End_Array ();
		if (EditorMission_Game_Object (node) != NULL) {
			const GameObjObserverList &observers = EditorMission_Game_Object (node)->Get_Observers ();
			bool attached = false;
			for (int observer = 0; observer < observers.Count (); observer ++) {
				attached = attached || (::lstrcmpi (observers[observer]->Get_Name (), script->Get_Name ()) == 0);
			}
			json.Bool ("attached", attached);
		}
		if (ScriptMgrClass::Find_Script (script->Get_Name ()) == NULL) {
			json.String ("problem", "the script DLL has no script with this name, so an exported level leaves it out");
		}
		json.End_Object ();
	}
	json.End_Array ();
	json.End_Object ();
	return json.Get_Text ();
}


int
Find_Script_Index (SCRIPT_LIST &scripts, const std::string &token)
{
	int index = -1;
	if (Parse_Int (token, index)) {
		return (index >= 0 && index < scripts.Count ()) ? index : -1;
	}
	for (index = 0; index < scripts.Count (); index ++) {
		if (::lstrcmpi (scripts[index]->Get_Name (), token.c_str ()) == 0) {
			return index;
		}
	}
	return -1;
}


void
Set_Script_Values (EditScriptClass *script, const std::string &params)
{
	if (ScriptMgrClass::Find_Script (script->Get_Name ()) != NULL) {
		script->Lookup_Param_Description ();
	} else {
		int count = params.empty () ? 0 : 1 + (int)std::count (params.begin (), params.end (), ',');
		std::string description;
		for (int index = 0; index < count; index ++) {
			char entry[32];
			::sprintf (entry, "%sParam%d:string", (index > 0) ? "," : "", index + 1);
			description += entry;
		}
		script->Set_Param_Desc (description.c_str ());
	}
	script->Set_Composite_Values (params.c_str ());
	return ;
}


bool
Script_List_Command (const std::vector<std::string> &tokens, std::string &result)
{
	std::string filter = Lower (Join (tokens, 1));
	const int limit = 150;
	int matched = 0;
	JsonWriterClass json;
	json.Begin_Object ();
	json.Begin_Array ("scripts");
	for (int index = 0; index < ScriptMgrClass::Get_Count (); index ++) {
		EditScriptClass *script = ScriptMgrClass::Get_Script (index);
		if (!filter.empty () && Lower (script->Get_Name ()).find (filter) == std::string::npos) {
			continue;
		}
		if (++ matched > limit) {
			continue;
		}
		std::string params;
		for (int param = 0; param < script->Get_Param_Count (); param ++) {
			params += (param > 0) ? ", " : "";
			params += script->Get_Param_Name (param);
			if (script->Get_Param_Value (param)[0] != 0) {
				params += std::string ("=") + script->Get_Param_Value (param);
			}
		}
		json.Begin_Object ();
		json.String ("name", script->Get_Name ());
		json.String ("params", params.c_str ());
		json.End_Object ();
	}
	json.End_Array ();
	json.Integer ("matched", matched);
	json.Integer ("total", ScriptMgrClass::Get_Count ());
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}


bool
Object_Script_Command (const std::string &command, const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	size_t needed = (command == "scripts") ? 2 : (command == "remove-script") ? 3 : 4;
	if (!Need_Level (error)) {
		return false;
	}
	if (tokens.size () < needed) {
		error = (command == "scripts") ? "usage: scripts <id>" :
			(command == "remove-script") ? "usage: remove-script <id> <script index or name>" :
			"usage: set-script <id> <script index or name> <param,param,...>";
		return false;
	}
	NodeClass *node = EditorCommandsClass::Find_Node (tokens[1].c_str ());
	SCRIPT_LIST *scripts = Script_List (node);
	if (scripts == NULL) {
		error = "no object or spawner (that can hold scripts) with ID or name " + tokens[1];
		return false;
	}
	if (command != "scripts") {
		int index = Find_Script_Index (*scripts, tokens[2]);
		if (index < 0) {
			error = "the object has no script " + tokens[2] + " (see scripts)";
			return false;
		}
		Begin_Script_Change (node);
		if (command == "remove-script") {
			delete (*scripts)[index];
			scripts->Delete (index);
		} else {
			Set_Script_Values ((*scripts)[index], Join (tokens, 3));
		}
		Attach_Scripts (node);
		::Set_Modified (true);
	}
	result = Scripts_Json (node);
	return true;
}



std::string
Spawn_Points_Json (SpawnerNodeClass *spawner)
{
	JsonWriterClass json;
	json.Begin_Object ();
	json.Unsigned ("id", spawner->Get_ID ());
	json.String ("name", spawner->Get_Name ());
	json.Vector ("position", spawner->Get_Transform ().Get_Translation ());
	json.Begin_Array ("points");
	for (int index = 0; index < spawner->Get_Sub_Node_Count (); index ++) {
		const Matrix3D &tm = spawner->Get_Sub_Node (index)->Get_Transform ();
		Vector3 x = tm.Get_X_Vector ();
		json.Begin_Object ();
		json.Integer ("index", index);
		json.Vector ("position", tm.Get_Translation ());
		json.Number ("heading_deg", RAD_TO_DEGF (::atan2 (x.Y, x.X)));
		json.End_Object ();
	}
	json.End_Array ();
	json.End_Object ();
	return json.Get_Text ();
}


bool
Spawn_Point_Command (const std::string &command, const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	if (!Need_Level (error)) {
		return false;
	}
	NodeClass *node = (tokens.size () > 1) ? EditorCommandsClass::Find_Node (tokens[1].c_str ()) : NULL;
	if (node == NULL || node->Get_Type () != NODE_TYPE_SPAWNER) {
		error = (tokens.size () > 1) ? "no spawner with ID or name " + tokens[1] :
			"usage: spawn-points <spawner> | spawn-point-add <spawner> <x> <y> <z> [heading] | "
			"spawn-point-move <spawner> <index> <x> <y> <z> [heading] | spawn-point-remove <spawner> <index>";
		return false;
	}
	SpawnerNodeClass *spawner = (SpawnerNodeClass *)node;
	size_t next = 2;
	int index = -1;
	if (command == "spawn-point-move" || command == "spawn-point-remove") {
		if (tokens.size () <= next || !Parse_Int (tokens[next], index) || index < 0 || index >= spawner->Get_Sub_Node_Count ()) {
			error = "that spawner has no such point (see spawn-points)";
			return false;
		}
		next ++;
	}

	if (command == "spawn-point-add" || command == "spawn-point-move") {
		float value[4] = { 0, 0, 0, 0 };
		size_t count = tokens.size () - next;
		bool ok = (count == 3 || count == 4);
		for (size_t number = 0; ok && number < count; number ++) {
			char *end = NULL;
			value[number] = (float)::strtod (tokens[next + number].c_str (), &end);
			ok = (*end == 0 && _finite (value[number]));
		}
		if (!ok) {
			error = command + " needs x y z and maybe a heading in degrees";
			return false;
		}
		Matrix3D tm (1);
		tm.Rotate_Z (DEG_TO_RADF (value[3]));
		tm.Set_Translation (Vector3 (value[0], value[1], value[2]));
		if (command == "spawn-point-add") {
			EditorUndoScopeClass undo ("Add point", EditorUndoScopeClass::OBJECTS);
			spawner->Add_Spawn_Point (tm);
		} else {
			NODE_LIST undo_nodes;
			undo_nodes.Add (spawner->Get_Sub_Node (index));
			::Get_Scene_Editor ()->Get_Undo_Mgr ().Begin_Operation (OPERATION_MOVE, undo_nodes);
			spawner->Get_Sub_Node (index)->Set_Transform (tm);
			spawner->Update_Lines ();
		}
		::Set_Modified (true);
	} else if (command == "spawn-point-remove") {
		EditorUndoScopeClass undo ("Delete point", EditorUndoScopeClass::OBJECTS);
		spawner->Get_Sub_Node (index)->Remove_From_Scene ();
		spawner->Remove_Spawn_Point ((SpawnPointNodeClass *)spawner->Get_Sub_Node (index));
		::Set_Modified (true);
	}
	result = Spawn_Points_Json (spawner);
	return true;
}



bool
String_Voice_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	if (tokens.size () < 2) {
		error = "usage: string-voice <name or id> [<sound preset, none or -> [<animation or none>]]";
		return false;
	}
	int number = 0;
	TDBObjClass *object = Parse_Int (tokens[1], number) ? TranslateDBClass::Find_Object ((uint32)number) :
		TranslateDBClass::Find_Object (tokens[1].c_str ());
	if (object == NULL) {
		error = "no string with name or ID " + tokens[1];
		return false;
	}

	if (tokens.size () > 2) {
		int sound_id = -1;
		bool keep_sound = (tokens[2] == "-");
		if (!keep_sound && Lower (tokens[2]) != "none") {
			PresetClass *preset = EditorCommandsClass::Find_Preset (tokens[2].c_str ());
			if (preset == NULL || preset->Get_Class_ID () != CLASSID_SOUND) {
				error = "no sound preset " + tokens[2] + " (import the .wav, then make a sound preset for it with preset_create)";
				return false;
			}
			sound_id = preset->Get_ID ();
		}
		if (!StringsMgrClass::Check_Out ()) {
			error = "could not check out the strings database";
			return false;
		}
		if (!keep_sound) {
			object->Set_Sound_ID (sound_id);
		}
		if (tokens.size () > 3) {
			object->Set_Animation_Name ((Lower (tokens[3]) == "none") ? "" : tokens[3].c_str ());
		}
		StringsMgrClass::Save_Translation_Database ();
		StringsMgrClass::Check_In ();
	}

	JsonWriterClass json;
	json.Begin_Object ();
	json.Unsigned ("id", object->Get_ID ());
	json.String ("name", object->Get_ID_Desc ());
	json.String ("english", object->Get_English_String ());
	PresetClass *sound = ((int)object->Get_Sound_ID () > 0) ? PresetMgrClass::Find_Preset (object->Get_Sound_ID ()) : NULL;
	json.String ("sound", (sound != NULL) ? sound->Get_Name () : "");
	json.String ("animation", object->Get_Animation_Name ());
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}



const char *	CINEMATICS_FOLDER	= "Cinematics";


std::string
Kit_Folder (void)
{
	char path[MAX_PATH] = { 0 };
	if (::GetEnvironmentVariable ("RENEGADE_SCRIPT_KIT", path, MAX_PATH) > 0) {
		return path;
	}
	::GetModuleFileName (NULL, path, MAX_PATH);
	return Folder_Of (path) + "\\script-kit";
}


bool
Mission_File_Path (const std::string &name, bool writing, std::string &path, std::string &error)
{
	bool kit = (Lower (name.substr (0, 4)) == "kit:");
	std::string plain = kit ? name.substr (4) : name;
	std::string lower = Lower (plain);
	size_t dot = lower.rfind ('.');
	std::string ending = (dot != std::string::npos) ? lower.substr (dot) : std::string ();
	bool source = (ending == ".cpp" || ending == ".h");
	bool good = !plain.empty () && plain.size () < 80 && plain[0] != '.' && (source || (ending == ".txt" && !kit));
	for (size_t index = 0; index < plain.size (); index ++) {
		good = good && (::isalnum ((unsigned char)plain[index]) || ::strchr ("_-.", plain[index]) != NULL);
	}
	if (!good) {
		error = "use a plain file name of letters, digits, _ and -: .cpp or .h for scripts, .txt for cinematics, "
			"or kit:<name> to read Westwood's source";
		return false;
	}
	if (kit && writing) {
		error = "the kit is read only; write a file of your own (one with the same name replaces the kit's when building)";
		return false;
	}
	std::string folder = kit ? Kit_Folder () : Package_Path (source ? SCRIPTS_PATH : CINEMATICS_FOLDER);
	if (writing) {
		::CreateDirectory (folder.c_str (), NULL);
	}
	path = folder + "\\" + plain;
	return true;
}


void
File_Names_Json (JsonWriterClass &json, const char *key, const std::string &folder, const char *first, const char *second)
{
	std::vector<std::string> names;
	List_Files (folder, first, names);
	if (second != NULL) {
		List_Files (folder, second, names);
	}
	json.Begin_Array (key);
	for (size_t index = 0; index < names.size (); index ++) {
		json.String (NULL, names[index].c_str ());
	}
	json.End_Array ();
	return ;
}


std::string
With_Crlf (const std::string &text)
{
	std::string out;
	for (size_t index = 0; index < text.size (); index ++) {
		if (text[index] == '\r') {
			continue;
		}
		if (text[index] == '\n') {
			out += '\r';
		}
		out += text[index];
	}
	return out;
}


bool
Save_Mission_File (const std::string &path, const std::string &text, std::string &result, std::string &error)
{
	if (!Write_Whole (path, text)) {
		error = "could not write " + path;
		return false;
	}

	bool included = false;
	if (Lower (path.substr (path.size () - 4)) == ".txt" && ::Get_Current_Document () != NULL) {
		STRING_LIST &list = ::Get_File_Mgr ()->Get_Include_File_List ();
		const char *mask = "Cinematics\\*.txt";
		bool found = false;
		for (int index = 0; index < list.Count (); index ++) {
			found = found || (list[index].CompareNoCase (mask) == 0);
		}
		if (!found) {
			EditorUndoScopeClass undo ("Include files", EditorUndoScopeClass::SETTINGS);
			list.Add (mask);
			::Set_Modified (true);
			included = true;
		}
	}
	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("path", path.c_str ());
	json.Integer ("lines", (int)std::count (text.begin (), text.end (), '\n'));
	if (included) {
		json.String ("note", "Cinematics\\*.txt was put on the level's include list");
	}
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}



std::string
Build_Folder (void)
{
	std::string package = (const char *)AssetPackageMgrClass::Get_Current_Package ();
	std::string folder = Own_Folder ("script-build") + "\\" + (package.empty () ? std::string ("default") : package);
	::CreateDirectory (folder.c_str (), NULL);
	return folder;
}


void
Keep_Painting (void)
{
	MSG message;
	while (::PeekMessage (&message, NULL, 0, 0, PM_REMOVE | PM_QS_PAINT)) {
		::DispatchMessage (&message);
	}
	return ;
}


bool
Run_Build (const std::string &batch, const std::string &log, DWORD &exit_code, std::string &error)
{
	SECURITY_ATTRIBUTES inherit = { sizeof (inherit), NULL, TRUE };
	HANDLE output = ::CreateFile (log.c_str (), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (output == INVALID_HANDLE_VALUE) {
		error = "could not write " + log;
		return false;
	}
	char shell[MAX_PATH] = { 0 };
	::GetSystemDirectory (shell, MAX_PATH);
	std::string command = std::string ("\"") + shell + "\\cmd.exe\" /d /c \"\"" + batch + "\"\"";
	std::vector<char> buffer (command.begin (), command.end ());
	buffer.push_back (0);
	STARTUPINFO startup = { sizeof (startup) };
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdOutput = output;
	startup.hStdError = output;
	PROCESS_INFORMATION process = { 0 };
	HANDLE job = (HANDLE)Make_Job ();
	BOOL started = ::CreateProcess (NULL, &buffer[0], NULL, NULL, TRUE,
		CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, NULL, NULL, &startup, &process);
	::CloseHandle (output);
	if (!started) {
		::CloseHandle (job);
		error = "could not start the compiler";
		return false;
	}
	::AssignProcessToJobObject (job, process.hProcess);
	::ResumeThread (process.hThread);
	::CloseHandle (process.hThread);

	DWORD start = ::GetTickCount ();
	DWORD last_progress = 0;
	bool ok = true;
	while (::WaitForSingleObject (process.hProcess, 100) == WAIT_TIMEOUT) {
		Keep_Painting ();
		if (::GetTickCount () - last_progress > 2000) {
			last_progress = ::GetTickCount ();
			EditorJobsClass::Progress ("build scripts", -1);
		}
		if (EditorJobsClass::Cancel_Requested () || ::GetTickCount () - start > 15 * 60 * 1000) {
			error = "the build was stopped";
			ok = false;
			break;
		}
	}
	::GetExitCodeProcess (process.hProcess, &exit_code);
	::CloseHandle (process.hProcess);
	::CloseHandle (job);
	return ok;
}


void
Build_Messages (const std::string &log, std::vector<std::string> &messages)
{
	std::string text;
	Read_Whole (log, text);
	std::vector<std::string> lines;
	Split_Lines (text, lines);
	for (size_t index = 0; index < lines.size () && messages.size () < 40; index ++) {
		std::string line = lines[index];
		if (line.find (" error ") == std::string::npos && line.find (": error") == std::string::npos &&
			 line.find ("warning C") == std::string::npos) {
			continue;
		}
		size_t end = line.find ('(');
		size_t slash = (end != std::string::npos) ? line.rfind ('\\', end) : std::string::npos;
		if (slash != std::string::npos && line.size () > 1 && line[1] == ':') {
			line = line.substr (slash + 1);
		}
		messages.push_back (line);
	}
	return ;
}


bool
Build_Scripts (std::vector<std::string> &messages, std::string &error)
{
	std::string kit = Kit_Folder ();
	if (!Exists (kit + "\\LevelEditMain.cpp")) {
		error = "the script kit is missing: " + kit + " should have Westwood's script source";
		return false;
	}
	std::vector<std::string> kit_sources;
	std::vector<std::string> sources;
	std::string source_folder = Package_Path (SCRIPTS_PATH);
	List_Files (kit, "*.cpp", kit_sources);
	List_Files (source_folder, "*.cpp", sources);
	std::string folder = Build_Folder ();
	std::string objects = folder + "\\obj";
	std::string kit_objects = Own_Folder ("script-build") + "\\_kit";
	::CreateDirectory (objects.c_str (), NULL);
	::CreateDirectory (kit_objects.c_str (), NULL);

	size_t kit_files = 0;
	ULONGLONG kit_time = Newest_Source (kit, kit_files);
	char stamp[64];
	::sprintf (stamp, "%u %I64u", (unsigned)kit_files, kit_time);
	std::string old_stamp;
	Read_Whole (kit_objects + "\\kit.stamp", old_stamp);
	bool compile_kit = (old_stamp != stamp);
	std::string kit_ok = kit_objects + "\\kit.ok";
	::DeleteFile (kit_ok.c_str ());

	std::string kit_list;
	std::string own_list;
	std::string link_list;
	for (size_t index = 0; index < kit_sources.size (); index ++) {
		const std::string &name = kit_sources[index];
		kit_list += "\"" + kit + "\\" + name + "\"\r\n";
		bool leave_out = (::_strnicmp (name.c_str (), "LevelEditMonitor", 16) == 0);
		for (size_t own = 0; own < sources.size (); own ++) {
			leave_out = leave_out || (::lstrcmpi (sources[own].c_str (), name.c_str ()) == 0);
		}
		if (!leave_out) {
			link_list += "\"" + kit_objects + "\\" + name.substr (0, name.size () - 4) + ".obj\"\r\n";
		}
	}
	for (size_t index = 0; index < sources.size (); index ++) {
		own_list += "\"" + source_folder + "\\" + sources[index] + "\"\r\n";
		link_list += "\"" + objects + "\\" + sources[index].substr (0, sources[index].size () - 4) + ".obj\"\r\n";
	}

	std::string strings = folder + "\\mod_string_ids.h";
	TranslateDBClass::Export_C_Header (strings.c_str ());

	const std::string compile = "cl /nologo /c /MP /MT /O1 /EHsc /Zc:forScope- /Zc:strictStrings- /wd4996 /wd4091 /D WIN32 /D _WINDOWS "
		"/D NDEBUG /D BUILDING_DLL /D _CRT_SECURE_NO_WARNINGS /D _CRT_NONSTDC_NO_DEPRECATE ";
	std::string batch =
		"@echo off\r\n"
		"set VS=\r\n"
		"for /f \"usebackq delims=\" %%i in (`\"%ProgramFiles(x86)%\\Microsoft Visual Studio\\Installer\\vswhere.exe\" -latest -products * "
			"-requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i\r\n"
		"if not defined VS exit /b 90\r\n"
		"call \"%VS%\\VC\\Auxiliary\\Build\\vcvarsall.bat\" x86 >nul 2>&1\r\n"
		"where cl >nul 2>&1 || exit /b 90\r\n";
	if (compile_kit) {
		batch += "cd /d \"" + kit_objects + "\" || exit /b 91\r\n"
			"del /q *.obj 2>nul\r\n" +
			compile + "/w /I\"" + kit + "\" @kit.rsp || exit /b 91\r\n"
			"echo ok>kit.ok\r\n";
	}
	batch += "cd /d \"" + objects + "\" || exit /b 92\r\n"
		"del /q *.obj 2>nul\r\n";
	if (!sources.empty ()) {
		batch += compile + "/W3 /FI\"" + strings + "\" /I\"" + source_folder + "\" /I\"" + kit + "\" @own.rsp || exit /b 92\r\n";
	}
	const std::string libraries = " user32.lib kernel32.lib winmm.lib || exit /b 93\r\n";
	batch += "link /nologo /DLL /IMPLIB:scripts2.lib /OUT:\"" + folder + "\\scripts2.dll\" @link.rsp \"" + kit_objects +
			"\\LevelEditMonitorStub.obj\"" + libraries +
		"link /nologo /DLL /IMPLIB:scripts-test.lib /OUT:\"" + folder + "\\scripts-test.dll\" @link.rsp \"" + kit_objects +
			"\\LevelEditMonitor.obj\"" + libraries;

	std::string log = folder + "\\build.log";
	if (!Write_Whole (kit_objects + "\\kit.rsp", kit_list) || !Write_Whole (objects + "\\own.rsp", own_list) ||
		 !Write_Whole (objects + "\\link.rsp", link_list) || !Write_Whole (folder + "\\build.cmd", batch)) {
		error = "could not write to " + folder;
		return false;
	}

	DWORD exit_code = 1;
	if (!Run_Build (folder + "\\build.cmd", log, exit_code, error)) {
		return false;
	}
	if (Exists (kit_ok)) {
		Write_Whole (kit_objects + "\\kit.stamp", stamp);
	}
	Build_Messages (log, messages);
	if (exit_code == 0) {
		return true;
	}
	if (exit_code == 90) {
		error = "no C++ compiler was found. Scripts need Visual Studio 2019 or newer, or the free Build Tools for Visual Studio, "
			"with \"Desktop development with C++\" installed";
		return false;
	}
	error = (exit_code == 91) ? "the script kit did not compile" : (exit_code == 93) ? "the scripts did not link" : "the scripts did not compile";
	for (size_t index = 0; index < messages.size (); index ++) {
		error += "\n" + messages[index];
	}
	if (messages.empty ()) {
		error += " (see " + log + ")";
	}
	return false;
}



struct RunningScriptStruct
{
	ScriptableGameObj *	Owner;
	std::string				Name;
	std::string				Params;
};


void
Unknown_Scripts_Json (JsonWriterClass &json)
{
	std::map<std::string, int> unknown;
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		SCRIPT_LIST *scripts = Script_List (node);
		for (int index = 0; scripts != NULL && index < scripts->Count (); index ++) {
			if (ScriptMgrClass::Find_Script ((*scripts)[index]->Get_Name ()) == NULL) {
				unknown[(*scripts)[index]->Get_Name ()] ++;
			}
		}
	}
	json.Begin_Array ("unknown_scripts_in_level");
	for (std::map<std::string, int>::iterator entry = unknown.begin (); entry != unknown.end (); ++ entry) {
		json.String (NULL, entry->first.c_str ());
	}
	json.End_Array ();
	return ;
}


bool
Load_Scripts (const std::string &new_dll, std::string &error)
{
	NetworkObjectMgrClass::Delete_Pending ();
	GameObjObserverManager::Delete_Pending ();
	ScriptManager::Destroy_Pending ();
	std::vector<RunningScriptStruct> running;
	for (int index = 0; index < ScriptManager::Get_Active_Count (); index ++) {
		ScriptClass *script = ScriptManager::Get_Active (index);
		if (script->Owner () != NULL) {
			char params[1024] = { 0 };
			script->Get_Parameters_String (params, sizeof (params));
			RunningScriptStruct entry;
			entry.Owner = script->Owner ();
			entry.Name = script->Get_Name ();
			entry.Params = params;
			running.push_back (entry);
		}
	}
	while (ScriptManager::Get_Active_Count () > 0) {
		ScriptManager::Request_Destroy_Script (ScriptManager::Get_Active (0));
	}
	ScriptManager::Destroy_Pending ();
	ScriptManager::Shutdown ();
	ScriptMgrClass::Shutdown ();

	std::string folder = Package_Path (SCRIPTS_PATH);
	bool copied = true;
	if (!new_dll.empty ()) {
		ScriptMgrClass::Trust_Mod ();
		std::string target = folder + "\\scripts2.dll";
		::CreateDirectory (folder.c_str (), NULL);
		copied = (::CopyFile (new_dll.c_str (), target.c_str (), FALSE) != FALSE);
		if (!copied) {
			error = "could not write " + target + " (is another program using it?)";
		}
	}

	char previous[MAX_PATH] = { 0 };
	::GetCurrentDirectory (MAX_PATH, previous);
	::SetCurrentDirectory (ScriptMgrClass::Get_Scripts_Folder ());
	ScriptMgrClass::Initialize ();
	ScriptManager::Init ();
	::SetCurrentDirectory (previous);

	std::map<ScriptableGameObj *, std::vector<std::string> > listed;
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		SCRIPT_LIST *scripts = Script_List (node);
		ScriptableGameObj *game_obj = EditorMission_Game_Object (node);
		for (int index = 0; scripts != NULL && index < scripts->Count (); index ++) {
			EditScriptClass *script = (*scripts)[index];
			Set_Script_Values (script, (LPCTSTR)script->Get_Composite_String ());
			if (game_obj != NULL) {
				listed[game_obj].push_back (Lower (script->Get_Name ()));
			}
		}
	}

	for (size_t index = 0; index < running.size (); index ++) {
		std::string name = Lower (running[index].Name);
		std::vector<std::string> &names = listed[running[index].Owner];
		size_t same_left = 0;
		for (size_t later = index; later < running.size (); later ++) {
			same_left += (running[later].Owner == running[index].Owner && Lower (running[later].Name) == name) ? 1 : 0;
		}
		if (same_left <= (size_t)std::count (names.begin (), names.end (), name)) {
			names.erase (std::find (names.begin (), names.end (), name));
			continue;
		}
		ScriptClass *script = ScriptManager::Create_Script (running[index].Name.c_str ());
		if (script != NULL) {
			script->Set_Parameters_String (running[index].Params.c_str ());
			running[index].Owner->Add_Observer (script);
		}
	}
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		if (EditorMission_Game_Object (node) != NULL) {
			Attach_Scripts (node);
		}
	}
	return copied;
}


bool
Script_Build_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	bool load = !(tokens.size () > 1 && Lower (tokens[1]) == "check");
	if (load && !Need_Level (error)) {
		return false;
	}
	std::vector<std::string> sources;
	List_Files (Package_Path (SCRIPTS_PATH), "*.cpp", sources);
	if (sources.empty ()) {
		error = "the mod has no scripts yet: there are no .cpp files in " + Package_Path (SCRIPTS_PATH);
		return false;
	}
	std::vector<std::string> messages;
	if (!Build_Scripts (messages, error) || (load && !Load_Scripts (Build_Folder () + "\\scripts2.dll", error))) {
		return false;
	}
	JsonWriterClass json;
	json.Begin_Object ();
	json.Bool ("built", true);
	json.Bool ("loaded", load);
	json.String ("dll", (load ? Package_Path (SCRIPTS_PATH) + "\\scripts2.dll" : Build_Folder () + "\\scripts2.dll").c_str ());
	json.Begin_Array ("warnings");
	for (size_t index = 0; index < messages.size (); index ++) {
		json.String (NULL, messages[index].c_str ());
	}
	json.End_Array ();
	if (load) {
		json.Integer ("scripts_in_dll", ScriptMgrClass::Get_Count ());
		Unknown_Scripts_Json (json);
	}
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}

}


ScriptableGameObj *
EditorMission_Game_Object (NodeClass *node)
{
	ObjectNodeClass *object = (node != NULL) ? node->As_ObjectNodeClass () : NULL;
	return (object != NULL) ? object->Peek_Scriptable_Obj () : NULL;
}


bool
EditorMission_Prepare_Test_Dll (std::string &dll, bool &has_sources, std::string &error)
{
	std::vector<std::string> sources;
	List_Files (Package_Path (SCRIPTS_PATH), "*.cpp", sources);
	has_sources = !sources.empty ();
	dll = Build_Folder () + "\\scripts-test.dll";
	size_t count = 0;
	ULONGLONG newest = std::max (Newest_Source (Package_Path (SCRIPTS_PATH), count), Newest_Source (Kit_Folder (), count));
	if (File_Time (dll) > newest) {
		return true;
	}
	std::vector<std::string> messages;
	return Build_Scripts (messages, error);
}


bool
EditorMission_Runs_Code (const std::string &command)
{
	std::string name = Lower (command);
	return name == "script-build" || name == "script-load" || name == "game-test" || name == "game-test-setup";
}


bool
EditorMission_Add_Script (NodeClass *node, const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	if (tokens.size () < 3) {
		error = "usage: add-script <id> <script> [\"param,param\"]";
		return false;
	}
	SCRIPT_LIST *scripts = Script_List (node);
	if (scripts == NULL) {
		error = "no object or spawner (that can hold scripts) with ID or name " + tokens[1];
		return false;
	}
	Begin_Script_Change (node);
	EditScriptClass *script = new EditScriptClass;
	script->Set_Name (tokens[2].c_str ());
	Set_Script_Values (script, Join (tokens, 3));
	scripts->Add (script);
	Attach_Scripts (node);
	::Set_Modified (true);
	result = Scripts_Json (node);
	return true;
}


bool
EditorMission_List_Files (std::string &result, std::string &error)
{
	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("package", AssetPackageMgrClass::Get_Current_Package ());
	File_Names_Json (json, "scripts", Package_Path (SCRIPTS_PATH), "*.cpp", "*.h");
	File_Names_Json (json, "cinematics", Package_Path (CINEMATICS_FOLDER), "*.txt", NULL);
	File_Names_Json (json, "kit", Kit_Folder (), "*.cpp", "*.h");
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}


bool
EditorMission_Read_File (const std::string &name, int first_line, int line_count, std::string &result, std::string &error)
{
	std::string path;
	std::string text;
	if (!Mission_File_Path (name, false, path, error)) {
		return false;
	}
	if (!Read_Whole (path, text)) {
		error = "there is no file " + name;
		return false;
	}
	std::vector<std::string> lines;
	Split_Lines (text, lines);
	int first = (first_line > 0) ? first_line - 1 : 0;
	int count = (line_count > 0 && line_count < 1000) ? line_count : 1000;
	std::string part;
	int index = first;
	for (; index < (int)lines.size () && index - first < count && part.size () < 40000; index ++) {
		part += lines[index] + "\n";
	}
	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("name", name.c_str ());
	json.Integer ("first_line", first + 1);
	json.Integer ("last_line", index);
	json.Integer ("total_lines", (int)lines.size ());
	json.String ("text", part.c_str ());
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}


bool
EditorMission_Search_Files (const std::string &text, bool kit, std::string &result, std::string &error)
{
	if (text.empty ()) {
		error = "the text to look for is missing";
		return false;
	}
	std::string wanted = Lower (text);
	std::string folder = kit ? Kit_Folder () : Package_Path (SCRIPTS_PATH);
	std::vector<std::string> names;
	List_Files (folder, "*.cpp", names);
	List_Files (folder, "*.h", names);
	const int limit = 80;
	int matched = 0;
	JsonWriterClass json;
	json.Begin_Object ();
	json.Begin_Array ("matches");
	for (size_t file = 0; file < names.size (); file ++) {
		std::string content;
		Read_Whole (folder + "\\" + names[file], content);
		std::vector<std::string> lines;
		Split_Lines (content, lines);
		for (size_t index = 0; index < lines.size (); index ++) {
			if (Lower (lines[index]).find (wanted) == std::string::npos || ++ matched > limit) {
				continue;
			}
			char number[32];
			::sprintf (number, ":%d: ", (int)index + 1);
			json.String (NULL, ((kit ? "kit:" : "") + names[file] + number + lines[index].substr (0, 220)).c_str ());
		}
	}
	json.End_Array ();
	json.Integer ("matched", matched);
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}


bool
EditorMission_Write_File (const std::string &name, const std::string &text, std::string &result, std::string &error)
{
	std::string path;
	return Mission_File_Path (name, true, path, error) && Save_Mission_File (path, With_Crlf (text), result, error);
}


bool
EditorMission_Edit_File (const std::string &name, const std::string &old_text, const std::string &new_text, std::string &result, std::string &error)
{
	std::string path;
	std::string text;
	if (!Mission_File_Path (name, true, path, error)) {
		return false;
	}
	if (!Read_Whole (path, text)) {
		error = "there is no file " + name;
		return false;
	}
	text = With_Crlf (text);
	std::string from = With_Crlf (old_text);
	size_t at = from.empty () ? std::string::npos : text.find (from);
	if (at == std::string::npos) {
		error = "the old text is not in " + name;
		return false;
	}
	if (text.find (from, at + 1) != std::string::npos) {
		error = "the old text is in " + name + " more than once; give more of the lines around it";
		return false;
	}
	text.replace (at, from.size (), With_Crlf (new_text));
	return Save_Mission_File (path, text, result, error);
}


bool
EditorMission_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = true;
	std::string command = tokens.empty () ? std::string () : Lower (tokens[0]);
	size_t argc = tokens.empty () ? 0 : tokens.size () - 1;

	if (command == "script-list") {
		return Script_List_Command (tokens, result);
	}
	if (command == "scripts" || command == "set-script" || command == "remove-script") {
		return Object_Script_Command (command, tokens, result, error);
	}
	if (command == "spawn-points" || command == "spawn-point-add" || command == "spawn-point-move" || command == "spawn-point-remove") {
		return Spawn_Point_Command (command, tokens, result, error);
	}
	if (command == "string-voice") {
		return String_Voice_Command (tokens, result, error);
	}
	if (command == "script-build") {
		return Script_Build_Command (tokens, result, error);
	}
	if (command == "script-load") {
		if (!Need_Level (error) || !Load_Scripts ("", error)) {
			return false;
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Integer ("scripts_in_dll", ScriptMgrClass::Get_Count ());
		Unknown_Scripts_Json (json);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "mission-files") {
		return EditorMission_List_Files (result, error);
	}
	if (command == "mission-file-write") {
		std::string text;
		if (argc < 2 || !Read_Whole (Join (tokens, 2), text)) {
			error = "usage: mission-file-write <name> <file to copy from>";
			return false;
		}
		return EditorMission_Write_File (tokens[1], text, result, error);
	}
	if (command == "mission-file-read") {
		int first = 1;
		int count = 0;
		if (argc < 1 || (argc > 1 && !Parse_Int (tokens[2], first)) || (argc > 2 && !Parse_Int (tokens[3], count))) {
			error = "usage: mission-file-read <name> [first line] [number of lines]";
			return false;
		}
		return EditorMission_Read_File (tokens[1], first, count, result, error);
	}
	if (command == "mission-file-search") {
		bool kit = (argc > 0 && Lower (tokens[1]) == "kit");
		return EditorMission_Search_Files (Join (tokens, kit ? 2 : 1), kit, result, error);
	}

	bool ok = EditorCinematics_Run_Command (tokens, result, error, handled);
	if (handled) {
		return ok;
	}
	return EditorGameTest_Run_Command (tokens, result, error, handled);
}
