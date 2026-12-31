// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#include "stdafx.h"
#include "uiscale.h"
#include "AssistantPage.h"
#include "editorbatch.h"
#include "editorsafety.h"
#include "editorwork.h"
#include "AssistantMissionTools.h"
#include "EditorLibrary.h"
#include "leveleditdoc.h"
#include "AssistantTabs.h"
#include <afxpriv.h>
#include "editorpresetcommands.h"
#include "presetmgr.h"
#include "utils.h"
#include <map>
#include <stdio.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>
#include "dialogtemplate.h"

extern bool Is_Unattended_Run (void);

static bool		Test_Has_Answers (const std::string &spec);

using namespace AssistantNet;




static void
Set_Text_Utf8 (HWND wnd, const std::string &utf8)
{
	::SetWindowTextW (wnd, Utf8_To_Wide (utf8).c_str ());
	return ;
}

static std::string
Get_Text_Utf8 (HWND wnd)
{
	int length = ::GetWindowTextLengthW (wnd);
	std::wstring text (length + 1, L'\0');
	::GetWindowTextW (wnd, &text[0], length + 1);
	text.resize (length);
	return Wide_To_Utf8 (text);
}

static std::string
Trim (const std::string &text)
{
	size_t start = text.find_first_not_of (" \t\r\n");
	if (start == std::string::npos) {
		return std::string ();
	}
	size_t end = text.find_last_not_of (" \t\r\n");
	return text.substr (start, end - start + 1);
}


enum
{
	IDC_S_CONN = 3101, IDC_S_MODEL, IDC_S_FETCH, IDC_S_URL, IDC_S_KEY, IDC_S_FORGET, IDC_S_KEYNOTE,
	IDC_S_EFFORT, IDC_S_VISION, IDC_S_SSH, IDC_S_SSHLOGIN, IDC_S_SSHPORT, IDC_S_SSHKEY, IDC_S_BROWSE,
	IDC_S_CONFIRM, IDC_S_STEPS, IDC_S_TEST, IDC_S_RESULT, IDC_S_ASK_AGAIN
};

static const char *EffortChoices[] = { "", "low", "medium", "high", "xhigh", "max" };

class AssistantSettingsDialogClass : public CDialog
{
public:
	AssistantSettingsDialogClass (CWnd *parent, AssistantSettingsClass &settings)
		:	CDialog (),
			Settings (settings),
			Work (settings),
			Shown (-1),
			AskAgain (false)
	{
		DialogTemplateClass dlg (Template, DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU, 300, 270, L"Assistant settings");
		typedef DialogTemplateClass T;
		dlg.Add (T::STATIC, SS_LEFT, 7, 9, 50, 8, -1, L"Service:");
		dlg.Add (T::COMBO, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 60, 7, 233, 140, IDC_S_CONN, L"");
		dlg.Add (T::STATIC, SS_LEFT, 7, 27, 50, 8, -1, L"Model:");
		dlg.Add (T::COMBO, CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL | WS_TABSTOP, 60, 25, 175, 160, IDC_S_MODEL, L"");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 240, 24, 53, 14, IDC_S_FETCH, L"Get list");
		dlg.Add (T::STATIC, SS_LEFT, 7, 45, 50, 8, -1, L"Base URL:");
		dlg.Add (T::EDIT, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 60, 43, 233, 14, IDC_S_URL, L"");
		dlg.Add (T::STATIC, SS_LEFT, 7, 63, 50, 8, -1, L"API key:");
		dlg.Add (T::EDIT, ES_AUTOHSCROLL | ES_PASSWORD | WS_BORDER | WS_TABSTOP, 60, 61, 175, 14, IDC_S_KEY, L"");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 240, 61, 53, 14, IDC_S_FORGET, L"Forget key");
		dlg.Add (T::STATIC, SS_LEFT, 60, 78, 233, 16, IDC_S_KEYNOTE, L"");
		dlg.Add (T::STATIC, SS_LEFT, 7, 99, 50, 8, -1, L"Effort:");
		dlg.Add (T::COMBO, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 60, 97, 85, 100, IDC_S_EFFORT, L"");
		dlg.Add (T::BUTTON, BS_AUTOCHECKBOX | WS_TABSTOP, 155, 98, 138, 10, IDC_S_VISION, L"The model can see pictures");
		dlg.Add (T::BUTTON, BS_GROUPBOX, 7, 114, 286, 76, -1, L"SSH tunnel");
		dlg.Add (T::BUTTON, BS_AUTOCHECKBOX | WS_TABSTOP, 14, 126, 272, 10, IDC_S_SSH,
			L"Connect through SSH (the base URL is then the address on the SSH server)");
		dlg.Add (T::STATIC, SS_LEFT, 14, 143, 44, 8, -1, L"Login:");
		dlg.Add (T::EDIT, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 60, 141, 140, 14, IDC_S_SSHLOGIN, L"");
		dlg.Add (T::STATIC, SS_LEFT, 207, 143, 20, 8, -1, L"Port:");
		dlg.Add (T::EDIT, ES_AUTOHSCROLL | ES_NUMBER | WS_BORDER | WS_TABSTOP, 230, 141, 56, 14, IDC_S_SSHPORT, L"");
		dlg.Add (T::STATIC, SS_LEFT, 14, 161, 44, 8, -1, L"Key file:");
		dlg.Add (T::EDIT, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 60, 159, 170, 14, IDC_S_SSHKEY, L"");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 234, 159, 52, 14, IDC_S_BROWSE, L"Browse...");
		dlg.Add (T::STATIC, SS_LEFT, 14, 176, 272, 10, -1,
			L"Windows OpenSSH with a key or ssh-agent. Login is user@host or a Host from ~/.ssh/config.");
		dlg.Add (T::BUTTON, BS_AUTOCHECKBOX | WS_TABSTOP, 7, 196, 286, 10, IDC_S_CONFIRM,
			L"Ask before exporting files and before long jobs (pathfind, VIS)");
		dlg.Add (T::STATIC, SS_LEFT, 7, 213, 110, 8, -1, L"Tool rounds per message:");
		dlg.Add (T::EDIT, ES_AUTOHSCROLL | ES_NUMBER | WS_BORDER | WS_TABSTOP, 115, 211, 30, 14, IDC_S_STEPS, L"");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 160, 211, 133, 14, IDC_S_ASK_AGAIN, L"");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 7, 230, 70, 14, IDC_S_TEST, L"Test connection");
		dlg.Add (T::STATIC, SS_LEFT, 82, 230, 211, 20, IDC_S_RESULT, L"");
		dlg.Add (T::BUTTON, BS_DEFPUSHBUTTON | WS_TABSTOP, 189, 250, 50, 14, IDOK, L"OK");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 243, 250, 50, 14, IDCANCEL, L"Cancel");
		InitModalIndirect ((LPCDLGTEMPLATE)&Template[0], parent);
	}

	LPCDLGTEMPLATE	Template_Data (void)	{ return (LPCDLGTEMPLATE)&Template[0]; }

protected:
	BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		HWND combo = Item (IDC_S_CONN);
		for (size_t index = 0; index < Work.Connections.size (); index ++) {
			::SendMessageW (combo, CB_ADDSTRING, 0, (LPARAM)Utf8_To_Wide (Work.Connections[index].Title).c_str ());
		}
		HWND effort = Item (IDC_S_EFFORT);
		for (int index = 0; index < (int)(sizeof (EffortChoices) / sizeof (EffortChoices[0])); index ++) {
			::SendMessageW (effort, CB_ADDSTRING, 0, (LPARAM)(index == 0 ? L"(service default)" : Utf8_To_Wide (EffortChoices[index]).c_str ()));
		}
		::SendMessage (Item (IDC_S_KEY), EM_SETLIMITTEXT, 1000, 0);
		::SendMessage (combo, CB_SETCURSEL, Work.CurrentIndex, 0);
		::CheckDlgButton (m_hWnd, IDC_S_CONFIRM, Work.ConfirmWrites ? BST_CHECKED : BST_UNCHECKED);
		::SetDlgItemInt (m_hWnd, IDC_S_STEPS, Work.MaxSteps, FALSE);
		Show_Connection (Work.CurrentIndex);
		Show_Ask_Again ();
		return TRUE;
	}

	BOOL OnCommand (WPARAM wParam, LPARAM lParam)
	{
		int id = LOWORD (wParam);
		int code = HIWORD (wParam);
		if (id == IDC_S_CONN && code == CBN_SELCHANGE) {
			Keep_Connection ();
			Show_Connection ((int)::SendMessage (Item (IDC_S_CONN), CB_GETCURSEL, 0, 0));
			return TRUE;
		} else if (id == IDC_S_SSH && code == BN_CLICKED) {
			Enable_Ssh ();
			return TRUE;
		} else if (id == IDC_S_ASK_AGAIN && code == BN_CLICKED) {
			AskAgain = true;
			Show_Ask_Again ();
			return TRUE;
		} else if (id == IDC_S_FORGET && code == BN_CLICKED) {
			const std::string &name = Work.Connections[Shown].Id;
			PendingKeys.erase (name);
			ForgetKeys[name] = true;
			::SetWindowTextW (Item (IDC_S_KEY), L"");
			Show_Key_Note ();
			return TRUE;
		} else if (id == IDC_S_BROWSE && code == BN_CLICKED) {
			CFileDialog dialog (TRUE, NULL, NULL, OFN_HIDEREADONLY | OFN_FILEMUSTEXIST, "SSH keys|*.*||", this);
			if (dialog.DoModal () == IDOK) {
				::SetWindowTextA (Item (IDC_S_SSHKEY), dialog.GetPathName ());
			}
			return TRUE;
		} else if ((id == IDC_S_TEST || id == IDC_S_FETCH) && code == BN_CLICKED) {
			Test ();
			return TRUE;
		}
		return CDialog::OnCommand (wParam, lParam);
	}

	void OnOK (void)
	{
		Keep_Connection ();
		Work.CurrentIndex = (int)::SendMessage (Item (IDC_S_CONN), CB_GETCURSEL, 0, 0);
		Work.ConfirmWrites = (::IsDlgButtonChecked (m_hWnd, IDC_S_CONFIRM) == BST_CHECKED);
		BOOL ok = FALSE;
		int steps = (int)::GetDlgItemInt (m_hWnd, IDC_S_STEPS, &ok, FALSE);
		Work.MaxSteps = (ok && steps > 0) ? ((steps > 200) ? 200 : steps) : 25;

		std::map<std::string, bool>::iterator forget;
		for (forget = ForgetKeys.begin (); forget != ForgetKeys.end (); ++ forget) {
			Key_Delete (forget->first);
		}
		std::map<std::string, std::string>::iterator key;
		for (key = PendingKeys.begin (); key != PendingKeys.end (); ++ key) {
			std::string error;
			if (!Key_Save (key->first, key->second, error)) {
				::MessageBoxW (m_hWnd, Utf8_To_Wide (error).c_str (), L"Assistant", MB_OK | MB_ICONWARNING);
				return ;
			}
		}

		if (AskAgain) {
			AssistantSettingsClass::Forget_Always_Allowed ();
		}
		Settings = Work;
		Settings.Save ();
		CDialog::OnOK ();
	}

