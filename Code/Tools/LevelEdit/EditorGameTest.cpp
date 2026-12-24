// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editormissioncommands.h"
#include "editorbatch.h"
#include "editorcommands.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "preset.h"
#include "scriptablegameobj.h"
#include "export.h"
#include "mover.h"
#include "phys.h"
#include "rendobj.h"
#include "collisiongroups.h"
#include "regkeys.h"
#include "utils.h"
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <tlhelp32.h>
#include <process.h>
#include <stdio.h>
#include <algorithm>

using namespace MissionFiles;

namespace
{

const char *	TEST_EXE_VALUE		= "TestGameExe";
const char *	TEST_ARGS_VALUE	= "TestGameArguments";
const char *	DEFAULT_ARGS		= "-launcher /MULTI -tt-background-test -tt-windowed-test -tt-windowed-1280 -tt-skip-intro-movies -map {map}";
const char *	BACKUP_ENDING		= ".leveledit-backup";
const char *	MANIFEST_NAME		= "leveledit-test-files.txt";
const char *	MONITOR_PLAN		= "leveledit-monitor.txt";
const char *	MONITOR_LOG			= "leveledit-monitor.log";
const char *	CRASH_REPORT		= "_except.txt";

struct GameTestStruct
{
	GameTestStruct (void) : Seconds (0), Monitored (false), StartTick (0), EndTick (0), ExitCode (0), Crashed (false) {}

	std::string			Exe;
	std::string			Folder;
	std::string			Command;
	std::string			OutFolder;
	std::string			Map;
	int					Seconds;
	bool					Monitored;
	DWORD					StartTick;

	DWORD					EndTick;
	DWORD					ExitCode;
	bool					Crashed;
	std::string			Ending;
	std::vector<std::string>	Problems;
};

GameTestStruct		Test;
volatile LONG		TestRunning = 0;
volatile LONG		TestStop = 0;



bool
Is_Protected_Game (const std::string &path)
{
	std::string lower = "\\" + Lower (path) + "\\";
	static const char *folders[] = { "\\program files", "\\origin games\\", "\\ea games\\", "\\steamapps\\", "\\renegadefds\\", "\\windows\\" };
	for (int index = 0; index < (int)(sizeof (folders) / sizeof (folders[0])); index ++) {
		if (lower.find (folders[index]) != std::string::npos) {
			return true;
		}
	}
	return false;
}


bool
Game_Is_Running (std::string &name)
{
	bool found = false;
	HANDLE snapshot = ::CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);
	PROCESSENTRY32 entry = { sizeof (entry) };
	for (BOOL ok = ::Process32First (snapshot, &entry); ok && !found; ok = ::Process32Next (snapshot, &entry)) {
		std::string exe = Lower (entry.szExeFile);
		size_t after = (exe.compare (0, 4, "game") == 0) ? exe.find_first_not_of ("0123456789", 4) : std::string::npos;
		if ((after != std::string::npos && (exe[after] == '.' || exe[after] == '_')) || exe == "renegade.exe") {
			name = entry.szExeFile;
			found = true;
		}
	}
	::CloseHandle (snapshot);
	return found;
}


bool
Server_Restart_Is_Set (void)
{
	HKEY key = NULL;
	DWORD value = 0;
	DWORD size = sizeof (value);
	if (::RegOpenKeyEx (HKEY_CURRENT_USER, "Software\\Westwood\\Renegade\\WOLSettings", 0, KEY_READ, &key) == ERROR_SUCCESS) {
		::RegQueryValueEx (key, "AutoRestartFlag", NULL, NULL, (LPBYTE)&value, &size);
		::RegCloseKey (key);
	}
	return value != 0;
}


