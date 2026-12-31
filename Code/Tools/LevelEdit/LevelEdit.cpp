/*
**	Command & Conquer Renegade(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// LevelEdit.cpp : Defines the class behaviors for the application.
//

#include "stdafx.h"
#include "EditorTextures.h"
#include <shlwapi.h>
#include "editorkeptsettings.h"
#include "leveledit.h"

#include "mainfrm.h"
#include "EditorWindow.h"
#include "leveleditdoc.h"
#include "leveleditview.h"
#include "assetmgr.h"
#include "chunkio.h"
#include "ww3d.h"
#include "wwdebug.h"
#include "utils.h"
#include "editorassetmgr.h"
#include "ScriptMgr.h"
#include "filemgr.h"
#include "aabtreecull.h"
#include "_assetmgr.h"
#include "wwphystrig.h"
#include "regkeys.h"
#include "_wwaudio.h"
#include "win.h"
#include "sceneeditor.h"
#include "editorsaveload.h"
#include "editorlevelfile.h"
#include "generatingvisdialog.h"
#include "splash.h"
#include "ffactory.h"
#include "wwsaveload.h"
#include "wwmath.h"
#include "wwphys.h"
#include "translatedb.h"
#include "presetmgr.h"
#include "preset.h"
#include "phys.h"
#include "utils.h"
#include "colorutils.h"
#include "assetpackagemgr.h"
#include "editorbuild.h"
#include "mixfiledatabase.h"
#include "export.h"
#include "procmapscenebuilder.h"
#include "pathfind.h"
#include "pathfindsector.h"
#include "terraindefinition.h"
#include <dbghelp.h>
#include "wwparallel.h"
#include "pathfindsectorbuilder.h"
#include "vissample.h"
#include "rawfile.h"
#include "vistable.h"
#include "loadprofiler.h"
#include "translatedb.h"
#include "translateobj.h"
#include <vector>
#include "presetsform.h"
#include "conversationpage.h"
#include <string>
#include "outputform.h"
#include "instancespage.h"
#include "node.h"
#include "nodemgr.h"
#include "LoadTimer.h"
#include "VisCheck.h"
#include "VisCheckDialog.h"
#include "physcoltest.h"
#include "collisiongroups.h"
#include <unordered_map>
#include <algorithm>
#include <math.h>
#include "editorextensions.h"
#include "EditorUpdate.h"
#include "editorbatch.h"
#include "assistantagent.h"


#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif


/////////////////////////////////////////////////////////////////////////////
//	Local prototypes
/////////////////////////////////////////////////////////////////////////////
void	Register_Light_Icon (void);


/////////////////////////////////////////////////////////////////////////////
// CLevelEditApp

BEGIN_MESSAGE_MAP(CLevelEditApp, CWinApp)
	//{{AFX_MSG_MAP(CLevelEditApp)
	ON_COMMAND(ID_APP_ABOUT, OnAppAbout)
	ON_COMMAND(ID_FILE_OPEN, OnFileOpen)
	//}}AFX_MSG_MAP
	// Standard file based document commands
	ON_COMMAND(ID_FILE_NEW, CWinApp::OnFileNew)
	ON_COMMAND(ID_FILE_OPEN, CWinApp::OnFileOpen)
END_MESSAGE_MAP()

/////////////////////////////////////////////////////////////////////////////
// CLevelEditApp construction

CLevelEditApp::CLevelEditApp()
{
	// TODO: add construction code here,
	// Place all significant initialization in InitInstance
}

/////////////////////////////////////////////////////////////////////////////
// The one and only CLevelEditApp object

CLevelEditApp theApp;

static bool		ProcMapBatchMode = false;
static int		ProcMapBatchExitCode = 0;
static CString	ProcMapBatchDataPath;
static CString	ProcMapBatchPackage;
static CString	ProcMapBatchExportPath;
static CString	ProcMapBatchResultPath;
static CString	ProcMapBatchCatalogPath;
static CString	ProcMapBatchSeed;
static CString	ProcMapBatchBiome;
static CString	ProcMapBatchModulesPath;
static CString	ProcMapBatchOptionsPath;
static bool		ProcMapGenerateScene = false;
static bool		ProcMapGeneratePathfind = true;
static bool		ProcMapGenerateVis = true;
static CString	ProcMapGenerationSummary;
static CString	ProcMapGenerationMetadata;
static PVOID	ProcMapBatchExceptionHandler = NULL;


//
//
static LARGE_INTEGER	LoadTimerFrequency = { 0 };
static LARGE_INTEGER	LoadTimerPackagePicked = { 0 };
static LARGE_INTEGER	LoadTimerLastMark = { 0 };
static CString			LoadTimingText;
static CString			LoadTimingDetail;
static bool				LoadTimingPending = false;
static CString			BenchLevelPath;


static double
Load_Timer_Ms (const LARGE_INTEGER &from, const LARGE_INTEGER &to)
{
	return (double)(to.QuadPart - from.QuadPart) * 1000.0 / (double)LoadTimerFrequency.QuadPart;
}


static void
Load_Timer_Mark (LPCTSTR phase)
{
	LoadProfiler::Mark (phase);
	if (!LoadTimingPending) {
		return ;
	}

	LARGE_INTEGER now;
	::QueryPerformanceCounter (&now);
	CString line;
	line.Format ("  %-34s %9.1f ms  (since package picked: %9.1f ms)\r\n",
		phase, Load_Timer_Ms (LoadTimerLastMark, now), Load_Timer_Ms (LoadTimerPackagePicked, now));
	LoadTimingText += LoadTimingDetail;
	LoadTimingDetail.Empty ();
	LoadTimingText += line;
	LoadTimerLastMark = now;
}


static CString
Get_Executable_Folder (void)
{
	TCHAR path[MAX_PATH] = { 0 };
	::GetModuleFileName (NULL, path, MAX_PATH);
	CString folder = path;
	int slash = folder.ReverseFind ('\\');
	if (slash >= 0) {
		folder = folder.Left (slash);
	}
	return folder;
}


static void
Append_Text_File (const CString &path, const CString &text)
{
	FILE *file = ::fopen (path, "ab");
	if (file != NULL) {
		::fwrite ((LPCTSTR)text, 1, text.GetLength (), file);
		::fclose (file);
	}
}


static bool
Get_Command_Line_Argument (LPCTSTR name, CString &value)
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
Has_Command_Line_Switch (LPCTSTR name)
{
	for (int index = 1; index < __argc; index ++) {
		if (::lstrcmpi (__argv[index], name) == 0) {
			return true;
		}
	}

	return false;
}


bool
Is_Unattended_Run (void)
{
	return Has_Command_Line_Switch ("-bench") || (::strstr (theApp.m_lpCmdLine, "-j=") != NULL) ||
		(Has_Command_Line_Switch ("-run") && !Has_Command_Line_Switch ("-run-keep-open")) ||
		Has_Command_Line_Switch ("-serve");
}


bool
Is_Hidden_Run (void)
{
	return Has_Command_Line_Switch ("-hidden") && (Is_Unattended_Run () || Has_Command_Line_Switch ("-assistant-test"));
}


bool
Is_Background_Run (void)
{
	return Has_Command_Line_Switch ("-serve") && !Is_Hidden_Run ();
}


int
Progress_Show_Command (void)
{
	CWnd *main_wnd = theApp.m_pMainWnd;
	bool unseen = Is_Hidden_Run () || (Is_Background_Run () && main_wnd != NULL && ::IsIconic (main_wnd->m_hWnd));
	return unseen ? SW_HIDE : SW_SHOW;
}


static LRESULT CALLBACK
Background_Run_Hook (int code, WPARAM wparam, LPARAM lparam)
{
	static bool _opened = false;
	HWND main_wnd = (theApp.m_pMainWnd != NULL) ? theApp.m_pMainWnd->m_hWnd : NULL;
	if (code == HCBT_MINMAX && main_wnd != NULL && (HWND)wparam == main_wnd) {
		int show = LOWORD (lparam);
		_opened = (show != SW_HIDE && show != SW_MINIMIZE && show != SW_SHOWMINIMIZED && show != SW_SHOWMINNOACTIVE && show != SW_FORCEMINIMIZE);
	} else if ((code == HCBT_ACTIVATE || code == HCBT_SETFOCUS) && !_opened) {
		return 1;
	} else if (code == HCBT_CREATEWND && !_opened && (((CBT_CREATEWND *)lparam)->lpcs->style & WS_CHILD) == 0 &&
		(HWND)wparam != main_wnd && main_wnd != NULL)
	{
		HWND wnd = (HWND)wparam;
		::SetWindowLong (wnd, GWL_EXSTYLE, ::GetWindowLong (wnd, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
	}
	return ::CallNextHookEx (NULL, code, wparam, lparam);
}


void
Keep_Background_Run_Quiet (void)
{
	if (Is_Background_Run () || Is_Hidden_Run ()) {
		::SetWindowsHookEx (WH_CBT, Background_Run_Hook, NULL, ::GetCurrentThreadId ());
	}
	return ;
}


CString
Hidden_Run_Suffix (void)
{
	char name[64] = { 0 };
	DWORD length = ::GetEnvironmentVariableA ("LEVELEDIT_TEST_NAME", name, sizeof (name));
	if (length == 0 || length >= sizeof (name) || ::strpbrk (name, "\\/:*?\"<>|.") != NULL) {
		return "";
	}
	return CString (" ") + name;
}


static LRESULT CALLBACK
Unseen_Dialog_Proc (HWND wnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	WNDPROC old = (WNDPROC)::GetProp (wnd, "UnseenDialog");
	if (message == WM_WINDOWPOSCHANGING) {
		WINDOWPOS *place = (WINDOWPOS *)lparam;
		place->x = -32000;
		place->y = -32000;
		place->flags = (place->flags & ~SWP_SHOWWINDOW) | SWP_NOACTIVATE;
		return 0;
	}
	if (message == WM_NCDESTROY) {
		::RemoveProp (wnd, "UnseenDialog");
	}
	return ::IsWindowUnicode (wnd) ? ::CallWindowProcW (old, wnd, message, wparam, lparam) :
		::CallWindowProcA (old, wnd, message, wparam, lparam);
}


bool Hidden_Run_Allows_Dialog = false;
int Hidden_Run_Progress_Dialogs = 0;

static LRESULT CALLBACK
Hidden_Run_Hook (int code, WPARAM wparam, LPARAM lparam)
{
	if (code == HCBT_CREATEWND) {
		const CREATESTRUCT *info = ((CBT_CREATEWND *)lparam)->lpcs;
		char name[64] = { 0 };
		::GetClassName ((HWND)wparam, name, sizeof (name));
		if (!Hidden_Run_Allows_Dialog && (info->style & WS_CHILD) == 0 && ::lstrcmp (name, "#32770") == 0) {
			if (Hidden_Run_Progress_Dialogs > 0 || ::GetEnvironmentVariableA ("LEVELEDIT_TEST_DIALOGS", NULL, 0) > 0) {
				HWND wnd = (HWND)wparam;
				((CBT_CREATEWND *)lparam)->lpcs->x = -32000;
				((CBT_CREATEWND *)lparam)->lpcs->y = -32000;
				if (::IsWindowUnicode (wnd)) {
					::SetProp (wnd, "UnseenDialog", (HANDLE)::GetWindowLongPtrW (wnd, GWLP_WNDPROC));
					::SetWindowLongPtrW (wnd, GWLP_WNDPROC, (LONG_PTR)Unseen_Dialog_Proc);
				} else {
					::SetProp (wnd, "UnseenDialog", (HANDLE)::GetWindowLongPtrA (wnd, GWLP_WNDPROC));
					::SetWindowLongPtrA (wnd, GWLP_WNDPROC, (LONG_PTR)Unseen_Dialog_Proc);
				}
				return ::CallNextHookEx (NULL, code, wparam, lparam);
			}
			FILE *file = ::fopen ("hidden-dialogs.log", "a");
			if (file != NULL) {
				::fprintf (file, "%s\n", (info->lpszName != NULL && HIWORD (info->lpszName) != 0) ? info->lpszName : "?");
				::fclose (file);
			}
			return 1;
		}
	}
	if (code == HCBT_ACTIVATE && ::GetProp ((HWND)wparam, "UnseenDialog") != NULL) {
		return 1;
	}
	return ::CallNextHookEx (NULL, code, wparam, lparam);
}


static bool
Has_Always_Data (const CString &path)
{
	CString always_path = path;
	if (always_path.GetLength () > 0 && always_path[always_path.GetLength () - 1] != '\\') {
		always_path += "\\";
	}
	always_path += "always.dat";
	return (::GetFileAttributes (always_path) != INVALID_FILE_ATTRIBUTES);
}


//
//
static bool
Read_Renegade_Install_Path (HKEY root, REGSAM view, CString &data_path)
{
	HKEY key = NULL;
	if (::RegOpenKeyEx (root, "Software\\Westwood\\Renegade", 0, KEY_READ | view, &key) != ERROR_SUCCESS) {
		return false;
	}

	TCHAR value[MAX_PATH] = { 0 };
	DWORD size = sizeof (value) - sizeof (TCHAR);
	DWORD type = 0;
	LONG result = ::RegQueryValueEx (key, "InstallPath", NULL, &type, (BYTE *)value, &size);
	::RegCloseKey (key);
	if (result != ERROR_SUCCESS || type != REG_SZ || value[0] == 0) {
		return false;
	}

	CString path = value;
	int slash = path.ReverseFind ('\\');
	if (slash >= 0) {
		path = path.Left (slash);
	}
	data_path = path + "\\Data";
	return Has_Always_Data (data_path);
}


//
//
static bool
Resolve_Editor_Data_Path (CString &data_path)
{
	if (Get_Command_Line_Argument ("-data", data_path)) {
		return Has_Always_Data (data_path);
	}

	return Read_Renegade_Install_Path (HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, data_path) ||
		Read_Renegade_Install_Path (HKEY_CURRENT_USER, 0, data_path);
}


CString
Get_Game_Folder (void)
{
	CString path;
	if (!Resolve_Editor_Data_Path (path)) {
		return "";
	}
	path.TrimRight ("\\/");
	int slash = max (path.ReverseFind ('\\'), path.ReverseFind ('/'));
	return (slash > 0) ? path.Left (slash) : CString ("");
}


//
//
static bool
Load_Miles_Runtime (void)
{
	TCHAR exe_path[MAX_PATH] = { 0 };
	::GetModuleFileName (NULL, exe_path, MAX_PATH);
	CString beside_exe = exe_path;
	int slash = beside_exe.ReverseFind ('\\');
	beside_exe = beside_exe.Left (slash + 1) + "mss32.dll";
	if (::GetFileAttributes (beside_exe) != INVALID_FILE_ATTRIBUTES) {
		return true;
	}

	CString data_path;
	Resolve_Editor_Data_Path (data_path);
	data_path.TrimRight ("\\/");
	if (!data_path.IsEmpty ()) {
		int data_slash = max (data_path.ReverseFind ('\\'), data_path.ReverseFind ('/'));
		CString game_dll = (data_slash >= 0 ? data_path.Left (data_slash + 1) : CString ("")) + "mss32.dll";
		if (::LoadLibraryEx (game_dll, NULL, LOAD_WITH_ALTERED_SEARCH_PATH) != NULL) {
			return true;
		}
	}

	::MessageBox (NULL, "The Level Editor needs mss32.dll from Command & Conquer Renegade.\n\n"
		"Install Renegade, start the editor with -data <your Renegade Data folder>, "
		"or copy mss32.dll from the game folder next to LevelEdit.exe.",
		"Renegade Level Editor", MB_OK | MB_ICONERROR);
	return false;
}


//
//
class EditorCommandLineInfoClass : public CCommandLineInfo
{
public:
	EditorCommandLineInfoClass (void)
		:	m_SkipNextParam (false)	{}

	virtual void ParseParam (LPCTSTR param, BOOL is_flag, BOOL is_last)
	{
		if (m_SkipNextParam && !is_flag) {
			m_SkipNextParam = false;
			ParseLast (is_last);
			return ;
		}

		m_SkipNextParam = false;
		static const char *VALUE_SWITCHES[] = { "data", "threads", "package", "bench", "bench-vis", "bench-out", "bench-merge-vis", "profile-load", "pathfind-threads", "bench-vis-check", "bench-vis-check-res", "bench-vis-check-verify", "assistant-test" };
		if (is_flag && Editor_Extensions_Is_Value_Switch (param)) {
			m_SkipNextParam = true;
			ParseLast (is_last);
			return ;
		}
		if (is_flag && Editor_Extensions_Is_Flag_Switch (param)) {
			ParseLast (is_last);
			return ;
		}
		if (is_flag) {
			for (int index = 0; index < sizeof (VALUE_SWITCHES) / sizeof (VALUE_SWITCHES[0]); index ++) {
				if (::lstrcmpi (param, VALUE_SWITCHES[index]) == 0) {
					m_SkipNextParam = true;
					ParseLast (is_last);
					return ;
				}
			}
			if (	::lstrcmpi (param, "bench-pathfind") == 0 || ::lstrcmpi (param, "bench-seed-objects") == 0 ||
					::lstrcmpi (param, "pathfind-legacy-queue") == 0 || ::lstrcmpi (param, "bench-vis-check-fix") == 0 || ::lstrcmpi (param, "bench-vis-check-ui") == 0) {
				ParseLast (is_last);
				return ;
			}
		}

		CCommandLineInfo::ParseParam (param, is_flag, is_last);
	}

private:
	bool m_SkipNextParam;
};


static void
Write_ProcMap_Batch_Result (LPCTSTR status, LPCTSTR detail)
{
	if (ProcMapBatchResultPath.IsEmpty ()) {
		return ;
	}

	FILE *file = ::fopen (ProcMapBatchResultPath, "wt");
	if (file != NULL) {
		::fprintf (file, "status=%s\n", status);
		::fprintf (file, "detail=%s\n", detail);
		::fprintf (file, "output=%s\n", (LPCTSTR)ProcMapBatchExportPath);
		::fclose (file);
	}

	return ;
}


static bool
Write_ProcMap_Preset_Catalog (void)
{
	if (ProcMapBatchCatalogPath.IsEmpty ()) {
		return true;
	}

	FILE *file = ::fopen (ProcMapBatchCatalogPath, "wt");
	if (file == NULL) {
		return false;
	}

	::fprintf (file, "class_id\tpreset_id\tname\tmodel_name\n");
	for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL;
		preset = PresetMgrClass::Get_Next (preset))
	{
		LPCTSTR model_name = "";
		if (preset->Get_Class_ID () == CLASSID_TERRAIN) {
			TerrainDefinitionClass *definition = static_cast<TerrainDefinitionClass *> (preset->Get_Definition ());
			if (definition != NULL) {
				model_name = definition->Get_Model_Name ();
			}
		}
		::fprintf (file, "%lu\t%lu\t%s\t%s\n", preset->Get_Class_ID (), preset->Get_ID (),
			preset->Get_Name (), model_name);
	}

	::fclose (file);
	return true;
}


static bool
Write_ProcMap_Metadata (const CString &metadata)
{
	CString path = ::Make_Path (AssetPackageMgrClass::Get_Current_Package_Path (), "procmap.ini");
	FILE *file = ::fopen (path, "wb");
	if (file == NULL) {
		return false;
	}

	const int length = metadata.GetLength ();
	const bool written = ::fwrite ((LPCTSTR)metadata, 1, length, file) == static_cast<size_t> (length);
	::fclose (file);
	if (written) {
		::Get_File_Mgr ()->Add_File (path);
	}
	return written;
}


void
Write_ProcMap_Batch_Trace (LPCTSTR message)
{
	//
	//
	if (LoadTimingPending) {
		static LARGE_INTEGER _last = { 0 };
		LARGE_INTEGER now;
		::QueryPerformanceCounter (&now);
		const LARGE_INTEGER &from = (_last.QuadPart > LoadTimerLastMark.QuadPart) ? _last : LoadTimerLastMark;
		CString line;
		line.Format ("      . %-40s %9.1f ms\r\n", message, Load_Timer_Ms (from, now));
		LoadTimingDetail += line;
		_last = now;
		LoadProfiler::Mark (message);
	}

	if (!ProcMapBatchMode || ProcMapBatchResultPath.IsEmpty ()) {
		return ;
	}

	FILE *file = ::fopen (ProcMapBatchResultPath, "at");
	if (file != NULL) {
		::fprintf (file, "trace=%s\n", message);
		::fclose (file);
	}

	return ;
}


static LONG WINAPI
Handle_ProcMap_Batch_Exception (PEXCEPTION_POINTERS exception_info)
{
	if (ProcMapBatchResultPath.IsEmpty () || LoadProfiler::Is_Sampler_Thread () ||
		exception_info == NULL || exception_info->ExceptionRecord == NULL ||
		exception_info->ContextRecord == NULL)
	{
		return EXCEPTION_CONTINUE_SEARCH;
	}

	DWORD code = exception_info->ExceptionRecord->ExceptionCode;
	if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION &&
		code != EXCEPTION_STACK_OVERFLOW && code != EXCEPTION_ARRAY_BOUNDS_EXCEEDED &&
		code != 0xE06D7363)
	{
		return EXCEPTION_CONTINUE_SEARCH;
	}

	FILE *file = ::fopen (ProcMapBatchResultPath, "at");
	if (file == NULL) {
		return EXCEPTION_CONTINUE_SEARCH;
	}

	::fprintf (file, "exception=0x%08lX address=0x%p\n", code,
		exception_info->ExceptionRecord->ExceptionAddress);

	HANDLE process = ::GetCurrentProcess ();
	HANDLE thread = ::GetCurrentThread ();
	bool own_symbols = false;
	if (LoadProfiler::Is_Running ()) {
	} else {
		::SymSetOptions (SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
		own_symbols = (::SymInitialize (process, NULL, TRUE) != FALSE);
	}
	if (own_symbols || LoadProfiler::Is_Running ()) {
		CONTEXT context = *exception_info->ContextRecord;
		STACKFRAME64 frame = { 0 };
		frame.AddrPC.Offset = context.Eip;
		frame.AddrPC.Mode = AddrModeFlat;
		frame.AddrFrame.Offset = context.Ebp;
		frame.AddrFrame.Mode = AddrModeFlat;
		frame.AddrStack.Offset = context.Esp;
		frame.AddrStack.Mode = AddrModeFlat;

		for (int index = 0; index < 48; index ++) {
			if (!::StackWalk64 (IMAGE_FILE_MACHINE_I386, process, thread, &frame, &context,
				NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL) || frame.AddrPC.Offset == 0)
			{
				break;
			}

			unsigned char symbol_buffer[sizeof (SYMBOL_INFO) + MAX_SYM_NAME] = { 0 };
			SYMBOL_INFO *symbol = reinterpret_cast<SYMBOL_INFO *> (symbol_buffer);
			symbol->SizeOfStruct = sizeof (SYMBOL_INFO);
			symbol->MaxNameLen = MAX_SYM_NAME;
			DWORD64 displacement = 0;
			if (::SymFromAddr (process, frame.AddrPC.Offset, &displacement, symbol)) {
				::fprintf (file, "stack[%d]=0x%08I64X %s+0x%I64X\n", index,
					frame.AddrPC.Offset, symbol->Name, displacement);
			} else {
				::fprintf (file, "stack[%d]=0x%08I64X\n", index, frame.AddrPC.Offset);
			}
		}

		if (own_symbols) {
			::SymCleanup (process);
		}
	}

	::fclose (file);
	return EXCEPTION_CONTINUE_SEARCH;
}


bool
Is_ProcMap_Batch_Mode (void)
{
	return ProcMapBatchMode;
}


LPCTSTR
Get_ProcMap_Batch_Export_Path (void)
{
	return ProcMapBatchExportPath;
}


/////////////////////////////////////////////////////////////////////////////
//
// fnMessage_Print_Func
//
/////////////////////////////////////////////////////////////////////////////
void
fnMessage_Print_Func (DebugType /*type*/, const char *message)
{
	::OutputDebugString (message);
	::Output_Message (message);
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
// fnAssert_Print_Func
//
/////////////////////////////////////////////////////////////////////////////
void
fnAssert_Print_Func (const char *message)
{
	::Output_Message (message);
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
// fnTrigger_Func
//
/////////////////////////////////////////////////////////////////////////////
bool
fnTrigger_Func (int trigger_num)
{
	// Assume not triggered
	bool retval = false;

	// Are we checking for inverted 'vis'?
	if (trigger_num == WWPHYS_TRIGGER_INVERT_VIS) {
		retval = bool(::GetKeyState (VK_F9) < 0);
	}

	// Return the true/false result code
	return retval;
}


bool File_Exists (LPCSTR filename)
{
	WIN32_FIND_DATA find_info;
   HANDLE file_handle = ::FindFirstFile (filename, &find_info);
	
	if (file_handle != INVALID_HANDLE_VALUE) {
		::FindClose (file_handle);
		return true;
	} else {
		return false;
	}
}


/////////////////////////////////////////////////////////////////////////////
//
// InitInstance
//
/////////////////////////////////////////////////////////////////////////////
BOOL
CLevelEditApp::InitInstance (void)
{
	//
	//
	Editor_Extensions_Init_Early ();

	if (!Load_Miles_Runtime ()) {
		return FALSE;
	}
	EditorKeptSettings_Install ();

	//
	//
	Assistant_Bridge_Main ();

	//
	//
	CString profile_path;
	if (Get_Command_Line_Argument ("-profile-load", profile_path)) {
		CString crash_folder;
		if (Get_Command_Line_Argument ("-bench-out", crash_folder)) {
			ProcMapBatchResultPath = crash_folder + "\\crash.txt";
			ProcMapBatchExceptionHandler = ::AddVectoredExceptionHandler (1, Handle_ProcMap_Batch_Exception);
		}
		LoadProfiler::Start (profile_path);
	}

	ProcMapBatchMode = Has_Command_Line_Switch ("-procmap-batch");

	if (ProcMapBatchMode) {
		Get_Command_Line_Argument ("-procmap-data", ProcMapBatchDataPath);
		Get_Command_Line_Argument ("-procmap-package", ProcMapBatchPackage);
		Get_Command_Line_Argument ("-procmap-export", ProcMapBatchExportPath);
		Get_Command_Line_Argument ("-procmap-result", ProcMapBatchResultPath);
		Get_Command_Line_Argument ("-procmap-catalog", ProcMapBatchCatalogPath);
		Get_Command_Line_Argument ("-procmap-modules", ProcMapBatchModulesPath);
		Get_Command_Line_Argument ("-procmap-options", ProcMapBatchOptionsPath);
		ProcMapGenerateScene = Get_Command_Line_Argument ("-procmap-seed", ProcMapBatchSeed);
		if (!Get_Command_Line_Argument ("-procmap-biome", ProcMapBatchBiome)) {
			ProcMapBatchBiome = "forest";
		}
		ProcMapGeneratePathfind = !Has_Command_Line_Switch ("-procmap-skip-pathfind");
		ProcMapGenerateVis = !Has_Command_Line_Switch ("-procmap-skip-vis");
		::DeleteFile (ProcMapBatchResultPath);
		Write_ProcMap_Batch_Trace ("arguments parsed");
		ProcMapBatchExceptionHandler = ::AddVectoredExceptionHandler (1, Handle_ProcMap_Batch_Exception);
		MixFileDatabaseClass::Set_Mix_File_Path_Override (ProcMapBatchDataPath);
		Set_Silent_Mode (true);
	} else {
		CString data_path;
		if (Resolve_Editor_Data_Path (data_path)) {
			MixFileDatabaseClass::Set_Mix_File_Path_Override (data_path);
		}
	}

	//
	//
	CString thread_count;
	if (Get_Command_Line_Argument ("-threads", thread_count)) {
		WWParallel::Set_Thread_Count (::atoi (thread_count));
	}
	FileMgrClass::LegacyLookup = Has_Command_Line_Switch ("-load-legacy");
	FileMgrClass::Forget_Gone_Server ();
	AABTreeCullSystemClass::Set_Parallel_Split_Search (!FileMgrClass::LegacyLookup);
	CString pathfind_threads;
	if (Get_Command_Line_Argument ("-pathfind-threads", pathfind_threads)) {
		PathfindSectorBuilderClass::PathfindThreads = ::atoi (pathfind_threads);
	}
	if (Has_Command_Line_Switch ("-pathfind-legacy-queue")) {
		PathfindSectorBuilderClass::Use_Legacy_Queue (true);
		WWParallel::Set_Thread_Count (1);
	}

	//
	//	Get the installation directory of this application
	//
	TCHAR install_path[MAX_PATH] = { 0 };
	::GetModuleFileName (::AfxGetInstanceHandle (), install_path, sizeof (install_path));
	if (install_path[::lstrlen(install_path)-1] == '\\') {
		install_path[::lstrlen(install_path)-1] = 0;
	}

	_pThe3DAssetManager = new EditorAssetMgrClass;

	//
	//	Let the user select which asset package they wish to work with
	//
	AssetPackageMgrClass::Initialize ();
	if (ProcMapBatchMode) {
		AssetPackageMgrClass::Set_Current_Package (ProcMapBatchPackage);
		Write_ProcMap_Batch_Trace ("asset package selected");
	} else {
		//
		//
		CString package_name;
		if (Get_Command_Line_Argument ("-package", package_name)) {
			AssetPackageMgrClass::Set_Current_Package (package_name);
		} else {
			AssetPackageMgrClass::Show_Package_Selection_UI ();
		}

		::QueryPerformanceFrequency (&LoadTimerFrequency);
		::QueryPerformanceCounter (&LoadTimerPackagePicked);
		LoadTimerLastMark = LoadTimerPackagePicked;
		LoadTimingPending = true;

		FILETIME created, exited, kernel, user;
		::GetProcessTimes (::GetCurrentProcess (), &created, &exited, &kernel, &user);
		FILETIME now_file;
		::GetSystemTimeAsFileTime (&now_file);
		ULARGE_INTEGER created_value, now_value;
		created_value.LowPart = created.dwLowDateTime;
		created_value.HighPart = created.dwHighDateTime;
		now_value.LowPart = now_file.dwLowDateTime;
		now_value.HighPart = now_file.dwHighDateTime;

		SYSTEMTIME local_time;
		::GetLocalTime (&local_time);
		LoadTimingText.Format ("%04d-%02d-%02d %02d:%02d:%02d  package \"%s\"  threads %d\r\n"
			"  %-34s %9.1f ms\r\n",
			local_time.wYear, local_time.wMonth, local_time.wDay,
			local_time.wHour, local_time.wMinute, local_time.wSecond,
			(LPCTSTR)AssetPackageMgrClass::Get_Current_Package (), WWParallel::Get_Thread_Count (),
			"process start to package picked", (double)(now_value.QuadPart - created_value.QuadPart) / 10000.0);
	}

	//
	//	Display the splash screen
	//
	SplashClass splash_screen;
	if (Is_Hidden_Run ()) {
		::SetWindowsHookEx (WH_CBT, Hidden_Run_Hook, NULL, ::GetCurrentThreadId ());
	}
	Keep_Background_Run_Quiet ();
	if (!ProcMapBatchMode && !Is_Hidden_Run () && !Is_Background_Run ()) {
		splash_screen.Show (true);
	}

	//
	//	Initialize the libraries
	//
	WWMath::Init ();
	WWPhys::Init ();
	WWSaveLoad::Init ();
	TranslateDBClass::Initialize ();	
	Load_Timer_Mark ("engine libraries");

	// Standard initialization
	// If you are not using these features and wish to reduce the size
	//  of your final executable, you should remove from the following
	//  the specific initialization routines you do not need.

#ifdef _AFXDLL
	Enable3dControls();			// Call this when using MFC in a shared DLL
#else
	Enable3dControlsStatic();	// Call this when linking to MFC statically
#endif

	RegisterColorPicker (::AfxGetInstanceHandle ());
	RegisterColorBar (::AfxGetInstanceHandle ());

	// Change the registry key under which our settings are stored.
	// You should modify this string to be something appropriate
	// such as the name of your company or organization.
	if (Is_Hidden_Run ()) {

		//
		//
		CString test_company = "Westwood Studios Test" + Hidden_Run_Suffix ();
		CString test_key = "Software\\" + test_company + "\\LevelEdit";
		HKEY settings = NULL;
		if (::GetEnvironmentVariableA ("LEVELEDIT_TEST_TRUST", NULL, 0) == 0) {
			::SHDeleteKey (HKEY_CURRENT_USER, test_key);
		}
		if (::RegCreateKeyEx (HKEY_CURRENT_USER, test_key, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &settings, NULL) == ERROR_SUCCESS) {
			::SHCopyKey (HKEY_CURRENT_USER, "Software\\Westwood Studios\\LevelEdit", settings, 0);
			::RegCloseKey (settings);
		}
		SetRegistryKey(test_company);
	} else {
		SetRegistryKey(_T("Westwood Studios"));	
	}

	//
	//	Handle the command line
	//
	LPCTSTR cmd_line = ::strstr (m_lpCmdLine, "-j=");
	if (cmd_line != NULL) {
		cmd_line += 3;

		Set_Silent_Mode (true);
	}


	LoadStdProfileSettings(9);  // Load standard INI file options (including MRU)

	::WWDebug_Install_Message_Handler (fnMessage_Print_Func);
	::WWDebug_Install_Assert_Handler (fnAssert_Print_Func);
	::WWDebug_Install_Trigger_Handler (fnTrigger_Func);
	EditorTextures_Start ();

	//
	//	Disable the 3DFX logo
	//
	_putenv ("FX_GLIDE_NO_SPLASH=1");

	// Register the application's document templates.  Document templates
	//  serve as the connection between documents, frame windows and views.

#ifdef PUBLIC_EDITOR_VER

	CSingleDocTemplate* pDocTemplate;
	pDocTemplate = new CSingleDocTemplate(
		IDR_MAINFRAME2,
		RUNTIME_CLASS(CLevelEditDoc),
		RUNTIME_CLASS(CMainFrame),       // main SDI frame window
		RUNTIME_CLASS(CLevelEditView));
	AddDocTemplate(pDocTemplate);

#else

	CSingleDocTemplate* pDocTemplate;
	pDocTemplate = new CSingleDocTemplate(
		IDR_MAINFRAME,
		RUNTIME_CLASS(CLevelEditDoc),
		RUNTIME_CLASS(CMainFrame),       // main SDI frame window
		RUNTIME_CLASS(CLevelEditView));
	AddDocTemplate(pDocTemplate);

#endif //PUBLIC_EDITOR_VER

	// Enable DDE Execute open
	if (!Is_Hidden_Run ()) {
		EnableShellOpen();
		RegisterShellFileTypes(TRUE);
	}

	// Parse command line for standard shell commands, DDE, file open
	EditorCommandLineInfoClass cmdInfo;
	if (!ProcMapBatchMode) {
		ParseCommandLine(cmdInfo);
	}

	// Dispatch commands specified on the command line
	if (Is_Hidden_Run ()) {
		m_nCmdShow = SW_HIDE;
	} else if (Is_Background_Run ()) {
		m_nCmdShow = SW_SHOWMINNOACTIVE;
	}
	Write_ProcMap_Batch_Trace ("creating editor document and frame");

	//
	//
	if (cmdInfo.m_nShellCommand == CCommandLineInfo::FileOpen) {
		char full_path[MAX_PATH] = { 0 };
		if (::GetFullPathName (cmdInfo.m_strFileName, sizeof (full_path), full_path, NULL) == 0) {
			::lstrcpyn (full_path, cmdInfo.m_strFileName, sizeof (full_path));
		}
		EditorLevelFileClass::Set_Start_Level (full_path);
		cmdInfo.m_nShellCommand = CCommandLineInfo::FileNew;
	}
	if (!ProcessShellCommand(cmdInfo))
		return FALSE;
	Write_ProcMap_Batch_Trace ("editor document and frame created");
	Load_Timer_Mark ("main frame, views, 3D device");

	// The one and only window has been initialized, so show and update it.
	if (!ProcMapBatchMode) {
		if (Is_Background_Run ()) {

			WINDOWPLACEMENT placement = { sizeof (placement) };
			::GetWindowPlacement (m_pMainWnd->m_hWnd, &placement);
			placement.flags = WPF_RESTORETOMAXIMIZED;
			placement.showCmd = SW_SHOWMINNOACTIVE;
			::SetWindowPlacement (m_pMainWnd->m_hWnd, &placement);
		} else {
			m_pMainWnd->ShowWindow(Is_Hidden_Run () ? SW_HIDE : SW_SHOW);
		}
		m_pMainWnd->UpdateWindow();
	}

	// Enable drag/drop open
	m_pMainWnd->DragAcceptFiles();

	ProgramInstance	= m_hInstance;
	MainWindow			= m_pMainWnd->m_hWnd;	
	ScriptMgrClass::Show_Report ();
	PresetMgrClass::Initialize ();
	Write_ProcMap_Batch_Trace ("preset manager initialized");
	Load_Timer_Mark ("presets and preset tree");

	if (ProcMapBatchMode) {
		if (ProcMapBatchDataPath.IsEmpty () || ProcMapBatchPackage.IsEmpty () || ProcMapBatchExportPath.IsEmpty ()) {
			Write_ProcMap_Batch_Result ("error", "missing required -procmap-data, -procmap-package, or -procmap-export argument");
			ProcMapBatchExitCode = 2;
			return FALSE;
		}

		if (!Write_ProcMap_Preset_Catalog ()) {
			Write_ProcMap_Batch_Result ("error", "could not write preset catalog");
			ProcMapBatchExitCode = 4;
			return FALSE;
		}
		Write_ProcMap_Batch_Trace ("preset catalog written");

		if (ProcMapGenerateScene) {
			char *end = NULL;
			std::uint64_t seed = _strtoui64 (ProcMapBatchSeed, &end, 10);
			if (end == (LPCTSTR)ProcMapBatchSeed || end[0] != 0) {
				Write_ProcMap_Batch_Result ("error", "invalid -procmap-seed value");
				ProcMapBatchExitCode = 5;
				return FALSE;
			}

			CString generation_error;
			Write_ProcMap_Batch_Trace ("procedural scene build started");
			if (!Build_ProcMap_Scene (seed, ProcMapBatchBiome, ProcMapBatchModulesPath, ProcMapBatchOptionsPath,
				ProcMapGenerationSummary, ProcMapGenerationMetadata, generation_error))
			{
				Write_ProcMap_Batch_Result ("error", generation_error);
				ProcMapBatchExitCode = 6;
				return FALSE;
			}
			Write_ProcMap_Batch_Trace (ProcMapGenerationSummary);

			if (ProcMapGeneratePathfind) {
				Write_ProcMap_Batch_Trace ("native pathfind generation started");
				::Get_Scene_Editor ()->Generate_Pathfind_Portals (false);
				Write_ProcMap_Batch_Trace ("native pathfind generation returned");

				DynamicVectorClass<PathfindSectorClass *> sectors;
				PathfindClass::Get_Instance ()->Get_Sector_List (sectors);
				if (sectors.Count () == 0) {
					Write_ProcMap_Batch_Result ("error", "native pathfind generation produced no sectors");
					ProcMapBatchExitCode = 7;
					return FALSE;
				}

				int portal_references = 0;
				for (int index = 0; index < sectors.Count (); index ++) {
					portal_references += sectors[index]->Get_Portal_Count ();
				}
				CString pathfind_summary;
				pathfind_summary.Format (" pathfind_sectors=%d pathfind_portals=%d", sectors.Count (), portal_references / 2);
				ProcMapGenerationSummary += pathfind_summary;
				CString pathfind_metadata;
				pathfind_metadata.Format ("pathfind_generated=1\r\npathfind_sectors=%d\r\npathfind_portals=%d\r\n",
					sectors.Count (), portal_references / 2);
				ProcMapGenerationMetadata += pathfind_metadata;
			} else {
				ProcMapGenerationMetadata += "pathfind_generated=0\r\npathfind_sectors=0\r\npathfind_portals=0\r\n";
			}
			if (!Finalize_ProcMap_Boundary_Asset (ProcMapBatchBiome, generation_error)) {
				Write_ProcMap_Batch_Result ("error", generation_error);
				ProcMapBatchExitCode = 8;
				return FALSE;
			}
			Write_ProcMap_Batch_Trace ("physical boundary asset finalized");

			if (ProcMapGenerateVis) {
				int vis_object_count = 0;
				int vis_sector_count = 0;
				int vis_table_count = 0;
				Write_ProcMap_Batch_Trace ("conservative all-visible VIS generation started");
				if (!::Get_Scene_Editor ()->Generate_All_Visible_Vis (
					vis_object_count, vis_sector_count, vis_table_count))
				{
					Write_ProcMap_Batch_Result ("error", "VIS generation produced no usable visibility tables");
					ProcMapBatchExitCode = 9;
					return FALSE;
				}
				Write_ProcMap_Batch_Trace ("conservative all-visible VIS generation returned");
				CString vis_summary;
				vis_summary.Format (" vis_objects=%d vis_sectors=%d vis_tables=%d",
					vis_object_count, vis_sector_count, vis_table_count);
				ProcMapGenerationSummary += vis_summary;
				CString vis_metadata;
				vis_metadata.Format ("vis_generated=1\r\nvis_mode=conservative_all_visible\r\nvis_objects=%d\r\nvis_sectors=%d\r\nvis_tables=%d\r\n",
					vis_object_count, vis_sector_count, vis_table_count);
				ProcMapGenerationMetadata += vis_metadata;
			} else {
				ProcMapGenerationMetadata += "vis_generated=0\r\nvis_mode=none\r\nvis_objects=0\r\nvis_sectors=0\r\nvis_tables=0\r\n";
			}

			if (!Write_ProcMap_Metadata (ProcMapGenerationMetadata)) {
				Write_ProcMap_Batch_Result ("error", "could not write procmap.ini into the asset package");
				ProcMapBatchExitCode = 8;
				return FALSE;
			}
			Write_ProcMap_Batch_Trace ("procmap.ini written");
		}

		ExporterClass exporter;
		exporter.Dont_Get_Latest_Versions (true);
		ChunkSaveClass::Reset_Deterministic_Pointer_IDs ();
		ChunkSaveClass::Set_Deterministic_Pointer_IDs (true);
		Write_ProcMap_Batch_Trace ("stock export started");
		bool exported = exporter.Export_Level (ProcMapBatchExportPath);
		ChunkSaveClass::Set_Deterministic_Pointer_IDs (false);
		ChunkSaveClass::Reset_Deterministic_Pointer_IDs ();
		Write_ProcMap_Batch_Trace ("stock export returned");

		WIN32_FILE_ATTRIBUTE_DATA file_info = { 0 };
		if (exported && ::GetFileAttributesEx (ProcMapBatchExportPath, GetFileExInfoStandard, &file_info) &&
			(file_info.nFileSizeHigh != 0 || file_info.nFileSizeLow != 0))
		{
			Write_ProcMap_Batch_Result ("ok", ProcMapGenerateScene ? ProcMapGenerationSummary : "stock LevelEdit exporter produced a non-empty MIX");
			ProcMapBatchExitCode = 0;
		} else {
			Write_ProcMap_Batch_Result ("error", exported ? "stock LevelEdit exporter did not produce a non-empty MIX" :
				exporter.Get_Report ().Get_Error ().c_str ());
			ProcMapBatchExitCode = 3;
		}

		return FALSE;
	}

	//
	//
	const char *INSTALL_KEY		= "Software\\Westwood Studios\\LevelEdit\\Install";
	const char *INSTALL_VALUE	= "Exe";
	HKEY reg_key = NULL;
	if (!Is_Hidden_Run () && !::Is_Unattended_Run () && ::RegCreateKeyEx (	HKEY_CURRENT_USER,
									INSTALL_KEY,
									0L,
									NULL,
									0L,
									KEY_ALL_ACCESS,
									NULL,
									&reg_key,
									NULL) == ERROR_SUCCESS)
	{		
		::RegSetValueEx (	reg_key,
								INSTALL_VALUE,
								0L,
								REG_SZ,
								(BYTE *)install_path,
								::lstrlen (install_path) + 1);
		::RegCloseKey (reg_key);
	}

	//
	//	Register an icon with the light file
	//
	if (!Is_Hidden_Run () && !::Is_Unattended_Run ()) {
		Register_Light_Icon ();
	}

	//
	//	Handle the command line
	//
	if (cmd_line != NULL) {
		::Perform_Job (cmd_line, true);
		Set_Modified (false);
		m_pMainWnd->PostMessage (WM_CLOSE);
	}

	Load_Timer_Mark ("rest of start-up");

	//
	//
	Editor_Extensions_After_Startup ();

	//
	//
	if (Get_Command_Line_Argument ("-bench", BenchLevelPath)) {
		Set_Silent_Mode (true);

		//
		//
		CString out_folder;
		if (!Get_Command_Line_Argument ("-bench-out", out_folder)) {
			out_folder = Get_Executable_Folder ();
		}
		ProcMapBatchResultPath = out_folder + "\\crash.txt";
		::DeleteFile (ProcMapBatchResultPath);
		ProcMapBatchExceptionHandler = ::AddVectoredExceptionHandler (1, Handle_ProcMap_Batch_Exception);
	}

	return TRUE;
}


////////////////////////////////////////////////////////////////////////////
//
//
////////////////////////////////////////////////////////////////////////////
static void Write_Vis_Bits (const char *bits_path);

struct VisCheckSummaryStruct
{
	int		Poses;
	int		NoSector;
	int		Rejected;
	int		BadPoses;
	int		BadStaticPoses;
	int		BadDynamicPoses;
	int		StaticObjects;
	int		DynamicCells;
	double	Ms;
};

static void
Vis_Check_Run
(
	const std::vector<VisCheckPoseStruct> &poses,
	int resolution,
	const CString &csv_prefix,
	VisCheckSummaryStruct &summary,
	VisCheckRunClass *keep_run
)
{
	LARGE_INTEGER frequency, start, end;
	::QueryPerformanceFrequency (&frequency);
	::QueryPerformanceCounter (&start);

	VisCheckRunClass local_run;
	VisCheckRunClass &run = (keep_run != NULL) ? *keep_run : local_run;
	run.Init (poses, resolution);
	while (!run.Step (512)) {
	}
	::QueryPerformanceCounter (&end);

	::memset (&summary, 0, sizeof (summary));
	summary.Poses				= run.Get_Total ();
	summary.NoSector			= run.NoSector;
	summary.Rejected			= run.Rejected;
	summary.BadPoses			= run.BadPoses;
	summary.BadStaticPoses	= run.BadObjectPoses;
	summary.BadDynamicPoses	= run.BadCellPoses;
	summary.Ms = (double)(end.QuadPart - start.QuadPart) * 1000.0 / frequency.QuadPart;

	struct MissStruct { int Poses; int Pose; };
	std::unordered_map<int, MissStruct> static_miss;
	std::unordered_map<int, MissStruct> cell_miss;

	FILE *pose_file = ::fopen (csv_prefix + "-poses.csv", "wb");
	if (pose_file != NULL) {
		::fprintf (pose_file, "pose,feet_x,feet_y,feet_z,camera,cam_x,cam_y,cam_z,sector,missing_objects,missing_cells,examples\r\n");
	}
	for (int index = 0; index < run.Get_Total (); index ++) {
		const VisCheckResultStruct &res = run.Results[index];
		CString examples;
		for (size_t bit = 0; bit < res.ObjectIds.size (); bit ++) {
			MissStruct &miss = static_miss[res.ObjectIds[bit]];
			if (miss.Poses ++ == 0) {
				miss.Pose = index;
			}
			if (bit < 4) {
				RenderObjClass *model = run.Ids.Find_Object (res.ObjectIds[bit])->Peek_Model ();
				examples += (model != NULL) ? model->Get_Name () : "?";
				examples += " ";
			}
		}
		for (size_t bit = 0; bit < res.CellIds.size (); bit ++) {
			MissStruct &miss = cell_miss[res.CellIds[bit]];
			if (miss.Poses ++ == 0) {
				miss.Pose = index;
			}
		}
		if (pose_file != NULL && (res.Is_Bad () || res.Sector == -1)) {
			const Vector3 &feet = poses[index].Feet;
			::fprintf (pose_file, "%d,%.2f,%.2f,%.2f,%s,%.2f,%.2f,%.2f,%d,%d,%d,%s\r\n",
				index, feet.X, feet.Y, feet.Z,
				(poses[index].Kind == 0) ? "first" : ((poses[index].Kind <= 8) ? "third" : "third-high"),
				res.Camera.X, res.Camera.Y, res.Camera.Z, res.Sector, res.MissingObjects, res.MissingCells,
				(res.Sector == -1) ? "no-vis-sector" : (LPCTSTR)examples);
		}
	}
	if (pose_file != NULL) {
		::fclose (pose_file);
	}
	summary.StaticObjects	= (int)static_miss.size ();
	summary.DynamicCells		= (int)cell_miss.size ();

	FILE *obj_file = ::fopen (csv_prefix + "-objects.csv", "wb");
	if (obj_file != NULL) {
		::fprintf (obj_file, "kind,vis_id,name,center_x,center_y,center_z,poses_missing,example_cam_x,example_cam_y,example_cam_z\r\n");
		for (std::unordered_map<int, MissStruct>::iterator it = static_miss.begin (); it != static_miss.end (); ++ it) {
			PhysClass *obj = run.Ids.Find_Object (it->first);
			RenderObjClass *model = obj->Peek_Model ();
			Vector3 center = obj->Get_Cull_Box ().Center;
			const Vector3 &cam = run.Results[it->second.Pose].Camera;
			::fprintf (obj_file, "object,%d,%s,%.2f,%.2f,%.2f,%d,%.2f,%.2f,%.2f\r\n", it->first,
				(model != NULL) ? model->Get_Name () : "?", center.X, center.Y, center.Z, it->second.Poses, cam.X, cam.Y, cam.Z);
		}
		for (std::unordered_map<int, MissStruct>::iterator it = cell_miss.begin (); it != cell_miss.end (); ++ it) {
			AABoxClass box;
			run.Ids.Find_Cell (it->first, &box);
			const Vector3 &cam = run.Results[it->second.Pose].Camera;
			::fprintf (obj_file, "dynamic-cell,%d,cell,%.2f,%.2f,%.2f,%d,%.2f,%.2f,%.2f\r\n", it->first,
				box.Center.X, box.Center.Y, box.Center.Z, it->second.Poses, cam.X, cam.Y, cam.Z);
		}
		::fclose (obj_file);
	}

	return ;
}

static CString
Vis_Check_Format (const char *tag, const VisCheckSummaryStruct &summary)
{
	CString text;
	text.Format (" %s_poses=%d %s_ms=%.0f %s_no_sector=%d %s_rejected=%d %s_bad_poses=%d %s_bad_static_poses=%d %s_bad_dynamic_poses=%d %s_missing_objects=%d %s_missing_cells=%d",
		tag, summary.Poses, tag, summary.Ms, tag, summary.NoSector, tag, summary.Rejected, tag, summary.BadPoses,
		tag, summary.BadStaticPoses, tag, summary.BadDynamicPoses, tag, summary.StaticObjects, tag, summary.DynamicCells);
	return text;
}

static CString
Vis_Check (const CString &out_folder, float spacing, int resolution, bool fix, float verify_spacing, const CString &progress_path)
{
	CString result;
	std::vector<VisCheckPoseStruct> poses;
	int sector_count = 0;
	int walk_points = Vis_Check_Build_Poses (spacing, 0.5F, poses, sector_count);
	CString part;
	part.Format (" vischeck_spacing=%.1f vischeck_res=%d vischeck_pathfind_sectors=%d vischeck_walk_points=%d vischeck_bits=%d",
		spacing, (resolution > 0) ? resolution : 256, sector_count, walk_points, Vis_Check_Total_Bits ());
	result += part;
	if (poses.empty ()) {
		result += " vischeck_error=no-pathfind-data";
		return result;
	}

	Append_Text_File (progress_path, "vis check\r\n");
	VisCheckRunClass run;
	VisCheckSummaryStruct before;
	Vis_Check_Run (poses, resolution, out_folder + "\\vischeck", before, &run);
	result += Vis_Check_Format ("vischeck", before);

	//
	//
	std::vector<VisCheckPoseStruct> verify_poses;
	if (verify_spacing > 0.0F) {
		int verify_sectors = 0;
		int verify_points = Vis_Check_Build_Poses (verify_spacing, 0.25F, verify_poses, verify_sectors);
		VisCheckSummaryStruct verify;
		Vis_Check_Run (verify_poses, resolution, out_folder + "\\vischeck-verify", verify, NULL);
		part.Format (" vischeck_verify_spacing=%.1f vischeck_verify_walk_points=%d", verify_spacing, verify_points);
		result += part + Vis_Check_Format ("vischeck_verify", verify);
	}

	if (fix && before.BadPoses > 0) {
		//
		//
		Append_Text_File (progress_path, "vis check fix\r\n");
		LARGE_INTEGER frequency, start, end;
		::QueryPerformanceFrequency (&frequency);
		::QueryPerformanceCounter (&start);
		VisCheckFixClass fixer;
		fixer.Init (run);
		while (!fixer.Step (512)) {
		}
		::QueryPerformanceCounter (&end);
		part.Format (" vischeck_fix_samples=%d vischeck_fix_rejected=%d vischeck_fix_rounds=%d vischeck_fix_ms=%.0f vischeck_fixed_bits=%d",
			(int)fixer.Added.size (), fixer.Rejected, fixer.Get_Rounds (),
			(double)(end.QuadPart - start.QuadPart) * 1000.0 / frequency.QuadPart, Vis_Check_Total_Bits ());
		result += part;

		VisCheckSummaryStruct after;
		Vis_Check_Run (poses, resolution, out_folder + "\\vischeck-after", after, NULL);
		result += Vis_Check_Format ("vischeck_after", after);
		if (!verify_poses.empty ()) {
			VisCheckSummaryStruct verify_after;
			Vis_Check_Run (verify_poses, resolution, out_folder + "\\vischeck-verify-after", verify_after, NULL);
			result += Vis_Check_Format ("vischeck_verify_after", verify_after);
		}

		::Get_Scene_Editor ()->Export_VIS (out_folder + "\\vis-fixed.vis");
		Write_Vis_Bits (out_folder + "\\vis-fixed.bits");
	}
	return result;
}


//
//
////////////////////////////////////////////////////////////////////////////
static void
Write_Vis_Bits (const char *bits_path)
{
	FILE *bits_file = ::fopen (bits_path, "wb");
	if (bits_file == NULL) {
		return ;
	}

	int sector_count = ::Get_Scene_Editor ()->Get_Vis_Table_Count ();
	for (int sector = 0; sector < sector_count; sector ++) {
		VisTableClass *table = ::Get_Scene_Editor ()->Get_Vis_Table (sector);
		int bit_count = (table != NULL) ? table->Get_Bit_Count () : 0;
		int byte_count = (bit_count + 7) / 8;
		::fwrite (&sector, sizeof (sector), 1, bits_file);
		::fwrite (&byte_count, sizeof (byte_count), 1, bits_file);
		if (table != NULL) {
			std::vector<unsigned char> bytes (byte_count, 0);
			for (int bit = 0; bit < bit_count; bit ++) {
				if (table->Get_Bit (bit)) {
					bytes[bit >> 3] |= (unsigned char)(1 << (bit & 7));
				}
			}
			if (byte_count > 0) {
				::fwrite (&bytes[0], 1, byte_count, bits_file);
			}
			REF_PTR_RELEASE (table);
		}
	}
	::fclose (bits_file);
	return ;
}


//
//
static unsigned int
Hash_Pathfind_Sectors (int &sector_count, int &portal_count)
{
	DynamicVectorClass<PathfindSectorClass *> sectors;
	PathfindClass::Get_Instance ()->Get_Sector_List (sectors);
	unsigned int hash = 2166136261u;
	sector_count = sectors.Count ();
	portal_count = 0;
	for (int index = 0; index < sectors.Count (); index ++) {
		const AABoxClass &box = sectors[index]->Get_Bounding_Box ();
		int portals = sectors[index]->Get_Portal_Count ();
		portal_count += portals;
		const unsigned char *bytes[3] = { (const unsigned char *)&box.Center, (const unsigned char *)&box.Extent, (const unsigned char *)&portals };
		const int sizes[3] = { sizeof (box.Center), sizeof (box.Extent), sizeof (portals) };
		for (int part = 0; part < 3; part ++) {
			for (int offset = 0; offset < sizes[part]; offset ++) {
				hash = (hash ^ bytes[part][offset]) * 16777619u;
			}
		}
	}
	portal_count /= 2;
	return hash;
}


////////////////////////////////////////////////////////////////////////////
//
//
////////////////////////////////////////////////////////////////////////////
static void
Hash_Tree (CTreeCtrl &tree, const char *label, CString &result)
{
	unsigned int hash = 2166136261u;
	int count = 0;
	std::vector<std::pair<HTREEITEM, int>> stack;
	for (HTREEITEM root = tree.GetRootItem (); root != NULL; root = tree.GetNextSiblingItem (root)) {
		stack.push_back (std::make_pair (root, 0));
		while (!stack.empty ()) {
			HTREEITEM item = stack.back ().first;
			int depth = stack.back ().second;
			stack.pop_back ();
			int image = 0, selected = 0;
			tree.GetItemImage (item, image, selected);
			CString line;
			line.Format ("%d|%s|%d|%d|%d|%u\n", depth, (LPCTSTR)tree.GetItemText (item), image, selected,
				(tree.GetItemData (item) != 0) ? 1 : 0, tree.GetItemState (item, TVIS_EXPANDED | TVIS_OVERLAYMASK));
			for (int ch = 0; ch < line.GetLength (); ch ++) {
				hash = (hash ^ (unsigned char)line[ch]) * 16777619u;
			}
			count ++;
			std::vector<HTREEITEM> children;
			for (HTREEITEM child = tree.GetChildItem (item); child != NULL; child = tree.GetNextSiblingItem (child)) {
				children.push_back (child);
			}
			for (size_t index = children.size (); index > 0; index --) {
				stack.push_back (std::make_pair (children[index - 1], depth + 1));
			}
		}
	}
	CString part;
	part.Format (" %s_items=%d %s_hash=%08X", label, count, label, hash);
	result += part;
}

static void
Run_Benchmark (void)
{
	CString out_folder;
	if (!Get_Command_Line_Argument ("-bench-out", out_folder)) {
		out_folder = Get_Executable_Folder ();
	}
	::CreateDirectory (out_folder, NULL);
	CString result_path = out_folder + "\\bench.txt";
	int threads = WWParallel::Get_Thread_Count ();

	LARGE_INTEGER frequency, start, end;
	::QueryPerformanceFrequency (&frequency);

	CString result;
	result.Format ("level=%s threads=%d", (LPCTSTR)BenchLevelPath, threads);

	CString progress_path = out_folder + "\\progress.txt";
	::DeleteFile (progress_path);
	Append_Text_File (progress_path, "loading level\r\n");
	::QueryPerformanceCounter (&start);
	::Get_Main_View ()->Allow_Repaint (false);
	LoadProfiler::Mark ("load level");

	//
	//
	char timer_off[8] = { 0 };
	LoadTimer::Reset ();
	LoadTimer::Enabled () = !((::GetEnvironmentVariableA ("LOADTIMER_OFF", timer_off, sizeof (timer_off)) > 0) && (timer_off[0] == '1'));
	::Get_Current_Document ()->OnOpenDocument (BenchLevelPath);
	LoadTimer::Enabled () = false;
	LoadProfiler::Mark ("after level load");
	::QueryPerformanceCounter (&end);
	CString part;
	extern long LoadDiskQueries;
	extern double LoadDiskQueryMs;
	extern std::string LoadSlowestQuery;
	part.Format (" load_ms=%.0f disk_queries=%ld disk_query_ms=%.0f slowest=%s", (double)(end.QuadPart - start.QuadPart) * 1000.0 / frequency.QuadPart,
		LoadDiskQueries, LoadDiskQueryMs, LoadSlowestQuery.c_str ());
	result += part;
	Append_Text_File (out_folder + "\\timers.txt", (LoadTimer::Report () + "\r\n").c_str ());
	extern long LoadNormalChecks, LoadNormalMismatches;
	part.Format (" path_checks=%ld path_mismatches=%ld", LoadNormalChecks, LoadNormalMismatches);
	result += part;

	//
	//
	{
		unsigned int file_hash = 2166136261u;
		FileMgrClass *file_mgr = ::Get_File_Mgr ();
		int file_count = file_mgr->Get_File_Count ();
		for (int index = 0; index < file_count; index ++) {
			CString line;
			line.Format ("%s|%d|%lu\n", (LPCTSTR)file_mgr->Get_File_Name (index),
				(int)file_mgr->Is_File_Path_Important (index), file_mgr->Get_File_Ref_Count (index));
			for (int ch = 0; ch < line.GetLength (); ch ++) {
				file_hash = (file_hash ^ (unsigned char)line[ch]) * 16777619u;
			}
		}

		unsigned int node_hash = 2166136261u;
		int node_count = 0;
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			Vector3 pos = node->Get_Transform ().Get_Translation ();
			PresetClass *preset = node->Get_Preset ();
			CString line;
			line.Format ("%u|%d|%u|%.3f|%.3f|%.3f\n", node->Get_ID (), (int)node->Get_Type (),
				(preset != NULL) ? preset->Get_ID () : 0u, pos.X, pos.Y, pos.Z);
			for (int ch = 0; ch < line.GetLength (); ch ++) {
				node_hash = (node_hash ^ (unsigned char)line[ch]) * 16777619u;
			}
			node_count ++;
		}
		part.Format (" files=%d files_hash=%08X nodes=%d nodes_hash=%08X", file_count, file_hash, node_count, node_hash);
		result += part;

		//
		//
		Flush_Output_Messages ();
		unsigned int output_hash = 2166136261u;
		int output_length = 0;
		CMainFrame *main_frame = (CMainFrame *)theApp.GetMainWnd ();
		OutputFormClass *output_form = (main_frame != NULL) ? (OutputFormClass *)main_frame->Get_Output_Toolbar ().Get_Form () : NULL;
		if (output_form != NULL) {
			CString text;
			output_form->m_OutputEdit.GetWindowText (text);

			//
			//
			int took = text.Find ("Level load took ");
			if (took >= 0) {
				int line_end = text.Find ('\n', took);
				text.Delete (took, ((line_end >= 0) ? line_end + 1 : text.GetLength ()) - took);
			}
			output_length = text.GetLength ();
			FILE *output_file = ::fopen (out_folder + "\\output.txt", "wb");
			if (output_file != NULL) {
				::fwrite ((LPCTSTR)text, 1, output_length, output_file);
				::fclose (output_file);
			}
			for (int ch = 0; ch < output_length; ch ++) {
				output_hash = (output_hash ^ (unsigned char)text[ch]) * 16777619u;
			}
		}
		part.Format (" output_chars=%d output_hash=%08X", output_length, output_hash);
		result += part;

		//
		//
		unsigned int list_hash = 2166136261u;
		int list_count = 0;
		InstancesPageClass *instances = ::Get_Instances_Form ();
		if ((instances != NULL) && ::IsWindow (instances->m_ListCtrl)) {
			list_count = instances->m_ListCtrl.GetItemCount ();
			for (int index = 0; index < list_count; index ++) {
				CString line;
				line.Format ("%s|%u\n", (LPCTSTR)instances->m_ListCtrl.GetItemText (index, 0),
					instances->m_ListCtrl.GetItemState (index, LVIS_OVERLAYMASK));
				for (int ch = 0; ch < line.GetLength (); ch ++) {
					list_hash = (list_hash ^ (unsigned char)line[ch]) * 16777619u;
				}
			}
		}
		part.Format (" list_items=%d list_hash=%08X", list_count, list_hash);
		result += part;

		//
		//
		ConversationPageClass *conversations = ::Get_Conversation_Form ();
		if ((conversations != NULL) && ::IsWindow (conversations->m_TreeCtrl)) {
			LARGE_INTEGER tab_start, tab_end, tab_frequency;
			::QueryPerformanceCounter (&tab_start);
			conversations->Ensure_Loaded ();
			::QueryPerformanceCounter (&tab_end);
			::QueryPerformanceFrequency (&tab_frequency);
			part.Format (" conv_tab_open_ms=%.0f", (double)(tab_end.QuadPart - tab_start.QuadPart) * 1000.0 / tab_frequency.QuadPart);
			result += part;
			Hash_Tree (conversations->m_TreeCtrl, "conv", result);
		}
		//
		//
		unsigned int strings_hash = 2166136261u;
		int strings_count = TranslateDBClass::Get_Object_Count ();
		for (int index = 0; index < strings_count; index ++) {
			TDBObjClass *object = TranslateDBClass::Get_Object (index);
			if (object != NULL) {
				CString line;
				line.Format ("%u|%s|%s|%u|%u\n", object->Get_ID (), (const char *)object->Get_ID_Desc (),
					(const char *)object->Get_English_String (), object->Get_Sound_ID (), object->Get_Category_ID ());
				for (int ch = 0; ch < line.GetLength (); ch ++) {
					strings_hash = (strings_hash ^ (unsigned char)line[ch]) * 16777619u;
				}
			}
		}
		part.Format (" strings=%d strings_hash=%08X", strings_count, strings_hash);
		result += part;

		PresetsFormClass *presets = ::Get_Presets_Form ();
		if ((presets != NULL) && ::IsWindow (presets->m_TreeCtrl)) {
			presets->Fill_All_Pending ();
			Hash_Tree (presets->m_TreeCtrl, "presets", result);
		}

		//
		//
		part.Format (" lights_hash=%08X sounds_hash=%08X", ::Get_Scene_Editor ()->Hash_Light_Partition (),
						 ::Get_Scene_Editor ()->Hash_Sound_Partition ());
		result += part;
	}

	if (Has_Command_Line_Switch ("-bench-pathfind")) {
		Append_Text_File (progress_path, "pathfind\r\n");
		int seeds = 0;
		double phase_ms[3] = { 0, 0, 0 };
		::QueryPerformanceCounter (&start);
		::Get_Scene_Editor ()->Generate_Pathfind_Portals_Timed (Has_Command_Line_Switch ("-bench-seed-objects"), seeds, phase_ms);
		::QueryPerformanceCounter (&end);
		int sectors = 0;
		int portals = 0;
		Append_Text_File (progress_path, "pathfind done, hashing\r\n");
		unsigned int hash = Hash_Pathfind_Sectors (sectors, portals);
		part.Format (" pathfind_ms=%.0f (floodfill %.0f, compress %.0f, heights %.0f) seeds=%d sectors=%d portals=%d pathfind_hash=%08X",
			(double)(end.QuadPart - start.QuadPart) * 1000.0 / frequency.QuadPart,
			phase_ms[0], phase_ms[1], phase_ms[2], seeds, sectors, portals, hash);
		result += part;
		extern double PathfindBenchPrecomputeMs;
		extern int PathfindBenchCacheHits, PathfindBenchCacheMisses, PathfindBenchPrecomputed, PathfindBenchPerimeterHits, PathfindBenchPerimeterMisses;
		part.Format (" pf_precompute_ms=%.0f pf_precomputed=%d pf_cache_hits=%d pf_cache_misses=%d pf_perimeter_hits=%d pf_perimeter_misses=%d",
			PathfindBenchPrecomputeMs, PathfindBenchPrecomputed, PathfindBenchCacheHits, PathfindBenchCacheMisses, PathfindBenchPerimeterHits, PathfindBenchPerimeterMisses);
		result += part;
	}

	CString granularity;
	if (Get_Command_Line_Argument ("-bench-vis", granularity)) {
		//
		//
		Append_Text_File (progress_path, "vis\r\n");
		LARGE_INTEGER t1, t2, t3;
		::QueryPerformanceCounter (&start);
		::Get_Scene_Editor ()->Reset_Vis (true);
		::QueryPerformanceCounter (&t1);
		::Get_Scene_Editor ()->Generate_Uniform_Sampled_Vis ((float)::atof (granularity), 10.0f, false, false);
		::QueryPerformanceCounter (&t2);
		::Get_Scene_Editor ()->Generate_Manual_Vis ();
		::QueryPerformanceCounter (&t3);
		::Get_Scene_Editor ()->Generate_Light_Vis ();
		::QueryPerformanceCounter (&end);
		extern double VisBenchPointsMs, VisBenchRenderMs, VisBenchOtherMs;
		extern double VisBenchParallelMs, VisBenchSerialMs, VisBenchSetupMs;
		extern double VisBenchDirSumMs, VisBenchDirMaxMs;
		extern double VisBenchBatchMs, VisBenchBatchGroupSumMs, VisBenchBatchGroupMaxMs;
		extern int VisBenchBatchSectors;
		CString batch;
		batch.Format (" vis_batch_ms=%.0f vis_batch_groups=%d vis_group_sum_ms=%.0f vis_group_max_ms=%.0f",
			VisBenchBatchMs, VisBenchBatchSectors, VisBenchBatchGroupSumMs, VisBenchBatchGroupMaxMs);
		result += batch;
		CString locks;
		locks.Format (" vis_dir_sum_ms=%.0f vis_dir_max_ms=%.0f", VisBenchDirSumMs, VisBenchDirMaxMs);
		result += locks;
		CString split;
		split.Format (" vis_genpoints_ms=%.0f vis_update_ms=%.0f vis_perpoint_other_ms=%.0f vis_dir_setup_ms=%.0f vis_dir_parallel_ms=%.0f vis_dir_serial_ms=%.0f",
			VisBenchPointsMs, VisBenchRenderMs, VisBenchOtherMs, VisBenchSetupMs, VisBenchParallelMs, VisBenchSerialMs);
		result += split;
		part.Format (" vis_points=%d vis_reset_ms=%.0f vis_uniform_ms=%.0f vis_manual_ms=%.0f vis_light_ms=%.0f",
			::Get_Scene_Editor ()->Get_Total_Vis_Points (),
			(double)(t1.QuadPart - start.QuadPart) * 1000.0 / frequency.QuadPart,
			(double)(t2.QuadPart - t1.QuadPart) * 1000.0 / frequency.QuadPart,
			(double)(t3.QuadPart - t2.QuadPart) * 1000.0 / frequency.QuadPart,
			(double)(end.QuadPart - t3.QuadPart) * 1000.0 / frequency.QuadPart);
		result += part;
		CString vis_path;
		vis_path.Format ("%s\\vis-t%d.vis", (LPCTSTR)out_folder, threads);
		::Get_Scene_Editor ()->Export_VIS (vis_path);

		CString bits_path;
		bits_path.Format ("%s\\vis-t%d.bits", (LPCTSTR)out_folder, threads);
		Write_Vis_Bits (bits_path);
		part.Format (" vis_ms=%.0f vis_file=%s",
			(double)(end.QuadPart - start.QuadPart) * 1000.0 / frequency.QuadPart, (LPCTSTR)vis_path);
		result += part;
	}

	//
	//
	if (Has_Command_Line_Switch ("-bench-vis-check-ui")) {
		Append_Text_File (progress_path, "vis check ui\r\n");
		result += VisCheckDialogClass::Self_Test ();
	}

	CString check_spacing;
	if (Get_Command_Line_Argument ("-bench-vis-check", check_spacing)) {
		CString check_res;
		int resolution = 0;
		if (Get_Command_Line_Argument ("-bench-vis-check-res", check_res)) {
			resolution = ::atoi (check_res);
		}
		CString verify_spacing;
		float verify = Get_Command_Line_Argument ("-bench-vis-check-verify", verify_spacing) ? (float)::atof (verify_spacing) : 0.0F;
		result += Vis_Check (out_folder, (float)::atof (check_spacing), resolution, Has_Command_Line_Switch ("-bench-vis-check-fix"), verify, progress_path);
	}

	//
	//
	CString merge_list;
	if (Get_Command_Line_Argument ("-bench-merge-vis", merge_list)) {
		::Get_Scene_Editor ()->Reset_Vis (true);
		int merged = 0;
		int rejected = 0;
		int start_index = 0;
		while (start_index < merge_list.GetLength ()) {
			int comma = merge_list.Find (',', start_index);
			if (comma < 0) {
				comma = merge_list.GetLength ();
			}
			CString vis_file = merge_list.Mid (start_index, comma - start_index);
			start_index = comma + 1;

			HANDLE hfile = ::CreateFile (vis_file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0L, NULL);
			if (hfile == INVALID_HANDLE_VALUE) {
				rejected ++;
				continue;
			}
			RawFileClass file_obj;
			file_obj.Attach (hfile);
			ChunkLoadClass chunk_load (&file_obj);
			if (merged == 0) {
				::Get_Scene_Editor ()->Import_Vis_Data (chunk_load);
				merged ++;
			} else if (::Get_Scene_Editor ()->Merge_Vis_Data (chunk_load)) {
				merged ++;
			} else {
				rejected ++;
			}
		}
		CString merged_path = out_folder + "\\merged.vis";
		::Get_Scene_Editor ()->Export_VIS (merged_path);
		Write_Vis_Bits (out_folder + "\\merged.bits");
		part.Format (" merged=%d rejected=%d merged_file=%s", merged, rejected, (LPCTSTR)merged_path);
		result += part;
	}

	::Get_Main_View ()->Allow_Repaint (true);
	result += "\r\n";
	Append_Text_File (result_path, result);
}


/////////////////////////////////////////////////////////////
//
//
BOOL
CLevelEditApp::OnIdle (LONG lCount)
{
	if (lCount == 0) {
		Flush_Output_Messages ();
	}

	//
	//
	if (lCount == 0) {
		Editor_Extensions_On_Idle ();
	}

	//
	//
	if (LoadTimingPending && lCount == 0) {
		Load_Timer_Mark ("first idle (editor ready)");
		LoadTimingPending = false;
		Append_Text_File (Get_Executable_Folder () + "\\leveledit-timing.log", LoadTimingText + "\r\n");

		if (!BenchLevelPath.IsEmpty ()) {
			Run_Benchmark ();
			LoadProfiler::Stop ();
			BenchLevelPath.Empty ();
			Set_Modified (false);
			m_pMainWnd->PostMessage (WM_CLOSE);
		}
	}

	return CWinApp::OnIdle (lCount);
}

/////////////////////////////////////////////////////////////////////////////
// CAboutDlg dialog used for App About

class CAboutDlg : public CDialog
{
public:
	CAboutDlg();

// Dialog Data
	//{{AFX_DATA(CAboutDlg)
	enum { IDD = IDD_ABOUTBOX };
	//}}AFX_DATA

	// ClassWizard generated virtual function overrides
	//{{AFX_VIRTUAL(CAboutDlg)
	public:
	protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV support
	//}}AFX_VIRTUAL
	virtual BOOL OnInitDialog()	{ CDialog::OnInitDialog(); SetDlgItemText(IDC_ABOUT_VERSION, EditorWindow_Version_Text ()); return TRUE; }

// Implementation
protected:
	//{{AFX_MSG(CAboutDlg)
		// No message handlers
	//}}AFX_MSG
	DECLARE_MESSAGE_MAP()
};

CAboutDlg::CAboutDlg() : CDialog(CAboutDlg::IDD)
{
	//{{AFX_DATA_INIT(CAboutDlg)
	//}}AFX_DATA_INIT
}

void CAboutDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialog::DoDataExchange(pDX);
	//{{AFX_DATA_MAP(CAboutDlg)
	//}}AFX_DATA_MAP
}