private:
	HWND Item (int id)	{ return ::GetDlgItem (m_hWnd, id); }

	void Show_Connection (int index)
	{
		if (index < 0 || index >= (int)Work.Connections.size ()) {
			return ;
		}
		Shown = index;
		const AssistantConnection &connection = Work.Connections[index];
		::SendMessage (Item (IDC_S_MODEL), CB_RESETCONTENT, 0, 0);
		Set_Text_Utf8 (Item (IDC_S_MODEL), connection.Model);
		Set_Text_Utf8 (Item (IDC_S_URL), connection.BaseUrl);
		std::map<std::string, std::string>::iterator pending = PendingKeys.find (connection.Id);
		Set_Text_Utf8 (Item (IDC_S_KEY), (pending != PendingKeys.end ()) ? pending->second : std::string ());
		int effort = 0;
		for (int choice = 0; choice < (int)(sizeof (EffortChoices) / sizeof (EffortChoices[0])); choice ++) {
			if (connection.Effort == EffortChoices[choice]) {
				effort = choice;
			}
		}
		::SendMessage (Item (IDC_S_EFFORT), CB_SETCURSEL, effort, 0);
		::CheckDlgButton (m_hWnd, IDC_S_VISION, connection.Vision ? BST_CHECKED : BST_UNCHECKED);
		::CheckDlgButton (m_hWnd, IDC_S_SSH, connection.UseSsh ? BST_CHECKED : BST_UNCHECKED);
		Set_Text_Utf8 (Item (IDC_S_SSHLOGIN), connection.SshLogin);
		if (connection.SshPort > 0) {
			::SetDlgItemInt (m_hWnd, IDC_S_SSHPORT, connection.SshPort, FALSE);
		} else {
			::SetWindowTextW (Item (IDC_S_SSHPORT), L"");
		}
		Set_Text_Utf8 (Item (IDC_S_SSHKEY), connection.SshKey);
		::SetWindowTextW (Item (IDC_S_RESULT), L"");
		Show_Key_Note ();
		Enable_Ssh ();
	}

	void Show_Ask_Again (void)
	{
		int count = AskAgain ? 0 : AssistantSettingsClass::Count_Always_Allowed ();
		char text[64] = "Nothing is always allowed";
		if (AskAgain) {
			::strcpy (text, "OK makes it ask again");
		} else if (count > 0) {
			::sprintf (text, "Forget \"don't ask again\" (%d)", count);
		}
		Set_Text_Utf8 (Item (IDC_S_ASK_AGAIN), text);
		::EnableWindow (Item (IDC_S_ASK_AGAIN), count > 0);
	}

	void Show_Key_Note (void)
	{
		const AssistantConnection &connection = Work.Connections[Shown];
		bool saved = Key_Exists (connection.Id) && ForgetKeys.find (connection.Id) == ForgetKeys.end ();
		const wchar_t *note = NULL;
		if (saved) {
			note = L"A key is saved in the Windows Credential Manager. Leave this empty to keep it.";
		} else if (connection.KeyRequired) {
			note = L"Needed. It is kept in the Windows Credential Manager, not in a file.";
		} else {
			note = L"Only if the server asks for one (for example a gateway key).";
		}
		::SetWindowTextW (Item (IDC_S_KEYNOTE), note);
	}

	void Enable_Ssh (void)
	{
		BOOL ssh = (::IsDlgButtonChecked (m_hWnd, IDC_S_SSH) == BST_CHECKED);
		::EnableWindow (Item (IDC_S_SSHLOGIN), ssh);
		::EnableWindow (Item (IDC_S_SSHPORT), ssh);
		::EnableWindow (Item (IDC_S_SSHKEY), ssh);
		::EnableWindow (Item (IDC_S_BROWSE), ssh);
	}

	void Keep_Connection (void)
	{
		if (Shown < 0) {
			return ;
		}
		AssistantConnection &connection = Work.Connections[Shown];
		connection.Model = Trim (Get_Text_Utf8 (Item (IDC_S_MODEL)));
		connection.BaseUrl = Trim (Get_Text_Utf8 (Item (IDC_S_URL)));
		int effort = (int)::SendMessage (Item (IDC_S_EFFORT), CB_GETCURSEL, 0, 0);
		connection.Effort = (effort > 0) ? EffortChoices[effort] : "";
		connection.Vision = (::IsDlgButtonChecked (m_hWnd, IDC_S_VISION) == BST_CHECKED);
		connection.UseSsh = (::IsDlgButtonChecked (m_hWnd, IDC_S_SSH) == BST_CHECKED);
		connection.SshLogin = Trim (Get_Text_Utf8 (Item (IDC_S_SSHLOGIN)));
		BOOL ok = FALSE;
		int port = (int)::GetDlgItemInt (m_hWnd, IDC_S_SSHPORT, &ok, FALSE);
		connection.SshPort = ok ? port : 0;
		connection.SshKey = Utf8_To_Ansi (Trim (Get_Text_Utf8 (Item (IDC_S_SSHKEY))));
		std::string key = Trim (Get_Text_Utf8 (Item (IDC_S_KEY)));
		if (!key.empty ()) {
			PendingKeys[connection.Id] = key;
			ForgetKeys.erase (connection.Id);
		}
	}

	void Test (void)
	{
		Keep_Connection ();
		const AssistantConnection &connection = Work.Connections[Shown];
		std::string key;
		std::map<std::string, std::string>::iterator pending = PendingKeys.find (connection.Id);
		if (pending != PendingKeys.end ()) {
			key = pending->second;
		} else if (ForgetKeys.find (connection.Id) == ForgetKeys.end ()) {
			Key_Load (connection.Id, key);
		}

		::SetWindowTextW (Item (IDC_S_RESULT), connection.UseSsh ? L"Opening the SSH tunnel and asking the server..." : L"Asking the server...");
		::UpdateWindow (Item (IDC_S_RESULT));
		CWaitCursor wait;
		std::vector<std::string> models;
		std::string error;
		if (!AssistantAgentClass::List_Models (connection, key, models, error)) {
			Set_Text_Utf8 (Item (IDC_S_RESULT), "Failed: " + error);
			return ;
		}

		HWND combo = Item (IDC_S_MODEL);
		std::string model = Get_Text_Utf8 (combo);
		::SendMessage (combo, CB_RESETCONTENT, 0, 0);
		bool listed = false;
		for (size_t index = 0; index < models.size (); index ++) {
			::SendMessageW (combo, CB_ADDSTRING, 0, (LPARAM)Utf8_To_Wide (models[index]).c_str ());
			listed = listed || (models[index] == model);
		}
		Set_Text_Utf8 (combo, model);

		char text[200];
		::sprintf (text, "Connected: %u models.%s", (unsigned)models.size (),
			models.empty () ? "" : (listed ? " The chosen model is one of them." : " Pick one from the Model list."));
		Set_Text_Utf8 (Item (IDC_S_RESULT), text);
		if (!models.empty ()) {
			::SendMessage (combo, CB_SHOWDROPDOWN, listed ? FALSE : TRUE, 0);
		}
	}

	AssistantSettingsClass &				Settings;
	AssistantSettingsClass					Work;
	int											Shown;
	bool											AskAgain;
	std::map<std::string, std::string>	PendingKeys;
	std::map<std::string, bool>			ForgetKeys;
	std::vector<BYTE>							Template;
};


enum
{
	IDC_A_CONNECTION = 3001, IDC_A_SETTINGS, IDC_A_TRANSCRIPT, IDC_A_CONTEXT, IDC_A_UNDO, IDC_A_NEW,
	IDC_A_INPUT, IDC_A_SEND, IDC_A_STOP, IDC_A_STATUS, IDC_A_ATTACH,
	IDC_A_HISTORY = 5850,
	IDC_A_CHIP = 3050,
	IDC_A_CHIP_LAST = IDC_A_CHIP + ASSISTANT_MAX_ATTACHMENTS - 1
};

enum
{
	WM_ASSIST_SHOW = WM_APP + 0x310,
	WM_ASSIST_STATUS,
	WM_ASSIST_RUN_TOOL,
	WM_ASSIST_DONE,
	WM_ASSIST_PARTIAL,
	WM_ASSIST_SAVE_FAILED,
	WM_ASSIST_DROP_QUESTION
};

struct ToolJobStruct
{
	const AssistantToolCall *	Call;
	AssistantToolResult *		Result;
	bool								Busy;
};


BEGIN_MESSAGE_MAP (AssistantPageClass, CDialog)
	ON_WM_SIZE ()
	ON_WM_DESTROY ()
END_MESSAGE_MAP ()


static bool		ToolRuns = false;
static HANDLE	LibraryTurn = ::CreateMutex (NULL, FALSE, NULL);


AssistantPageClass::AssistantPageClass (AssistantTabsClass *tabs, bool first)
	:	CDialog (),
		Tabs (tabs),
		OneOfSeveral (false),
		Mixed (false),
		KeepChats (false),
		SaveFailed (false),
		Worker (NULL),
		Busy (0),
		Closing (0),
		TurnSteps (25),
		Answered (::CreateEvent (NULL, FALSE, FALSE, NULL)),
		QuestionsOff (0),
		UndoBefore (0),
		PresetUndoBefore (0),
		UndoAfter (0),
		PresetUndoAfter (0),
		TestKeyGiven (false),
		TestStarted (0),
		TestUndoBeforeKeys (0),
		TestMessage (1),
		TestQuestions (0),
		LastKind (0),
		PartialStart (-1)
{
	for (int index = 1; first && index < __argc - 1; index ++) {
		if (::lstrcmpiA (__argv[index], "-assistant-test") == 0) {
			char full[MAX_PATH] = { 0 };
			::GetFullPathNameA (__argv[index + 1], MAX_PATH, full, NULL);
			TestSpec = full;
		}
	}
	Settings.Load ();
	DialogTemplateClass dlg (Template, WS_CHILD | DS_CONTROL, 200, 300, L"");
	CreateIndirect ((LPCDLGTEMPLATE)&Template[0], tabs);
	return ;
}


AssistantPageClass::~AssistantPageClass (void)
{
	::CloseHandle (Answered);
	return ;
}


BOOL
AssistantPageClass::OnInitDialog (void)
{
	CDialog::OnInitDialog ();

	HFONT font = (HFONT)::SendMessage (m_hWnd, WM_GETFONT, 0, 0);
	HINSTANCE instance = ::AfxGetInstanceHandle ();
	struct { const wchar_t *cls; DWORD style; DWORD ex; int id; const wchar_t *text; } controls[] =
	{
		{ L"COMBOBOX",	CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, IDC_A_CONNECTION, L"" },
		{ L"BUTTON",	BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_A_SETTINGS, L"Settings..." },
		{ L"EDIT",		ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, IDC_A_TRANSCRIPT, L"" },
		{ L"BUTTON",	BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_A_CONTEXT, L"Share selection and view" },
		{ L"BUTTON",	BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_A_UNDO, L"Undo reply" },
		{ L"BUTTON",	BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_A_NEW, L"New chat" },
		{ L"EDIT",		ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, IDC_A_INPUT, L"" },
		{ L"BUTTON",	BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_A_SEND, L"Send" },
		{ L"BUTTON",	BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_A_STOP, L"Stop" },
		{ L"BUTTON",	BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_A_HISTORY, L"History..." },
		{ L"BUTTON",	BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_A_ATTACH, L"Attach..." },
		{ L"STATIC",	SS_LEFT | SS_ENDELLIPSIS | SS_NOPREFIX, 0, IDC_A_STATUS, L"" },
	};
	for (int index = 0; index < (int)(sizeof (controls) / sizeof (controls[0])); index ++) {
		HWND wnd = ::CreateWindowExW (controls[index].ex, controls[index].cls, controls[index].text,
			controls[index].style | WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, m_hWnd, (HMENU)(INT_PTR)controls[index].id, instance, NULL);
		::SendMessage (wnd, WM_SETFONT, (WPARAM)font, FALSE);
	}
	for (int index = 0; index < ASSISTANT_MAX_ATTACHMENTS; index ++) {
		HWND wnd = ::CreateWindowExW (0, L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP | WS_CHILD, 0, 0, 10, 10, m_hWnd,
			(HMENU)(INT_PTR)(IDC_A_CHIP + index), instance, NULL);
		::SendMessage (wnd, WM_SETFONT, (WPARAM)font, FALSE);
	}
	Card.Create (this, font);
	DragAcceptFiles (TRUE);
	::SendMessage (Control (IDC_A_TRANSCRIPT), EM_SETLIMITTEXT, 0, 0);
	::SendMessage (Control (IDC_A_INPUT), EM_SETLIMITTEXT, 0, 0);
	::CheckDlgButton (m_hWnd, IDC_A_CONTEXT, Settings.ShareContext ? BST_CHECKED : BST_UNCHECKED);

	Fill_Connections ();
	Append (L"Ask for changes to the open level, for example: \"put a GDI guard tower at each corner of the "
		L"selected building\" or \"which spawners are below the terrain?\". The assistant edits the level with the "
		L"editor's own commands; Ctrl+Z or Undo reply takes its changes back.\r\n\r\n"
		L"To add pictures, Word, PDF or text files, models (.w3d) or sounds, use Attach, drop them here, or paste a screenshot into the message.\r\n\r\n");

	KeepChats = Chats_Are_Kept ();
	Chat.Start_New (Settings.Current ());
	Update_Buttons ();
	Update_Idle_Status ();
	Layout ();
	if (!TestSpec.empty ()) {
		TestStarted = ::GetTickCount ();
		SetTimer (1, 500, NULL);
	}
	return TRUE;
}



