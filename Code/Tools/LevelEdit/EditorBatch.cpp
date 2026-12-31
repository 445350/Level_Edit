// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorundosteps.h"
#include "editorbatch.h"
#include "editormissioncommands.h"
#include "assistantmoretools.h"
#include "editorcommands.h"
#include "editorfootprint.h"
#include "editorextensions.h"
#include "editorserve.h"
#include "editorcollab.h"
#include "editorfeatures.h"
#include "EditorWindow.h"
#include "editorsafety.h"
#include "editorlevelfile.h"
#include "editorrecovery.h"
#include "editorsaveload.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "leveleditview.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "preset.h"
#include "undomgr.h"
#include "utils.h"
#include "export.h"
#include "pathfind.h"
#include "cameramgr.h"
#include "camera.h"
#include "stringsmgr.h"
#include "filemgr.h"
#include "assetdatabase.h"
#include "objectnode.h"
#include "editscript.h"
#include "scriptmgr.h"
#include <stdio.h>
#include <math.h>
#include <vector>


bool			EditorBatchClass::Pending		= false;
bool			EditorBatchClass::Unattended	= false;
bool			EditorBatchClass::KeepOpen		= false;
int			EditorBatchClass::ExitCode		= 0;
std::string	EditorBatchClass::ScriptPath;
std::string	EditorBatchClass::OutFolder;

static std::string	EventsPath;
static std::string	CancelPath;
static bool				CancelRequested	= false;
static DWORD			LastProgressTick	= 0;
static std::string	LastProgressStage;
static std::string	ScriptFolder;


static bool
Get_Argument (const char *name, std::string &value)
{
	for (int index = 1; index < __argc - 1; index ++) {
		if (::lstrcmpi (__argv[index], name) == 0) {
			value = __argv[index + 1];
			return true;
		}
	}
	return false;
}


static bool
Has_Switch (const char *name)
{
	for (int index = 1; index < __argc; index ++) {
		if (::lstrcmpi (__argv[index], name) == 0) {
			return true;
		}
	}
	return false;
}


static std::string
Full_Path (const std::string &path)
{
	if (path.empty ()) {
		return path;
	}
	if ((path.size () > 1 && path[1] == ':') || path[0] == '\\' || path[0] == '/') {
		return path;
	}
	if (!ScriptFolder.empty ()) {
		return ScriptFolder + "\\" + path;
	}

	char exe[MAX_PATH] = { 0 };
	::GetModuleFileName (NULL, exe, MAX_PATH);
	std::string in_editor = exe;
	in_editor = in_editor.substr (0, in_editor.find_last_of ('\\') + 1) + path;

	std::string in_mod = (::Get_File_Mgr () != NULL) ? (LPCTSTR)::Get_File_Mgr ()->Get_Base_Path () : "";
	if (in_mod.empty ()) {
		return in_editor;
	}
	if (in_mod[in_mod.size () - 1] != '\\') {
		in_mod += '\\';
	}
	in_mod += path;

	if (::GetFileAttributes (in_editor.c_str ()) != INVALID_FILE_ATTRIBUTES) {
		return in_editor;
	}
	if (::GetFileAttributes (in_mod.c_str ()) != INVALID_FILE_ATTRIBUTES) {
		return in_mod;
	}

	std::string::size_type slash = path.find_last_of ("\\/");
	if (slash != std::string::npos) {
		size_t name_length = path.size () - slash;
		if (::GetFileAttributes (in_editor.substr (0, in_editor.size () - name_length).c_str ()) == INVALID_FILE_ATTRIBUTES &&
			 ::GetFileAttributes (in_mod.substr (0, in_mod.size () - name_length).c_str ()) != INVALID_FILE_ATTRIBUTES)
		{
			return in_mod;
		}
	}
	return in_editor;
}


std::string
EditorBatchClass::Resolve_Path (const std::string &path)
{
	return Full_Path (path);
}


static std::string
Folder_Of (const std::string &path)
{
	char full[MAX_PATH] = { 0 };
	char *file_part = NULL;
	::GetFullPathName (path.c_str (), MAX_PATH, full, &file_part);
	if (file_part != NULL) {
		*file_part = 0;
	}
	std::string folder = full;
	while (!folder.empty () && (folder[folder.size () - 1] == '\\' || folder[folder.size () - 1] == '/')) {
		folder.erase (folder.size () - 1);
	}
	return folder;
}


void
EditorJobsClass::Set_Events_File (const char *path, const char *cancel_path)
{
	EventsPath = (path != NULL) ? path : "";
	CancelPath = (cancel_path != NULL) ? cancel_path : "";
	return ;
}


bool
EditorJobsClass::Has_Events_File (void)
{
	return !EventsPath.empty ();
}


void
EditorJobsClass::Write_Event (const std::string &json_object)
{
	if (EventsPath.empty ()) {
		return ;
	}

	FILE *file = ::fopen (EventsPath.c_str (), "ab");
	if (file != NULL) {
		::fwrite (json_object.c_str (), 1, json_object.size (), file);
		::fwrite ("\n", 1, 1, file);
		::fclose (file);
	}
	EditorServeClass::Forward_Event (json_object);
	return ;
}