bool
Restore_Game_Files (const std::string &folder)
{
	std::string manifest = folder + "\\" + MANIFEST_NAME;
	std::string text;
	if (!Read_Whole (manifest, text)) {
		return true;
	}
	bool ok = true;
	std::vector<std::string> lines;
	Split_Lines (text, lines);
	for (size_t index = 0; index < lines.size (); index ++) {
		if (lines[index].size () < 3) {
			continue;
		}
		std::string path = folder + "\\" + lines[index].substr (2);
		if (lines[index][0] == 'R') {
			if (Exists (path + BACKUP_ENDING)) {
				ok = (::MoveFileEx ((path + BACKUP_ENDING).c_str (), path.c_str (), MOVEFILE_REPLACE_EXISTING) != FALSE) && ok;
			}
		} else if (Exists (path)) {
			ok = (::DeleteFile (path.c_str ()) != FALSE) && ok;
		}
	}
	if (ok) {
		::DeleteFile (manifest.c_str ());
	}
	return ok;
}


static std::string
Game_Scripts_Name (const std::string &folder)
{
	std::string tt_scripts;
	if (Exists (folder + "\\scripts2.dll") && Read_Whole (folder + "\\scripts.dll", tt_scripts)) {
		std::string lower = tt_scripts;
		std::transform (lower.begin (), lower.end (), lower.begin (), ::tolower);
		if (lower.find ("scripts2.dll") != std::string::npos) {
			return "Scripts2.dll";
		}
	}
	return "Scripts.dll";
}



bool
Install_Game_File (const std::string &folder, const std::string &source, const std::string &relative, std::string &manifest, std::string &error)
{
	std::string target = folder + "\\" + relative;
	bool had = Exists (target);
	if (had && !::CopyFile (target.c_str (), (target + BACKUP_ENDING).c_str (), FALSE)) {
		error = "could not back up " + target;
		return false;
	}
	manifest += std::string (had ? "R " : "N ") + relative + "\r\n";
	if (!Write_Whole (folder + "\\" + MANIFEST_NAME, manifest) || !::CopyFile (source.c_str (), target.c_str (), FALSE)) {
		error = "could not write " + target;
		return false;
	}
	return true;
}



template <class T> void
Let_Go (T *&object)
{
	if (object != NULL) {
		object->Release ();
		object = NULL;
	}
	return ;
}


void
Mute_Process (DWORD pid)
{
	IMMDeviceEnumerator *enumerator = NULL;
	IMMDeviceCollection *devices = NULL;
	if (FAILED (::CoCreateInstance (__uuidof (MMDeviceEnumerator), NULL, CLSCTX_ALL, __uuidof (IMMDeviceEnumerator), (void **)&enumerator))) {
		return ;
	}
	UINT device_count = 0;
	if (SUCCEEDED (enumerator->EnumAudioEndpoints (eRender, DEVICE_STATE_ACTIVE, &devices))) {
		devices->GetCount (&device_count);
	}
	for (UINT device_index = 0; device_index < device_count; device_index ++) {
		IMMDevice *device = NULL;
		IAudioSessionManager2 *manager = NULL;
		IAudioSessionEnumerator *sessions = NULL;
		int session_count = 0;
		if (SUCCEEDED (devices->Item (device_index, &device)) &&
			 SUCCEEDED (device->Activate (__uuidof (IAudioSessionManager2), CLSCTX_ALL, NULL, (void **)&manager)) &&
			 SUCCEEDED (manager->GetSessionEnumerator (&sessions))) {
			sessions->GetCount (&session_count);
		}
		for (int index = 0; index < session_count; index ++) {
			IAudioSessionControl *control = NULL;
			IAudioSessionControl2 *control2 = NULL;
			ISimpleAudioVolume *volume = NULL;
			DWORD owner = 0;
			if (SUCCEEDED (sessions->GetSession (index, &control)) &&
				 SUCCEEDED (control->QueryInterface (__uuidof (IAudioSessionControl2), (void **)&control2)) &&
				 SUCCEEDED (control2->GetProcessId (&owner)) && owner == pid &&
				 SUCCEEDED (control2->QueryInterface (__uuidof (ISimpleAudioVolume), (void **)&volume))) {
				volume->SetMute (TRUE, NULL);
			}
			Let_Go (volume);
			Let_Go (control2);
			Let_Go (control);
		}
		Let_Go (sessions);
		Let_Go (manager);
		Let_Go (device);
	}
	Let_Go (devices);
	Let_Go (enumerator);
	return ;
}


