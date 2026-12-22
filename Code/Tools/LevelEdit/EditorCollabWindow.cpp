// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#include "stdafx.h"
#include "editorcollab.h"
#include "editorcollabnet.h"
#include "assistantnet.h"
#include <shellapi.h>
#include "dialogtemplate.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "assetpackagemgr.h"
#include "utils.h"
#include "resource.h"

extern bool Is_Hidden_Run (void);
extern bool Hidden_Run_Allows_Dialog;

static const char *	MENU_TITLE		= "Sess&ion";
static const char *	SETTINGS			= "SharedSession";
static const char *	DEFAULT_SERVER	= "leveledit.renegadeneverdies.com";

enum
{
	IDC_CS_NAME = 3201, IDC_CS_SERVER, IDC_CS_SESSION, IDC_CS_LIST, IDC_CS_REFRESH, IDC_CS_INFO, IDC_CS_SIGN, IDC_CS_CODE, IDC_CS_OPEN
};


class SignInDialogClass : public CDialog
{
public:
	SignInDialogClass (CWnd *parent, const std::string &server, const std::string &code, const std::string &url, const std::string &secret)
		:	CDialog (),
			Server (server),
			Code (code),
			Url (url),
			Secret (secret),
			Worker (NULL),
			Stop (0),
			Result (0)
	{
		typedef DialogTemplateClass T;
		T dlg (Template, DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU, 250, 112, L"Sign in");
		dlg.Add (T::STATIC, SS_LEFT | SS_NOPREFIX, 7, 8, 236, 26, IDC_CS_INFO, L"");
		dlg.Add (T::EDIT, ES_READONLY | ES_CENTER | WS_BORDER | WS_TABSTOP, 75, 40, 100, 18, IDC_CS_CODE, L"");
		dlg.Add (T::STATIC, SS_LEFT, 7, 66, 236, 18, -1, L"This window closes by itself once the page has accepted the code. You only do this once on this PC.");
		dlg.Add (T::BUTTON, BS_DEFPUSHBUTTON | WS_TABSTOP, 119, 91, 70, 14, IDC_CS_OPEN, L"Open the page");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 193, 91, 50, 14, IDCANCEL, L"Cancel");
		InitModalIndirect ((LPCDLGTEMPLATE)&Template[0], parent);
	}

	~SignInDialogClass (void)
	{
		End_Worker ();
	}

	std::string	Error;

protected:
	BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		SetDlgItemText (IDC_CS_INFO, ("Your browser opens " + Url.substr (0, Url.find ("/#")) + ". Sign in there with your website account and type this code:").c_str ());
		SetDlgItemText (IDC_CS_CODE, Code.c_str ());
		DWORD thread_id = 0;
		Worker = ::CreateThread (NULL, 0, Wait_Thread, this, 0, &thread_id);
		SetTimer (1, 300, NULL);
		Open_Page ();
		return TRUE;
	}

	void Open_Page (void)
	{
		if (!Is_Hidden_Run ()) {
			::ShellExecute (m_hWnd, "open", Url.c_str (), NULL, NULL, SW_SHOWNORMAL);
		}
		return ;
	}

	static DWORD WINAPI Wait_Thread (LPVOID parameter)
	{
		SignInDialogClass *dialog = (SignInDialogClass *)parameter;
		int failures = 0;
		while (dialog->Stop == 0) {
			for (int count = 0; count < 20 && dialog->Stop == 0; count ++) {
				::Sleep (100);
			}
			bool done = false;
			std::string error;
			if (dialog->Stop == 0 && !CollabNet::Sign_In_Wait (dialog->Server, dialog->Secret, done, error)) {
				if (++ failures < 4) {
					continue;
				}
				dialog->Error = error;
				::InterlockedExchange (&dialog->Result, 2);
				break;
			}
			failures = 0;
			if (done) {
				::InterlockedExchange (&dialog->Result, 1);
				break;
			}
		}
		return 0;
	}

	void End_Worker (void)
	{
		::InterlockedExchange (&Stop, 1);
		if (Worker != NULL) {
			::WaitForSingleObject (Worker, INFINITE);
			::CloseHandle (Worker);
			Worker = NULL;
		}
		return ;
	}

	LRESULT WindowProc (UINT message, WPARAM wparam, LPARAM lparam)
	{
		if (message == WM_TIMER && Result != 0) {
			KillTimer (1);
			End_Worker ();
			EndDialog (Result == 1 ? IDOK : IDABORT);
			return 0;
		}
		return CDialog::WindowProc (message, wparam, lparam);
	}

	BOOL OnCommand (WPARAM wparam, LPARAM lparam)
	{
		if (LOWORD (wparam) == IDC_CS_OPEN) {
			Open_Page ();
			return TRUE;
		}
		return CDialog::OnCommand (wparam, lparam);
	}