bool
AssistantPageClass::Chats_Are_Kept (void)
{
	if (::Is_Hidden_Run ()) {
		char chats[8] = { 0 };
		::GetEnvironmentVariableA ("LEVELEDIT_TEST_CHATS", chats, sizeof (chats));
		return chats[0] == '1';
	}
	for (int index = 1; index < __argc - 1; index ++) {
		if (::lstrcmpiA (__argv[index], "-assistant-test") == 0) {
			return false;
		}
	}
	return !::Is_Unattended_Run ();
}


std::string
AssistantPageClass::Title (void) const
{
	const std::string &title = Waiting.Id.empty () ? Chat.Info ().Title : Waiting.Title;
	return title.empty () ? std::string ("New chat") : title;
}


std::string
AssistantPageClass::Saved_Chat_Id (void)
{
	if (!Waiting.Id.empty ()) {
		return Waiting.Id;
	}
	return Chat.Has_Messages () ? Chat.Info ().Id : std::string ();
}


bool
AssistantPageClass::Has_Unsent (void)
{
	return !Attachments.empty () || !Trim (Get_Text_Utf8 (Control (IDC_A_INPUT))).empty ();
}


void
AssistantPageClass::Open_Later (const AssistantChatInfo &chat, bool one_of_several)
{
	Waiting = chat;
	OneOfSeveral = one_of_several;
	return ;
}


void
AssistantPageClass::Load_Waiting_Chat (void)
{
	if (!Waiting.Id.empty ()) {
		std::string id = Waiting.Id;
		Waiting.Id.erase ();
		Open_Chat (id, true);
	}
	return ;
}


void
AssistantPageClass::Reload_Settings (void)
{
	std::string id = Settings.Current ().Id;
	Settings.Load ();
	for (size_t index = 0; index < Settings.Connections.size (); index ++) {
		if (Settings.Connections[index].Id == id) {
			Settings.CurrentIndex = (int)index;
		}
	}
	Fill_Connections ();
	::CheckDlgButton (m_hWnd, IDC_A_CONTEXT, Settings.ShareContext ? BST_CHECKED : BST_UNCHECKED);
	if (Busy == 0) {
		Update_Idle_Status ();
	}
	return ;
}


void
AssistantPageClass::Focus_Message (void)
{
	::SetFocus (Control (IDC_A_INPUT));
	return ;
}


void
AssistantPageClass::Say_Status (const std::string &utf8)
{
	Set_Text_Utf8 (Control (IDC_A_STATUS), utf8);
	return ;
}


bool
AssistantPageClass::Needs_Other_Tunnel (const AssistantPageClass &busy)
{
	const AssistantConnection &mine = Settings.Current ();
	const AssistantConnection &other = busy.TurnConnection;
	return mine.UseSsh && other.UseSsh && (mine.SshLogin != other.SshLogin || mine.SshPort != other.SshPort ||
		mine.SshKey != other.SshKey || mine.BaseUrl != other.BaseUrl);
}


void
AssistantPageClass::Begin_Closing (void)
{
	::InterlockedExchange (&Closing, 1);
	Agent.Cancel ();
	return ;
}


void
AssistantPageClass::Fill_Connections (void)
{
	HWND combo = Control (IDC_A_CONNECTION);
	::SendMessage (combo, CB_RESETCONTENT, 0, 0);
	for (size_t index = 0; index < Settings.Connections.size (); index ++) {
		::SendMessageW (combo, CB_ADDSTRING, 0, (LPARAM)Utf8_To_Wide (Settings.Connections[index].Display_Name ()).c_str ());
	}
	::SendMessage (combo, CB_SETCURSEL, Settings.CurrentIndex, 0);
	return ;
}


void
AssistantPageClass::OnSize (UINT type, int cx, int cy)
{
	CDialog::OnSize (type, cx, cy);
	Layout ();
	return ;
}


void
AssistantPageClass::Layout (void)
{
	if (Control (IDC_A_STATUS) == NULL) {
		return ;
	}
	CRect rect;
	GetClientRect (&rect);
	int width = rect.Width ();
	int height = rect.Height ();
	const int margin = Ui_Scale (4);
	const int row = Ui_Scale (23);
	const int button = Ui_Scale (70);
	const int status = Ui_Scale (16);
	int inner = width - margin * 2;

	::MoveWindow (Control (IDC_A_CONNECTION), margin, margin, inner - button - margin, Ui_Scale (300), TRUE);
	::MoveWindow (Control (IDC_A_SETTINGS), width - margin - button, margin, button, row, TRUE);

	int bottom = height - margin;
	::MoveWindow (Control (IDC_A_STATUS), margin, bottom - status, inner, status, TRUE);
	bottom -= status + margin;
	int narrow = (inner - margin * 3) / 4;
	narrow = (narrow < button) ? narrow : button;
	::MoveWindow (Control (IDC_A_SEND), margin, bottom - row, narrow, row, TRUE);
	::MoveWindow (Control (IDC_A_STOP), margin * 2 + narrow, bottom - row, narrow, row, TRUE);
	::MoveWindow (Control (IDC_A_HISTORY), width - margin * 2 - narrow * 2, bottom - row, narrow, row, TRUE);
	::MoveWindow (Control (IDC_A_ATTACH), width - margin - narrow, bottom - row, narrow, row, TRUE);
	bottom -= row + margin;
	int input_height = Ui_Scale (70);
	::MoveWindow (Control (IDC_A_INPUT), margin, bottom - input_height, inner, input_height, TRUE);
	bottom -= input_height + margin;

	int count = (int)Attachments.size ();
	if (count > 0) {
		const int chip = Ui_Scale (30);
		int per_row = (inner + margin) / (Ui_Scale (140) + margin);
		per_row = (per_row < 1) ? 1 : per_row;
		int rows = (count + per_row - 1) / per_row;
		int chip_width = (inner + margin) / per_row - margin;
		int chips_top = bottom - rows * (chip + 2) + 2;
		for (int index = 0; index < count; index ++) {
			::MoveWindow (Control (IDC_A_CHIP + index), margin + (index % per_row) * (chip_width + margin),
				chips_top + (index / per_row) * (chip + 2), chip_width, chip, TRUE);
		}
		bottom = chips_top - margin;
	}
	::MoveWindow (Control (IDC_A_CONTEXT), margin, bottom - row, inner - (button + margin) * 2, row, TRUE);
	::MoveWindow (Control (IDC_A_UNDO), width - margin - button * 2 - margin, bottom - row, button, row, TRUE);
	::MoveWindow (Control (IDC_A_NEW), width - margin - button, bottom - row, button, row, TRUE);
	bottom -= row + margin;

	int top = margin + row + margin;

	if (Card.Is_Open ()) {
		int card = Card.Height_For (inner, bottom - top - Ui_Scale (60) - margin);
		Card.Place (margin, bottom - card, inner, card);
		bottom -= card + margin;
	}
	::MoveWindow (Control (IDC_A_TRANSCRIPT), margin, top, inner, (bottom > top + 20) ? bottom - top : 20, TRUE);
	return ;
}


void
AssistantPageClass::Update_Buttons (void)
{
	bool busy = (Busy != 0);
	::EnableWindow (Control (IDC_A_SEND), !busy);
	::EnableWindow (Control (IDC_A_STOP), busy);
	::EnableWindow (Control (IDC_A_CONNECTION), !busy);
	::EnableWindow (Control (IDC_A_SETTINGS), !busy);
	::EnableWindow (Control (IDC_A_NEW), !busy);
	::EnableWindow (Control (IDC_A_HISTORY), !busy);
	::EnableWindow (Control (IDC_A_UNDO), !busy && (UndoAfter > UndoBefore || PresetUndoAfter > PresetUndoBefore));
	return ;
}


void
AssistantPageClass::Update_Idle_Status (void)
{
	const AssistantConnection &connection = Settings.Current ();
	std::string text = "Ready: " + connection.Title;
	if (connection.KeyRequired && !Key_Exists (connection.Id)) {
		text += " (no API key yet: open Settings)";
	} else if (connection.UseSsh) {
		text += " over SSH to " + (connection.SshLogin.empty () ? std::string ("(no login set)") : connection.SshLogin);
	}
	Set_Text_Utf8 (Control (IDC_A_STATUS), text);
	return ;
}


void
AssistantPageClass::Append (const std::wstring &text)
{
	HWND transcript = Control (IDC_A_TRANSCRIPT);
	int length = ::GetWindowTextLengthW (transcript);
	::SendMessageW (transcript, EM_SETSEL, length, length);
	::SendMessageW (transcript, EM_REPLACESEL, FALSE, (LPARAM)text.c_str ());
	::SendMessageW (transcript, EM_SCROLLCARET, 0, 0);
	return ;
}


static std::wstring
With_Crlf (const std::wstring &text)
{
	std::wstring out;
	out.reserve (text.size () + 16);
	for (size_t index = 0; index < text.size (); index ++) {
		if (text[index] == L'\n' && (index == 0 || text[index - 1] != L'\r')) {
			out += L'\r';
		}
		out += text[index];
	}
	return out;
}


void
AssistantPageClass::Append_Utf8 (char kind, const std::string &utf8)
{
	std::wstring text = With_Crlf (Utf8_To_Wide (utf8));
	PlaceStruct place;
	Remember_Place (place);
	place.Follow = place.Follow || kind == 'u';
	End_Partial (kind == 'a');
	if (LastKind == 't' && kind != 't') {
		Append (L"\r\n");
	}
	LastKind = kind;
	switch (kind) {
		case 'u':	Append (L"You:\r\n" + text + L"\r\n\r\n");		break;
		case 'a':	Append (Utf8_To_Wide (TurnConnection.Title) + L":\r\n" + text + L"\r\n\r\n");	break;
		case 't':	Append (L"    > " + text + L"\r\n");				break;
		case 'e':	Append (L"[Problem] " + text + L"\r\n\r\n");	break;
		default:		Append (L"[" + text + L"]\r\n\r\n");			break;
	}
	Return_To_Place (place);
	return ;
}


void
AssistantPageClass::Remember_Place (PlaceStruct &place)
{
	HWND transcript = Control (IDC_A_TRANSCRIPT);
	place.Start = place.End = 0;
	::SendMessageW (transcript, EM_GETSEL, (WPARAM)&place.Start, (LPARAM)&place.End);
	place.Top = (int)::SendMessage (transcript, EM_GETFIRSTVISIBLELINE, 0, 0);
	RECT view = { 0 };
	::SendMessage (transcript, EM_GETRECT, 0, (LPARAM)&view);
	LRESULT below = ::SendMessage (transcript, EM_CHARFROMPOS, 0, MAKELPARAM (view.left + 1, view.bottom - 2));
	int lines = (int)::SendMessage (transcript, EM_GETLINECOUNT, 0, 0);
	place.Follow = (place.Start == place.End) && HIWORD (below) + 3 >= lines % 65536;
	::SendMessage (transcript, WM_SETREDRAW, FALSE, 0);
	return ;
}


void
AssistantPageClass::Return_To_Place (const PlaceStruct &place)
{
	HWND transcript = Control (IDC_A_TRANSCRIPT);
	if (place.Follow) {
		::SendMessage (transcript, WM_VSCROLL, SB_BOTTOM, 0);
	} else {
		::SendMessageW (transcript, EM_SETSEL, place.Start, place.End);
		::SendMessage (transcript, EM_LINESCROLL, 0, place.Top - (int)::SendMessage (transcript, EM_GETFIRSTVISIBLELINE, 0, 0));
	}
	::SendMessage (transcript, WM_SETREDRAW, TRUE, 0);
	::InvalidateRect (transcript, NULL, TRUE);
	return ;
}


void
AssistantPageClass::Append_Partial (const std::string &utf8)
{
	PlaceStruct place;
	Remember_Place (place);
	std::wstring text = With_Crlf (Utf8_To_Wide (utf8));
	if (PartialStart < 0) {
		PartialStart = ::GetWindowTextLengthW (Control (IDC_A_TRANSCRIPT));
		std::wstring head = (LastKind == 't') ? L"\r\n" : L"";
		head += Utf8_To_Wide (TurnConnection.Title) + L":\r\n";
		text = head + text;
	}
	Append (text);
	Return_To_Place (place);
	return ;
}


void
AssistantPageClass::End_Partial (bool remove)
{
	if (PartialStart < 0) {
		return ;
	}
	HWND transcript = Control (IDC_A_TRANSCRIPT);
	if (remove) {
		int length = ::GetWindowTextLengthW (transcript);
		::SendMessageW (transcript, EM_SETSEL, PartialStart, length);
		::SendMessageW (transcript, EM_REPLACESEL, FALSE, (LPARAM)L"");
		PartialStart = -1;
	} else {
		PartialStart = -1;
		LastKind = 'a';
		Append (L"\r\n\r\n");
	}
	return ;
}