void
EditorJobsClass::Progress (const char *stage, float fraction)
{
	if (EventsPath.empty ()) {
		return ;
	}

	DWORD now = ::GetTickCount ();
	if (LastProgressStage == stage && (now - LastProgressTick) < 500 && fraction < 1.0F) {
		return ;
	}
	LastProgressTick = now;
	LastProgressStage = stage;

	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("event", "progress");
	json.String ("stage", stage);
	if (fraction >= 0.0F) {
		json.Number ("fraction", fraction);
	}
	json.End_Object ();
	Write_Event (json.Get_Text ());
	return ;
}


bool
EditorJobsClass::Cancel_Requested (void)
{
	if (!CancelRequested && !CancelPath.empty ()) {
		static DWORD _last_check = 0;
		DWORD now = ::GetTickCount ();
		if ((now - _last_check) >= 250) {
			_last_check = now;
			CancelRequested = (::GetFileAttributes (CancelPath.c_str ()) != INVALID_FILE_ATTRIBUTES);
		}
	}
	return CancelRequested;
}


bool
EditorJobsClass::Cancel_Signalled (void)
{
	if (!CancelRequested && !CancelPath.empty () &&
		 ::GetFileAttributes (CancelPath.c_str ()) != INVALID_FILE_ATTRIBUTES) {
		CancelRequested = true;
	}
	return CancelRequested;
}


void
EditorJobsClass::Request_Cancel (void)
{
	CancelRequested = true;
	return ;
}


void
EditorJobsClass::Clear_Cancel (void)
{
	CancelRequested = false;
	if (!CancelPath.empty ()) {
		::DeleteFile (CancelPath.c_str ());
	}
	return ;
}


bool
EditorBatchClass::Parse_Command_Line (void)
{
	std::string script;
	if (!Get_Argument ("-run", script)) {
		return false;
	}

	char full[MAX_PATH] = { 0 };
	::GetFullPathName (script.c_str (), MAX_PATH, full, NULL);
	ScriptPath	= full;
	KeepOpen		= Has_Switch ("-run-keep-open");
	Unattended	= !KeepOpen;
	Pending		= true;

	if (!Get_Argument ("-run-out", OutFolder)) {
		OutFolder = Folder_Of (ScriptPath);
	}
	::CreateDirectory (OutFolder.c_str (), NULL);

	std::string events;
	if (!Get_Argument ("-run-events", events)) {
		events = OutFolder + "\\events.jsonl";
	}
	::DeleteFile (events.c_str ());
	EditorJobsClass::Set_Events_File (events.c_str (), (OutFolder + "\\cancel").c_str ());
	EditorJobsClass::Clear_Cancel ();
	return true;
}


int
EditorBatchClass::Run_Pending (void)
{
	if (!Pending) {
		return ExitCode;
	}
	Pending = false;

	int failed = 0;
	bool ran = Run_Script (ScriptPath.c_str (), failed);
	if (!ran) {
		ExitCode = 2;
	} else if (EditorJobsClass::Cancel_Requested ()) {
		ExitCode = 3;
	} else {
		ExitCode = (failed > 0) ? 1 : 0;
	}

	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("event", "exit");
	json.Integer ("exit_code", ExitCode);
	json.Integer ("failed_commands", failed);
	json.End_Object ();
	EditorJobsClass::Write_Event (json.Get_Text ());

	if (Unattended && ::AfxGetMainWnd () != NULL) {
		::Set_Modified (false);
		::AfxGetMainWnd ()->PostMessage (WM_CLOSE);
	}

	return ExitCode;
}


static void
Tokenize (const std::string &line, std::vector<std::string> &tokens)
{
	size_t index = 0;
	while (index < line.size ()) {
		while (index < line.size () && (line[index] == ' ' || line[index] == '\t')) {
			index ++;
		}
		if (index >= line.size ()) {
			break;
		}

		std::string token;
		if (line[index] == '"') {
			index ++;
			while (index < line.size () && line[index] != '"') {
				token += line[index ++];
			}
			index ++;
		} else {
			while (index < line.size () && line[index] != ' ' && line[index] != '\t') {
				token += line[index ++];
			}
		}
		tokens.push_back (token);
	}
	return ;
}