struct WindowSearchStruct
{
	DWORD				Pid;
	bool				Minimise;
	std::string		Dialog;
};


BOOL CALLBACK
Dialog_Text_Proc (HWND window, LPARAM param)
{
	char text[512] = { 0 };
	char name[32] = { 0 };
	DWORD_PTR length = 0;
	::GetClassName (window, name, sizeof (name));
	if (::lstrcmpi (name, "Static") == 0 &&
		 ::SendMessageTimeout (window, WM_GETTEXT, sizeof (text), (LPARAM)text, SMTO_ABORTIFHUNG, 200, &length) && text[0] != 0) {
		*(std::string *)param += std::string (" ") + text;
	}
	return TRUE;
}


BOOL CALLBACK
Game_Window_Proc (HWND window, LPARAM param)
{
	WindowSearchStruct &search = *(WindowSearchStruct *)param;
	DWORD pid = 0;
	::GetWindowThreadProcessId (window, &pid);
	if (pid != search.Pid || !::IsWindowVisible (window)) {
		return TRUE;
	}
	char name[32] = { 0 };
	::GetClassName (window, name, sizeof (name));
	if (::lstrcmp (name, "#32770") == 0) {
		char title[128] = { 0 };
		::GetWindowText (window, title, sizeof (title));
		search.Dialog = title[0] != 0 ? title : "(no title)";
		::EnumChildWindows (window, Dialog_Text_Proc, (LPARAM)&search.Dialog);
	} else if (search.Minimise) {
		::ShowWindowAsync (window, SW_SHOWMINNOACTIVE);
	}
	return TRUE;
}



void
Watch_Game (HANDLE process, DWORD pid)
{
	std::string log = Test.Folder + "\\" + MONITOR_LOG;
	DWORD last_mute = 0;
	int in_front = 0;
	for (;;) {
		if (::WaitForSingleObject (process, 250) == WAIT_OBJECT_0) {
			::GetExitCodeProcess (process, &Test.ExitCode);
			Test.Crashed = true;
			Test.Ending = "the game closed by itself";
			return ;
		}
		DWORD now = ::GetTickCount ();
		if (now - last_mute > 700) {
			last_mute = now;
			Mute_Process (pid);
		}

		DWORD front = 0;
		::GetWindowThreadProcessId (::GetForegroundWindow (), &front);
		WindowSearchStruct search;
		search.Pid = pid;
		search.Minimise = (front == pid);
		::EnumWindows (Game_Window_Proc, (LPARAM)&search);
		if (!search.Dialog.empty ()) {
			Test.Ending = "the game stopped with a message: " + search.Dialog;
			Test.Problems.push_back (Test.Ending);
			return ;
		}
		in_front = search.Minimise ? in_front + 1 : 0;
		if (in_front > 8) {
			Test.Ending = "stopped, because the game kept coming to the front of the screen";
			return ;
		}
		if (TestStop != 0) {
			Test.Ending = "stopped on request";
			return ;
		}

		std::string text;
		if (Test.Monitored) {
			Read_Whole (log, text);
			size_t at = text.find ("] FINISHED ");
			if (at != std::string::npos) {
				at += 11;
				Test.Ending = text.substr (at, text.find_first_of ("\r\n", at) - at);
				return ;
			}
		}

		DWORD limit = (DWORD)(Test.Seconds + (Test.Monitored ? 180 : 0)) * 1000;
		if (now - Test.StartTick > limit) {
			Test.Ending = Test.Monitored ? "stopped: the test did not reach its end in time" : "the time is up";
			if (Test.Monitored) {
				Test.Problems.push_back ((text.find ("the player is in the level") == std::string::npos) ?
					"the player never got into the level" : Test.Ending);
			}
			return ;
		}
	}
}