void
AssistantPageClass::Say (char kind, const std::string &utf8)
{
	Chat.Add (kind, utf8);
	Append_Utf8 (kind, utf8);
	return ;
}


void
AssistantPageClass::Save_Chat (void)
{
	std::string error;
	if (KeepChats && !Chat.Save (Agent, TurnKey, error) && !SaveFailed) {
		SaveFailed = true;
		::PostMessage (m_hWnd, WM_ASSIST_SAVE_FAILED, 0, (LPARAM)new std::string (error));
	}
	return ;
}


void
AssistantPageClass::Open_Chat (const std::string &id, bool at_start)
{
	AJson state;
	std::string error;
	if (!Chat.Load (id, state, error)) {
		if (at_start) {
			Append_Utf8 ('n', "The last chat could not be opened: " + error + ".");
		} else {
			Append_Utf8 ('e', "Could not open the chat: " + error);
		}
		return ;
	}

	::SetWindowTextW (Control (IDC_A_TRANSCRIPT), L"");
	LastKind = 0;
	PartialStart = -1;
	UndoBefore = UndoAfter = 0;
	PresetUndoBefore = PresetUndoAfter = 0;

	int match = -1;
	for (size_t index = 0; index < Settings.Connections.size (); index ++) {
		if (AssistantAgentClass::Chat_Key (Settings.Connections[index]) == Chat.Info ().Key) {
			match = (int)index;
			TurnConnection = Settings.Connections[index];
		}
	}
	if (match < 0) {
		TurnConnection.Title = Chat.Info ().Service;
	}
	const std::vector<AssistantChatClass::EntryStruct> &entries = Chat.Entries ();
	for (size_t index = 0; index < entries.size (); index ++) {
		if (entries[index].Kind != 'r') {
			Append_Utf8 (entries[index].Kind, entries[index].Text);
		}
	}

	if (match >= 0) {
		Agent.Set_State (Chat.Info ().Key, state);
		if (Settings.CurrentIndex != match) {
			Settings.CurrentIndex = match;
			Settings.Save ();
			Tabs->Settings_Saved (this);
			::SendMessage (Control (IDC_A_CONNECTION), CB_SETCURSEL, match, 0);
		}
		Append_Utf8 ('n', (at_start && OneOfSeveral) ? "This chat was open last time. You can go on with it. The AI does not know what changed in the level since." :
			at_start ? "This is your last chat. You can go on with it, or press New chat. The AI does not know what changed in the level since." :
			"You can go on with this chat. The AI does not know what changed in the level since.");
	} else {
		Agent.Reset ();
		Append_Utf8 ('n', "You can only read this chat: it was held with " + Chat.Info ().Service + ", which is no longer set up that way. A new message starts a new chat.");
	}
	Update_Buttons ();
	Update_Idle_Status ();
	Tabs->Page_Changed (this);
	return ;
}


void
AssistantPageClass::On_History (void)
{
	if (Busy != 0) {
		return ;
	}
	Tabs->Show_History (this);
	return ;
}


void
AssistantPageClass::Show_Partial (const std::string &utf8)
{
	if (Closing == 0) {
		::PostMessage (m_hWnd, WM_ASSIST_PARTIAL, 0, (LPARAM)new std::string (utf8));
	}
	return ;
}


void
AssistantPageClass::Drop_Partial (void)
{
	if (Closing == 0) {
		::PostMessage (m_hWnd, WM_ASSIST_PARTIAL, 0, 0);
	}
	return ;
}


std::string
AssistantPageClass::Digest (size_t limit)
{
	return Chat.Digest (limit);
}


void
AssistantPageClass::Record_Result (const std::string &utf8)
{
	Chat.Add_Result (utf8);
	return ;
}


void
AssistantPageClass::Save_Point (void)
{
	if (Chat.Since_Save () >= 5000) {
		Save_Chat ();
	}
	return ;
}


void
AssistantPageClass::Show (char kind, const std::string &utf8)
{
	Chat.Add (kind, utf8);
	if (Closing == 0) {
		::PostMessage (m_hWnd, WM_ASSIST_SHOW, (WPARAM)kind, (LPARAM)new std::string (utf8));
	}
	return ;
}


void
AssistantPageClass::Status (const std::string &utf8)
{
	if (Closing == 0) {
		::PostMessage (m_hWnd, WM_ASSIST_STATUS, 0, (LPARAM)new std::string (utf8));
	}
	return ;
}


void
AssistantPageClass::Run_Tool (const AssistantToolCall &call, AssistantToolResult &result)
{
	if (EditorLibrary_Is_Tool (call.Name)) {
		DWORD wait = WAIT_TIMEOUT;
		while (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) {
			if (Closing != 0 || Agent.Cancel_Flag () != 0) {
				result.IsError = true;
				result.Text = "stopped";
				return ;
			}
			wait = ::WaitForSingleObject (LibraryTurn, 100);
		}
		for (bool first = true; EditorLibrary_Worker_Step (call, Agent.Cancel_Flag (), first, result); first = false) {
			Run_On_Editor (call, result);
		}
		::ReleaseMutex (LibraryTurn);
		return ;
	}
	AssistantMission_Wait (call.Name, call.Arguments, Agent.Cancel_Flag ());
	Run_On_Editor (call, result);
	return ;
}


void
AssistantPageClass::Run_On_Editor (const AssistantToolCall &call, AssistantToolResult &result)
{
	ToolJobStruct job = { &call, &result, false };
	result.Answers.clear ();
	for (;;) {
		if (Closing != 0) {
			result.IsError = true;
			result.Text = "the editor is closing";
			return ;
		}
		job.Busy = false;
		::SendMessage (m_hWnd, WM_ASSIST_RUN_TOOL, 0, (LPARAM)&job);
		if (!job.Busy && result.Question.Choices.empty ()) {
			return ;
		}
		if (!job.Busy) {
			if (!Wait_For_Answer ()) {
				result.Question = AssistantQuestion ();
				result.IsError = true;
				result.Text = (Closing != 0) ? "the editor is closing" : "the user stopped the assistant instead of answering";
				return ;
			}
			result.Answers.push_back (LastAnswer);
			continue;
		}
		::Sleep (300);
	}
}


bool
AssistantPageClass::Wait_For_Answer (void)
{
	while (::WaitForSingleObject (Answered, 100) != WAIT_OBJECT_0) {
		if (Closing != 0) {
			return false;
		}
		if (Agent.Cancel_Flag () != 0 || QuestionsOff != 0) {
			::SendMessage (m_hWnd, WM_ASSIST_DROP_QUESTION, 0, 0);
			return false;
		}
	}
	return true;
}


void
AssistantPageClass::Allow_Questions (bool allow)
{
	::InterlockedExchange (&QuestionsOff, allow ? 0 : 1);
	return ;
}


void
AssistantPageClass::Show_Question (const AssistantQuestion &question)
{
	::ResetEvent (Answered);
	Card.Open (question);
	Card.Set_Typed (::GetWindowTextLengthW (Control (IDC_A_INPUT)) > 0);

	PlaceStruct place;
	Remember_Place (place);
	Layout ();
	Return_To_Place (place);
	Set_Text_Utf8 (Control (IDC_A_STATUS), "The assistant waits for your answer.");
	Mark_Question (true);
	if (!TestSpec.empty ()) {
		SetTimer (2, 1000, NULL);
	}
	return ;
}


void
AssistantPageClass::Take_Answer (void)
{
	if (!Card.Is_Open ()) {
		return ;
	}
	const AssistantQuestion question = Card.Question ();
	AssistantAnswer answer;
	answer.Question = question.Text;
	answer.Choice = Card.Answer ();
	if (answer.Choice < 0) {
		HWND input = Control (IDC_A_INPUT);
		answer.Text = Trim (Get_Text_Utf8 (input));
		if (answer.Text.empty ()) {
			return ;
		}
		::SetWindowTextW (input, L"");
	}
	Close_Question ();
	Say ('n', question.Text + "\nYour answer: " + ((answer.Choice < 0) ? answer.Text : question.Choices[answer.Choice].Label));
	Set_Text_Utf8 (Control (IDC_A_STATUS), "Working...");
	LastAnswer = answer;
	::SetEvent (Answered);
	return ;
}


void
AssistantPageClass::Close_Question (void)
{
	if (!Card.Is_Open ()) {
		return ;
	}
	HWND focus = ::GetFocus ();
	bool inside = focus != NULL && ::IsChild (Card.m_hWnd, focus);
	Card.Close ();
	if (inside) {
		::SetFocus (Control (IDC_A_INPUT));
	}
	PlaceStruct place;
	Remember_Place (place);
	Layout ();
	Return_To_Place (place);
	Mark_Question (false);
	return ;
}


void
AssistantPageClass::Mark_Question (bool open)
{
	Tabs->Page_Changed (this);
	if (!open && Tabs->Any_Question ()) {
		return ;
	}
	CWnd *main = ::AfxGetMainWnd ();
	if (main == NULL || ::Is_Hidden_Run ()) {
		return ;
	}
	if (open) {
		main->SendMessage (WM_SETMESSAGESTRING, 0, (LPARAM)"The assistant has a question for you: see the Assistant tab.");
	} else {
		main->SendMessage (WM_SETMESSAGESTRING, AFX_IDS_IDLEMESSAGE, 0);
	}
	if (!open || ::GetForegroundWindow () != main->m_hWnd) {
		FLASHWINFO flash = { sizeof (flash), main->m_hWnd, (DWORD)(open ? (FLASHW_TRAY | FLASHW_TIMERNOFG) : FLASHW_STOP), 0, 0 };
		::FlashWindowEx (&flash);
	}
	return ;
}


UINT __cdecl
AssistantPageClass::Worker_Proc (LPVOID param)
{
	AssistantPageClass *page = (AssistantPageClass *)param;
	page->Agent.Run_Turn (page->TurnConnection, page->TurnKey, page->TurnSteps, page->TurnText,
		page->TurnAttachments, *page);
	page->Save_Chat ();
	if (page->Closing == 0) {
		::PostMessage (page->m_hWnd, WM_ASSIST_DONE, 0, 0);
	}
	return 0;
}


