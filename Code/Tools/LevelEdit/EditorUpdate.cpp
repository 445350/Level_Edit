// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "resource.h"
#include "leveledit.h"
#include "EditorUpdate.h"
#include "EditorVersion.h"
#include "UpdateCore.h"
#include "AssistantNet.h"
#include "editorsafety.h"
#include "editorlevelfile.h"
#include "EditorMeshCommands.h"
#include "assetpackagemgr.h"
#include "utils.h"
#include <process.h>
#include <shellapi.h>
#include <time.h>

extern bool Is_Hidden_Run (void);


static const char *	UPDATE_SECTION		= "Update";
static const char *	USER_AGENT			= "RenegadeLevelEditor/" EDITOR_VERSION_TEXT;
static const char *	TITLE					= "Level Editor Update";

static const UpdateCore::KeyStruct	KEYS[] = { EDITOR_UPDATE_KEYS };
static const int							KEY_COUNT = sizeof (KEYS) / sizeof (KEYS[0]);


enum JOB { JOB_NONE = 0, JOB_CHECK, JOB_DOWNLOAD };

struct UpdateStateStruct
{
	UpdateStateStruct (void) : Job (JOB_NONE), Running (0), Thread (NULL), Ok (false), Found (false), Checked (false) {}

	JOB									Job;
	volatile LONG						Running;
	HANDLE								Thread;
	bool									Ok;
	bool									Found;
	bool									Checked;
	std::string							Error;
	UpdateCore::ReleaseStruct		Release;
	UpdateCore::ProgressClass		Progress;
};

static UpdateStateStruct				State;
static UpdateCore::InstallerClass *	Installer			= NULL;
static bool									AutomaticCheck		= false;
static bool									NoticeWaiting		= false;
static bool									InstallOnExit		= false;
static bool									FrameClosing		= false;
static bool									CleanUpPending		= false;
static DWORD								CleanUpTick			= 0;
static CString								RestartPackage;
static CString								RestartLevel;


static bool
Has_Key (void)
{
	return KEYS[0].Name != NULL;
}


static CString
Program_Path (void)
{
	char path[MAX_PATH] = { 0 };
	::GetModuleFileName (NULL, path, MAX_PATH);
	return path;
}


static UpdateCore::InstallerClass &
Get_Installer (void)
{
	if (Installer == NULL) {
		Installer = new UpdateCore::InstallerClass ((LPCTSTR)Program_Path ());
	}
	return *Installer;
}


static unsigned __stdcall
Worker (void *)
{
	State.Error.clear ();
	if (State.Job == JOB_CHECK) {
		State.Ok = UpdateCore::Check (EDITOR_UPDATE_ADDRESS, USER_AGENT, KEYS, KEY_COUNT, State.Progress,
			State.Found, State.Release, State.Error);
		State.Checked = State.Ok;
	} else {
		State.Ok = Get_Installer ().Stage (EDITOR_UPDATE_ADDRESS, USER_AGENT, State.Release, EDITOR_VERSION_TEXT,
			State.Progress, State.Error);
	}
	::InterlockedExchange (&State.Running, 0);

	if (MainWindow != NULL) {
		::PostMessage (MainWindow, WM_NULL, 0, 0);
	}
	return 0;
}


static void
Wait_For_Worker (void)
{
	if (State.Thread != NULL) {
		::WaitForSingleObject (State.Thread, INFINITE);
		::CloseHandle (State.Thread);
		State.Thread = NULL;
	}
}


static void
Start_Job (JOB job)
{
	if (State.Running != 0) {
		return ;
	}
	Wait_For_Worker ();
	Get_Installer ();
	State.Job = job;
	State.Ok = false;
	State.Progress.Reset ();
	State.Running = 1;
	State.Thread = (HANDLE)::_beginthreadex (NULL, 0, Worker, NULL, 0, NULL);
	if (State.Thread == NULL) {
		State.Running = 0;
		State.Error = "the update could not be started";
	}
}


static bool
Newer_Version_Known (void)
{
	return State.Running == 0 && State.Checked && State.Found && UpdateCore::Is_Newer (State.Release.Version, EDITOR_VERSION_TEXT);
}


static void
Say (const CString &text)
{
	::Output_Message (text + "\r\n");
}


class EditorUpdateDialogClass : public CDialog
{
public:
	EditorUpdateDialogClass (CWnd *parent) : CDialog (IDD_EDITOR_UPDATE, parent), WasRunning (false), Install (false) {}

	bool		Should_Install (void) const	{ return Install; }

protected:
	enum { POLL_TIMER = 1 };