unsigned __stdcall
Game_Test_Proc (void *)
{
	::CoInitializeEx (NULL, COINIT_MULTITHREADED);
	STARTUPINFO startup = { sizeof (startup) };
	startup.dwFlags = STARTF_USESHOWWINDOW;
	startup.wShowWindow = SW_SHOWMINNOACTIVE;
	PROCESS_INFORMATION process = { 0 };
	std::vector<char> command (Test.Command.begin (), Test.Command.end ());
	command.push_back (0);
	HANDLE job = (HANDLE)Make_Job ();
	UINT old_mode = ::SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
	BOOL started = ::CreateProcess (Test.Exe.c_str (), &command[0], NULL, NULL, FALSE,
		CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, NULL, Test.Folder.c_str (), &startup, &process);
	::SetErrorMode (old_mode);

	if (!started) {
		Test.Ending = "the game could not be started";
		Test.Problems.push_back (Test.Ending);
	} else {
		::AssignProcessToJobObject (job, process.hProcess);
		::ResumeThread (process.hThread);
		Watch_Game (process.hProcess, process.dwProcessId);
		::TerminateProcess (process.hProcess, 0);
		::WaitForSingleObject (process.hProcess, 5000);
		::CloseHandle (process.hThread);
		::CloseHandle (process.hProcess);
	}
	::CloseHandle (job);
	::Sleep (300);

	::MoveFileEx ((Test.Folder + "\\" + MONITOR_LOG).c_str (), (Test.OutFolder + "\\" + MONITOR_LOG).c_str (),
		MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED);
	std::string crash;
	if (Read_Whole (Test.Folder + "\\" + CRASH_REPORT, crash) && crash.size () > 40) {
		::CopyFile ((Test.Folder + "\\" + CRASH_REPORT).c_str (), (Test.OutFolder + "\\" + CRASH_REPORT).c_str (), FALSE);
	}
	::DeleteFile ((Test.Folder + "\\" + MONITOR_PLAN).c_str ());
	if (!Restore_Game_Files (Test.Folder)) {
		Test.Problems.push_back ("some files in the test game's folder could not be put back; the next test tries again");
	}
	Test.EndTick = ::GetTickCount ();
	::CoUninitialize ();
	::InterlockedExchange (&TestRunning, 0);
	return 0;
}



std::string
Expected_Objects (void)
{
	std::string text;
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		ScriptableGameObj *game_obj = EditorMission_Game_Object (node);
		if (game_obj == NULL) {
			continue;
		}
		std::string name = node->Get_Name ();
		if (name.empty () && node->Get_Preset () != NULL) {
			name = node->Get_Preset ()->Get_Name ();
		}
		std::replace (name.begin (), name.end (), '\n', ' ');
		char line[400];
		::_snprintf (line, sizeof (line) - 1, "expect %u %.2f %s\r\n", node->Get_ID (),
			(game_obj->As_PhysicalGameObj () != NULL) ? node->Get_Transform ().Get_Translation ().Z : -100000.0F, name.c_str ());
		line[sizeof (line) - 1] = 0;
		text += line;
	}
	return text;
}