LRESULT
AssistantPageClass::WindowProc (UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message) {
		case WM_ASSIST_SHOW:
		{
			std::string *text = (std::string *)lParam;
			Append_Utf8 ((char)wParam, *text);
			delete text;
			return 0;
		}

		case WM_ASSIST_PARTIAL:
		{
			std::string *text = (std::string *)lParam;
			if (text != NULL) {
				Append_Partial (*text);
				delete text;
			} else {
				PlaceStruct place;
				Remember_Place (place);
				End_Partial (true);
				Return_To_Place (place);
			}
			return 0;
		}

		case WM_ASSIST_SAVE_FAILED:
		{
			std::string *text = (std::string *)lParam;
			Append_Utf8 ('n', "This chat is not being saved: " + *text + ".");
			delete text;
			return 0;
		}

		case WM_ASSIST_STATUS:
		{
			std::string *text = (std::string *)lParam;
			Set_Text_Utf8 (Control (IDC_A_STATUS), *text);
			delete text;
			return 0;
		}

		case WM_ASSIST_RUN_TOOL:
		{
			ToolJobStruct *job = (ToolJobStruct *)lParam;
			if (Closing != 0) {
				job->Result->IsError = true;
				job->Result->Text = "the editor is closing";
				return 0;
			}
			CWnd *main = ::AfxGetMainWnd ();
			if ((main != NULL && !main->IsWindowEnabled ()) || ToolRuns || EditorWorkClass::Is_Active ()) {
				job->Busy = true;
				return 0;
			}
			job->Result->CanAsk = TestSpec.empty () ? (::Is_Hidden_Run () ?
				(::GetEnvironmentVariableA ("LEVELEDIT_TEST_CARDS", NULL, 0) != 0) : !::Is_Unattended_Run ()) : Test_Has_Answers (TestSpec);
			int undo[2] = { 0, 0 };
			int preset_undo[2] = { 0, 0 };
			AssistantToolsClass::Undo_Counts (undo[0], preset_undo[0]);
			ToolRuns = true;
			if (!EditorToolRunClass::Is_Running ()) {
				EditorJobsClass::Clear_Cancel ();
			}
			EditorWorkClass::Set_Stop_Button (Control (IDC_A_STOP));
			AssistantToolsClass::Run (*job->Call, Settings.ConfirmWrites, *job->Result);
			EditorWorkClass::Set_Stop_Button (NULL);
			ToolRuns = false;
			AssistantToolsClass::Undo_Counts (undo[1], preset_undo[1]);
			if (undo[0] != undo[1] || preset_undo[0] != preset_undo[1]) {
				Tabs->Level_Changed_By (this);
			}
			if (!job->Result->Question.Choices.empty ()) {
				Show_Question (job->Result->Question);
			}
			return 0;
		}

		case WM_ASSISTANT_ANSWERED:
			Take_Answer ();
			return 0;

		case WM_ASSIST_DROP_QUESTION:
			if (Card.Is_Open ()) {
				std::string text = Card.Question ().Text;
				Close_Question ();
				Say ('n', text + "\nNot answered.");
			}
			return 0;

		case WM_DROPFILES:
			Add_Drop ((HDROP)wParam);
			return 0;

		case WM_DRAWITEM:
			if (wParam >= IDC_A_CHIP && wParam <= IDC_A_CHIP_LAST) {
				Draw_Attachment (*(const DRAWITEMSTRUCT *)lParam);
				return TRUE;
			}
			break;

		case WM_TIMER:
			if (wParam == 1) {
				CLevelEditDoc *doc = ::Get_Current_Document ();
				bool ready = !EditorBatchClass::Is_Pending () && doc != NULL && !doc->GetPathName ().IsEmpty ();
				if (ready || ::GetTickCount () - TestStarted > 120000) {
					KillTimer (1);
					Test_Start ();
				}
				return 0;
			}
			if (wParam == 2) {
				KillTimer (2);
				Test_Question ();
				return 0;
			}
			if (wParam == 3) {
				KillTimer (3);
				if (!TestSpec.empty () && Busy == 0 && ::GetWindowTextLengthW (Control (IDC_A_INPUT)) > 0) {
					Test_Log ("FAIL the message was not sent, the box has \"" + Get_Text_Utf8 (Control (IDC_A_INPUT)) + "\"");
					Test_Finish ();
				}
				return 0;
			}
			break;

		case WM_ASSIST_DONE:
		{
			if (Worker != NULL) {
				::WaitForSingleObject (Worker, 5000);
				::CloseHandle (Worker);
				Worker = NULL;
			}
			::InterlockedExchange (&Busy, 0);
			TurnAttachments.clear ();
			AssistantToolsClass::Undo_Counts (UndoAfter, PresetUndoAfter);
			Update_Buttons ();
			Update_Idle_Status ();
			Tabs->Page_Finished (this);
			if (!TestSpec.empty () && !Test_Next_Message ()) {
				Test_Finish ();
			}
			return 0;
		}
	}
	return CDialog::WindowProc (message, wParam, lParam);
}


BOOL
AssistantPageClass::OnCommand (WPARAM wParam, LPARAM lParam)
{
	int id = LOWORD (wParam);
	int code = HIWORD (wParam);
	if (id >= IDC_A_CHIP && id <= IDC_A_CHIP_LAST) {
		if (code == BN_CLICKED) {
			Remove_Attachment (id - IDC_A_CHIP);
		}
		return TRUE;
	}
	switch (id) {
		case IDC_A_INPUT:
			if (code == EN_CHANGE && Card.Is_Open ()) {
				Card.Set_Typed (::GetWindowTextLengthW (Control (IDC_A_INPUT)) > 0);
			}
			return TRUE;

		case IDC_A_ATTACH:	if (code == BN_CLICKED) { On_Attach (); }	return TRUE;
		case IDC_A_SEND:		if (code == BN_CLICKED) { On_Send (); }		return TRUE;
		case IDC_A_STOP:		if (code == BN_CLICKED) { On_Stop (); }		return TRUE;
		case IDC_A_UNDO:		if (code == BN_CLICKED) { On_Undo_Reply (); }	return TRUE;
		case IDC_A_NEW:		if (code == BN_CLICKED) { On_New_Chat (); }	return TRUE;
		case IDC_A_HISTORY:	if (code == BN_CLICKED) { On_History (); }	return TRUE;
		case IDC_A_SETTINGS:	if (code == BN_CLICKED) { On_Settings (); }	return TRUE;

		case IDC_A_CONTEXT:
			if (code == BN_CLICKED) {
				Settings.ShareContext = (::IsDlgButtonChecked (m_hWnd, IDC_A_CONTEXT) == BST_CHECKED);
				Settings.Save ();
				Tabs->Settings_Saved (this);
			}
			return TRUE;

		case IDC_A_CONNECTION:
			if (code == CBN_SELCHANGE) {
				int index = (int)::SendMessage (Control (IDC_A_CONNECTION), CB_GETCURSEL, 0, 0);
				if (index >= 0 && index < (int)Settings.Connections.size ()) {
					Settings.CurrentIndex = index;
					Settings.Save ();
					Tabs->Settings_Saved (this);
					Update_Idle_Status ();
				}
			}
			return TRUE;
	}
	return CDialog::OnCommand (wParam, lParam);
}


BOOL
AssistantPageClass::PreTranslateMessage (MSG *msg)
{
	if (msg->message >= WM_KEYFIRST && msg->message <= WM_KEYLAST) {
		HWND input = Control (IDC_A_INPUT);
		HWND transcript = Control (IDC_A_TRANSCRIPT);
		if (msg->hwnd == input || msg->hwnd == transcript || (Card.Is_Open () && msg->hwnd == Card.Text_Window ())) {
			if (!TestSpec.empty ()) {
				BYTE keys[256] = { 0 };
				::SetKeyboardState (keys);
			}
			bool control = (::GetKeyState (VK_CONTROL) & 0x8000) != 0;
			bool shift = (::GetKeyState (VK_SHIFT) & 0x8000) != 0;
			if (msg->message == WM_KEYDOWN && msg->hwnd == input && msg->wParam == VK_RETURN && !shift) {
				if (Busy == 0) {
					On_Send ();
				} else if (Card.Is_Open ()) {
					Set_Text_Utf8 (Control (IDC_A_STATUS), "Click an answer to the question first.");
				}
				return TRUE;
			}
			if (msg->message == WM_KEYDOWN && control && msg->wParam == 'A') {
				::SendMessage (msg->hwnd, EM_SETSEL, 0, -1);
				return TRUE;
			}
			if (msg->message == WM_KEYDOWN && msg->hwnd == input &&
				 ((control && msg->wParam == 'V') || (shift && msg->wParam == VK_INSERT)) && Paste_Attachments ()) {
				return TRUE;
			}
			if (msg->message == WM_KEYDOWN && msg->wParam == VK_TAB && control) {
				Tabs->Step (shift ? -1 : 1);
				return TRUE;
			}
			if (msg->message == WM_KEYDOWN && msg->wParam == VK_TAB) {
				return CDialog::PreTranslateMessage (msg);
			}
			if (msg->message == WM_SYSKEYDOWN || msg->message == WM_SYSKEYUP) {
				return CDialog::PreTranslateMessage (msg);
			}
			::TranslateMessage (msg);
			::DispatchMessage (msg);
			return TRUE;
		}
	}
	return CDialog::PreTranslateMessage (msg);
}


void
AssistantPageClass::Not_Sent (const std::string &reason)
{
	Append_Utf8 ('n', reason);
	if (!TestSpec.empty ()) {
		PostMessage (WM_ASSIST_DONE);
	}
	return ;
}


void
AssistantPageClass::On_Send (void)
{
	if (Busy != 0) {
		return ;
	}
	std::string text = Trim (Get_Text_Utf8 (Control (IDC_A_INPUT)));
	if (text.empty () && Attachments.empty ()) {
		return ;
	}

	bool pictures = false;
	std::string shown = text;
	std::string notes;
	const AssistantConnection &current = Settings.Current ();
	bool pdf_pages = Assistant_Pdf_Way (current) == PDF_PAGES;
	for (size_t index = 0; index < Attachments.size (); index ++) {
		const AssistantAttachment &attachment = Attachments[index];
		pictures = pictures || attachment.IsImage;
		shown += (shown.empty () ? "[attached: " : "\n[attached: ") + attachment.Name;
		if (attachment.IsImage) {
			char size[64];
			::sprintf (size, ", %d x %d", attachment.SourceWidth, attachment.SourceHeight);
			shown += size;
		} else if (attachment.IsPdf && attachment.Pages > 0) {
			char size[64];
			::sprintf (size, ", %d page%s", attachment.Pages, (attachment.Pages == 1) ? "" : "s");
			shown += size;
		}
		shown += "]";

		if (attachment.IsPdf && pdf_pages) {
			if (!current.Vision || attachment.Pictures.empty ()) {
				Not_Sent ("Not sent: " + current.Title + " cannot read PDFs" + (current.Vision ?
					", and the pages could not be turned into pictures. Choose another service or remove " :
					". It can get the pages as pictures if its model can see them: then tick \"The model can see pictures\" in "
					"Settings. Otherwise choose another service or remove ") + attachment.Name + ".");
				return ;
			}
			if ((int)attachment.Pictures.size () < attachment.Pages) {
				char line[128];
				::sprintf (line, " as pictures. Only the first %d of its %d pages were sent.", (int)attachment.Pictures.size (), attachment.Pages);
				notes += (notes.empty () ? "" : "\n") + current.Title + " takes " + attachment.Name + line;
			}
		}
		if (attachment.IsWord && ((!current.Vision && !attachment.Pictures.empty ()) || attachment.PicturesLeftOut > 0)) {
			notes += (notes.empty () ? "" : "\n") + ((!current.Vision && !attachment.Pictures.empty ()) ?
				"Only the text of " + attachment.Name + " was sent, because the model is set as one that cannot see pictures." :
				"Some pictures in " + attachment.Name + " could not be included.");
		}
	}
	if (pictures && !Settings.Current ().Vision) {
		Not_Sent ("Not sent: " + Settings.Current ().Title + " is set as a model that cannot see pictures. If it can, "
			"tick \"The model can see pictures\" in Settings. Otherwise choose another service or remove the pictures.");
		return ;
	}

	std::vector<AssistantPart> parts;
	Assistant_Parts (Attachments, current, parts);
	size_t bytes = 0;
	for (size_t index = 0; index < parts.size (); index ++) {
		bytes += parts[index].Base64.size ();
	}
	if (parts.size () > 20 || bytes > 19000000) {
		Not_Sent ((parts.size () > 20) ? "Not sent: that is more than 20 pictures and PDF pages for one message. Remove some and send them later." :
			"Not sent: the attachments are too large together (about 14 MB is the limit). Remove some and send them later.");
		return ;
	}
	if (text.empty ()) {
		text = "(No message, only the attachments.)";
	}
	if (Tabs->Other_Ssh_Busy (this)) {
		Not_Sent ("Not sent: a chat in another tab is using another SSH tunnel. Wait until its reply is complete.");
		return ;
	}

	TurnConnection = Settings.Current ();

	if (AssistantAgentClass::Chat_Key (TurnConnection) != Chat.Info ().Key) {
		bool started = Chat.Has_Messages ();
		Agent.Reset ();
		Chat.Start_New (TurnConnection);
		if (started) {
			Append_Utf8 ('n', KeepChats ? "The connection changed, so a new chat starts. The one above stays in History." :
				"The connection changed, so a new chat starts.");
		}
	}
	TurnKey.clear ();
	if (TestKeyGiven) {
		TurnKey = TestKey;
	} else {
		Key_Load (TurnConnection.Id, TurnKey);
	}
	TurnSteps = Settings.MaxSteps;
	TurnText = Settings.ShareContext ? AssistantToolsClass::Editor_Context () + text : text;
	if (Tabs->Others_Busy (this)) {
		TurnText = "[Another chat in this editor is changing the same level at this moment. Look objects up again before you change them.]\n" + TurnText;
	}

	Take_Attachments (TurnAttachments);

	::SetWindowTextW (Control (IDC_A_INPUT), L"");
	Say ('u', shown);
	if (!notes.empty ()) {
		Say ('n', notes);
	}

	AssistantToolsClass::Undo_Counts (UndoBefore, PresetUndoBefore);
	UndoAfter = UndoBefore;
	PresetUndoAfter = PresetUndoBefore;
	Mixed = false;

	Save_Chat ();

	::InterlockedExchange (&Busy, 1);
	Update_Buttons ();
	Tabs->Page_Changed (this);
	CWinThread *thread = ::AfxBeginThread (Worker_Proc, this, THREAD_PRIORITY_NORMAL, 0, CREATE_SUSPENDED);
	if (thread == NULL) {
		::InterlockedExchange (&Busy, 0);
		Append_Utf8 ('e', "could not start the assistant's thread");
		Update_Buttons ();
		Tabs->Page_Changed (this);
		return ;
	}
	thread->m_bAutoDelete = TRUE;
	::DuplicateHandle (::GetCurrentProcess (), thread->m_hThread, ::GetCurrentProcess (), &Worker, SYNCHRONIZE, FALSE, 0);
	thread->ResumeThread ();
	return ;
}