BEGIN_MESSAGE_MAP(CAboutDlg, CDialog)
	//{{AFX_MSG_MAP(CAboutDlg)
		// No message handlers
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()

// App command to run the dialog
void CLevelEditApp::OnAppAbout()
{
	CAboutDlg aboutDlg;
	aboutDlg.DoModal();
}

/////////////////////////////////////////////////////////////////////////////
// CLevelEditApp commands

/*
**
*/
void Debug_Refs(void)
{
#ifndef NDEBUG
	TRACE("Detecting Active Refs...\r\n");
   //ODS("At time %s", cMiscUtil::Get_Text_Time());
	RefCountNodeClass * first = RefCountClass::ActiveRefList.First();
	RefCountNodeClass * node = first;
	while (node->Is_Valid())
	{
		RefCountClass * obj = node->Get();
		ActiveRefStruct * ref = &(obj->ActiveRefInfo);

		bool display = true;
		int	count = 0;
		RefCountNodeClass * search = first;
		while (search->Is_Valid()) {

			if (search == node) {	// if this is not the first one
				if (count != 0) {
					display = false;
					break;
				}
			}

			RefCountClass * search_obj = search->Get();
			ActiveRefStruct * search_ref = &(search_obj->ActiveRefInfo);

			if ( ref->File && search_ref->File &&
				  !strcmp(search_ref->File, ref->File) &&
				  (search_ref->Line == ref->Line) ) {
				count++;
			} else if ( (ref->File == NULL) &&  (search_ref->File == NULL) ) {
				count++;
			}

			search = search->Next();
		}

		if ( display ) {
			TRACE ( "%d Active Ref: %s %d %p\n", count, ref->File,ref->Line,obj);

			static int num_printed = 0;
			if (++num_printed > 20) {
				TRACE( "And Many More......\n");
				break;
			}
		}

		node = node->Next();
	}
	TRACE("Done.\r\n");
   //ODS("At time %s", cMiscUtil::Get_Text_Time());
#endif
}