private:
	std::vector<BYTE>	Template;
	std::string			Server;
	std::string			Code;
	std::string			Url;
	std::string			Secret;
	HANDLE				Worker;
	volatile LONG		Stop;
	volatile LONG		Result;
};


class SessionDialogClass : public CDialog
{
public:
	SessionDialogClass (CWnd *parent, bool starting)
		:	CDialog (),
			Starting (starting)
	{
		typedef DialogTemplateClass T;
		int height = starting ? 134 : 212;
		T dlg (Template, DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU, 260, height,
			starting ? L"Start a session" : L"Join a session");
		dlg.Add (T::STATIC, SS_LEFT, 7, 9, 58, 8, -1, L"Session server:");
		dlg.Add (T::EDIT, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 68, 7, 185, 14, IDC_CS_SERVER, L"");
		dlg.Add (T::STATIC, SS_LEFT, 7, 27, 58, 8, -1, L"Your name:");
		dlg.Add (T::EDIT, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 68, 25, 127, 14, IDC_CS_NAME, L"");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 199, 25, 54, 14, IDC_CS_SIGN, L"Sign In...");
		if (starting) {
			dlg.Add (T::STATIC, SS_LEFT, 7, 45, 58, 8, -1, L"Session name:");
			dlg.Add (T::EDIT, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 68, 43, 185, 14, IDC_CS_SESSION, L"");
			dlg.Add (T::STATIC, SS_LEFT | SS_NOPREFIX, 7, 63, 246, 46, IDC_CS_INFO, L"");
		} else {
			dlg.Add (T::STATIC, SS_LEFT, 7, 47, 180, 8, -1, L"Your sessions and those you were invited to:");
			dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 199, 43, 54, 12, IDC_CS_REFRESH, L"Refresh");
			dlg.Add (T::LISTBOX, LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_BORDER | WS_VSCROLL | WS_TABSTOP, 7, 58, 246, 88, IDC_CS_LIST, L"");
			dlg.Add (T::STATIC, SS_LEFT | SS_NOPREFIX, 7, 150, 246, 36, IDC_CS_INFO, L"");
		}
		dlg.Add (T::BUTTON, BS_DEFPUSHBUTTON | WS_TABSTOP, 149, height - 21, 50, 14, IDOK, starting ? L"Start" : L"Join");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 203, height - 21, 50, 14, IDCANCEL, L"Cancel");
		InitModalIndirect ((LPCDLGTEMPLATE)&Template[0], parent);
	}

	bool Create_Unseen (void)	{ return CreateIndirect ((LPCDLGTEMPLATE)&Template[0], m_pParentWnd) != FALSE; }