bool
EditorBatchClass::Run_Script (const char *path, int &failed_commands)
{
	failed_commands = 0;
	FILE *file = ::fopen (path, "rb");
	if (file == NULL) {
		CString message;
		message.Format ("Could not open the command script %s.\r\n", path);
		::Output_Message (message);
		JsonWriterClass json;
		json.Begin_Object ();
		json.String ("event", "error");
		json.String ("message", "could not open the command script");
		json.End_Object ();
		EditorJobsClass::Write_Event (json.Get_Text ());
		return false;
	}

	std::string previous_folder = ScriptFolder;
	ScriptFolder = Folder_Of (path);

	std::vector<std::string> lines;
	char buffer[4096];
	while (::fgets (buffer, sizeof (buffer), file) != NULL) {
		std::string line = buffer;
		while (!line.empty () && (line[line.size () - 1] == '\n' || line[line.size () - 1] == '\r')) {
			line.erase (line.size () - 1);
		}
		if (lines.empty () && line.size () >= 3 && (BYTE)line[0] == 0xEF && (BYTE)line[1] == 0xBB && (BYTE)line[2] == 0xBF) {
			line.erase (0, 3);
		}
		lines.push_back (line);
	}
	::fclose (file);

	for (size_t index = 0; index < lines.size (); index ++) {
		std::string line = lines[index];
		size_t first = line.find_first_not_of (" \t");
		if (first == std::string::npos || line[first] == '#') {
			continue;
		}

		if (EditorJobsClass::Cancel_Requested ()) {
			::Output_Message ("The command script was cancelled.\r\n");
			break;
		}

		JsonWriterClass start;
		start.Begin_Object ();
		start.String ("event", "start");
		start.Integer ("line", (int)index + 1);
		start.String ("command", line.c_str ());
		start.End_Object ();
		EditorJobsClass::Write_Event (start.Get_Text ());

		DWORD start_tick = ::GetTickCount ();
		std::string result;
		std::string error;
		bool ok = Run_Command (line.c_str (), result, error);
		DWORD elapsed = ::GetTickCount () - start_tick;

		JsonWriterClass done;
		done.Begin_Object ();
		done.String ("event", ok ? "done" : "error");
		done.Integer ("line", (int)index + 1);
		done.Unsigned ("ms", elapsed);
		if (ok) {
			done.Raw ("result", result.empty () ? "null" : result.c_str ());
		} else {
			done.String ("message", error.c_str ());
		}
		done.End_Object ();
		EditorJobsClass::Write_Event (done.Get_Text ());

		CString message;
		if (ok) {
			message.Format ("[script line %d] %s: ok (%lu ms)\r\n", (int)index + 1, line.c_str (), elapsed);
		} else {
			failed_commands ++;
			message.Format ("[script line %d] %s: FAILED: %s\r\n", (int)index + 1, line.c_str (), error.c_str ());
		}
		::Output_Message (message);
	}

	ScriptFolder = previous_folder;
	return true;
}


static bool
Parse_Float (const std::string &text, float &value)
{
	char *end = NULL;
	value = (float)::strtod (text.c_str (), &end);
	return end != NULL && *end == 0 && !text.empty () && _finite (value);
}


static uint32 LastPlacedId = 0;

static NodeClass *
Batch_Find_Node (const char *token)
{
	if (::lstrcmpi (token, "last") == 0) {
		return (LastPlacedId != 0) ? NodeMgrClass::Find_Node (LastPlacedId) : NULL;
	}
	return EditorCommandsClass::Find_Node (token);
}


static bool
Collect_Nodes (const std::vector<std::string> &tokens, size_t first, NODE_LIST &nodes, std::string &error, std::vector<std::string> *extra = NULL)
{
	for (size_t index = first; index < tokens.size (); index ++) {
		NodeClass *node = Batch_Find_Node (tokens[index].c_str ());
		if (node != NULL) {
			nodes.Add_Unique (node);
		} else if (extra != NULL) {
			extra->push_back (tokens[index]);
		} else {
			error = "no object with ID or name " + tokens[index];
			return false;
		}
	}

	if (nodes.Count () == 0) {
		error = "no objects given";
		return false;
	}
	return true;
}


static Matrix3D
Make_Transform (const Vector3 &position, float heading_deg)
{
	Matrix3D tm (1);
	tm.Rotate_Z (DEG_TO_RADF (heading_deg));
	tm.Set_Translation (position);
	return tm;
}


static std::string
Node_Json (NodeClass *node)
{
	JsonWriterClass json;
	EditorCommandsClass::Describe_Node (json, node, true);
	return json.Get_Text ();
}


static bool
Need_Level (std::string &error)
{
	if (::Get_Current_Document () == NULL || ::Get_Scene_Editor () == NULL) {
		error = "no level is open";
		return false;
	}
	return true;
}