/////////////////////////////////////////////////////////////
//
//	ExitInstance
//
int
CLevelEditApp::ExitInstance (void)
{
	Editor_Extensions_Shutdown ();

	if (ProcMapBatchExceptionHandler != NULL) {
		::RemoveVectoredExceptionHandler (ProcMapBatchExceptionHandler);
		ProcMapBatchExceptionHandler = NULL;
	}

	// Remove the debug handlers we installed earlier
	::WWDebug_Install_Message_Handler (NULL);
	::WWDebug_Install_Assert_Handler (NULL);
	::WWDebug_Install_Trigger_Handler (NULL);
	EditorTextures_Stop ();

	//
	// Free the audio manager
	//
	SAFE_DELETE (_pTheAudioManager);	

	//
	//	Shutdown the libraries
	//
	WWMath::Shutdown ();
	WWPhys::Shutdown ();
	WWSaveLoad::Shutdown ();
	TranslateDBClass::Shutdown ();
	PresetMgrClass::Shutdown ();

	//
	// Check for active refs
	//
	Debug_Refs ();
	
	// Allow the base class to process this message
	int retval = CWinApp::ExitInstance();
	EditorUpdate_On_Exit ();
	if (EditorBatchClass::Is_Running_Unattended ()) {
		return EditorBatchClass::Get_Exit_Code ();
	}
	return ProcMapBatchMode ? ProcMapBatchExitCode : retval;
}


