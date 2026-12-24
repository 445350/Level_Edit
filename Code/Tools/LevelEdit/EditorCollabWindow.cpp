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
#include "node.h"
#include "preset.h"
#include "sceneeditor.h"
#include "groupmgr.h"
#include "resource.h"

extern bool Is_Hidden_Run (void);
extern bool Hidden_Run_Allows_Dialog;

static const char *	MENU_TITLE		= "Sess&ion";
static const char *	SETTINGS			= "SharedSession";
static const char *	DEFAULT_SERVER	= "leveledit.renegadeneverdies.com";

enum
{
	IDC_CS_NAME = 3201, IDC_CS_SERVER, IDC_CS_SESSION, IDC_CS_LIST, IDC_CS_REFRESH, IDC_CS_INFO, IDC_CS_SIGN, IDC_CS_CODE, IDC_CS_OPEN,
	IDC_CS_MESSAGE, IDC_CS_COMMIT, IDC_CS_FROM, IDC_CS_TO, IDC_CS_COMPARE, IDC_CS_REVERT, IDC_CS_BACK, IDC_CS_TEXT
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


static CString
Sentence (const std::string &text)
{
	CString result = text.c_str ();
	if (!result.IsEmpty ()) {
		result.SetAt (0, (char)::toupper ((unsigned char)result[0]));
	}
	return result;
}


class BlameDialogClass : public CDialog
{
public:
	BlameDialogClass (CWnd *parent, const std::string &name, const std::string &number)
		:	CDialog (),
			Name (name),
			Number (number)
	{
		typedef DialogTemplateClass T;
		T dlg (Template, DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU, 340, 210, L"Who changed this?");
		dlg.Add (T::STATIC, SS_LEFT | SS_NOPREFIX, 7, 7, 326, 9, IDC_CS_INFO, L"");
		dlg.Add (T::EDIT, ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_BORDER | WS_TABSTOP, 7, 19, 326, 164, IDC_CS_TEXT, L"");
		dlg.Add (T::BUTTON, BS_DEFPUSHBUTTON | WS_TABSTOP, 283, 189, 50, 14, IDCANCEL, L"Close");
		InitModalIndirect ((LPCDLGTEMPLATE)&Template[0], parent);
	}

	bool Create_Unseen (void)	{ return CreateIndirect ((LPCDLGTEMPLATE)&Template[0], m_pParentWnd) != FALSE; }

protected:
	BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		CWaitCursor wait;
		EditorCollabClass::HistoryRows rows;
		std::string error;
		if (!EditorCollabClass::Ask_History ("blame", Number, rows, error)) {
			SetDlgItemText (IDC_CS_INFO, Sentence (error) + ".");
		} else if (rows.empty ()) {
			SetDlgItemText (IDC_CS_INFO, (Name + ": nobody changed it since the session began.").c_str ());
		} else {
			SetDlgItemText (IDC_CS_INFO, (Name + ", newest change first. Before the first one it was as the session began.").c_str ());
			SetDlgItemText (IDC_CS_TEXT, EditorCollabClass::History_Text (rows).c_str ());
		}
		GetDlgItem (IDCANCEL)->SetFocus ();
		return FALSE;
	}

private:
	std::vector<BYTE>	Template;
	std::string			Name;
	std::string			Number;
};