protected:
	BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		SetDlgItemText (IDC_CS_SERVER, theApp.GetProfileString (SETTINGS, "Server", DEFAULT_SERVER));
		Show_Account ();
		if (Starting) {
			CString level = ::Get_Filename_From_Path (::Get_Current_Document ()->GetPathName ());
			CString name = level;
			int dot = name.ReverseFind ('.');
			SetDlgItemText (IDC_CS_SESSION, (dot > 0) ? name.Left (dot) : name);
			SetDlgItemText (IDC_CS_INFO, "Shares " + level + " as it is now, with the presets and files of the mod package " + AssetPackageMgrClass::Get_Current_Package () +
				". Others need a mod package of that name to join. On a website only people you invite can: make the invite link on its page.");
		} else {
			Refresh ();
		}
		return TRUE;
	}

	std::string Text (int id)
	{
		CString text;
		GetDlgItemText (id, text);
		text.TrimLeft ();
		text.TrimRight ();
		return std::string ((LPCTSTR)text);
	}

	void Show_Account (void)
	{
		std::string server = Text (IDC_CS_SERVER);
		bool website = CollabNet::Is_Website (server);
		std::string name = website ? CollabNet::Account_Name (server) : "";
		if (!website) {
			char user[64] = { 0 };
			DWORD size = sizeof (user);
			::GetUserName (user, &size);
			name = (LPCTSTR)theApp.GetProfileString (SETTINGS, "Name", user);
		}
		SetDlgItemText (IDC_CS_NAME, name.c_str ());
		GetDlgItem (IDC_CS_NAME)->EnableWindow (!website);
		SetDlgItemText (IDC_CS_SIGN, (website && !name.empty ()) ? "Sign Out" : "Sign In...");
		GetDlgItem (IDC_CS_SIGN)->EnableWindow (website);
		return ;
	}

	void Sign (void)
	{
		std::string server = Text (IDC_CS_SERVER);
		if (!CollabNet::Account_Name (server).empty ()) {
			CollabNet::Sign_Out (server);
		} else {
			std::string code;
			std::string url;
			std::string secret;
			std::string error;
			bool ok;
			{
				CWaitCursor wait;
				ok = CollabNet::Sign_In_Start (server, code, url, secret, error);
			}
			if (ok) {
				SignInDialogClass dialog (this, server, code, url, secret);
				ok = (dialog.DoModal () != IDABORT);
				error = dialog.Error;
			}
			if (!ok) {
				MessageBox (("Could not sign in: " + error).c_str (), "Sign in", MB_ICONEXCLAMATION | MB_OK);
			}
		}
		Show_Account ();
		if (!Starting) {
			Refresh ();
		}
		return ;
	}

	void Refresh (void)
	{
		CWaitCursor wait;
		SendDlgItemMessage (IDC_CS_LIST, LB_RESETCONTENT, 0, 0);
		std::string error;
		if (!EditorCollabClass::List_Sessions (Text (IDC_CS_SERVER), Sessions, error)) {
			Sessions.clear ();
			SetDlgItemText (IDC_CS_INFO, ("Could not get the list: " + error + ".").c_str ());
			return ;
		}
		for (size_t index = 0; index < Sessions.size (); index ++) {
			CString line;
			line.Format ("%s   (%d %s)", Sessions[index].Name.c_str (), Sessions[index].PeopleCount,
				Sessions[index].PeopleCount == 1 ? "person" : "people");
			SendDlgItemMessage (IDC_CS_LIST, LB_ADDSTRING, 0, (LPARAM)(LPCTSTR)line);
		}
		SendDlgItemMessage (IDC_CS_LIST, LB_SETCURSEL, 0, 0);
		Show_Selected ();
		return ;
	}

	int Selected (void)
	{
		int index = (int)SendDlgItemMessage (IDC_CS_LIST, LB_GETCURSEL, 0, 0);
		return (index >= 0 && index < (int)Sessions.size ()) ? index : -1;
	}

	void Show_Selected (void)
	{
		int index = Selected ();
		if (index < 0) {
			SetDlgItemText (IDC_CS_INFO, "There are no sessions on this server yet.");
			return ;
		}
		const CollabSessionStruct &session = Sessions[index];
		CString text;
		text.Format ("Level %s, mod package %s, %d changes so far.\nIn it now: %s", session.Level.c_str (),
			session.Package.c_str (), session.Changes, session.People.empty () ? "nobody" : session.People.c_str ());
		SetDlgItemText (IDC_CS_INFO, text);
		return ;
	}

	BOOL OnCommand (WPARAM wparam, LPARAM lparam)
	{
		if (LOWORD (wparam) == IDC_CS_SIGN && HIWORD (wparam) == BN_CLICKED) {
			Sign ();
			return TRUE;
		}
		if (LOWORD (wparam) == IDC_CS_SERVER && HIWORD (wparam) == EN_KILLFOCUS) {
			Show_Account ();
			return TRUE;
		}
		if (LOWORD (wparam) == IDC_CS_REFRESH && HIWORD (wparam) == BN_CLICKED) {
			Refresh ();
			return TRUE;
		}
		if (LOWORD (wparam) == IDC_CS_LIST && HIWORD (wparam) == LBN_SELCHANGE) {
			Show_Selected ();
			return TRUE;
		}
		if (LOWORD (wparam) == IDC_CS_LIST && HIWORD (wparam) == LBN_DBLCLK) {
			OnOK ();
			return TRUE;
		}
		return CDialog::OnCommand (wparam, lparam);
	}

	void OnOK (void)
	{
		std::string error;
		bool ok = false;
		if (Starting) {
			CWaitCursor wait;
			ok = EditorCollabClass::Start_Session (Text (IDC_CS_SERVER), Text (IDC_CS_NAME), Text (IDC_CS_SESSION), error);
		} else if (Selected () < 0) {
			error = "choose a session first";
		} else if (!::Get_Current_Document ()->SaveModified ()) {
			return ;
		} else {
			CWaitCursor wait;
			ok = EditorCollabClass::Join_Session (Text (IDC_CS_SERVER), Text (IDC_CS_NAME), Sessions[Selected ()], error);
		}
		if (!ok) {
			CString message = error.c_str ();
			if (!message.IsEmpty ()) {
				message.SetAt (0, (char)::toupper ((unsigned char)message[0]));
			}
			MessageBox (message, Starting ? "Start a session" : "Join a session", MB_ICONEXCLAMATION | MB_OK);
			return ;
		}
		if (!CollabNet::Is_Website (Text (IDC_CS_SERVER))) {
			theApp.WriteProfileString (SETTINGS, "Name", Text (IDC_CS_NAME).c_str ());
		}
		theApp.WriteProfileString (SETTINGS, "Server", Text (IDC_CS_SERVER).c_str ());
		CDialog::OnOK ();
		return ;
	}