void
AssistantPageClass::On_Stop (void)
{
	if (Busy != 0) {
		Set_Text_Utf8 (Control (IDC_A_STATUS), "Stopping...");
		Agent.Cancel ();
		if (EditorWorkClass::Get_Stop_Button () == Control (IDC_A_STOP)) {
			EditorWorkClass::Stop ();
		}
	}
	return ;
}


void
AssistantPageClass::On_Undo_Reply (void)
{
	if (Mixed) {
		Append_Utf8 ('n', "Nothing was undone: a chat in another tab changed the level during this reply, so the changes are mixed. Use Edit > Undo instead.");
		return ;
	}
	int undo = 0;
	int preset_undo = 0;
	AssistantToolsClass::Undo_Counts (undo, preset_undo);
	if (undo != UndoAfter || preset_undo != PresetUndoAfter) {
		::MessageBoxW (m_hWnd, L"The level was changed after the assistant's reply, so its changes cannot be taken back "
			L"as one step. Use Edit > Undo instead.", L"Assistant", MB_OK | MB_ICONINFORMATION);
		return ;
	}

	std::string result;
	std::string error;
	int steps = 0;

	bool ok = true;
	while (ok && (UndoAfter > UndoBefore || PresetUndoAfter > PresetUndoBefore)) {
		bool object = UndoAfter > UndoBefore && (PresetUndoAfter <= PresetUndoBefore || UndoAfter > Preset_Undo_Object_Steps ());
		ok = EditorBatchClass::Run_Command (object ? "undo" : "preset-undo", result, error);
		if (ok) {
			steps ++;
			(object ? UndoAfter : PresetUndoAfter) --;
		}
	}
	char text[160];
	::sprintf (text, "Undid the last reply's changes (%d step%s). Files it saved or copied, if any, are still there.", steps,
		(steps == 1) ? "" : "s");
	if (!ok) {
		Append_Utf8 ('n', "Not all of it could be undone: " + Ansi_To_Utf8 (error));
	}
	UndoAfter = UndoBefore;
	PresetUndoAfter = PresetUndoBefore;
	Tabs->Level_Changed_By (this);
	Say ('n', text);
	Save_Chat ();
	Update_Buttons ();
	return ;
}


void
AssistantPageClass::On_New_Chat (void)
{
	if (Busy != 0) {
		return ;
	}
	Agent.Reset ();
	Chat.Start_New (Settings.Current ());
	::SetWindowTextW (Control (IDC_A_TRANSCRIPT), L"");
	LastKind = 0;
	PartialStart = -1;
	UndoBefore = UndoAfter = 0;
	PresetUndoBefore = PresetUndoAfter = 0;
	Append (L"New conversation.\r\n\r\n");
	Waiting.Id.erase ();
	Update_Buttons ();
	Tabs->Page_Changed (this);
	return ;
}


void
AssistantPageClass::On_Settings (void)
{
	if (Busy != 0) {
		return ;
	}
	AssistantSettingsDialogClass dialog (this, Settings);
	if (dialog.DoModal () == IDOK) {
		Fill_Connections ();
		Update_Idle_Status ();
		Tabs->Settings_Saved (this);
	}
	return ;
}


void
AssistantPageClass::On_Attach (void)
{
	std::vector<wchar_t> names (32768, L'\0');
	OPENFILENAMEW dialog = { 0 };
	dialog.lStructSize = sizeof (dialog);
	dialog.hwndOwner = ::GetAncestor (m_hWnd, GA_ROOT);
	dialog.lpstrFilter = L"Pictures, documents, models and sounds\0*.w3d;*.wav;*.mp3;*.docx;*.docm;*.doc;*.pdf;*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp;*.tga;*.dds;*.txt;*.log;*.ini;*.csv;*.json;*.xml;*.md;*.cpp;*.h\0"
		L"Pictures\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp;*.tga;*.dds\0Models, textures and sounds\0*.w3d;*.tga;*.dds;*.wav;*.mp3\0Word and PDF\0*.docx;*.docm;*.doc;*.pdf\0All files\0*.*\0";
	dialog.lpstrFile = &names[0];
	dialog.nMaxFile = (DWORD)names.size ();
	dialog.lpstrTitle = L"Attach pictures, documents, models or sounds";
	dialog.Flags = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
	if (!::GetOpenFileNameW (&dialog)) {
		return ;
	}

	std::vector<std::wstring> paths;
	std::wstring first = &names[0];
	const wchar_t *next = &names[0] + first.size () + 1;
	if (*next == 0) {
		paths.push_back (first);
	}
	for (; *next != 0; next += ::wcslen (next) + 1) {
		paths.push_back (first + ((first[first.size () - 1] == L'\\') ? L"" : L"\\") + next);
	}
	Add_Files (paths);
	return ;
}


void
AssistantPageClass::Add_Files (const std::vector<std::wstring> &paths)
{
	CWaitCursor wait;
	for (size_t index = 0; index < paths.size (); index ++) {
		AssistantAttachment attachment;
		HBITMAP thumbnail = NULL;
		std::string error;
		if (!Assistant_Load_Attachment (paths[index], attachment, thumbnail, error)) {
			Append_Utf8 ('n', "Could not attach " + attachment.Name + ": " + error + ".");
		} else if (!Add_Attachment (attachment, thumbnail)) {
			break;
		}
	}
	::SetFocus (Control (IDC_A_INPUT));
	return ;
}


void
AssistantPageClass::Add_Drop (HDROP drop)
{
	std::vector<std::wstring> paths;
	UINT count = ::DragQueryFileW (drop, 0xFFFFFFFF, NULL, 0);
	for (UINT index = 0; index < count; index ++) {
		std::vector<wchar_t> path (::DragQueryFileW (drop, index, NULL, 0) + 1);
		::DragQueryFileW (drop, index, &path[0], (UINT)path.size ());
		paths.push_back (&path[0]);
	}
	::DragFinish (drop);
	Add_Files (paths);
	return ;
}


bool
AssistantPageClass::Paste_Attachments (void)
{
	bool files = ::IsClipboardFormatAvailable (CF_HDROP) != FALSE;
	if (!files && (::IsClipboardFormatAvailable (CF_UNICODETEXT) || !::IsClipboardFormatAvailable (CF_BITMAP))) {
		return false;
	}
	if (!::OpenClipboard (m_hWnd)) {
		return false;
	}

	std::vector<std::wstring> paths;
	AssistantAttachment attachment;
	HBITMAP thumbnail = NULL;
	std::string error;
	bool picture = false;
	if (files) {
		HDROP drop = (HDROP)::GetClipboardData (CF_HDROP);
		UINT count = (drop != NULL) ? ::DragQueryFileW (drop, 0xFFFFFFFF, NULL, 0) : 0;
		for (UINT index = 0; index < count; index ++) {
			std::vector<wchar_t> path (::DragQueryFileW (drop, index, NULL, 0) + 1);
			::DragQueryFileW (drop, index, &path[0], (UINT)path.size ());
			paths.push_back (&path[0]);
		}
	} else {
		HBITMAP bitmap = (HBITMAP)::GetClipboardData (CF_BITMAP);
		picture = bitmap != NULL && Assistant_Attach_Bitmap (bitmap, "pasted picture", attachment, thumbnail, error);
	}
	::CloseClipboard ();

	if (files) {
		Add_Files (paths);
	} else if (picture) {
		Add_Attachment (attachment, thumbnail);
	} else {
		Append_Utf8 ('n', "Could not paste: " + (error.empty () ? std::string ("the clipboard could not be read") : error) + ".");
	}
	return true;
}


bool
AssistantPageClass::Add_Attachment (const AssistantAttachment &attachment, HBITMAP thumbnail)
{
	if (Attachments.size () >= ASSISTANT_MAX_ATTACHMENTS) {
		if (thumbnail != NULL) {
			::DeleteObject (thumbnail);
		}
		char text[96];
		::sprintf (text, "A message can have up to %d attachments; the rest were left out.", (int)ASSISTANT_MAX_ATTACHMENTS);
		Append_Utf8 ('n', text);
		return false;
	}
	Attachments.push_back (attachment);
	Thumbnails.push_back (thumbnail);
	Update_Attachments ();
	return true;
}


void
AssistantPageClass::Remove_Attachment (int index)
{
	if (index < 0 || index >= (int)Attachments.size ()) {
		return ;
	}
	if (Thumbnails[index] != NULL) {
		::DeleteObject (Thumbnails[index]);
	}
	Attachments.erase (Attachments.begin () + index);
	Thumbnails.erase (Thumbnails.begin () + index);
	Update_Attachments ();
	::SetFocus (Control (IDC_A_INPUT));
	return ;
}


void
AssistantPageClass::Take_Attachments (std::vector<AssistantAttachment> &attachments)
{
	attachments.clear ();
	attachments.swap (Attachments);
	for (size_t index = 0; index < Thumbnails.size (); index ++) {
		if (Thumbnails[index] != NULL) {
			::DeleteObject (Thumbnails[index]);
		}
	}
	Thumbnails.clear ();
	Update_Attachments ();
	return ;
}


void
AssistantPageClass::Update_Attachments (void)
{
	for (int index = 0; index < ASSISTANT_MAX_ATTACHMENTS; index ++) {
		HWND chip = Control (IDC_A_CHIP + index);
		bool used = index < (int)Attachments.size ();
		if (used) {
			Set_Text_Utf8 (chip, "Remove " + Attachments[index].Name);
		}
		::ShowWindow (chip, used ? SW_SHOWNA : SW_HIDE);
	}
	Layout ();
	::InvalidateRect (m_hWnd, NULL, TRUE);
	return ;
}