class RevisionsDialogClass : public CDialog
{
public:
	RevisionsDialogClass (CWnd *parent)
		:	CDialog ()
	{
		typedef DialogTemplateClass T;
		T dlg (Template, DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU, 400, 300, L"Revisions");
		dlg.Add (T::STATIC, SS_LEFT | SS_NOPREFIX, 7, 7, 386, 9, IDC_CS_INFO, L"");
		dlg.Add (T::STATIC, SS_LEFT, 7, 22, 106, 8, -1, L"What did you change, and why?");
		dlg.Add (T::EDIT, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 115, 20, 224, 14, IDC_CS_MESSAGE, L"");
		dlg.Add (T::BUTTON, BS_DEFPUSHBUTTON | WS_TABSTOP, 343, 20, 50, 14, IDC_CS_COMMIT, L"Commit");
		dlg.Add (T::LISTBOX, LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_USETABSTOPS | WS_BORDER | WS_VSCROLL | WS_TABSTOP, 7, 40, 386, 96, IDC_CS_LIST, L"");
		dlg.Add (T::STATIC, SS_LEFT, 7, 144, 32, 8, -1, L"Compare");
		dlg.Add (T::COMBO, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 40, 142, 62, 200, IDC_CS_FROM, L"");
		dlg.Add (T::STATIC, SS_LEFT, 107, 144, 16, 8, -1, L"with");
		dlg.Add (T::COMBO, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 124, 142, 62, 200, IDC_CS_TO, L"");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 190, 142, 50, 14, IDC_CS_COMPARE, L"Compare");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 265, 142, 62, 14, IDC_CS_REVERT, L"Take Back...");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 331, 142, 62, 14, IDC_CS_BACK, L"Go Back to It...");
		dlg.Add (T::EDIT, ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_BORDER | WS_TABSTOP, 7, 162, 386, 112, IDC_CS_TEXT, L"");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 343, 279, 50, 14, IDCANCEL, L"Close");
		InitModalIndirect ((LPCDLGTEMPLATE)&Template[0], parent);
	}

	bool Create_Unseen (void)	{ return CreateIndirect ((LPCDLGTEMPLATE)&Template[0], m_pParentWnd) != FALSE; }