	virtual BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		CheckDlgButton (IDC_UPD_AUTO, theApp.GetProfileInt (UPDATE_SECTION, "Automatic", 0) == 1 ? BST_CHECKED : BST_UNCHECKED);
		if (EDITOR_RELEASE_BUILD && Has_Key ()) {
			if (!Newer_Version_Known () && State.Running == 0) {
				Start_Job (JOB_CHECK);
			}
			SetTimer (POLL_TIMER, 100, NULL);
		}
		Refresh ();
		return TRUE;
	}

	virtual BOOL OnCommand (WPARAM wparam, LPARAM lparam)
	{
		if (HIWORD (wparam) == BN_CLICKED && LOWORD (wparam) == IDC_UPD_SKIP) {
			theApp.WriteProfileString (UPDATE_SECTION, "Skip", State.Release.Version.c_str ());
			Close (IDCANCEL);
			return TRUE;
		}
		if (HIWORD (wparam) == BN_CLICKED && LOWORD (wparam) == IDC_UPD_WEBSITE) {
			::ShellExecute (m_hWnd, "open", EDITOR_DOWNLOAD_PAGE, NULL, NULL, SW_SHOWNORMAL);
			return TRUE;
		}
		return CDialog::OnCommand (wparam, lparam);
	}

	virtual LRESULT WindowProc (UINT message, WPARAM wparam, LPARAM lparam)
	{
		if (message == WM_TIMER && wparam == POLL_TIMER) {
			Poll ();
			return 0;
		}
		return CDialog::WindowProc (message, wparam, lparam);
	}

	virtual void OnOK (void)
	{
		if (Newer_Version_Known ()) {
			theApp.WriteProfileString (UPDATE_SECTION, "Skip", "");
			Start_Job (JOB_DOWNLOAD);
			Refresh ();
		}
	}

	virtual void OnCancel (void)
	{
		if (State.Running != 0) {
			State.Progress.Cancel ();
			if (State.Job == JOB_DOWNLOAD) {
				return ;
			}
		}
		Close (IDCANCEL);
	}

	void Close (int result)
	{
		KillTimer (POLL_TIMER);
		theApp.WriteProfileInt (UPDATE_SECTION, "Automatic", IsDlgButtonChecked (IDC_UPD_AUTO) == BST_CHECKED ? 1 : 0);
		EndDialog (result);
	}

	void Poll (void)
	{
		bool running = State.Running != 0;
		if (running) {
			if (State.Job == JOB_DOWNLOAD) {
				LONG total = State.Progress.Total;
				LONG done = State.Progress.Done;
				SendDlgItemMessage (IDC_UPD_PROGRESS, PBM_SETPOS, total > 0 ? (WPARAM)((double)done * 1000.0 / total) : 0, 0);
			}
		} else if (WasRunning) {
			Wait_For_Worker ();
			if (State.Job == JOB_DOWNLOAD && State.Ok) {
				Install = true;
				Close (IDOK);
				return ;
			}
			Refresh ();
		}
		WasRunning = running;
	}

	void Show (int id, bool show)
	{
		GetDlgItem (id)->ShowWindow (show ? SW_SHOW : SW_HIDE);
	}

	void Refresh (void)
	{
		bool running = State.Running != 0;
		bool downloading = running && State.Job == JOB_DOWNLOAD;
		bool offer = !running && Newer_Version_Known ();
		bool failed = !running && !State.Ok && !State.Error.empty () && State.Error != "cancelled";
		WasRunning = running;

		CString text;
		if (!EDITOR_RELEASE_BUILD) {
			text = "This is a development build made after version " EDITOR_VERSION_TEXT ". Only released versions update themselves.";
		} else if (!Has_Key ()) {
			text = "This copy of the editor has no update key, so it can't check that an update is genuine. Get new versions from the website.";
		} else if (downloading) {
			text.Format ("Downloading version %s. You can cancel; nothing has been changed yet.", State.Release.Version.c_str ());
		} else if (running) {
			text = "Looking for a new version...";
		} else if (offer) {
			text.Format ("Version %s is out. You have %s.\n\n", State.Release.Version.c_str (), EDITOR_VERSION_TEXT);
			if (failed) {
				text += CString ("The update was not installed: ") + State.Error.c_str () + ".";
			} else {
				text += "Update now downloads it, asks about unsaved work, and starts the new version.";
			}
		} else if (failed) {
			text = CString ("Could not look for updates: ") + State.Error.c_str () + ".";
		} else {
			text = "You have the newest version, " EDITOR_VERSION_TEXT ".";
		}
		SetDlgItemText (IDC_UPD_TEXT, text);

		CString notes = offer || downloading ? AssistantNet::Utf8_To_Ansi (State.Release.Notes).c_str () : "";
		notes.Replace ("\r\n", "\n");
		notes.Replace ("\n", "\r\n");
		SetDlgItemText (IDC_UPD_NOTES, notes);
		Show (IDC_UPD_NOTES, !notes.IsEmpty ());

		SendDlgItemMessage (IDC_UPD_PROGRESS, PBM_SETRANGE, 0, MAKELPARAM (0, 1000));
		Show (IDC_UPD_PROGRESS, downloading);
		Show (IDOK, offer || downloading);
		Show (IDC_UPD_SKIP, offer);
		Show (IDC_UPD_WEBSITE, !offer && !running || failed);
		Show (IDC_UPD_AUTO, EDITOR_RELEASE_BUILD && Has_Key ());
		GetDlgItem (IDOK)->EnableWindow (offer);
		SetDlgItemText (IDOK, failed ? "&Try again" : "&Update now");
		SetDlgItemText (IDCANCEL, downloading ? "Cancel" : (offer ? "&Later" : "Close"));
	}

	bool		WasRunning;
	bool		Install;
};