bool
EditorBatchClass::Run_Command (const char *line, std::string &result, std::string &error)
{
	std::vector<std::string> tokens;
	Tokenize (line, tokens);
	if (tokens.empty ()) {
		return true;
	}

	std::string command = tokens[0];
	for (size_t index = 0; index < command.size (); index ++) {
		command[index] = (char)::tolower (command[index]);
	}
	size_t argc = tokens.size () - 1;
	CString cerror;
	CLevelEditDoc *doc = ::Get_Current_Document ();

	if (command == "help") {
		result = "\"commands: open, new, save, save-copy, export-game, export-options, export-json, export-pathfind, export-vis, "
					"describe, footprint, list, place, waypath, move, set-position, rename, comment, delete, drop, select, undo, redo, "
					"scatter, bulk-list, bulk-select, bulk-move, bulk-drop, bulk-turn, bulk-delete, bulk-check, "
					"pathfind, vis, check, render, export-strings, import-strings, checkin, autosave, recovery-list, recover, echo, "
					"status, presets, preset, set-preset, preset-undo, preset-redo, preset-select, preset-move, edit-undo, edit-redo, edit-history, save-presets, vis-check, bounds, missing-models, "
					"group-create, group-select, group-delete, groups, shortcuts, raw-sectors, show-sectors, vis-camera, auto-view-distance, "
					"auto-level, camera-mode, git-test, git-pull, git-push, include, "
					"add-script, set-script, remove-script, scripts, script-list, script-build, script-load, zone-size, path-test, level-settings, "
					"spawn-points, spawn-point-add, spawn-point-move, spawn-point-remove, strings, string-add, string-set, string-delete, "
					"string-category, string-voice, conversations, conversation, conversation-add, conversation-set, conversation-delete, "
					"mission-files, mission-file-read, mission-file-search, mission-file-write, mission-file-edit, export-package, fixed-camera, cinematic-music, "
					"game-test-setup, game-test, game-test-report, game-test-stop, "
					"library-status, library-find-packages, library-find-presets, library-find-files, library-find-textures, library-check-files, library-resolve, "
					"library-package, library-install, library-updates, library-update-plan, library-update-apply, library-update-undo, library-my-uploads, library-connect, library-disconnect, mesh-batch, assistant-tools, quit\"";
		return true;
	}

	if (command == "echo") {
		std::string text = (argc > 0) ? std::string (line).substr (std::string (line).find (tokens[1])) : "";
		::Output_Message ((text + "\r\n").c_str ());
		result = "\"" + JsonWriterClass::Escape (text.c_str ()) + "\"";
		return true;
	}

	if (command == "open") {
		if (argc < 1 || doc == NULL) {
			error = "usage: open <level.lvl>";
			return false;
		}
		std::string path = Full_Path (tokens[1]);
		if (::GetFileAttributes (path.c_str ()) == INVALID_FILE_ATTRIBUTES) {
			error = "the level file does not exist: " + path;
			return false;
		}
		if (!doc->OnOpenDocument (path.c_str ())) {
			error = EditorLevelFileClass::Get_Last_Error ();
			return false;
		}
		doc->SetPathName (path.c_str (), FALSE);
		EditorLevelFileClass::Show_Title ();
		result = EditorCommandsClass::Describe_Level (false);
		return true;
	}

	if (command == "new") {
		if (doc == NULL || !doc->OnNewDocument ()) {
			error = "could not start a new level";
			return false;
		}
		return true;
	}

	if (command == "save" || command == "save-copy") {
		if (!Need_Level (error)) {
			return false;
		}
		std::string path = (argc >= 1) ? Full_Path (tokens[1]) : std::string ((LPCTSTR)doc->GetPathName ());
		if (path.empty ()) {
			error = "the level has no file name yet: save <level.lvl>";
			return false;
		}
		bool ok = false;
		if (command == "save") {
			doc->SetPathName (path.c_str (), FALSE);
			ok = (doc->OnSaveDocument (path.c_str ()) != FALSE);
		} else {
			ok = EditorSaveLoadClass::Save_Level_Copy (path.c_str ());
		}
		if (!ok) {
			error = "could not save " + path;
			return false;
		}
		result = "\"" + JsonWriterClass::Escape (path.c_str ()) + "\"";
		return true;
	}

	if (command == "export-game") {
		if (!Need_Level (error)) {
			return false;
		}
		std::string path = (argc >= 1) ? Full_Path (tokens[1]) : std::string ((LPCTSTR)doc->GetPathName ());
		if (path.empty ()) {
			error = "usage: export-game <level.lvl>";
			return false;
		}
		ExporterClass exporter;
		if (path.size () > 4 && ::_stricmp (path.c_str () + path.size () - 4, ".mix") == 0) {
			exporter.Export_Level (path.c_str ());
		} else {
			exporter.Export_Level_Only (path.c_str ());
		}
		if (exporter.Get_Report ().Has_Failed ()) {
			error = exporter.Get_Report ().Get_Error ();
			return false;
		}
		result = exporter.Get_Report ().To_Json ();
		return true;
	}

	if (command == "export-options") {

		bool pack = EditorMixFileCreator::Is_Packing_From_Maps ();
		bool compress = EditorMixFileCreator::Are_Textures_Compressed ();
		for (size_t index = 1; index < tokens.size (); index += 2) {
			std::string value = (index + 1 < tokens.size ()) ? tokens[index + 1] : std::string ();
			bool yes = (value == "yes");
			if ((!yes && value != "no") || (tokens[index] != "pack" && tokens[index] != "compress")) {
				error = "usage: export-options [pack yes|no] [compress yes|no]";
				return false;
			}
			((tokens[index] == "pack") ? pack : compress) = yes;
		}
		if (tokens.size () > 1) {
			EditorMixFileCreator::Set_Pack_From_Maps (pack);
			EditorMixFileCreator::Set_Texture_Compression (compress);
		}
		result = std::string ("{\"pack\":") + (pack ? "true" : "false") + ",\"compress\":" + (compress ? "true" : "false") + "}";
		return true;
	}

	if (command == "include") {
		if (!Need_Level (error)) {
			return false;
		}
		STRING_LIST &list = ::Get_File_Mgr ()->Get_Include_File_List ();
		if (argc >= 1) {
			bool found = false;
			for (int index = 0; index < list.Count (); index ++) {
				found = found || (list[index].CompareNoCase (tokens[1].c_str ()) == 0);
			}
			CString clean;
			CString why;
			if (!found && !FileMgrClass::Is_Safe_Include (tokens[1].c_str (), clean, why)) {
				error = "cannot include " + tokens[1] + ": " + (LPCTSTR)why;
				return false;
			}
			if (!found) {
				EditorUndoScopeClass undo ("Include files", EditorUndoScopeClass::SETTINGS);
				list.Add (clean);
			}
		}
		result = "[";
		for (int index = 0; index < list.Count (); index ++) {
			result += (index > 0) ? ",\"" : "\"";
			result += JsonWriterClass::Escape ((LPCTSTR)list[index]) + "\"";
		}
		result += "]";
		return true;
	}

	if (command == "add-script") {
		if (!Need_Level (error)) {
			return false;
		}
		if (argc < 2) {
			error = "usage: add-script <id> <script> [\"param,param\"]";
			return false;
		}
		NodeClass *node = Batch_Find_Node (tokens[1].c_str ());
		return EditorMission_Add_Script (node, tokens, result, error);
	}

	if (command == "export-json") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: export-json <file.json>" : error;
			return false;
		}
		if (!EditorCommandsClass::Export_Level_Json (Full_Path (tokens[1]).c_str (), cerror)) {
			error = (LPCTSTR)cerror;
			return false;
		}
		return true;
	}

	if (command == "export-pathfind" || command == "export-vis") {
		if (!Need_Level (error) || argc < 1) {
			error = error.empty () ? "usage: " + command + " <file>" : error;
			return false;
		}
		std::string path = Full_Path (tokens[1]);
		if (command == "export-pathfind") {
			PathfindImportExportSaveLoadClass::Export_Pathfind (path.c_str ());
		} else {
			::Get_Scene_Editor ()->Export_VIS (path.c_str ());
		}
		if (::GetFileAttributes (path.c_str ()) == INVALID_FILE_ATTRIBUTES) {
			error = "nothing was written to " + path;
			return false;
		}
		return true;
	}

	if (command == "describe") {
		if (!Need_Level (error)) {
			return false;
		}
		if (argc >= 1) {
			NodeClass *node = Batch_Find_Node (tokens[1].c_str ());
			if (node == NULL) {
				error = "no object with ID or name " + tokens[1];
				return false;
			}
			result = Node_Json (node);
		} else {
			result = EditorCommandsClass::Describe_Level (false);
		}
		return true;
	}

	if (command == "footprint") {
		if (!Need_Level (error)) {
			return false;
		}
		if (argc < 1) {
			error = "footprint needs an object ID or name";
			return false;
		}
		NodeClass *node = Batch_Find_Node (tokens[1].c_str ());
		if (node == NULL) {
			error = "no object with ID or name " + tokens[1];
			return false;
		}
		JsonWriterClass json;
		if (!EditorFootprint_Describe (node, json, false, error)) {
			return false;
		}
		result = json.Get_Text ();
		return true;
	}

	if (command == "list") {
		if (!Need_Level (error)) {
			return false;
		}
		std::string type = (argc >= 1) ? tokens[1] : "";
		JsonWriterClass json;
		json.Begin_Array ();
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			if (type.empty () || ::lstrcmpi (type.c_str (), EditorCommandsClass::Get_Node_Type_Name (node->Get_Type ())) == 0) {
				EditorCommandsClass::Describe_Node (json, node, false);
			}
		}
		json.End_Array ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "place") {
		Vector3 pos;
		float heading = 0;
		if (!Need_Level (error)) {
			return false;
		}
		if (argc < 4 || !Parse_Float (tokens[2], pos.X) || !Parse_Float (tokens[3], pos.Y) || !Parse_Float (tokens[4], pos.Z) ||
			 (argc >= 5 && !Parse_Float (tokens[5], heading)))
		{
			error = "usage: place <preset name or ID> <x> <y> <z> [heading_deg]";
			return false;
		}
		PresetClass *preset = EditorCommandsClass::Find_Preset (tokens[1].c_str ());
		if (preset == NULL) {
			error = "no preset with name or ID " + tokens[1];
			return false;
		}
		Matrix3D tm = Make_Transform (pos, heading);
		NodeClass *node = EditorCommandsClass::Place_Preset (preset, &tm, cerror);
		if (node == NULL) {
			error = (LPCTSTR)cerror;
			return false;
		}
		LastPlacedId = node->Get_ID ();
		result = Node_Json (node);
		return true;
	}

	if (command == "waypath") {
		if (!Need_Level (error)) {
			return false;
		}
		size_t first = 2;
		int flags = -1;
		if (argc >= 2 && tokens[2].compare (0, 6, "flags=") == 0) {
			flags = 0;
			std::string list = tokens[2].substr (6) + ",";
			for (size_t start = 0, comma; (comma = list.find (',', start)) != std::string::npos; start = comma + 1) {
				std::string flag_name = list.substr (start, comma - start);
				if (flag_name.empty ()) {
					continue;
				}
				int index = 0;
				while (EditorCommandsClass::WaypathFlagNames[index].Name != NULL &&
						 ::_stricmp (EditorCommandsClass::WaypathFlagNames[index].Name, flag_name.c_str ()) != 0)
				{
					index ++;
				}
				if (EditorCommandsClass::WaypathFlagNames[index].Name == NULL) {
					error = "unknown waypath flag " + flag_name + " (use two_way, looping, human, ground_vehicle, flying_vehicle, innate_pathfind)";
					return false;
				}
				flags |= EditorCommandsClass::WaypathFlagNames[index].Flag;
			}
			first = 3;
		}
		DynamicVectorClass<Vector3> points;
		for (size_t index = first; index + 2 < tokens.size () + 0; index += 3) {
			Vector3 point;
			if (!Parse_Float (tokens[index], point.X) || !Parse_Float (tokens[index + 1], point.Y) || !Parse_Float (tokens[index + 2], point.Z)) {
				error = "waypath points must be numbers";
				return false;
			}
			points.Add (point);
		}
		if (argc < 1 || points.Count () == 0 || (tokens.size () - first) % 3 != 0) {
			error = "usage: waypath <preset> [flags=two_way,ground_vehicle,...] <x y z> [<x y z>...]";
			return false;
		}
		PresetClass *preset = EditorCommandsClass::Find_Preset (tokens[1].c_str ());
		if (preset == NULL) {
			error = "no preset with name or ID " + tokens[1];
			return false;
		}
		NodeClass *node = EditorCommandsClass::Create_Waypath (preset, points, flags, cerror);
		if (node == NULL) {
			error = (LPCTSTR)cerror;
			return false;
		}
		LastPlacedId = node->Get_ID ();
		result = Node_Json (node);
		return true;
	}

	if (command == "move") {
		Vector3 offset;
		NODE_LIST nodes;
		if (!Need_Level (error)) {
			return false;
		}
		if (argc < 4 || !Parse_Float (tokens[1], offset.X) || !Parse_Float (tokens[2], offset.Y) || !Parse_Float (tokens[3], offset.Z)) {
			error = "usage: move <dx> <dy> <dz> <id>...";
			return false;
		}
		if (!Collect_Nodes (tokens, 4, nodes, error)) {
			return false;
		}
		if (!EditorCommandsClass::Move_Nodes (nodes, offset, cerror)) {
			error = (LPCTSTR)cerror;
			return false;
		}
		return true;
	}

	if (command == "set-position") {
		Vector3 pos;
		float heading = 0;
		if (!Need_Level (error)) {
			return false;
		}
		if (argc < 4 || !Parse_Float (tokens[2], pos.X) || !Parse_Float (tokens[3], pos.Y) || !Parse_Float (tokens[4], pos.Z)) {
			error = "usage: set-position <id> <x> <y> <z> [heading_deg]";
			return false;
		}
		NodeClass *node = Batch_Find_Node (tokens[1].c_str ());
		if (node == NULL) {
			error = "no object with ID or name " + tokens[1];
			return false;
		}
		Matrix3D tm = node->Get_Transform ();
		if (argc >= 5) {
			if (!Parse_Float (tokens[5], heading)) {
				error = "the heading is not a number";
				return false;
			}
			tm = Make_Transform (pos, heading);
		} else {
			tm.Set_Translation (pos);
		}
		if (!EditorCommandsClass::Set_Node_Transform (node, tm, cerror)) {
			error = (LPCTSTR)cerror;
			return false;
		}
		result = Node_Json (node);
		return true;
	}

	if (command == "rename" || command == "comment") {
		if (!Need_Level (error)) {
			return false;
		}
		if (argc < 2) {
			error = "usage: " + command + " <id> <text>";
			return false;
		}
		NodeClass *node = Batch_Find_Node (tokens[1].c_str ());
		if (node == NULL) {
			error = "no object with ID or name " + tokens[1];
			return false;
		}
		std::string text = tokens[2];
		for (size_t index = 3; index < tokens.size (); index ++) {
			text += " " + tokens[index];
		}
		bool ok = (command == "rename") ?
			EditorCommandsClass::Set_Node_Name (node, text.c_str (), cerror) :
			EditorCommandsClass::Set_Node_Comments (node, text.c_str (), cerror);
		if (!ok) {
			error = (LPCTSTR)cerror;
			return false;
		}
		return true;
	}

	if (command == "properties-window") {
		NodeClass *node = (argc >= 1 && Need_Level (error)) ? Batch_Find_Node (tokens[1].c_str ()) : NULL;
		if (node == NULL || ::GetEnvironmentVariableA ("LEVELEDIT_TEST_DIALOGS", NULL, 0) == 0) {
			error = error.empty () ? "only for a test of the dialogs: properties-window <id>" : error;
			return false;
		}
		result = EditorCommandsClass::Edit_Node_Properties (node) ? "true" : "false";
		return true;
	}

	if (command == "delete") {
		NODE_LIST nodes;
		if (!Need_Level (error) || !Collect_Nodes (tokens, 1, nodes, error)) {
			return false;
		}
		int count = nodes.Count ();
		if (!EditorCommandsClass::Delete_Nodes (nodes, cerror)) {
			error = (LPCTSTR)cerror;
			return false;
		}
		char text[32];
		::sprintf (text, "%d", count);
		result = text;
		return true;
	}

	if (command == "drop") {
		NODE_LIST nodes;
		std::vector<std::string> extra;
		if (!Need_Level (error) || !Collect_Nodes (tokens, 1, nodes, error, &extra)) {
			return false;
		}
		bool align = false;
		for (size_t index = 0; index < extra.size (); index ++) {
			if (::lstrcmpi (extra[index].c_str (), "align") == 0) {
				align = true;
			} else {
				error = "no object with ID or name " + extra[index];
				return false;
			}
		}
		if (!EditorCommandsClass::Drop_To_Surface (nodes, align, cerror)) {
			error = (LPCTSTR)cerror;
			return false;
		}
		return true;
	}

	if (command == "select") {
		NODE_LIST nodes;
		if (!Need_Level (error) || !Collect_Nodes (tokens, 1, nodes, error)) {
			return false;
		}
		EditorCommandsClass::Select_Nodes (nodes, false);
		return true;
	}

	if (command == "undo" || command == "redo") {
		if (!Need_Level (error)) {
			return false;
		}
		UndoMgrClass &undo_mgr = ::Get_Scene_Editor ()->Get_Undo_Mgr ();
		int available = (command == "undo") ? undo_mgr.Get_Possible_Undo_Count () : undo_mgr.Get_Possible_Redo_Count ();
		if (available == 0) {
			error = "there is nothing to " + command;
			return false;
		}
		if (command == "undo") {
			::Get_Scene_Editor ()->Undo ();
		} else {
			::Get_Scene_Editor ()->Redo ();
		}
		return true;
	}

	if (command == "pathfind") {
		if (!Need_Level (error)) {
			return false;
		}
		::Get_Scene_Editor ()->Generate_Pathfind_Portals ();
		::Set_Modified (true);
		if (EditorJobsClass::Cancel_Requested ()) {
			error = "cancelled";
			return false;
		}
		DynamicVectorClass<PathfindSectorClass *> sectors;
		PathfindClass::Get_Instance ()->Get_Sector_List (sectors);
		char text[64];
		::sprintf (text, "{\"sectors\":%d}", sectors.Count ());
		result = text;
		return true;
	}

	if (command == "vis") {
		float granularity = 1.0F;
		if (!Need_Level (error)) {
			return false;
		}
		if (argc >= 1 && (!Parse_Float (tokens[1], granularity) || granularity <= 0)) {
			error = "usage: vis [granularity in metres, default 1]";
			return false;
		}

		SceneEditorClass *scene_editor = ::Get_Scene_Editor ();
		bool kept = scene_editor->Keep_Vis_For_Cancel ();
		scene_editor->Reset_Vis (true);
		bool finished = scene_editor->Generate_Uniform_Sampled_Vis (granularity, 10.0F, false, false);
		finished = finished && !EditorJobsClass::Cancel_Requested () && scene_editor->Generate_Manual_Vis ();
		finished = finished && !EditorJobsClass::Cancel_Requested () && scene_editor->Generate_Light_Vis ();
		if (!finished || EditorJobsClass::Cancel_Requested ()) {
			bool restored = kept && scene_editor->Restore_Kept_Vis ();
			if (!restored) {
				::Set_Modified (true);
			}
			error = EditorJobsClass::Cancel_Requested () ? "cancelled" : "VIS generation stopped before it finished";
			error += restored ? "; the level's previous VIS was kept" : "; the previous VIS could not be put back, so the level has none";
			return false;
		}
		::Set_Modified (true);
		scene_editor->Forget_Kept_Vis ();
		char text[64];
		::sprintf (text, "{\"vis_points\":%d}", ::Get_Scene_Editor ()->Get_Total_Vis_Points ());
		result = text;
		return true;
	}

	if (command == "check") {
		if (!Need_Level (error)) {
			return false;
		}
		std::vector<LevelProblemStruct> problems;
		LevelCheckerClass::Run (problems);
		result = LevelCheckerClass::To_Json (problems);
		if (argc >= 1) {
			std::string path = Full_Path (tokens[1]);
			SafeSaveFileClass file (path.c_str (), false);
			if (!file.Is_Open ()) {
				error = "could not create " + path;
				return false;
			}
			file.Write (result.c_str (), (int)result.size ());
			file.Commit (false);
		}
		int errors = 0;
		for (size_t index = 0; index < problems.size (); index ++) {
			if (problems[index].severity == LevelProblemStruct::ERROR_LEVEL) {
				errors ++;
			}
		}
		if (errors > 0) {
			char text[64];
			::sprintf (text, "the level has %d errors", errors);
			error = text;
			return false;
		}
		return true;
	}

	if (command == "render") {
		if (!Need_Level (error)) {
			return false;
		}
		if (argc != 1 && argc != 7) {
			error = "usage: render <image.png|bmp|jpg> [x y z target_x target_y target_z]";
			return false;
		}
		Vector3 pos, target;
		bool has_camera = (argc == 7);
		if (has_camera && (!Parse_Float (tokens[2], pos.X) || !Parse_Float (tokens[3], pos.Y) || !Parse_Float (tokens[4], pos.Z) ||
			 !Parse_Float (tokens[5], target.X) || !Parse_Float (tokens[6], target.Y) || !Parse_Float (tokens[7], target.Z)))
		{
			error = "the camera position and target must be numbers";
			return false;
		}
		return Render_View_To_File (Full_Path (tokens[1]).c_str (), has_camera ? &pos : NULL, has_camera ? &target : NULL, error);
	}

	if (command == "export-strings" || command == "import-strings") {
		int lang_id = 1;
		if (argc < 1) {
			error = "usage: " + command + " <file.csv> [language number, 1 = French]";
			return false;
		}
		if (argc >= 2) {
			lang_id = ::atoi (tokens[2].c_str ());
		}
		std::string path = Full_Path (tokens[1]);
		if (command == "export-strings") {
			StringsMgrClass::Export_For_Translation (path.c_str (), (uint32)lang_id);
			if (::GetFileAttributes (path.c_str ()) == INVALID_FILE_ATTRIBUTES) {
				error = "nothing was written to " + path;
				return false;
			}
		} else {
			if (::GetFileAttributes (path.c_str ()) == INVALID_FILE_ATTRIBUTES) {
				error = "the file does not exist: " + path;
				return false;
			}
			StringsMgrClass::Import_From_Translation (path.c_str (), (uint32)lang_id);
		}
		return true;
	}

	if (command == "checkin") {
		if (argc < 1) {
			error = "usage: checkin <file in the mod package> [comment]";
			return false;
		}
		std::string path = Full_Path (tokens[1]);
		std::string comment;
		for (size_t index = 2; index < tokens.size (); index ++) {
			comment += (index > 2 ? " " : "") + tokens[index];
		}
		if (!::Get_File_Mgr ()->Get_Database_Interface ().Check_In (path.c_str (), comment.empty () ? NULL : comment.c_str ())) {
			error = "check in failed (see the output window)";
			return false;
		}
		return true;
	}

	if (command == "autosave") {
		if (!Need_Level (error)) {
			return false;
		}
		if (!EditorSafetyClass::Autosave_Now (true)) {
			error = "the recovery copy could not be written";
			return false;
		}
		result = "\"" + JsonWriterClass::Escape (EditorSafetyClass::Get_Last_Autosave_Path ()) + "\"";
		return true;
	}

	if (command == "debug-crash") {
		::RaiseException (0xE0000002, EXCEPTION_NONCONTINUABLE, 0, NULL);
		return false;
	}

	bool handled = false;
	bool extra_ok = EditorAssistant_Run_Command (tokens, result, error, handled);
	if (handled) {
		return extra_ok;
	}

	extra_ok = EditorServeClass::Run_Extra_Command (tokens, result, error, handled);
	if (handled) {
		return extra_ok;
	}

	extra_ok = EditorRecoveryClass::Run_Command (tokens, result, error, handled);
	if (handled) {
		return extra_ok;
	}
	extra_ok = EditorCollabClass::Run_Command (tokens, result, error, handled);
	if (handled) {
		return extra_ok;
	}

	extra_ok = Editor_Features_Run_Command (tokens, result, error, handled);
	if (handled) {
		return extra_ok;
	}

	extra_ok = EditorWindow_Run_Command (tokens, result, error, handled);
	if (handled) {
		return extra_ok;
	}

	error = "unknown command " + tokens[0] + " (try help)";
	return false;
}