protected:
	BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		SendDlgItemMessage (IDC_CS_MESSAGE, EM_LIMITTEXT, 200, 0);
		int stops[] = { 24, 96, 160 };
		SendDlgItemMessage (IDC_CS_LIST, LB_SETTABSTOPS, 3, (LPARAM)stops);
		Refresh ();
		return TRUE;
	}

	bool Ask (const std::string &verb, const std::string &rest, EditorCollabClass::HistoryRows &rows)
	{
		CWaitCursor wait;
		std::string error;
		if (!EditorCollabClass::Ask_History (verb, rest, rows, error)) {
			SetDlgItemText (IDC_CS_TEXT, Sentence (error) + ".");
			return false;
		}
		return true;
	}

	void Add_Choice (const std::string &name)
	{
		SendDlgItemMessage (IDC_CS_FROM, CB_ADDSTRING, 0, (LPARAM)name.c_str ());
		SendDlgItemMessage (IDC_CS_TO, CB_ADDSTRING, 0, (LPARAM)name.c_str ());
		return ;
	}

	void Refresh (void)
	{
		EditorCollabClass::HistoryRows rows;
		SendDlgItemMessage (IDC_CS_LIST, LB_RESETCONTENT, 0, 0);
		SendDlgItemMessage (IDC_CS_FROM, CB_RESETCONTENT, 0, 0);
		SendDlgItemMessage (IDC_CS_TO, CB_RESETCONTENT, 0, 0);
		Numbers.clear ();
		bool ok = Ask ("log", "", rows);
		int open = 0;
		Add_Choice ("Now");
		for (size_t index = 0; index < rows.size (); index ++) {
			const std::vector<std::string> &row = rows[index];
			if (row[0] == "U") {
				open = ::atoi (row[1].c_str ());
				std::string text = "All changes are in a revision.";
				if (open > 0) {
					text = row[1] + ((open == 1) ? " change" : " changes") + (row[2].empty () ? std::string () : " by " + row[2]) +
						" not in a revision yet. A new revision takes all of them.";
				}
				SetDlgItemText (IDC_CS_INFO, text.c_str ());
			} else if (row[0] == "R") {
				Numbers.push_back (::atoi (row[1].c_str ()));
				std::string line = row[1] + "\t" + EditorCollabClass::Time_Text (row[2]) + "\t" + row[3] + "\t" + row[4];
				SendDlgItemMessage (IDC_CS_LIST, LB_ADDSTRING, 0, (LPARAM)line.c_str ());
				Add_Choice ("Revision " + row[1]);
			}
		}
		Add_Choice ("The start");
		SendDlgItemMessage (IDC_CS_FROM, CB_SETCURSEL, 1, 0);
		SendDlgItemMessage (IDC_CS_TO, CB_SETCURSEL, 0, 0);
		GetDlgItem (IDC_CS_COMMIT)->EnableWindow (ok && open > 0);
		GetDlgItem (IDC_CS_COMPARE)->EnableWindow (ok);
		Show_Selected ();
		return ;
	}

	int Selected (void)
	{
		int index = (int)SendDlgItemMessage (IDC_CS_LIST, LB_GETCURSEL, 0, 0);
		return (index >= 0 && index < (int)Numbers.size ()) ? Numbers[index] : 0;
	}

	void Show_Selected (void)
	{
		if (Selected () > 0) {
			int index = (int)SendDlgItemMessage (IDC_CS_LIST, LB_GETCURSEL, 0, 0);
			SendDlgItemMessage (IDC_CS_FROM, CB_SETCURSEL, index + 2, 0);
			SendDlgItemMessage (IDC_CS_TO, CB_SETCURSEL, index + 1, 0);
		}
		GetDlgItem (IDC_CS_REVERT)->EnableWindow (Selected () > 0);
		GetDlgItem (IDC_CS_BACK)->EnableWindow (Selected () > 0);
		return ;
	}

	std::string Chosen (int id)
	{
		int index = (int)SendDlgItemMessage (id, CB_GETCURSEL, 0, 0);
		CString text;
		text.Format ("%d", (index <= 0) ? -1 : (index <= (int)Numbers.size ()) ? Numbers[index - 1] : 0);
		return (LPCTSTR)text;
	}

	void Compare (void)
	{
		EditorCollabClass::HistoryRows rows;
		if (Ask ("diff", Chosen (IDC_CS_FROM) + " " + Chosen (IDC_CS_TO), rows)) {
			SetDlgItemText (IDC_CS_TEXT, rows.empty () ? "The map is the same in both." : EditorCollabClass::History_Text (rows).c_str ());
		}
		return ;
	}

	void Commit (void)
	{
		CString message;
		GetDlgItemText (IDC_CS_MESSAGE, message);
		message.TrimLeft ();
		message.TrimRight ();
		if (message.IsEmpty ()) {
			SetDlgItemText (IDC_CS_TEXT, "Write what you changed first.");
			GetDlgItem (IDC_CS_MESSAGE)->SetFocus ();
			return ;
		}
		EditorCollabClass::HistoryRows rows;
		if (Ask ("commit", EditorCollabClass::Word ((LPCTSTR)message), rows)) {
			SetDlgItemText (IDC_CS_MESSAGE, "");
			SetDlgItemText (IDC_CS_TEXT, EditorCollabClass::History_Text (rows).c_str ());
			Refresh ();
		}
		return ;
	}

	void Put_Back (bool whole)
	{
		int number = Selected ();
		if (number <= 0) {
			return ;
		}
		CString text;
		text.Format (whole ?
			"The map becomes as it was in revision %d, for everybody. That is a new revision, so nothing is lost: later revisions stay, and changes that are not in one yet get their own first.\n\nGo back to revision %d?" :
			"Only what revision %d changed is undone, for everybody, and that is a new revision. What was changed again after it stays as it is now, and you see which.\n\nTake back revision %d?", number, number);
		if (MessageBox (text, "Revisions", MB_ICONQUESTION | MB_YESNO) != IDYES) {
			return ;
		}
		CString rest;
		rest.Format (whole ? "%d" : "%d 0", number);
		EditorCollabClass::HistoryRows rows;
		if (!Ask (whole ? "back" : "revert", (LPCTSTR)rest, rows)) {
			return ;
		}
		std::string result = EditorCollabClass::History_Text (rows);
		SetDlgItemText (IDC_CS_TEXT, result.c_str ());
		if (!whole && result.find ("it was changed again after this revision") != std::string::npos &&
			MessageBox ("Some things were changed again after this revision, so they stayed as they are now. They are in the list.\n\nTake these back too? The later changes to them are undone as well.",
				"Revisions", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) == IDYES)
		{
			rest.Format ("%d 1", number);
			if (Ask ("revert", (LPCTSTR)rest, rows)) {
				SetDlgItemText (IDC_CS_TEXT, EditorCollabClass::History_Text (rows).c_str ());
			}
		}
		Refresh ();
		return ;
	}

	BOOL OnCommand (WPARAM wparam, LPARAM lparam)
	{
		int id = LOWORD (wparam);
		int code = HIWORD (wparam);
		if ((id == IDC_CS_COMMIT && code == BN_CLICKED) || id == IDOK) {
			if (GetDlgItem (IDC_CS_COMMIT)->IsWindowEnabled ()) {
				Commit ();
			}
			return TRUE;
		}
		if (id == IDC_CS_LIST && code == LBN_SELCHANGE) {
			Show_Selected ();
			return TRUE;
		}
		if ((id == IDC_CS_LIST && code == LBN_DBLCLK) || (id == IDC_CS_COMPARE && code == BN_CLICKED)) {
			Compare ();
			return TRUE;
		}
		if ((id == IDC_CS_REVERT || id == IDC_CS_BACK) && code == BN_CLICKED) {
			Put_Back (id == IDC_CS_BACK);
			return TRUE;
		}
		return CDialog::OnCommand (wparam, lparam);
	}