/////////////////////////////////////////////////////////////
//
//	OnFileOpen
//
void
CLevelEditApp::OnFileOpen (void) 
{
	CFileDialog dialog (TRUE,
							  ".lvl",
							  NULL,
							  OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT | OFN_EXPLORER,
							  "Level Files|*.lvl||",
							  ::AfxGetMainWnd ());
	
	//
	//	Setup the initial directory
	//
	CString full_path = theApp.GetProfileString (CONFIG_KEY, LAST_SAVE_DIR_VALUE);
	if (full_path.GetLength () != 0) {
		dialog.m_ofn.lpstrInitialDir = full_path;
	}

	//
	//	Let the user pick a file
	//
	if (dialog.DoModal () == IDOK) {
		OpenDocumentFile (dialog.GetPathName ());
	}

	// Determine which directory we should use as a default for the open
	/*CString full_path = theApp.GetProfileString (CONFIG_KEY, LAST_SAVE_DIR_VALUE);
	if (full_path.GetLength () != 0) {
		::SetCurrentDirectory (full_path);
		::Get_Current_Document ()->Set_Current_Path (full_path);
	}

	// Allow the base class to process this message
	CWinApp::OnFileOpen ();*/
	return ;	
}


/////////////////////////////////////////////////////////////
//
//	Register_Light_Icon
//
/////////////////////////////////////////////////////////////
void
Register_Light_Icon (void)
{
	DWORD disp		= 0;
	HKEY reg_key	= NULL;

	const char *LIGHT_ICON_APP_NAME	= "W3D Light";
	const char *LIGHT_ICON_KEY			= "Software\\Classes\\W3D Light\\DefaultIcon";

	//
	//
	if (::RegCreateKeyEx (	HKEY_CURRENT_USER,
									"Software\\Classes\\.wlt",
									0,
									NULL,
									REG_OPTION_NON_VOLATILE,
									KEY_ALL_ACCESS,
									NULL,
									&reg_key,
									&disp) == ERROR_SUCCESS)
	{
		//
		//	Write the name of the application under this extension's default value
		//
		::RegSetValueEx (reg_key, NULL, 0, REG_SZ, (const BYTE *)LIGHT_ICON_APP_NAME, ::lstrlen (LIGHT_ICON_APP_NAME) + 1);
		::RegCloseKey (reg_key);

		//
		//	Open the application key
		//
		if (::RegCreateKeyEx (	HKEY_CURRENT_USER,
										LIGHT_ICON_KEY,
										0,
										NULL,
										REG_OPTION_NON_VOLATILE,
										KEY_ALL_ACCESS,
										NULL,
										&reg_key,
										&disp) == ERROR_SUCCESS)
		{
			//
			//	Build a string representing the path to the level editor and
			// the icon's index.
			//
			TCHAR path[MAX_PATH] = { 0 };
			::GetModuleFileName (NULL, path, MAX_PATH);

			CString icon_path;
			icon_path.Format ("%s,-%d", path, IDI_LIGHT);

			//
			//	Write the icon's location under this key
			//
			::RegSetValueEx (reg_key, NULL, 0, REG_SZ, (const BYTE *)(LPCTSTR)icon_path, ::lstrlen (icon_path) + 1);
			::RegCloseKey (reg_key);
		}
	}

	return ;
}