void
AssistantPageClass::Draw_Attachment (const DRAWITEMSTRUCT &draw)
{
	int index = (int)draw.CtlID - IDC_A_CHIP;
	if (index < 0 || index >= (int)Attachments.size ()) {
		return ;
	}
	RECT rect = draw.rcItem;
	bool pressed = (draw.itemState & ODS_SELECTED) != 0;
	::FillRect (draw.hDC, &rect, ::GetSysColorBrush (pressed ? COLOR_BTNFACE : COLOR_WINDOW));
	::FrameRect (draw.hDC, &rect, ::GetSysColorBrush (COLOR_BTNSHADOW));
	if (draw.itemState & ODS_FOCUS) {
		RECT focus = rect;
		::InflateRect (&focus, -1, -1);
		::DrawFocusRect (draw.hDC, &focus);
	}

	int left = rect.left + 2;
	int middle = (rect.top + rect.bottom) / 2;
	HGDIOBJ old_font = ::SelectObject (draw.hDC, (HFONT)::SendMessage (draw.hwndItem, WM_GETFONT, 0, 0));
	::SetBkMode (draw.hDC, TRANSPARENT);
	::SetTextColor (draw.hDC, ::GetSysColor (COLOR_WINDOWTEXT));

	int thumb = Ui_Scale (ASSISTANT_THUMB_SIZE);
	RECT box = { left, middle - thumb / 2, left + thumb, middle + thumb / 2 };
	if (Thumbnails[index] != NULL) {
		BITMAP info = { 0 };
		::GetObject (Thumbnails[index], sizeof (info), &info);
		HDC dc = ::CreateCompatibleDC (draw.hDC);
		HGDIOBJ old = ::SelectObject (dc, Thumbnails[index]);
		int width = Ui_Scale (info.bmWidth);
		int height = Ui_Scale (info.bmHeight);
		::SetStretchBltMode (draw.hDC, HALFTONE);
		::SetBrushOrgEx (draw.hDC, 0, 0, NULL);
		::StretchBlt (draw.hDC, left + (thumb - width) / 2, middle - height / 2, width, height,
			dc, 0, 0, info.bmWidth, info.bmHeight, SRCCOPY);
		::SelectObject (dc, old);
		::DeleteDC (dc);
	} else {
		::DrawTextW (draw.hDC, Attachments[index].GameFile == "model" ? L"w3d" : Attachments[index].GameFile == "sound" ? L"snd" : Attachments[index].GameFile == "texture" ? L"dds" : Attachments[index].IsImage ? L"img" : Attachments[index].IsPdf ? L"pdf" : Attachments[index].IsWord ? L"doc" : L"txt", -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	}

	RECT cross = { rect.right - Ui_Scale (18), rect.top, rect.right - 2, rect.bottom };
	::DrawTextW (draw.hDC, L"\x00D7", 1, &cross, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	RECT name = { box.right + 4, rect.top, cross.left - 2, rect.bottom };
	::DrawTextW (draw.hDC, Utf8_To_Wide (Attachments[index].Name).c_str (), -1, &name,
		DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
	::SelectObject (draw.hDC, old_font);
	return ;
}


void
AssistantPageClass::Wait_For_Worker (DWORD timeout_ms)
{
	if (Worker == NULL) {
		return ;
	}
	DWORD start = ::GetTickCount ();
	while (::GetTickCount () - start < timeout_ms) {
		DWORD wait = ::MsgWaitForMultipleObjects (1, &Worker, FALSE, 100, QS_SENDMESSAGE);
		if (wait == WAIT_OBJECT_0) {
			break;
		}
		MSG msg;
		::PeekMessage (&msg, NULL, 0, 0, PM_NOREMOVE);
	}
	::CloseHandle (Worker);
	Worker = NULL;
	return ;
}


void
AssistantPageClass::OnDestroy (void)
{
	::InterlockedExchange (&Closing, 1);
	Agent.Cancel ();
	Wait_For_Worker (10000);
	for (size_t index = 0; index < Thumbnails.size (); index ++) {
		if (Thumbnails[index] != NULL) {
			::DeleteObject (Thumbnails[index]);
		}
	}
	Thumbnails.clear ();
	Attachments.clear ();
	CDialog::OnDestroy ();
	return ;
}


static std::string
Spec (const std::string &file, const char *key, const char *def = "")
{
	char buffer[4096] = { 0 };
	::GetPrivateProfileStringA ("test", key, def, buffer, sizeof (buffer), file.c_str ());
	return buffer;
}


static bool
Test_Has_Answers (const std::string &spec)
{
	return !Spec (spec, "answers", "").empty ();
}


void
AssistantPageClass::Test_Question (void)
{
	if (!Card.Is_Open ()) {
		return ;
	}
	std::string answers = Spec (TestSpec, "answers", "") + "|";
	for (int skip = 0; skip < TestQuestions && answers.find ('|') != std::string::npos; skip ++) {
		answers.erase (0, answers.find ('|') + 1);
	}
	std::string answer = answers.substr (0, answers.find ('|'));
	TestQuestions ++;
	const AssistantQuestion question = Card.Question ();
	Test_Log ("question: " + question.Text);

	HWND input = Control (IDC_A_INPUT);
	::SetWindowTextW (input, L"");
	static const WPARAM keys[] = { 'Y', VK_SPACE, 'N', VK_RETURN, VK_ESCAPE, VK_RETURN, VK_SPACE };
	for (int index = 0; index < (int)(sizeof (keys) / sizeof (keys[0])); index ++) {
		MSG msg = { 0 };
		msg.hwnd = input;
		msg.message = WM_KEYDOWN;
		msg.wParam = keys[index];
		msg.lParam = 1 | (::MapVirtualKey ((UINT)keys[index], 0) << 16);
		if (!::AfxGetThread ()->PreTranslateMessage (&msg)) {
			::TranslateMessage (&msg);
			::DispatchMessage (&msg);
		}
	}
	MSG typed;
	while (::PeekMessage (&typed, input, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE)) {
		if (!::AfxGetThread ()->PreTranslateMessage (&typed)) {
			::DispatchMessage (&typed);
		}
	}
	std::string text = Get_Text_Utf8 (input);
	Test_Log (std::string ((Card.Is_Open () && Trim (text).size () == 3) ? "PASS" : "FAIL") + " typing left the question open, the message box has \"" + text + "\"");
	Test_Log (std::string ((::GetFocus () == NULL || !::IsChild (Card.m_hWnd, ::GetFocus ())) ? "PASS" : "FAIL") + " the question did not take the keyboard");

	if (TestQuestions == 2 && !Spec (TestSpec, "second_screenshot", "").empty ()) {
		Test_Screenshot (Spec (TestSpec, "second_screenshot", ""), false);
	}
	if (TestQuestions == 1 && !Spec (TestSpec, "question_screenshot", "").empty ()) {
		Test_Show_Page ();
		Test_Screenshot (Spec (TestSpec, "question_screenshot", ""));
	}

	if (answer == "stop") {
		On_Stop ();
		return ;
	}

	HWND button = NULL;
	if (answer.compare (0, 6, "typed:") == 0) {
		Set_Text_Utf8 (input, answer.substr (6));
		button = question.TakesText ? Card.Typed_Button () : NULL;
	} else {
		for (size_t index = 0; index < question.Choices.size (); index ++) {
			if (question.Choices[index].Label == answer) {
				button = Card.Button ((int)index);
			}
		}
	}
	if (button == NULL) {
		Test_Log ("FAIL the question has no answer \"" + answer + "\"");
		On_Stop ();
		return ;
	}

	Card.Open (question);
	::SendMessage (button, BM_CLICK, 0, 0);
	Test_Log (std::string (Card.Is_Open () ? "PASS" : "FAIL") + " a click as the question comes up does not answer it");
	::Sleep (800);
	::SendMessage (button, BM_CLICK, 0, 0);
	Test_Log (std::string (!Card.Is_Open () ? "PASS" : "FAIL") + " answered " + answer);
	if (!Spec (TestSpec, "answer_screenshot", "").empty ()) {
		Test_Screenshot (Spec (TestSpec, "answer_screenshot", ""), false);
	}
	std::string left = Get_Text_Utf8 (input);
	bool kept = (answer.compare (0, 6, "typed:") == 0) ? left.empty () : left == text;
	Test_Log (std::string (kept ? "PASS" : "FAIL") + " the message box after the answer: \"" + left + "\"");
	return ;
}


void
AssistantPageClass::Test_Log (const std::string &line)
{
	TestLog += line + "\r\n";
	return ;
}


void
AssistantPageClass::Test_Start (void)
{
	TestOut = Spec (TestSpec, "out", "assistant-test.log");
	Test_Log ("spec " + TestSpec);
	if (!Spec (TestSpec, "screenshot", "").empty ()) {
		Test_Show_Page ();
	}

	{
		AssistantSettingsClass copy = Settings;
		AssistantSettingsDialogClass dialog (this, copy);
		CDialog probe;
		BOOL created = probe.CreateIndirect (dialog.Template_Data (), this);
		int children = 0;
		if (created) {
			for (HWND child = ::GetWindow (probe.m_hWnd, GW_CHILD); child != NULL; child = ::GetWindow (child, GW_HWNDNEXT)) {
				children ++;
			}
			probe.DestroyWindow ();
		}
		char text[96];
		::sprintf (text, "%s settings dialog: %d controls", (created && children == 32) ? "PASS" : "FAIL", children);
		Test_Log (text);
	}

	if (!Spec (TestSpec, "forget_allowed", "").empty ()) {
		AssistantSettingsClass::Always_Allow ("selftest");
		int counts[3] = { AssistantSettingsClass::Count_Always_Allowed (), 0, 0 };
		for (int pass = 0; pass < 2; pass ++) {
			AssistantSettingsClass copy = Settings;
			AssistantSettingsDialogClass dialog (this, copy);
			if (dialog.CreateIndirect (dialog.Template_Data (), this)) {
				HWND button = ::GetDlgItem (dialog.m_hWnd, IDC_S_ASK_AGAIN);
				Test_Log ("button: " + Get_Text_Utf8 (button));
				::SendMessage (button, BM_CLICK, 0, 0);
				Test_Log ("button after the click: " + Get_Text_Utf8 (button));
				::SendMessage (dialog.m_hWnd, WM_COMMAND, (pass == 0) ? IDCANCEL : IDOK, 0);
				dialog.DestroyWindow ();
			}
			counts[pass + 1] = AssistantSettingsClass::Count_Always_Allowed ();
		}
		char text[96];
		::sprintf (text, "%s always allowed: %d, after Cancel %d, after OK %d", (counts[0] > 0 && counts[1] == counts[0] && counts[2] == 0) ? "PASS" : "FAIL", counts[0], counts[1], counts[2]);
		Test_Log (text);
	}

	{
		std::string error;
		std::string loaded;
		bool saved = Key_Save ("selftest", "sk-test-1234", error);
		bool read = Key_Load ("selftest", loaded) && loaded == "sk-test-1234";
		bool deleted = Key_Delete ("selftest") && !Key_Exists ("selftest");
		Test_Log (std::string ((saved && read && deleted) ? "PASS" : "FAIL") + " credential manager save/load/delete " + error);
	}

	{
		const AJson all = AssistantToolsClass::Describe_All ();
		int count = 0;
		for (size_t index = 0; index < all.Items.size (); index ++) {
			count += all.Items[index].Get_Bool ("always_sent") ? 1 : 0;
		}
		bool ok = (int)all.Items.size () == AssistantToolsClass::Count () && count > 0 && AssistantToolsClass::Anthropic_Tools ().Items.size () == (size_t)count &&
					 AssistantToolsClass::Responses_Tools ().Items.size () == (size_t)count &&
					 AssistantToolsClass::Chat_Tools ().Items.size () == (size_t)count;
		const AJson tools = AssistantToolsClass::Anthropic_Tools ();
		for (size_t index = 0; index < tools.Items.size (); index ++) {
			const AJson *schema = tools.Items[index].Get ("input_schema");
			if (schema == NULL || !schema->Is_Object () || schema->Get ("properties") == NULL) {
				ok = false;
				Test_Log ("FAIL bad schema for " + tools.Items[index].Get_String ("name"));
			}
		}
		char text[64];
		::sprintf (text, "%s %d tools with schemas", ok ? "PASS" : "FAIL", count);
		Test_Log (text);
	}

	std::string id = Spec (TestSpec, "connection", "");
	for (size_t index = 0; index < Settings.Connections.size (); index ++) {
		if (Settings.Connections[index].Id == id) {
			Settings.CurrentIndex = (int)index;
		}
	}
	AssistantConnection &connection = Settings.Current ();
	connection.BaseUrl = Spec (TestSpec, "base_url", connection.BaseUrl.c_str ());
	connection.Model = Spec (TestSpec, "model", connection.Model.c_str ());
	connection.Effort = Spec (TestSpec, "effort", connection.Effort.c_str ());
	connection.Vision = ::atoi (Spec (TestSpec, "vision", connection.Vision ? "1" : "0").c_str ()) != 0;
	connection.UseSsh = ::atoi (Spec (TestSpec, "ssh", connection.UseSsh ? "1" : "0").c_str ()) != 0;
	connection.SshLogin = Spec (TestSpec, "ssh_login", connection.SshLogin.c_str ());
	connection.SshPort = ::atoi (Spec (TestSpec, "ssh_port", "0").c_str ());
	connection.SshKey = Spec (TestSpec, "ssh_key", connection.SshKey.c_str ());
	Settings.ConfirmWrites = ::atoi (Spec (TestSpec, "confirm", "0").c_str ()) != 0;
	Settings.ShareContext = ::atoi (Spec (TestSpec, "share_context", "1").c_str ()) != 0;
	Settings.MaxSteps = ::atoi (Spec (TestSpec, "max_steps", "25").c_str ());
	char marker[] = "\x01none\x01";
	std::string key = Spec (TestSpec, "key", marker);
	TestKeyGiven = (key != marker);
	TestKey = TestKeyGiven ? key : std::string ();
	::SendMessage (Control (IDC_A_CONNECTION), CB_SETCURSEL, Settings.CurrentIndex, 0);
	Test_Log ("connection " + connection.Id + " " + connection.Model + " at " + connection.BaseUrl +
		(connection.UseSsh ? " over ssh " + connection.SshLogin : ""));

	if (::atoi (Spec (TestSpec, "list_models", "0").c_str ()) != 0) {
		std::vector<std::string> models;
		std::string error;
		DWORD start = ::GetTickCount ();
		bool ok = AssistantAgentClass::List_Models (connection, TestKey, models, error);
		char text[128];
		::sprintf (text, "%s list models: %u in %lu ms ", ok ? "PASS" : "FAIL", (unsigned)models.size (), ::GetTickCount () - start);
		std::string line = text + (ok ? (models.empty () ? std::string () : models[0]) : error);
		Test_Log (line);
	}

	if (!Spec (TestSpec, "attach", "").empty ()) {
		Test_Attach ();
	}

	std::string message = Spec (TestSpec, "message", "");
	if (message.empty ()) {
		Test_Finish ();
		return ;
	}
	Test_Send (message);
	return ;
}


void
AssistantPageClass::Test_Send (const std::string &message)
{
	TestStarted = ::GetTickCount ();
	std::string result;
	std::string error;
	EditorBatchClass::Run_Command ("list", result, error);
	AJson objects;
	if (AJson::Parse (Ansi_To_Utf8 (result), objects, error) && objects.Is_Array () && !objects.Items.empty ()) {
		char line[64];
		::sprintf (line, "select %d", (int)objects.Items[0].Get_Number ("id"));
		EditorBatchClass::Run_Command (line, result, error);
	}
	int preset_undo = 0;
	AssistantToolsClass::Undo_Counts (TestUndoBeforeKeys, preset_undo);
	HWND input = Control (IDC_A_INPUT);
	Set_Text_Utf8 (input, message);
	int length = ::GetWindowTextLengthW (input);
	::SendMessage (input, EM_SETSEL, length, length);
	::PostMessage (input, WM_KEYDOWN, VK_DELETE, 0);
	::PostMessage (input, WM_KEYDOWN, VK_RETURN, 0);
	SetTimer (3, 10000, NULL);
	return ;
}


bool
AssistantPageClass::Test_Next_Message (void)
{
	std::string message = Spec (TestSpec, "message2", "");
	if (TestMessage != 1 || message.empty ()) {
		return false;
	}
	TestMessage = 2;
	Test_Send (message);
	return true;
}


void
AssistantPageClass::Test_Attach (void)
{
	std::wstring list = Utf8_To_Wide (Spec (TestSpec, "attach", ""));
	size_t wanted = 1 - ::atoi (Spec (TestSpec, "attach_refused", "0").c_str ());
	for (size_t index = 0; index < list.size (); index ++) {
		if (list[index] == L'|') {
			list[index] = L'\0';
			wanted ++;
		}
	}
	list.append (2, L'\0');
	HGLOBAL memory = ::GlobalAlloc (GHND, sizeof (DROPFILES) + list.size () * sizeof (wchar_t));
	DROPFILES *files = (DROPFILES *)::GlobalLock (memory);
	files->pFiles = sizeof (DROPFILES);
	files->fWide = TRUE;
	::memcpy (files + 1, list.data (), list.size () * sizeof (wchar_t));
	::GlobalUnlock (memory);

	bool on_frame = ::atoi (Spec (TestSpec, "attach_on_frame", "0").c_str ()) != 0;
	CLevelEditDoc *doc = ::Get_Current_Document ();
	CString level = (doc != NULL) ? doc->GetPathName () : CString ();
	::SendMessage (on_frame ? ::AfxGetMainWnd ()->m_hWnd : m_hWnd, WM_DROPFILES, (WPARAM)memory, 0);
	if (on_frame) {
		doc = ::Get_Current_Document ();
		bool same = doc != NULL && !level.IsEmpty () && level == doc->GetPathName ();
		Test_Log (same ? "PASS drop on the main window: the level stayed open" : "FAIL drop on the main window: the level changed");
		Test_Log (::IsWindowVisible (Control (IDC_A_ATTACH)) || (GetStyle () & WS_VISIBLE) ? "PASS the Assistant tab is in front" :
			"FAIL the Assistant tab is not in front");
	}

	char text[256];
	::sprintf (text, "%s attached %u of %u files", (Attachments.size () == wanted) ? "PASS" : "FAIL", (unsigned)Attachments.size (),
		(unsigned)wanted);
	Test_Log (text);
	for (size_t index = 0; index < Attachments.size (); index ++) {
		const AssistantAttachment &attachment = Attachments[index];
		::sprintf (text, ": %s %dx%d sent as %dx%d, %u characters, thumbnail %s", !attachment.MediaType.empty () ? attachment.MediaType.c_str () : attachment.IsWord ? "word" : "text",
			attachment.SourceWidth, attachment.SourceHeight, attachment.Width, attachment.Height,
			(unsigned)(!attachment.MediaType.empty () ? attachment.Base64.size () : attachment.Text.size ()), (Thumbnails[index] != NULL) ? "yes" : "no");
		Test_Log ("  " + attachment.Name + text);
		if (attachment.IsPdf || attachment.IsWord) {
			::sprintf (text, "    %d pages, %d pictures, %d left out", attachment.Pages, (int)attachment.Pictures.size (), attachment.PicturesLeftOut);
			Test_Log (text);
		}
	}

	{
		HDC screen = ::GetDC (NULL);
		HBITMAP bitmap = ::CreateCompatibleBitmap (screen, 64, 48);
		::ReleaseDC (NULL, screen);
		AssistantAttachment attachment;
		HBITMAP thumbnail = NULL;
		std::string error;
		size_t before = Attachments.size ();
		bool ok = Assistant_Attach_Bitmap (bitmap, "pasted picture", attachment, thumbnail, error) &&
					 attachment.Width == 64 && attachment.Height == 48 && attachment.MediaType == "image/png";
		::DeleteObject (bitmap);
		ok = ok && Add_Attachment (attachment, thumbnail) && Attachments.size () == before + 1;
		if (ok) {
			::SendMessage (m_hWnd, WM_COMMAND, MAKEWPARAM (IDC_A_CHIP + (int)before, BN_CLICKED),
				(LPARAM)Control (IDC_A_CHIP + (int)before));
		}
		ok = ok && Attachments.size () == before;
		Test_Log (std::string (ok ? "PASS" : "FAIL") + " bitmap attached and removed " + error);
	}

	if (!Spec (TestSpec, "attach_screenshot", "").empty ()) {
		Test_Show_Page ();
		Test_Screenshot (Spec (TestSpec, "attach_screenshot", ""));
	}
	return ;
}


void
AssistantPageClass::Test_Show_Page (void)
{
	HWND bar = ::GetParent (::GetParent (m_hWnd));
	HWND tab = (bar != NULL) ? ::FindWindowEx (bar, NULL, WC_TABCONTROL, NULL) : NULL;
	if (tab != NULL) {
		int count = TabCtrl_GetItemCount (tab);
		for (int index = 0; index < count; index ++) {
			char name[64] = { 0 };
			TCITEM item = { 0 };
			item.mask = TCIF_TEXT;
			item.pszText = name;
			item.cchTextMax = sizeof (name);
			TabCtrl_GetItem (tab, index, &item);
			if (::_strnicmp (name, "Assistant", 9) == 0) {
				TabCtrl_SetCurSel (tab, index);
				NMHDR header = { 0 };
				header.hwndFrom = tab;
				header.idFrom = ::GetDlgCtrlID (tab);
				header.code = TCN_SELCHANGE;
				::SendMessage (bar, WM_NOTIFY, header.idFrom, (LPARAM)&header);
				break;
			}
		}
	}

	CWnd *main = ::AfxGetMainWnd ();
	if (main != NULL) {
		HWND frame = main->m_hWnd;
		::SetWindowLong (frame, GWL_EXSTYLE, ::GetWindowLong (frame, GWL_EXSTYLE) | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW);
		::SetLayeredWindowAttributes (frame, 0, 0, LWA_ALPHA);
		::ShowWindow (frame, SW_SHOWNOACTIVATE);
		::SetWindowPos (frame, HWND_BOTTOM, -6000, 0, 1600, 1000, SWP_NOACTIVATE);
	}
	return ;
}

void
AssistantPageClass::Test_Screenshot (const std::string &path, bool redraw)
{
	CWnd *main = ::AfxGetMainWnd ();
	if (main == NULL) {
		Test_Log ("FAIL screenshot: no main window");
		return ;
	}
	HWND frame = main->m_hWnd;
	if (redraw) {
		main->RedrawWindow (NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
	} else {
		MSG msg;
		DWORD start = ::GetTickCount ();
		while (::GetTickCount () - start < 1000) {
			while (::PeekMessage (&msg, NULL, WM_PAINT, WM_PAINT, PM_REMOVE)) {
				::DispatchMessage (&msg);
			}
			::Sleep (20);
		}
	}
	::GdiFlush ();
	::Sleep (250);
	RECT rect;
	::GetWindowRect (frame, &rect);
	int width = rect.right - rect.left;
	int height = rect.bottom - rect.top;
	HDC screen = ::GetDC (NULL);
	HDC dc = ::CreateCompatibleDC (screen);
	HBITMAP bitmap = ::CreateCompatibleBitmap (screen, width, height);
	HGDIOBJ old = ::SelectObject (dc, bitmap);
	BOOL printed = ::PrintWindow (frame, dc, 2);
	::SelectObject (dc, old);

	BITMAPINFOHEADER info = { 0 };
	info.biSize = sizeof (info);
	info.biWidth = width;
	info.biHeight = height;
	info.biPlanes = 1;
	info.biBitCount = 24;
	info.biCompression = BI_RGB;
	int stride = ((width * 3) + 3) & ~3;
	std::string pixels (stride * height, '\0');
	::GetDIBits (dc, bitmap, 0, height, &pixels[0], (BITMAPINFO *)&info, DIB_RGB_COLORS);
	::DeleteObject (bitmap);
	::DeleteDC (dc);
	::ReleaseDC (NULL, screen);

	BITMAPFILEHEADER file_header = { 0 };
	file_header.bfType = 0x4D42;
	file_header.bfOffBits = sizeof (file_header) + sizeof (info);
	file_header.bfSize = file_header.bfOffBits + (DWORD)pixels.size ();
	FILE *file = ::fopen (path.c_str (), "wb");
	if (file != NULL) {
		::fwrite (&file_header, sizeof (file_header), 1, file);
		::fwrite (&info, sizeof (info), 1, file);
		::fwrite (pixels.data (), 1, pixels.size (), file);
		::fclose (file);
	}
	char text[128];
	::sprintf (text, "%s screenshot %dx%d", (printed && file != NULL) ? "PASS" : "FAIL", width, height);
	Test_Log (text);
	return ;
}

void
AssistantPageClass::Test_Finish (void)
{
	if (TestStarted != 0 && !Spec (TestSpec, "message", "").empty ()) {
		char text[96];
		::sprintf (text, "turn finished in %lu ms; undo steps %d -> %d, preset undo %d -> %d", ::GetTickCount () - TestStarted,
			UndoBefore, UndoAfter, PresetUndoBefore, PresetUndoAfter);
		Test_Log (text);
		::sprintf (text, "%s keys typed in the chat did not reach the level (undo steps %d before the keys, %d at send)",
			(TestUndoBeforeKeys == UndoBefore) ? "PASS" : "FAIL", TestUndoBeforeKeys, UndoBefore);
		Test_Log (text);
		if (!Spec (TestSpec, "screenshot", "").empty ()) {
			Test_Screenshot (Spec (TestSpec, "screenshot", ""));
		}
		if (::atoi (Spec (TestSpec, "undo_reply", "0").c_str ()) != 0) {
			int before = UndoBefore;
			int presets_before = PresetUndoBefore;
			On_Undo_Reply ();
			int undo = 0;
			int preset_undo = 0;
			AssistantToolsClass::Undo_Counts (undo, preset_undo);
			::sprintf (text, "%s undo reply: undo steps now %d (was %d before the turn)", (undo == before && preset_undo == presets_before) ? "PASS" : "FAIL", undo, before);
			Test_Log (text);
		}
	}

	Test_Log ("---- transcript ----");
	TestLog += Get_Text_Utf8 (Control (IDC_A_TRANSCRIPT));
	FILE *file = ::fopen (TestOut.c_str (), "wb");
	if (file != NULL) {
		::fwrite (TestLog.data (), 1, TestLog.size (), file);
		::fclose (file);
	}

	TestSpec.clear ();
	::Set_Modified (false);
	PresetMgrClass::Set_Presets_Dirty (false);
	if (::AfxGetMainWnd () != NULL) {
		::AfxGetMainWnd ()->PostMessage (WM_CLOSE);
	}
	return ;
}