private:
	std::vector<BYTE>							Template;
	std::vector<CollabSessionStruct>		Sessions;
	bool											Starting;
};


void
EditorCollabClass::Ensure_Menu (void)
{
	CWnd *main = ::AfxGetMainWnd ();
	HMENU bar = (main != NULL && main->m_hWnd != NULL) ? ::GetMenu (main->m_hWnd) : NULL;
	if (bar == NULL) {
		return ;
	}
	int count = ::GetMenuItemCount (bar);
	for (int index = 0; index < count; index ++) {
		char text[64] = { 0 };
		::GetMenuString (bar, index, text, sizeof (text), MF_BYPOSITION);
		if (::strcmp (text, MENU_TITLE) == 0) {
			return ;
		}
	}

	HMENU popup = ::CreatePopupMenu ();
	::AppendMenu (popup, MF_STRING, IDM_EX_SESSION_START, "&Start a Session...");
	::AppendMenu (popup, MF_STRING, IDM_EX_SESSION_JOIN, "&Join a Session...");
	::AppendMenu (popup, MF_STRING, IDM_EX_SESSION_LEAVE, "&Leave Session");
	::AppendMenu (popup, MF_SEPARATOR, 0, NULL);
	::AppendMenu (popup, MF_STRING, IDM_EX_SESSION_STATUS, "Not in a session");

	::InsertMenu (bar, count > 0 ? count - 1 : 0, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)popup, MENU_TITLE);
	::DrawMenuBar (main->m_hWnd);
	return ;
}


bool
EditorCollabClass::On_Command (UINT id)
{
	CWnd *main = ::AfxGetMainWnd ();
	CLevelEditDoc *doc = ::Get_Current_Document ();
	if (id == IDM_EX_SESSION_JOIN) {
		SessionDialogClass (main, false).DoModal ();
	} else if (id == IDM_EX_SESSION_LEAVE) {
		Leave_Session ();
	} else if (id == IDM_EX_SESSION_START) {

		if (doc->IsModified () || doc->GetPathName ().IsEmpty ()) {
			if (::MessageBox (main->m_hWnd, "The level has to be saved first, because the others start from the saved file. Save it now?",
				"Start a session", MB_ICONQUESTION | MB_YESNO) != IDYES)
			{
				return true;
			}
			main->SendMessage (WM_COMMAND, ID_FILE_SAVE, 0);
			if (doc->IsModified () || doc->GetPathName ().IsEmpty ()) {
				return true;
			}
		}
		SessionDialogClass (main, true).DoModal ();
	} else {
		return false;
	}
	return true;
}


bool
EditorCollabClass::Open_Unseen (bool starting)
{
	static SessionDialogClass *_dialog = NULL;
	if (!Is_Hidden_Run ()) {
		return false;
	}
	if (_dialog != NULL) {
		_dialog->DestroyWindow ();
		delete _dialog;
	}
	_dialog = new SessionDialogClass (::AfxGetMainWnd (), starting);
	Hidden_Run_Allows_Dialog = true;
	bool ok = _dialog->Create_Unseen ();
	Hidden_Run_Allows_Dialog = false;
	return ok;
}


bool
EditorCollabClass::On_Update_Command (CCmdUI *cmd_ui)
{
	switch (cmd_ui->m_nID)
	{
		case IDM_EX_SESSION_START:
		case IDM_EX_SESSION_JOIN:
			cmd_ui->Enable (!Is_Joined ());
			return true;

		case IDM_EX_SESSION_LEAVE:
			cmd_ui->Enable (Is_Joined ());
			return true;

		case IDM_EX_SESSION_STATUS:
		{
			CString text = Status_Text ().c_str ();
			text.Replace ("&", "&&");
			cmd_ui->SetText (text);
			cmd_ui->Enable (FALSE);
			return true;
		}
	}
	return false;
}
