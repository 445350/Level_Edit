// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include <signal.h>
#include "editorsafety.h"
#include <algorithm>
#include "editorfeatures.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "editorsaveload.h"
#include "editorrecovery.h"
#include "nodemgr.h"
#include "presetmgr.h"
#include "assetpackagemgr.h"
#include "filemgr.h"
#include "filelocations.h"
#include "utils.h"
#include <dbghelp.h>
#include <shlobj.h>
#include <psapi.h>
#include <new.h>
#include <stdlib.h>


CString	EditorSafetyClass::SessionFilePath;
CString	EditorSafetyClass::AutosavePath;
CString	EditorSafetyClass::PresetsPath;
unsigned	EditorSafetyClass::PresetsVersion	= 0;
CString	EditorSafetyClass::LevelPath;
DWORD		EditorSafetyClass::LastAutosaveTick	= 0;
DWORD		EditorSafetyClass::LastChangeTick	= 0;
bool		EditorSafetyClass::Initialized		= false;

static const char *	SAFETY_SECTION			= "Safety";
extern bool Is_Hidden_Run (void);
extern CString Hidden_Run_Suffix (void);

static const char *	USER_FOLDER_NAME		= "Renegade Level Editor";

enum { OUTPUT_RING_LINES = 64, OUTPUT_RING_WIDTH = 256 };
static char				OutputRing[OUTPUT_RING_LINES][OUTPUT_RING_WIDTH];
static LONG				OutputRingNext = 0;
static CRITICAL_SECTION	OutputRingLock;
static bool				OutputRingReady = false;
static LONG				CrashReportWritten = 0;
static char				CrashFolder[MAX_PATH] = { 0 };



static int
Save_Test_Limit (const char *name)
{
	char text[32] = { 0 };
	if (!Is_Hidden_Run () || ::GetEnvironmentVariableA (name, text, sizeof (text)) == 0) {
		return INT_MAX;
	}
	return ::atoi (text);
}


SafeSaveFileClass::SafeSaveFileClass (LPCTSTR final_path, bool keep_backup)
	:	m_FinalPath (final_path),
		m_Handle (INVALID_HANDLE_VALUE),
		m_Error (ERROR_SUCCESS),
		m_KeepBackup (keep_backup && EditorSafetyClass::Get_Keep_Backups ()),
		m_Committed (false),
		m_InMemory (true),
		m_Position (0),
		m_Length (0),
		m_Written (0),
		m_MemoryLimit (Save_Test_Limit ("LEVELEDIT_TEST_SAVE_MEMORY")),
		m_DiskLimit (Save_Test_Limit ("LEVELEDIT_TEST_SAVE_FAIL"))
{
	m_TempPath = m_FinalPath + ".saving";
	m_Handle = ::CreateFile (m_TempPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, NULL);
	if (m_Handle == INVALID_HANDLE_VALUE) {
		m_Error = ::GetLastError ();
	} else {
		Attach (m_Handle, WRITE);
	}

	return ;
}


SafeSaveFileClass::~SafeSaveFileClass (void)
{
	if (!m_Committed) {
		Abort ();
	}

	Free_Blocks ();
	return ;
}