void
EditorUpdate_Show (void)
{
	AutomaticCheck = false;
	NoticeWaiting = false;

	EditorUpdateDialogClass dialog (::AfxGetMainWnd ());
	dialog.DoModal ();
	if (dialog.Should_Install ()) {
		EditorUpdate_Close_And_Install ();
	}
}


bool
EditorUpdate_Close_And_Install (void)
{
	CWnd *main_window = ::AfxGetMainWnd ();
	HWND window = (main_window != NULL) ? main_window->m_hWnd : NULL;

	if (EditorMesh_Is_Modified ()) {
		Get_Installer ().Discard ();
		Get_Installer ().Unlock ();
		::AfxMessageBox ("The open model has unsaved changes. Save or close it (Mesh menu), then update again.\n\nNothing was installed.",
			MB_OK | MB_ICONEXCLAMATION);
		return false;
	}

	InstallOnExit = true;
	FrameClosing = false;
	RestartPackage = AssetPackageMgrClass::Get_Current_Package ();
	RestartLevel.Empty ();
	::SendMessage (window, WM_CLOSE, 0, 0);

	if (FrameClosing) {
		return true;
	}

	InstallOnExit = false;
	Get_Installer ().Discard ();
	Get_Installer ().Unlock ();
	Say ("The update was not installed, because the editor stayed open. Tools > Check for Updates offers it again.");
	return false;
}


static void
Clean_Up_Earlier_Update (void)
{
	std::string version;
	CString backup = EditorSafetyClass::Get_User_Folder ("Previous version");
	UpdateCore::InstallerClass::LEFTOVER result = Get_Installer ().Clean_Up ((LPCTSTR)backup, version);
	CleanUpPending	= (result == UpdateCore::InstallerClass::PENDING);
	CleanUpTick		= ::GetTickCount ();
	if (result == UpdateCore::InstallerClass::UPDATED) {
		Say (CString ("The Level Editor was updated to version ") + version.c_str () + ". The files it replaced are in " + backup + ".");
	} else if (result == UpdateCore::InstallerClass::UNDONE) {
		Say (CString ("An update to version ") + version.c_str () + " was interrupted. The previous version was put back.");
	}
}


void
EditorUpdate_After_Startup (void)
{
	for (int index = 1; index < __argc - 1; index ++) {
		if (::lstrcmpi (__argv[index], "-open-level") == 0) {
			EditorLevelFileClass::Set_Start_Level (__argv[index + 1]);
			break;
		}
	}
	EditorLevelFileClass::Open_Start_Level ();

	if (!EDITOR_RELEASE_BUILD) {
		return ;
	}
	Clean_Up_Earlier_Update ();

	if (!Has_Key () || ::Is_Unattended_Run () || Is_Hidden_Run () || ::Is_Silent_Mode ()) {
		return ;
	}

	int automatic = (int)theApp.GetProfileInt (UPDATE_SECTION, "Automatic", -1);
	if (automatic == -1) {
		automatic = (::MessageBox (::AfxGetMainWnd ()->m_hWnd,
			"Should the Level Editor tell you when a new version is out?\n\n"
			"It would ask renegadeneverdies.com once a day. It sends its own version number, and nothing about you or your levels. "
			"Nothing is installed until you click Update now.\n\n"
			"You can change this in Tools > Check for Updates.", TITLE, MB_YESNO | MB_ICONQUESTION) == IDYES) ? 1 : 0;
		theApp.WriteProfileInt (UPDATE_SECTION, "Automatic", automatic);
	}

	int today = (int)(::time (NULL) / 86400);
	if (automatic == 1 && (int)theApp.GetProfileInt (UPDATE_SECTION, "LastCheck", 0) != today) {
		theApp.WriteProfileInt (UPDATE_SECTION, "LastCheck", today);
		AutomaticCheck = true;
		Start_Job (JOB_CHECK);
	}
}