bool
EditorBatchClass::Render_View_To_File (const char *path, const Vector3 *camera_pos, const Vector3 *target, std::string &error)
{
	CameraClass *camera = ::Get_Scene_Editor ()->Get_Render_Camera ();
	if (camera == NULL) {
		error = "the 3D view has no camera";
		return false;
	}

	Matrix3D old_transform = camera->Get_Transform ();
	float old_znear = 0;
	float old_zfar = 0;
	camera->Get_Clip_Planes (old_znear, old_zfar);
	bool old_fog = ::Get_Scene_Editor ()->Get_Fog_Enable ();
	bool old_vis = ::Get_Scene_Editor ()->Is_Vis_Enabled ();
	if (camera_pos != NULL && target != NULL) {
		if ((*target - *camera_pos).Length2 () < 0.0001F) {
			error = "the camera target is the same as its position";
			return false;
		}
		Matrix3D tm (1);
		tm.Look_At (*camera_pos, *target, 0);
		camera->Set_Transform (tm);

		float reach = (*target - *camera_pos).Length () + 1500.0F;
		if (reach > old_zfar) {
			camera->Set_Clip_Planes (old_znear, reach);

			::Get_Scene_Editor ()->Set_Fog_Enable (false);

			::Get_Scene_Editor ()->Enable_Vis (false);
		}
	}

	bool ok = Editor_Capture_Next_Frame (path, error);

	if (camera_pos != NULL) {
		camera->Set_Clip_Planes (old_znear, old_zfar);
		::Get_Scene_Editor ()->Set_Fog_Enable (old_fog);
		::Get_Scene_Editor ()->Enable_Vis (old_vis);
		camera->Set_Transform (old_transform);
		::Refresh_Main_View ();
	}

	return ok;
}