std::string
Ground_Positions (const std::string &plan)
{
	std::string text;
	std::vector<std::string> lines;
	Split_Lines (plan, lines);
	for (size_t index = 0; index < lines.size (); index ++) {
		int id = 0;
		NodeClass *node = NULL;
		if (::sscanf (lines[index].c_str (), " go %d", &id) == 1) {
			node = NodeMgrClass::Find_Node (id);
		}
		if (node == NULL) {
			continue;
		}

		Vector3 position = node->Get_Position ();
		float top = position.Z + 1.0F;
		float bottom = position.Z - 2.0F;
		PhysClass *phys_obj = node->Peek_Physics_Obj ();
		if (phys_obj != NULL) {
			if (phys_obj->Peek_Model () != NULL) {
				const AABoxClass &box = phys_obj->Peek_Model ()->Get_Bounding_Box ();
				top = max (top, box.Center.Z + box.Extent.Z);
				bottom = min (bottom, box.Center.Z - box.Extent.Z);
			}
			phys_obj->Inc_Ignore_Counter ();
		}
		CastResultStruct hit;
		Vector3 start (position.X, position.Y, top);
		Vector3 end (position.X, position.Y, bottom);
		bool found = (MoverClass::Cast_Ray (hit, start, end, GAME_COLLISION_GROUP) != NULL && !hit.StartBad);
		float ground = start.Z + (end.Z - start.Z) * hit.Fraction;
		if (phys_obj != NULL) {
			phys_obj->Dec_Ignore_Counter ();
		}

		char line[160];
		if (found) {
			::_snprintf (line, sizeof (line) - 1, "ground %d %.3f %.3f %.3f\r\n", id, position.X, position.Y, ground);
		} else {
			::_snprintf (line, sizeof (line) - 1, "noground %d\r\n", id);
		}
		line[sizeof (line) - 1] = 0;
		text += line;
	}
	return text;
}


bool
Setup (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	if (tokens.size () > 1) {
		char full[MAX_PATH] = { 0 };
		::GetFullPathName (tokens[1].c_str (), MAX_PATH, full, NULL);
		std::string exe = full;
		if (exe.size () < 5 || Lower (exe.substr (exe.size () - 4)) != ".exe" || !Exists (exe)) {
			error = "that is not a game .exe: " + exe;
			return false;
		}
		if (Is_Protected_Game (exe)) {
			error = "an installed game is never used for tests, because a test replaces files in its folder. Copy the game to a folder of its own first";
			return false;
		}
		if (!Exists (Folder_Of (exe) + "\\Data\\always.dat")) {
			error = "there is no Data\\always.dat beside " + exe;
			return false;
		}
		theApp.WriteProfileString (CONFIG_KEY, TEST_EXE_VALUE, exe.c_str ());
		if (tokens.size () > 2) {
			theApp.WriteProfileString (CONFIG_KEY, TEST_ARGS_VALUE, Join (tokens, 2).c_str ());
		}
	}
	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("exe", theApp.GetProfileString (CONFIG_KEY, TEST_EXE_VALUE));
	json.String ("arguments", theApp.GetProfileString (CONFIG_KEY, TEST_ARGS_VALUE, DEFAULT_ARGS));
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}