private:
	std::vector<BYTE>	Template;
	std::vector<int>	Numbers;
};


enum { BLAME_OBJECT = 0, BLAME_PRESET = 3, BLAME_GROUND = 7 };


static void
Show_Blame (int kind, unsigned id, const std::string &name)
{
	BlameDialogClass (::AfxGetMainWnd (), name, EditorCollabClass::Object_Number (kind, id)).DoModal ();
	return ;
}


static std::string
Node_Name (NodeClass *node)
{
	std::string name = (node->Get_Name () != NULL) ? node->Get_Name () : "";
	if (name.empty () && node->Get_Preset () != NULL) {
		name = node->Get_Preset ()->Get_Name ();
	}
	return name.empty () ? "This object" : name;
}


static NodeClass *
Selected_Node (void)
{
	if (::Get_Current_Document () == NULL || ::Get_Scene_Editor () == NULL || ::Get_Selection_Mgr ().Get_Count () == 0) {
		return NULL;
	}
	return ::Get_Selection_Mgr ().Get_At (0);
}


static CString
Menu_Text (const std::string &text)
{
	CString result = text.c_str ();
	result.Replace ("&", "&&");
	return result;
}


void
EditorCollabClass::Right_Click (NodeClass *node, CPoint screen)
{
	CWnd *main = ::AfxGetMainWnd ();
	if (!Is_Joined () || Is_Hidden_Run () || main == NULL) {
		return ;
	}
	const UINT OBJECT = 1, PRESET = 2, REVISIONS = 3, COLORS = 4, GROUND = 10;
	const size_t MOST_GROUNDS = 5;

	unsigned node_id = 0;
	unsigned preset_id = 0;
	std::string node_name;
	std::string preset_name;
	std::vector<std::pair<uint32, std::string> > grounds;
	HMENU menu = ::CreatePopupMenu ();
	if (node != NULL) {
		node_id = node->Get_ID ();
		node_name = Node_Name (node);
		::AppendMenu (menu, MF_STRING, OBJECT, "&Who Changed This? (" + Menu_Text (node_name) + ")");
		if (node->Get_Preset () != NULL) {
			preset_id = node->Get_Preset ()->Get_ID ();
			preset_name = node->Get_Preset ()->Get_Name ();
			::AppendMenu (menu, MF_STRING, PRESET, "Who Changed Its &Preset? (" + Menu_Text (preset_name) + ")");
		}
	} else {
		grounds = Ground_List ();
		for (size_t index = 0; index < grounds.size () && index < MOST_GROUNDS; index ++) {
			::AppendMenu (menu, MF_STRING, GROUND + (UINT)index, "Who Changed " + Menu_Text (grounds[index].second) + "?");
		}
	}
	if (::GetMenuItemCount (menu) > 0) {
		::AppendMenu (menu, MF_SEPARATOR, 0, NULL);
	}
	::AppendMenu (menu, MF_STRING | (Is_Coloring () ? MF_CHECKED : 0), COLORS, "&Color by Who Changed It Last");
	::AppendMenu (menu, MF_STRING, REVISIONS, "&Revisions...");

	UINT chosen = (UINT)::TrackPopupMenu (menu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, screen.x, screen.y, 0, main->m_hWnd, NULL);
	::DestroyMenu (menu);
	if (chosen == OBJECT) {
		Show_Blame (BLAME_OBJECT, node_id, node_name);
	} else if (chosen == PRESET) {
		Show_Blame (BLAME_PRESET, preset_id, "Preset " + preset_name);
	} else if (chosen == COLORS) {
		Color_By_Author (!Is_Coloring ());
	} else if (chosen == REVISIONS) {
		RevisionsDialogClass (main).DoModal ();
	} else if (chosen >= GROUND && chosen - GROUND < grounds.size ()) {
		Show_Blame (BLAME_GROUND, grounds[chosen - GROUND].first, grounds[chosen - GROUND].second);
	}
	return ;
}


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
	::AppendMenu (popup, MF_STRING, IDM_EX_SESSION_REVISIONS, "&Revisions...");
	::AppendMenu (popup, MF_STRING, IDM_EX_SESSION_BLAME, "&Who Changed This?");
	::AppendMenu (popup, MF_STRING, IDM_EX_SESSION_COLORS, "&Color by Who Changed It Last");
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
	} else if (id == IDM_EX_SESSION_REVISIONS) {
		RevisionsDialogClass (main).DoModal ();
	} else if (id == IDM_EX_SESSION_COLORS) {
		Color_By_Author (!Is_Coloring ());
	} else if (id == IDM_EX_SESSION_BLAME) {
		NodeClass *node = Selected_Node ();
		if (node != NULL) {
			Show_Blame (BLAME_OBJECT, node->Get_ID (), Node_Name (node));
		}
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
EditorCollabClass::Open_Unseen (const std::string &window)
{
	static CDialog *_dialog = NULL;
	if (!Is_Hidden_Run ()) {
		return false;
	}
	if (_dialog != NULL) {
		_dialog->DestroyWindow ();
		delete _dialog;
		_dialog = NULL;
	}
	CWnd *main = ::AfxGetMainWnd ();
	NodeClass *node = Selected_Node ();
	bool ok = false;
	Hidden_Run_Allows_Dialog = true;
	if (window == "revisions") {
		RevisionsDialogClass *dialog = new RevisionsDialogClass (main);
		_dialog = dialog;
		ok = dialog->Create_Unseen ();
	} else if (window == "blame" && node != NULL) {
		BlameDialogClass *dialog = new BlameDialogClass (main, Node_Name (node), Object_Number (BLAME_OBJECT, node->Get_ID ()));
		_dialog = dialog;
		ok = dialog->Create_Unseen ();
	} else if (window == "start" || window == "join") {
		SessionDialogClass *dialog = new SessionDialogClass (main, window == "start");
		_dialog = dialog;
		ok = dialog->Create_Unseen ();
	}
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

		case IDM_EX_SESSION_REVISIONS:
			cmd_ui->Enable (Is_Joined ());
			return true;

		case IDM_EX_SESSION_BLAME:
			cmd_ui->Enable (Is_Joined () && Selected_Node () != NULL);
			return true;

		case IDM_EX_SESSION_COLORS:
		{
			CString text = Menu_Text (Color_Text ());
			cmd_ui->SetText ("&Color by Who Changed It Last" + (text.IsEmpty () ? text : " (" + text + ")"));
			cmd_ui->Enable (Is_Joined ());
			cmd_ui->SetCheck (Is_Coloring () ? 1 : 0);
			return true;
		}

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