bool
SafeSaveFileClass::Reserve (int size)
{
	static const DWORDLONG KEEP_FREE = 256 * 1024 * 1024;

	if (size > m_MemoryLimit) {
		return false;
	}

	while (m_Blocks.size () * BLOCK_SIZE < (size_t)size) {
		MEMORYSTATUSEX memory = { 0 };
		memory.dwLength = sizeof (memory);
		if (!::GlobalMemoryStatusEx (&memory) || memory.ullAvailVirtual < KEEP_FREE || memory.ullAvailPageFile < KEEP_FREE) {
			return false;
		}
		BYTE *block = (BYTE *)::VirtualAlloc (NULL, BLOCK_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
		if (block == NULL) {
			return false;
		}
		m_Blocks.push_back (block);
	}

	return true;
}


void
SafeSaveFileClass::Free_Blocks (void)
{
	for (size_t index = 0; index < m_Blocks.size (); index ++) {
		::VirtualFree (m_Blocks[index], 0, MEM_RELEASE);
	}
	m_Blocks.clear ();
	return ;
}


void
SafeSaveFileClass::Write_Blocks (void)
{
	if (!m_InMemory) {
		return ;
	}

	m_InMemory = false;
	for (int offset = 0; offset < m_Length && m_Error == ERROR_SUCCESS; offset += BLOCK_SIZE) {
		Write_To_Disk (m_Blocks[offset / BLOCK_SIZE], min ((int)BLOCK_SIZE, m_Length - offset));
	}
	Free_Blocks ();
	RawFileClass::Seek (m_Position, SEEK_SET);
	return ;
}


int
SafeSaveFileClass::Seek (int pos, int dir)
{
	if (m_Handle == INVALID_HANDLE_VALUE) {
		return 0;
	}
	if (!m_InMemory) {
		return RawFileClass::Seek (pos, dir);
	}

	__int64 target = pos;
	if (dir == SEEK_CUR) {
		target += m_Position;
	} else if (dir == SEEK_END) {
		target += m_Length;
	}
	if (target < 0 || target > INT_MAX) {
		return -1;
	}

	m_Position = (int)target;
	return m_Position;
}


int
SafeSaveFileClass::Size (void)
{
	return (m_InMemory || m_Handle == INVALID_HANDLE_VALUE) ? m_Length : (int)::GetFileSize (m_Handle, NULL);
}


int
SafeSaveFileClass::Write (void const *buffer, int size)
{
	if (m_Handle == INVALID_HANDLE_VALUE) {
		return 0;
	}

	if (m_InMemory) {
		if (size <= INT_MAX - m_Position && Reserve (m_Position + size)) {
			const BYTE *source = (const BYTE *)buffer;
			for (int left = size; left > 0; ) {
				int offset = m_Position % BLOCK_SIZE;
				int count = min (left, BLOCK_SIZE - offset);
				::memcpy (m_Blocks[m_Position / BLOCK_SIZE] + offset, source, count);
				source += count;
				m_Position += count;
				left -= count;
			}
			m_Length = max (m_Length, m_Position);
			return size;
		}
		Write_Blocks ();
	}

	return Write_To_Disk (buffer, size);
}


int
SafeSaveFileClass::Write_To_Disk (void const *buffer, int size)
{
	int written = 0;
	if (size > m_DiskLimit - m_Written) {
		::SetLastError (ERROR_DISK_FULL);
	} else {
		written = RawFileClass::Write (buffer, size);
		m_Written += written;
	}
	if (written != size && m_Error == ERROR_SUCCESS) {
		m_Error = ::GetLastError ();
		if (m_Error == ERROR_SUCCESS) {
			m_Error = ERROR_WRITE_FAULT;
		}
	}

	return written;
}


void
SafeSaveFileClass::Abort (void)
{
	if (m_Handle != INVALID_HANDLE_VALUE) {
		Detach ();
		::CloseHandle (m_Handle);
		m_Handle = INVALID_HANDLE_VALUE;
	}

	::DeleteFile (m_TempPath);
	return ;
}


bool
SafeSaveFileClass::Commit (bool report_errors)
{
	if (m_Committed) {
		return true;
	}

	if (m_Handle != INVALID_HANDLE_VALUE) {
		Write_Blocks ();
	}
	bool ok = (m_Handle != INVALID_HANDLE_VALUE) && (m_Error == ERROR_SUCCESS);

	if (m_Handle != INVALID_HANDLE_VALUE) {
		if (ok && !::FlushFileBuffers (m_Handle)) {
			m_Error = ::GetLastError ();
			ok = false;
		}
		Detach ();
		if (!::CloseHandle (m_Handle) && ok) {
			m_Error = ::GetLastError ();
			ok = false;
		}
		m_Handle = INVALID_HANDLE_VALUE;
	}

	if (ok) {

		bool had_file = (::GetFileAttributes (m_FinalPath) != INVALID_FILE_ATTRIBUTES);
		if (had_file && m_KeepBackup) {
			CString backup_path = m_FinalPath + ".bak";
			::SetFileAttributes (backup_path, FILE_ATTRIBUTE_NORMAL);
			if (!::CopyFile (m_FinalPath, backup_path, FALSE)) {
				CString message;
				message.Format ("Could not keep a backup of %s (error %lu); saving anyway.\r\n",
					(LPCTSTR)m_FinalPath, ::GetLastError ());
				::Output_Message (message);
			}
		}

		if (!::MoveFileEx (m_TempPath, m_FinalPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
			m_Error = ::GetLastError ();
			ok = false;
		}
	}

	if (!ok) {
		::DeleteFile (m_TempPath);
		if (report_errors) {
			EditorSafetyClass::Report_File_Error ("save", m_FinalPath, m_Error);
		}
	}

	m_Committed = ok;
	return ok;
}


int
EditorSafetyClass::Get_Autosave_Minutes (void)
{
	return (int)theApp.GetProfileInt (SAFETY_SECTION, "AutosaveMinutes", 5);
}

void
EditorSafetyClass::Set_Autosave_Minutes (int minutes)
{
	theApp.WriteProfileInt (SAFETY_SECTION, "AutosaveMinutes", (minutes < 0) ? 0 : minutes);
	return ;
}

bool
EditorSafetyClass::Get_Keep_Backups (void)
{
	return theApp.GetProfileInt (SAFETY_SECTION, "KeepBackups", 1) != 0;
}

void
EditorSafetyClass::Set_Keep_Backups (bool onoff)
{
	theApp.WriteProfileInt (SAFETY_SECTION, "KeepBackups", onoff ? 1 : 0);
	return ;
}


CString
EditorSafetyClass::Get_User_Folder (LPCTSTR sub_folder)
{
	char base[MAX_PATH] = { 0 };
	if (FAILED (::SHGetFolderPath (NULL, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE, NULL, 0, base))) {
		::GetTempPath (MAX_PATH, base);
	}

	CString folder = base;
	if (folder.Right (1) != "\\") {
		folder += "\\";
	}
	folder += USER_FOLDER_NAME;
	if (Is_Hidden_Run ()) {
		folder += " Test" + Hidden_Run_Suffix ();
	}
	::CreateDirectory (folder, NULL);

	if (sub_folder != NULL && sub_folder[0] != 0) {
		folder += "\\";
		folder += sub_folder;
		::SHCreateDirectoryEx (NULL, folder, NULL);
	}

	return folder;
}


void
EditorSafetyClass::Report_File_Error (LPCTSTR what, LPCTSTR path, DWORD error)
{
	char reason[512] = { 0 };
	::FormatMessage (FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, error,
		0, reason, sizeof (reason) - 1, NULL);
	CString text = reason;
	text.TrimRight ();

	CString message;
	message.Format ("Could not %s %s: %s (error %lu). The file on disk was not changed.",
		what, path, (LPCTSTR)text, error);
	Report_Message (message, "Level Editor", MB_ICONERROR | MB_OK);
	return ;
}


void
EditorSafetyClass::Report_Message (LPCTSTR message, LPCTSTR title, UINT flags, HWND owner)
{
	::Output_Message (CString (message) + "\r\n");
	if (EditorToolRunClass::Is_Quiet ()) {
		EditorToolRunClass::Add_Note (message);
	} else if (::AfxGetMainWnd () != NULL) {
		::MessageBox ((owner != NULL) ? owner : ::AfxGetMainWnd ()->m_hWnd, message, title, flags);
	}
	return ;
}


int									EditorToolRunClass::Depth = 0;
std::vector<std::string>		EditorToolRunClass::Notes;

bool
EditorToolRunClass::Is_Quiet (void)
{
	return Depth > 0 || ::Is_Silent_Mode () || ::Is_Unattended_Run ();
}


void
EditorToolRunClass::Add_Note (LPCTSTR note)
{
	const size_t most = 20;
	if (Depth > 0 && Notes.size () <= most) {
		std::string text = (Notes.size () < most) ? note : "There was more: the output window has the rest.";
		while (!text.empty () && (text[text.size () - 1] == '\n' || text[text.size () - 1] == '\r')) {
			text.erase (text.size () - 1);
		}
		if (std::find (Notes.begin (), Notes.end (), text) == Notes.end ()) {
			Notes.push_back (text);
		}
	}
	return ;
}


void
EditorSafetyClass::Remember_Output (LPCTSTR message)
{
	if (!OutputRingReady || message == NULL) {
		return ;
	}

	::EnterCriticalSection (&OutputRingLock);
	int slot = (int)(OutputRingNext % OUTPUT_RING_LINES);
	::lstrcpyn (OutputRing[slot], message, OUTPUT_RING_WIDTH);
	OutputRingNext ++;
	::LeaveCriticalSection (&OutputRingLock);
	return ;
}


static void
Write_Text (HANDLE file, const char *text)
{
	DWORD written = 0;
	::WriteFile (file, text, ::lstrlen (text), &written, NULL);
	return ;
}


static DWORD	CrashThreadId		= 0;
static HANDLE	CrashThreadHandle	= NULL;

static void
Write_Stack (HANDLE file, EXCEPTION_POINTERS *info)
{
	HANDLE process = ::GetCurrentProcess ();
	HANDLE thread = (CrashThreadHandle != NULL) ? CrashThreadHandle : ::GetCurrentThread ();
	::SymSetOptions (SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
	bool own_symbols = (::SymInitialize (process, NULL, TRUE) != FALSE);

	CONTEXT context = *info->ContextRecord;
	STACKFRAME64 frame = { 0 };
	frame.AddrPC.Offset = context.Eip;
	frame.AddrPC.Mode = AddrModeFlat;
	frame.AddrFrame.Offset = context.Ebp;
	frame.AddrFrame.Mode = AddrModeFlat;
	frame.AddrStack.Offset = context.Esp;
	frame.AddrStack.Mode = AddrModeFlat;

	char line[MAX_SYM_NAME + 128];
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
		IMAGEHLP_LINE64 source = { 0 };
		source.SizeOfStruct = sizeof (source);
		DWORD line_displacement = 0;

		if (::SymFromAddr (process, frame.AddrPC.Offset, &displacement, symbol)) {
			if (::SymGetLineFromAddr64 (process, frame.AddrPC.Offset, &line_displacement, &source)) {
				::wsprintf (line, "  %2d  0x%08lX  %s+0x%lX  (%s:%lu)\r\n", index,
					(DWORD)frame.AddrPC.Offset, symbol->Name, (DWORD)displacement,
					source.FileName, source.LineNumber);
			} else {
				::wsprintf (line, "  %2d  0x%08lX  %s+0x%lX\r\n", index,
					(DWORD)frame.AddrPC.Offset, symbol->Name, (DWORD)displacement);
			}
		} else {
			::wsprintf (line, "  %2d  0x%08lX\r\n", index, (DWORD)frame.AddrPC.Offset);
		}
		Write_Text (file, line);
	}

	if (own_symbols) {
		::SymCleanup (process);
	}

	return ;
}


static DWORD WINAPI
Crash_Report_Thread (LPVOID info)
{
	return (DWORD)EditorSafetyClass::Write_Crash_Report_Now ((EXCEPTION_POINTERS *)info);
}


LONG
EditorSafetyClass::Write_Crash_Report (EXCEPTION_POINTERS *info)
{
	if (::InterlockedExchange (&CrashReportWritten, 1) != 0 || info == NULL ||
		info->ExceptionRecord == NULL || info->ContextRecord == NULL)
	{
		return EXCEPTION_CONTINUE_SEARCH;
	}

	CrashThreadId = ::GetCurrentThreadId ();
	::DuplicateHandle (::GetCurrentProcess (), ::GetCurrentThread (), ::GetCurrentProcess (),
		&CrashThreadHandle, 0, FALSE, DUPLICATE_SAME_ACCESS);
	HANDLE worker = ::CreateThread (NULL, 1024 * 1024, Crash_Report_Thread, info, 0, NULL);
	if (worker == NULL)
	{
		return Write_Crash_Report_Now (info);
	}
	::WaitForSingleObject (worker, INFINITE);
	DWORD result = (DWORD)EXCEPTION_EXECUTE_HANDLER;
	::GetExitCodeThread (worker, &result);
	::CloseHandle (worker);
	return (LONG)result;
}


LONG
EditorSafetyClass::Write_Crash_Report_Now (EXCEPTION_POINTERS *info)
{
	SYSTEMTIME now;
	::GetLocalTime (&now);
	char base[MAX_PATH];
	::wsprintf (base, "%s\\leveledit-%04d%02d%02d-%02d%02d%02d-%lu", CrashFolder,
		now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
		::GetCurrentProcessId ());

	char dump_path[MAX_PATH];
	char text_path[MAX_PATH];
	::wsprintf (dump_path, "%s.dmp", base);
	::wsprintf (text_path, "%s.txt", base);

	HANDLE dump = ::CreateFile (dump_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (dump != INVALID_HANDLE_VALUE) {
		MINIDUMP_EXCEPTION_INFORMATION exception_info;
		exception_info.ThreadId				= (CrashThreadId != 0) ? CrashThreadId : ::GetCurrentThreadId ();
		exception_info.ExceptionPointers	= info;
		exception_info.ClientPointers		= FALSE;
		::MiniDumpWriteDump (::GetCurrentProcess (), ::GetCurrentProcessId (), dump,
			(MINIDUMP_TYPE)(MiniDumpWithIndirectlyReferencedMemory | MiniDumpScanMemory | MiniDumpWithThreadInfo),
			&exception_info, NULL, NULL);
		::CloseHandle (dump);
	}

	HANDLE text = ::CreateFile (text_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (text != INVALID_HANDLE_VALUE) {
		char line[1024];
		char exe_path[MAX_PATH] = { 0 };
		::GetModuleFileName (NULL, exe_path, MAX_PATH);

		HMODULE module = NULL;
		char module_path[MAX_PATH] = "?";
		::GetModuleHandleEx (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			(LPCTSTR)info->ExceptionRecord->ExceptionAddress, &module);
		if (module != NULL) {
			::GetModuleFileName (module, module_path, MAX_PATH);
		}

		::wsprintf (line, "Level Editor crash report\r\n\r\nExecutable: %s\r\nTime: %04d-%02d-%02d %02d:%02d:%02d\r\n"
			"Exception: 0x%08lX at 0x%08lX (%s+0x%lX)\r\n",
			exe_path, now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
			info->ExceptionRecord->ExceptionCode, (DWORD)info->ExceptionRecord->ExceptionAddress,
			module_path, (DWORD)info->ExceptionRecord->ExceptionAddress - (DWORD)module);
		Write_Text (text, line);

		if (info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
			info->ExceptionRecord->NumberParameters >= 2)
		{
			::wsprintf (line, "Access violation: %s address 0x%08lX\r\n",
				info->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading",
				(DWORD)info->ExceptionRecord->ExceptionInformation[1]);
			Write_Text (text, line);
		}

		::wsprintf (line, "Level: %s\r\nLast autosave: %s\r\nMinidump: %s\r\n\r\nStack:\r\n",
			(LPCTSTR)LevelPath, AutosavePath.IsEmpty () ? "(none)" : (LPCTSTR)AutosavePath, dump_path);
		Write_Text (text, line);
		Write_Stack (text, info);

		Write_Text (text, "\r\nLast output window lines:\r\n");
		LONG next = OutputRingNext;
		LONG first = (next > OUTPUT_RING_LINES) ? (next - OUTPUT_RING_LINES) : 0;
		for (LONG index = first; index < next; index ++) {
			Write_Text (text, "  ");
			Write_Text (text, OutputRing[index % OUTPUT_RING_LINES]);
			int length = ::lstrlen (OutputRing[index % OUTPUT_RING_LINES]);
			if (length == 0 || OutputRing[index % OUTPUT_RING_LINES][length - 1] != '\n') {
				Write_Text (text, "\r\n");
			}
		}
		::CloseHandle (text);
	}

	if (!::Is_Silent_Mode () && !::Is_Unattended_Run ()) {
		char message[1024];
		::wsprintf (message, "The Level Editor has crashed.\n\nA crash report was saved to:\n%s\n\n%s",
			text_path,
			AutosavePath.IsEmpty () ? (PresetsPath.IsEmpty () ? "There was no autosave of the level." :
			"The last autosave of the changed presets will be offered the next time the editor starts.") :
			"The last autosave of the level will be offered the next time the editor starts.");
		::MessageBox (NULL, message, "Level Editor", MB_ICONERROR | MB_OK | MB_TASKMODAL | MB_SETFOREGROUND);
	}

	return EXCEPTION_EXECUTE_HANDLER;
}


static LONG WINAPI
Unhandled_Exception_Filter (EXCEPTION_POINTERS *info)
{
	return EditorSafetyClass::Write_Crash_Report (info);
}


static void
Raise_Crash (void)
{
	::RaiseException (0xE0000001, EXCEPTION_NONCONTINUABLE, 0, NULL);
	return ;
}

static void __cdecl
Invalid_Parameter_Handler (const wchar_t *, const wchar_t *, const wchar_t *, unsigned int, uintptr_t)
{
	Raise_Crash ();
	return ;
}

static void __cdecl
Abort_Signal_Handler (int)
{
	Raise_Crash ();
	return ;
}


void
EditorSafetyClass::Initialize (void)
{
	if (Initialized) {
		return ;
	}

	Initialized = true;
	::InitializeCriticalSection (&OutputRingLock);
	OutputRingReady = true;

	CString crash_folder = Get_User_Folder ("Crashes");
	::lstrcpyn (CrashFolder, crash_folder, MAX_PATH);

	::SetUnhandledExceptionFilter (Unhandled_Exception_Filter);
	_set_invalid_parameter_handler (Invalid_Parameter_Handler);
	::signal (SIGABRT, Abort_Signal_Handler);
	_set_abort_behavior (0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);

	LastAutosaveTick	= ::GetTickCount ();
	LastChangeTick		= LastAutosaveTick;
	return ;
}


CString
EditorSafetyClass::Make_Autosave_Path (void)
{
	CString package = AssetPackageMgrClass::Get_Current_Package ();
	if (package.IsEmpty ()) {
		package = "default";
	}

	CString name = "untitled";
	if (!LevelPath.IsEmpty ()) {
		name = ::Get_Filename_From_Path (LevelPath);
		int dot = name.ReverseFind ('.');
		if (dot > 0) {
			name = name.Left (dot);
		}
	}

	CString path;
	path.Format ("%s\\%s-%lu.lvl", (LPCTSTR)Get_User_Folder ("Recovery\\" + package), (LPCTSTR)name,
		::GetCurrentProcessId ());
	return path;
}


void
EditorSafetyClass::Write_Session_File (void)
{
	CString package = AssetPackageMgrClass::Get_Current_Package ();
	if (!SessionFilePath.IsEmpty ()) {
		EditorRecoveryClass::Write_Info (SessionFilePath, ::GetCurrentProcessId (), package, LevelPath, AutosavePath, PresetsPath);
	}

	const CString *copies[] = { &AutosavePath, &PresetsPath };
	for (int index = 0; index < 2; index ++) {
		if (!copies[index]->IsEmpty ()) {
			CString info_path = copies[index]->Left (copies[index]->ReverseFind ('.')) + ".txt";
			EditorRecoveryClass::Write_Info (info_path, ::GetCurrentProcessId (), package, LevelPath, AutosavePath, PresetsPath);
		}
	}

	return ;
}


void
EditorSafetyClass::Delete_Autosave (CString &path)
{
	if (!path.IsEmpty ()) {
		::DeleteFile (path);
		::DeleteFile (path + ".bak");
		CString base = path.Left (path.ReverseFind ('.'));
		path.Empty ();
		if (::GetFileAttributes (base + ".lvl") == INVALID_FILE_ATTRIBUTES && ::GetFileAttributes (base + ".presets") == INVALID_FILE_ATTRIBUTES) {
			::DeleteFile (base + ".txt");
		}
	}

	return ;
}


bool
Is_Process_Running (DWORD pid, const CString &exe_path)
{
	HANDLE process = ::OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
	if (process == NULL) {
		return (::GetLastError () == ERROR_ACCESS_DENIED);
	}

	bool running = (::WaitForSingleObject (process, 0) == WAIT_TIMEOUT);
	if (running && !exe_path.IsEmpty ()) {
		char image[MAX_PATH] = { 0 };
		DWORD size = MAX_PATH;
		if (::QueryFullProcessImageName (process, 0, image, &size)) {
			running = (::lstrcmpi (image, exe_path) == 0);
		}
	}

	::CloseHandle (process);
	return running;
}


CString
Read_Session_Value (const CString &text, LPCTSTR key)
{
	CString prefix = CString (key) + "=";
	int start = 0;
	while (start < text.GetLength ()) {
		int end = text.Find ('\n', start);
		if (end < 0) {
			end = text.GetLength ();
		}
		CString line = text.Mid (start, end - start);
		line.TrimRight ("\r");
		if (line.Left (prefix.GetLength ()) == prefix) {
			return line.Mid (prefix.GetLength ());
		}
		start = end + 1;
	}

	return CString ();
}


void
EditorSafetyClass::Startup_Recovery_Check (void)
{
	CString recovery_folder = Get_User_Folder ("Recovery");
	SessionFilePath.Format ("%s\\session-%lu.txt", (LPCTSTR)recovery_folder, ::GetCurrentProcessId ());

	if (::Is_Unattended_Run () || ::Is_Silent_Mode ()) {
		SessionFilePath.Empty ();
		return ;
	}

	RecoveryCopyStruct best;
	std::vector<CString> new_copies;
	CStringArray stale_sessions;
	CString package = AssetPackageMgrClass::Get_Current_Package ();

	WIN32_FIND_DATA find_data;
	HANDLE find = ::FindFirstFile (recovery_folder + "\\session-*.txt", &find_data);
	if (find != INVALID_HANDLE_VALUE) {
		do {
			CString session_path = recovery_folder + "\\" + find_data.cFileName;
			CString text;
			FILE *file = ::fopen (session_path, "rt");
			if (file != NULL) {
				char buffer[4096] = { 0 };
				size_t read = ::fread (buffer, 1, sizeof (buffer) - 1, file);
				buffer[read] = 0;
				::fclose (file);
				text = buffer;
			}

			DWORD pid = (DWORD)::strtoul (Read_Session_Value (text, "pid"), NULL, 10);
			if (pid == ::GetCurrentProcessId () || Is_Process_Running (pid, Read_Session_Value (text, "exe"))) {
				continue;
			}

			stale_sessions.Add (text);
			stale_sessions.Add (session_path);
		} while (::FindNextFile (find, &find_data));
		::FindClose (find);
	}

	int others = 0;
	for (int index = 0; index + 1 < stale_sessions.GetSize (); index += 2) {
		RecoveryCopyStruct copy;
		if (!::DeleteFile (stale_sessions[index + 1]) || !EditorRecoveryClass::Take_Session (stale_sessions[index], copy)) {
			continue;
		}
		new_copies.push_back (copy.Base);
		others ++;
		if (copy.Package.CompareNoCase (package) == 0 && ::CompareFileTime (&copy.Time, &best.Time) > 0) {
			best = copy;
		}
	}
	EditorRecoveryClass::Clean_Up (new_copies);
	Write_Session_File ();

	if (best.Base.IsEmpty () ? others > 0 : others > 1) {
		::Output_Message ("There are recovery copies of other levels: see Tools > Recover Level.\r\n");
	}
	if (best.Base.IsEmpty ()) {
		return ;
	}

	CString question;
	question.Format ("The Level Editor did not close normally last time.\n\n"
		"Level: %s\nContains: %s\nSaved: %s\n\n"
		"Recover this copy now?  (If you choose No, you can find it later in Tools > Recover Level.)",
		best.Level.IsEmpty () ? (LPCTSTR)best.Describe_Level () : (LPCTSTR)best.Level,
		(LPCTSTR)best.Describe_Contents (), (LPCTSTR)best.Describe_Time ());

	if (::MessageBox (::AfxGetMainWnd ()->m_hWnd, question, "Recover Level", MB_ICONQUESTION | MB_YESNO) != IDYES) {
		::Output_Message ("The recovery copy was kept: see Tools > Recover Level.\r\n");
		return ;
	}

	CString message;
	if (!EditorRecoveryClass::Recover (best, message)) {
		::MessageBox (::AfxGetMainWnd ()->m_hWnd, message + "\n\nThe copy was kept: see Tools > Recover Level.", "Recover Level", MB_ICONERROR | MB_OK);
	}

	return ;
}


void
EditorSafetyClass::On_Level_Changed (LPCTSTR path)
{
	Delete_Autosave (AutosavePath);

	LevelPath			= (path != NULL) ? path : "";
	LastAutosaveTick	= ::GetTickCount ();
	Write_Session_File ();
	EditorRecoveryClass::On_Level_Changed ();
	Editor_Features_On_Level_Changed (path);
	return ;
}


void
EditorSafetyClass::On_Level_Saved (LPCTSTR path)
{
	Editor_Features_On_Level_Saved (path);

	Delete_Autosave (AutosavePath);

	LevelPath			= (path != NULL) ? path : "";
	LastAutosaveTick	= ::GetTickCount ();
	Write_Session_File ();
	EditorRecoveryClass::On_Level_Saved ();
	return ;
}


bool
EditorSafetyClass::Autosave_Now (bool force)
{
	CLevelEditDoc *doc = ::Get_Current_Document ();
	bool presets_ok = (doc != NULL) && Autosave_Presets ();
	if (doc == NULL || (!doc->IsModified () && (!force || NodeMgrClass::Get_First () == NULL))) {
		LastAutosaveTick = ::GetTickCount ();
		return presets_ok;
	}

	CString path = Make_Autosave_Path ();
	if (AutosavePath.CompareNoCase (path) != 0) {
		Delete_Autosave (AutosavePath);
	}

	CWaitCursor wait_cursor;
	DWORD start = ::GetTickCount ();
	bool ok = EditorSaveLoadClass::Save_Level_Copy (path);
	LastAutosaveTick = ::GetTickCount ();

	if (ok) {
		AutosavePath = path;
		Write_Session_File ();
		SYSTEMTIME now;
		::GetLocalTime (&now);
		CString message;
		message.Format ("Autosaved a recovery copy at %02d:%02d (%lu ms): %s\r\n",
			now.wHour, now.wMinute, LastAutosaveTick - start, (LPCTSTR)path);
		::Output_Message (message);
	}

	return ok;
}


bool
EditorSafetyClass::Autosave_Presets (void)
{
	if (!PresetMgrClass::Are_Presets_Dirty ()) {
		if (!PresetsPath.IsEmpty ()) {
			Delete_Autosave (PresetsPath);
			Write_Session_File ();
		}
		return false;
	}

	unsigned version = EditorRecoveryClass::Get_Preset_Version ();
	if (!PresetsPath.IsEmpty () && PresetsVersion == version) {
		return true;
	}

	CString path = Make_Autosave_Path ();
	path = path.Left (path.ReverseFind ('.')) + ".presets";
	if (!EditorRecoveryClass::Save_Preset_Changes (path)) {
		return false;
	}
	if (PresetsPath.CompareNoCase (path) != 0) {
		Delete_Autosave (PresetsPath);
	}
	PresetsPath = path;
	PresetsVersion = version;
	Write_Session_File ();
	return true;
}


void
EditorSafetyClass::On_Idle (void)
{
	EditorRecoveryClass::On_Idle ();
	if (!PresetsPath.IsEmpty () && !PresetMgrClass::Are_Presets_Dirty ()) {
		Autosave_Presets ();
	}

	if (SessionFilePath.IsEmpty ()) {
		return ;
	}

	int minutes = Get_Autosave_Minutes ();
	if (minutes <= 0) {
		return ;
	}

	DWORD now = ::GetTickCount ();
	if ((now - LastAutosaveTick) < (DWORD)minutes * 60000) {
		return ;
	}

	CWnd *main_wnd = ::AfxGetMainWnd ();
	if (main_wnd == NULL || !main_wnd->IsWindowEnabled () || ::GetCapture () != NULL ||
		(::GetAsyncKeyState (VK_LBUTTON) & 0x8000) || (::GetAsyncKeyState (VK_RBUTTON) & 0x8000))
	{
		return ;
	}

	CLevelEditDoc *doc = ::Get_Current_Document ();
	if (doc == NULL || (!doc->IsModified () && !PresetMgrClass::Are_Presets_Dirty ())) {
		LastAutosaveTick = now;
		return ;
	}

	Autosave_Now ();
	return ;
}


void
EditorSafetyClass::Shutdown (void)
{
	Delete_Autosave (AutosavePath);
	Delete_Autosave (PresetsPath);

	if (!SessionFilePath.IsEmpty ()) {
		::DeleteFile (SessionFilePath);
		SessionFilePath.Empty ();
	}

	return ;
}