void
EditorUpdate_On_Idle (void)
{
	if (CleanUpPending && ::GetTickCount () - CleanUpTick > 5000 && State.Running == 0) {
		Clean_Up_Earlier_Update ();
	}

	if (AutomaticCheck && State.Running == 0) {
		AutomaticCheck = false;
		Wait_For_Worker ();
		if (!State.Ok) {
			Say (CString ("Could not look for a new version of the editor: ") + State.Error.c_str () + ".");
		} else if (Newer_Version_Known () && theApp.GetProfileString (UPDATE_SECTION, "Skip", "") != State.Release.Version.c_str ()) {
			Say (CString ("Version ") + State.Release.Version.c_str () + " of the Level Editor is out (Tools > Check for Updates).");
			NoticeWaiting = true;
		}
	}
	if (!NoticeWaiting) {
		return ;
	}

	CWnd *main_window = ::AfxGetMainWnd ();
	if (main_window == NULL || !main_window->IsWindowEnabled () || ::GetForegroundWindow () != main_window->m_hWnd ||
		::GetCapture () != NULL || (::GetAsyncKeyState (VK_LBUTTON) & 0x8000) || (::GetAsyncKeyState (VK_RBUTTON) & 0x8000))
	{
		return ;
	}
	EditorUpdate_Show ();
}


void
EditorUpdate_On_Frame_Closing (LPCTSTR level_path)
{
	FrameClosing = true;
	RestartLevel = (level_path != NULL) ? level_path : "";
}


static std::string
Restart_Command_Line (void)
{
	std::string line = UpdateCore::Quote_Argument ((LPCTSTR)Program_Path ());
	static const char *VALUES[] = { "-data", "-threads" };
	static const char *FLAGS[] = { "-no-recovery", "-dpi-unaware" };
	for (int index = 1; index < __argc; index ++) {
		for (int which = 0; which < 2; which ++) {
			if (::lstrcmpi (__argv[index], VALUES[which]) == 0 && index + 1 < __argc) {
				line += std::string (" ") + VALUES[which] + " " + UpdateCore::Quote_Argument (__argv[index + 1]);
			}
			if (::lstrcmpi (__argv[index], FLAGS[which]) == 0) {
				line += std::string (" ") + FLAGS[which];
			}
		}
	}
	if (!RestartPackage.IsEmpty ()) {
		line += " -package " + UpdateCore::Quote_Argument ((LPCTSTR)RestartPackage);
	}
	if (!RestartLevel.IsEmpty () && ::GetFileAttributes (RestartLevel) != INVALID_FILE_ATTRIBUTES) {
		line += " -open-level " + UpdateCore::Quote_Argument ((LPCTSTR)RestartLevel);
	}
	return line;
}


void
EditorUpdate_On_Exit (void)
{
	if (State.Running != 0) {
		State.Progress.Cancel ();
	}
	Wait_For_Worker ();

	if (InstallOnExit) {
		InstallOnExit = false;
		std::string error;
		if (!Get_Installer ().Install (error)) {
			CString text = CString ("The update could not be installed: ") + error.c_str () + ".\n\nThe version you had will start again.";
			::MessageBox (NULL, text, TITLE, MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
		}

		std::string line = Restart_Command_Line ();
		std::vector<char> buffer (line.begin (), line.end ());
		buffer.push_back (0);
		STARTUPINFO startup = { sizeof (startup) };
		PROCESS_INFORMATION process = { 0 };
		if (::CreateProcess (Program_Path (), &buffer[0], NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process)) {
			::AllowSetForegroundWindow (process.dwProcessId);
			::CloseHandle (process.hThread);
			::CloseHandle (process.hProcess);
		} else {
			::MessageBox (NULL, "The Level Editor could not be started again. Start it yourself.", TITLE, MB_OK | MB_ICONEXCLAMATION | MB_SETFOREGROUND);
		}
	}

	delete Installer;
	Installer = NULL;
}