bool
Start (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	int seconds = 60;
	if (tokens.size () > 1 && (!Parse_Int (tokens[1], seconds) || seconds < 10 || seconds > 1800)) {
		error = "usage: game-test [seconds, 10 to 1800] [plan file]";
		return false;
	}
	std::string plan;
	if (tokens.size () > 2 && !Read_Whole (Join (tokens, 2), plan)) {
		error = "could not read the plan " + Join (tokens, 2);
		return false;
	}
	if (::Get_Current_Document () == NULL || ::Get_Scene_Editor () == NULL) {
		error = "no level is open";
		return false;
	}
	std::string exe = (LPCTSTR)theApp.GetProfileString (CONFIG_KEY, TEST_EXE_VALUE);
	if (exe.empty () || !Exists (exe) || Is_Protected_Game (exe)) {
		error = "no usable test game is set" + (exe.empty () ? std::string () : " (" + exe + ")") +
			". It has to be a separate copy of the game, not the installed one: game-test-setup <path of its .exe>";
		return false;
	}
	if (TestRunning != 0) {
		error = "a game test is running already (see game-test-report)";
		return false;
	}
	std::string other;
	if (Game_Is_Running (other)) {
		error = other + " is running on this PC; the test can start when it is closed";
		return false;
	}
	if (Server_Restart_Is_Set ()) {
		error = "a game server that ran on this PC has left its auto-restart setting on, so the test game would start as that server; close the server first";
		return false;
	}
	std::string folder = Folder_Of (exe);
	if (!Restore_Game_Files (folder)) {
		error = "files of an earlier test could not be put back in " + folder;
		return false;
	}

	std::string dll;
	std::string note;
	bool has_sources = false;
	bool monitored = EditorMission_Prepare_Test_Dll (dll, has_sources, error);
	if (!monitored) {
		if (has_sources) {
			return false;
		}
		note = "this test has no monitor, so it only shows whether the game crashes: " + error;
		error.erase ();
	}

	std::string map = File_Name ((LPCTSTR)::Get_Current_Document ()->GetPathName ());
	map = map.substr (0, map.rfind ('.'));
	bool mission = (map.size () > 1 && ::toupper (map[0]) == 'M' && ::isdigit ((unsigned char)map[1]));
	if (!mission && ::_strnicmp (map.c_str (), "C&C_", 4) != 0) {
		map = "M99_" + (map.empty () ? std::string ("test") : map);
		std::replace (map.begin (), map.end (), ' ', '_');
	}
	std::string stage = Own_Folder ("game-test") + "\\stage";
	std::string out = Own_Folder ("game-test") + "\\last";
	::CreateDirectory (stage.c_str (), NULL);
	::CreateDirectory (out.c_str (), NULL);
	std::string mix = stage + "\\" + map + ".mix";
	std::string always = stage + "\\always.dbs";
	::DeleteFile (mix.c_str ());
	::DeleteFile (always.c_str ());
	::DeleteFile ((out + "\\" + MONITOR_LOG).c_str ());
	::DeleteFile ((out + "\\" + CRASH_REPORT).c_str ());

	EditorJobsClass::Progress ("export for the game test", -1);
	CString last_export = theApp.GetProfileString (CONFIG_KEY, LAST_EXPORT_DIR_VALUE);
	std::string export_error;
	{
		ExporterClass exporter;
		exporter.Export_Level (mix.c_str ());
		export_error = exporter.Get_Report ().Get_Error ();
	}
	theApp.WriteProfileString (CONFIG_KEY, LAST_EXPORT_DIR_VALUE, last_export);
	if (!export_error.empty ()) {
		error = "the level could not be exported: " + export_error;
		return false;
	}

	std::string manifest;
	char run_line[32];
	::sprintf (run_line, "run %d\r\n", seconds);
	bool ok = Install_Game_File (folder, mix, "Data\\" + map + ".mix", manifest, error) &&
		(!Exists (always) || Install_Game_File (folder, always, "Data\\always.dbs", manifest, error)) &&
		(!monitored || Install_Game_File (folder, dll, Game_Scripts_Name (folder), manifest, error));
	if (ok && !Write_Whole (folder + "\\" + MONITOR_PLAN, run_line + Expected_Objects () + Ground_Positions (plan) + plan)) {
		error = "could not write to " + folder;
		ok = false;
	}
	if (!ok) {
		Restore_Game_Files (folder);
		return false;
	}
	::DeleteFile ((folder + "\\" + MONITOR_LOG).c_str ());
	::DeleteFile ((folder + "\\" + CRASH_REPORT).c_str ());

	std::string arguments = (LPCTSTR)theApp.GetProfileString (CONFIG_KEY, TEST_ARGS_VALUE, DEFAULT_ARGS);
	size_t at = arguments.find ("{map}");
	if (at != std::string::npos) {
		arguments.replace (at, 5, map + ".mix");
	}
	Test = GameTestStruct ();
	Test.Exe = exe;
	Test.Folder = folder;
	Test.Command = "\"" + exe + "\" " + arguments;
	Test.OutFolder = out;
	Test.Map = map;
	Test.Seconds = seconds;
	Test.Monitored = monitored;
	Test.StartTick = ::GetTickCount ();
	::InterlockedExchange (&TestStop, 0);
	::InterlockedExchange (&TestRunning, 1);
	HANDLE thread = (HANDLE)::_beginthreadex (NULL, 0, Game_Test_Proc, NULL, 0, NULL);
	if (thread == NULL) {
		::InterlockedExchange (&TestRunning, 0);
		Restore_Game_Files (folder);
		error = "could not start the test";
		return false;
	}
	::CloseHandle (thread);

	JsonWriterClass json;
	json.Begin_Object ();
	json.Bool ("started", true);
	json.String ("map", map.c_str ());
	json.Integer ("seconds", seconds);
	json.Bool ("monitored", monitored);
	if (!note.empty ()) {
		json.String ("note", note.c_str ());
	}
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}