/////////////////////////////////////////////////////////////
//
//	PreTranslateMessage
//
//	This is a hack to ensure that translator keys are
// processed even if we are in one of the sidebar windows.
//
/////////////////////////////////////////////////////////////
BOOL
CLevelEditApp::PreTranslateMessage (MSG *pMsg) 
{
	BOOL retval = false;

	//
	//
	if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_ESCAPE) {
		CMainFrame *frame = DYNAMIC_DOWNCAST (CMainFrame, ::AfxGetMainWnd ());
		if (frame != NULL && frame->Get_Main_Dialog_Bar ().Cancel_Drag ()) {
			return TRUE;
		}
	}

	//
	//	Is this window registered for global translation?
	//
	if (pMsg->hwnd != NULL && ::GetProp (pMsg->hwnd, "TRANS_ACCS") == (HANDLE)1) {

		//
		//	Translate the accelerator
		//
		CMainFrame *main_wnd = (CMainFrame *)::AfxGetMainWnd ();
		if (main_wnd !=  NULL) {
			HACCEL accel_table = main_wnd->GetDefaultAccelerator ();
			if (::TranslateAccelerator (main_wnd->m_hWnd, accel_table, pMsg)) {
				retval = true;
			}		
		}
	} 
	
	if (retval == false) {
		retval = CWinApp::PreTranslateMessage (pMsg);
	}
		
	return retval;
}