bool
Report (std::string &result, std::string &error)
{
	if (Test.Exe.empty ()) {
		error = "no game test was started since the editor opened";
		return false;
	}
	bool running = (TestRunning != 0);
	std::string log;
	Read_Whole ((running ? Test.Folder : Test.OutFolder) + "\\" + MONITOR_LOG, log);
	std::vector<std::string> lines;
	Split_Lines (log, lines);
	std::vector<std::string> faults;
	std::vector<std::string> events;
	if (!running) {
		if (Test.Crashed) {
			char text[96];
			::sprintf (text, "the game closed by itself (exit code 0x%08lX)", Test.ExitCode);
			faults.push_back (text);
		}
		faults.insert (faults.end (), Test.Problems.begin (), Test.Problems.end ());
	}
	for (size_t index = 0; index < lines.size (); index ++) {
		size_t at = lines[index].find ("] FAULT ");
		if (at != std::string::npos) {
			faults.push_back (lines[index].substr (0, at + 2) + lines[index].substr (at + 8));
		} else {
			events.push_back (lines[index]);
		}
	}

	JsonWriterClass json;
	json.Begin_Object ();
	json.Bool ("running", running);
	json.String ("map", Test.Map.c_str ());
	json.Integer ("seconds", (int)(((running ? ::GetTickCount () : Test.EndTick) - Test.StartTick) / 1000));
	if (!running) {
		json.String ("ending", Test.Ending.c_str ());
		std::string crash;
		if (Read_Whole (Test.OutFolder + "\\" + CRASH_REPORT, crash)) {
			json.String ("crash_report", crash.substr (0, 3000).c_str ());
		}
	}
	json.Integer ("fault_count", (int)faults.size ());
	json.Begin_Array ("faults");
	for (size_t index = 0; index < faults.size () && index < 100; index ++) {
		json.String (NULL, faults[index].c_str ());
	}
	json.End_Array ();
	const size_t shown = 150;
	size_t first = (events.size () > shown) ? events.size () - shown : 0;
	json.Integer ("earlier_events_not_shown", (int)first);
	json.Begin_Array ("events");
	for (size_t index = first; index < events.size (); index ++) {
		json.String (NULL, events[index].c_str ());
	}
	json.End_Array ();
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}

}


bool
EditorGameTest_Is_Running (void)
{
	return TestRunning != 0;
}


bool
EditorGameTest_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = true;
	std::string command = tokens.empty () ? std::string () : Lower (tokens[0]);
	if (command == "game-test-setup") {
		return Setup (tokens, result, error);
	}
	if (command == "game-test") {
		return Start (tokens, result, error);
	}
	if (command == "game-test-report") {
		return Report (result, error);
	}
	if (command == "game-test-stop") {
		::InterlockedExchange (&TestStop, 1);
		result = "true";
		return true;
	}
	handled = false;
	return false;
}
