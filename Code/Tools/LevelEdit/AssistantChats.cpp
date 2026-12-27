// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "AssistantChats.h"
#include "DialogTemplate.h"
#include <stdio.h>
#include <algorithm>

using namespace AssistantNet;

static const size_t					MAX_STATE = 8000000;
static const size_t					MAX_SHOWN = 2000000;
static const size_t					MAX_CHATS = 50;
static const unsigned __int64		MAX_TOTAL = 200000000;
static const char						EXTENSION[] = ".chat";


std::string
AssistantChatClass::Folder (void)
{
	std::string folder = Settings_Folder () + "\\chats";
	::CreateDirectoryA (folder.c_str (), NULL);
	return folder;
}


static std::string
Chat_Path (const std::string &id)
{
	return AssistantChatClass::Folder () + "\\" + id + EXTENSION;
}


static bool
File_Time (const std::string &path, FILETIME &time)
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	if (!::GetFileAttributesExA (path.c_str (), GetFileExInfoStandard, &data)) {
		return false;
	}
	time = data.ftLastWriteTime;
	return true;
}


static bool
Write_Safely (const std::string &path, const std::string &data, std::string &error)
{
	std::string temp = path + ".tmp";
	HANDLE file = ::CreateFileA (temp.c_str (), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	bool ok = (file != INVALID_HANDLE_VALUE);
	if (ok) {
		DWORD written = 0;
		ok = ::WriteFile (file, data.data (), (DWORD)data.size (), &written, NULL) && written == data.size () && ::FlushFileBuffers (file);
	}
	DWORD code = ::GetLastError ();
	if (file != INVALID_HANDLE_VALUE) {
		::CloseHandle (file);
	}
	if (ok) {
		ok = ::MoveFileExA (temp.c_str (), path.c_str (), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
		code = ::GetLastError ();
	}
	if (!ok) {
		::DeleteFileA (temp.c_str ());
		char text[64];
		::sprintf (text, " (Windows error %lu)", code);
		error = "could not write " + Ansi_To_Utf8 (path) + text;
	}
	return ok;
}


static bool
Read_Lines (const std::string &path, size_t count, std::vector<std::string> &lines)
{
	lines.clear ();
	HANDLE file = ::CreateFileA (path.c_str (), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
		FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return false;
	}
	std::string line;
	std::vector<char> buffer (65536);
	DWORD got = 0;
	while (lines.size () < count && ::ReadFile (file, &buffer[0], (count == 1) ? 2048 : (DWORD)buffer.size (), &got, NULL) && got > 0) {
		size_t from = 0;
		for (size_t index = 0; index < got && lines.size () < count; index ++) {
			if (buffer[index] == '\n') {
				line.append (&buffer[from], index - from);
				lines.push_back (std::string ());
				lines.back ().swap (line);
				from = index + 1;
			}
		}
		if (lines.size () < count) {
			line.append (&buffer[from], got - from);
		}
	}
	::CloseHandle (file);
	return true;
}


static void
Replace_All (std::string &text, const std::string &from, const std::string &to)
{
	size_t at = 0;
	while ((at = text.find (from, at)) != std::string::npos) {
		text.replace (at, from.size (), to);
		at += to.size ();
	}
	return ;
}


static void
Remove_Keys (std::string &json, const std::string &key)
{
	static const char removed[] = "[key removed]";
	if (key.size () >= 8) {
		std::string quoted = AJson::Quote (key);
		Replace_All (json, quoted.substr (1, quoted.size () - 2), removed);
	}
	size_t at = 0;
	while ((at = json.find ("sk-", at)) != std::string::npos) {
		size_t end = at + 3;
		while (end < json.size () && (::isalnum ((unsigned char)json[end]) || json[end] == '-' || json[end] == '_')) {
			end ++;
		}
		bool starts = at == 0 || !::isalnum ((unsigned char)json[at - 1]) || (at > 1 && json[at - 2] == '\\');
		if (starts && end - at >= 23) {
			json.replace (at, end - at, removed);
			end = at;
		}
		at = (end > at) ? end : at + 3;
	}
	return ;
}


AssistantChatClass::AssistantChatClass (void)
	:	LastSave (0)
{
	::InitializeCriticalSection (&Lock);
	::memset (&Written, 0, sizeof (Written));
	::GetLocalTime (&Header.Time);
	Header.Size = 0;
	return ;
}


AssistantChatClass::~AssistantChatClass (void)
{
	::DeleteCriticalSection (&Lock);
	return ;
}


static std::string
New_Id (void)
{
	SYSTEMTIME now;
	::GetLocalTime (&now);
	char id[96];
	static volatile long number = 0;
	::sprintf (id, "%04d%02d%02d-%02d%02d%02d-%lu-%lu-%ld", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
		::GetCurrentProcessId (), ::GetTickCount (), ::InterlockedIncrement (&number));
	return id;
}


void
AssistantChatClass::Start_New (const AssistantConnection &connection)
{
	::EnterCriticalSection (&Lock);
	Header.Id = New_Id ();
	Header.Title.clear ();
	Header.Service = connection.Display_Name ();
	Header.ConnectionId = connection.Id;
	Header.Key = AssistantAgentClass::Chat_Key (connection);
	List.clear ();
	::memset (&Written, 0, sizeof (Written));
	LastSave = 0;
	::LeaveCriticalSection (&Lock);
	return ;
}


static std::string
Cut (const std::string &text, size_t length)
{
	if (text.size () <= length) {
		return text;
	}
	while (length > 0 && (text[length] & 0xC0) == 0x80) {
		length --;
	}
	return text.substr (0, length) + "...";
}


void
AssistantChatClass::Add (char kind, const std::string &text)
{
	EntryStruct entry = { kind, text };
	::EnterCriticalSection (&Lock);
	if (kind == 'u' && Header.Title.empty ()) {
		std::string title = text;
		std::replace (title.begin (), title.end (), '\r', ' ');
		std::replace (title.begin (), title.end (), '\n', ' ');
		std::replace (title.begin (), title.end (), '\t', ' ');
		Header.Title = Cut (title, 100);
	}
	List.push_back (entry);
	::LeaveCriticalSection (&Lock);
	return ;
}


void
AssistantChatClass::Add_Result (const std::string &text)
{
	Add ('r', Cut (text, 300));
	return ;
}


bool
AssistantChatClass::Has_Messages (void)
{
	bool found = false;
	::EnterCriticalSection (&Lock);
	for (size_t index = 0; index < List.size () && !found; index ++) {
		found = (List[index].Kind == 'u');
	}
	::LeaveCriticalSection (&Lock);
	return found;
}


std::string
AssistantChatClass::Digest (size_t limit)
{
	std::string digest;
	::EnterCriticalSection (&Lock);
	size_t current = List.size ();
	while (current > 0 && List[current - 1].Kind != 'u') {
		current --;
	}
	bool cut = false;
	for (size_t index = List.size (); index > 0; index --) {
		const EntryStruct &entry = List[index - 1];
		std::string line;
		switch (entry.Kind) {
			case 'u':	line = (index == current) ? std::string () : "User: " + Cut (entry.Text, limit / 8) + "\n";		break;
			case 'a':	line = "You: " + Cut (entry.Text, limit / 8) + "\n";			break;
			case 't':	line = "You used a tool: " + Cut (entry.Text, 300) + "\n";	break;
			case 'r':	line = "    its answer began: " + entry.Text + "\n";			break;
		}
		if (digest.size () + line.size () > limit) {
			cut = true;
			break;
		}
		digest = line + digest;
	}
	if (cut) {
		for (size_t index = 0; index < List.size () && index + 1 < current; index ++) {
			if (List[index].Kind == 'u') {
				digest = "User (the first message): " + Cut (List[index].Text, limit / 8) + "\n[...]\n" + digest;
				break;
			}
		}
	}
	::LeaveCriticalSection (&Lock);
	return digest;
}


bool
AssistantChatClass::Save (const AssistantAgentClass &agent, const std::string &key, std::string &error)
{
	if (!Has_Messages ()) {
		return true;
	}

	std::string state = agent.Get_State (true).Dump ();
	if (state.size () > MAX_STATE) {
		state = agent.Get_State (false).Dump ();
		if (state.size () > MAX_STATE) {
			state = "{}";
		}
	}

	AJson entries = AJson::Make_Array ();
	AJson header = AJson::Make_Object ();
	::EnterCriticalSection (&Lock);
	size_t first = List.size ();
	size_t bytes = 0;
	while (first > 0 && bytes + List[first - 1].Text.size () <= MAX_SHOWN) {
		bytes += List[-- first].Text.size ();
	}
	if (first > 0) {
		AJson entry = AJson::Make_Array ();
		entry.Add (AJson::Make_String ("n"));
		entry.Add (AJson::Make_String ("The start of this chat was too long to keep."));
		entries.Add (entry);
	}
	for (size_t index = first; index < List.size (); index ++) {
		AJson entry = AJson::Make_Array ();
		entry.Add (AJson::Make_String (std::string (1, List[index].Kind)));
		entry.Add (AJson::Make_String (List[index].Text));
		entries.Add (entry);
	}
	header.Set ("version", AJson::Make_Number (1));
	header.Set ("title", AJson::Make_String (Header.Title));
	header.Set ("service", AJson::Make_String (Header.Service));
	header.Set ("connection", AJson::Make_String (Header.ConnectionId));
	header.Set ("key", AJson::Make_String (Header.Key));
	::LeaveCriticalSection (&Lock);

	std::string text = header.Dump () + "\n" + entries.Dump () + "\n" + state + "\n";
	Remove_Keys (text, key);

	std::string path = Chat_Path (Header.Id);
	FILETIME now;
	if (File_Time (path, now) && ::CompareFileTime (&now, &Written) != 0) {
		Header.Id = New_Id ();
		path = Chat_Path (Header.Id);
	}
	bool fresh = (::GetFileAttributesA (path.c_str ()) == INVALID_FILE_ATTRIBUTES);
	LastSave = ::GetTickCount ();
	if (!Write_Safely (path, text, error)) {
		return false;
	}
	File_Time (path, Written);

	if (fresh) {
		std::vector<AssistantChatInfo> chats;
		List_Saved (chats);
		unsigned __int64 total = 0;
		for (size_t index = 0; index < chats.size (); index ++) {
			total += chats[index].Size;
			if ((index >= MAX_CHATS || total > MAX_TOTAL) && chats[index].Id != Header.Id) {
				Delete (chats[index].Id);
			}
		}
	}
	return true;
}


bool
AssistantChatClass::Load (const std::string &id, AJson &state, std::string &error)
{
	std::string path = Chat_Path (id);
	std::vector<std::string> lines;
	AJson header;
	AJson entries;
	std::string ignore;
	FILETIME time = { 0 };
	File_Time (path, time);
	if (!Read_Lines (path, 3, lines)) {
		error = "the file of this chat could not be opened";
		return false;
	}
	if (lines.size () < 2 || !AJson::Parse (lines[0], header, ignore) || !header.Is_Object () || !AJson::Parse (lines[1], entries, ignore) ||
		 !entries.Is_Array ()) {
		error = "the file of this chat is damaged";
		return false;
	}
	if (header.Get_Number ("version") > 1) {
		error = "this chat was saved by a newer editor";
		return false;
	}
	state = AJson::Make_Object ();
	AJson read;
	if (lines.size () > 2 && AJson::Parse (lines[2], read, ignore) && read.Is_Object ()) {
		state = read;
	}

	::EnterCriticalSection (&Lock);
	Header.Id = id;
	Header.Title = header.Get_String ("title");
	Header.Service = header.Get_String ("service");
	Header.ConnectionId = header.Get_String ("connection");
	Header.Key = header.Get_String ("key");
	List.clear ();
	for (size_t index = 0; index < entries.Items.size (); index ++) {
		const std::vector<AJson> &parts = entries.Items[index].Items;
		if (parts.size () == 2 && parts[0].String.size () == 1) {
			EntryStruct entry = { parts[0].String[0], parts[1].String };
			List.push_back (entry);
		}
	}
	Written = time;
	LastSave = ::GetTickCount ();
	::LeaveCriticalSection (&Lock);
	return true;
}


static bool
Newer (const std::pair<unsigned __int64, AssistantChatInfo> &left, const std::pair<unsigned __int64, AssistantChatInfo> &right)
{
	return left.first > right.first;
}


void
AssistantChatClass::List_Saved (std::vector<AssistantChatInfo> &chats)
{
	std::vector<std::pair<unsigned __int64, AssistantChatInfo> > found;
	std::string folder = Folder () + "\\";
	WIN32_FIND_DATAA data;
	HANDLE find = ::FindFirstFileA ((folder + "*").c_str (), &data);
	for (BOOL more = (find != INVALID_HANDLE_VALUE); more; more = ::FindNextFileA (find, &data)) {
		std::string name = data.cFileName;
		size_t dot = name.rfind ('.');
		if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 || dot == std::string::npos || name.substr (dot) != EXTENSION) {
			continue;
		}
		AssistantChatInfo info;
		info.Id = name.substr (0, dot);
		info.Size = ((unsigned __int64)data.nFileSizeHigh << 32) | data.nFileSizeLow;
		FILETIME local;
		::FileTimeToLocalFileTime (&data.ftLastWriteTime, &local);
		::FileTimeToSystemTime (&local, &info.Time);
		std::vector<std::string> lines;
		AJson header;
		std::string ignore;
		if (Read_Lines (folder + name, 1, lines) && !lines.empty () && AJson::Parse (lines[0], header, ignore)) {
			info.Title = header.Get_String ("title");
			info.Service = header.Get_String ("service");
			info.ConnectionId = header.Get_String ("connection");
			info.Key = header.Get_String ("key");
		} else {
			info.Title = "(damaged)";
		}
		found.push_back (std::make_pair (((unsigned __int64)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime, info));
	}
	if (find != INVALID_HANDLE_VALUE) {
		::FindClose (find);
	}
	std::sort (found.begin (), found.end (), Newer);
	chats.clear ();
	for (size_t index = 0; index < found.size (); index ++) {
		chats.push_back (found[index].second);
	}
	return ;
}


bool
AssistantChatClass::Delete (const std::string &id)
{
	::DeleteFileA ((Chat_Path (id) + ".tmp").c_str ());
	return ::DeleteFileA (Chat_Path (id).c_str ()) != FALSE;
}


int
AssistantChatClass::Delete_All (void)
{
	std::vector<AssistantChatInfo> chats;
	List_Saved (chats);
	int left = 0;
	for (size_t index = 0; index < chats.size (); index ++) {
		left += Delete (chats[index].Id) ? 0 : 1;
	}
	return left;
}


enum { IDC_H_LIST = 5851, IDC_H_DELETE, IDC_H_DELETE_ALL };

class AssistantHistoryDialogClass : public CDialog
{
public:
	AssistantHistoryDialogClass (CWnd *parent, const std::vector<std::string> &open_now)
		:	CDialog (),
			OpenNow (open_now)
	{
		DialogTemplateClass dlg (Template, DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU, 330, 200, L"Assistant history");
		typedef DialogTemplateClass T;
		dlg.Add (T::STATIC, SS_LEFT, 7, 7, 316, 8, -1, L"Earlier chats, newest first. They are kept on this PC only.");
		dlg.Add (T::LISTBOX, LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_HSCROLL | WS_BORDER | WS_TABSTOP, 7, 19, 316, 154, IDC_H_LIST, L"");
		dlg.Add (T::BUTTON, BS_DEFPUSHBUTTON | WS_TABSTOP, 7, 179, 50, 14, IDOK, L"Open");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 61, 179, 50, 14, IDC_H_DELETE, L"Delete...");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 115, 179, 60, 14, IDC_H_DELETE_ALL, L"Delete all...");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 273, 179, 50, 14, IDCANCEL, L"Close");
		InitModalIndirect ((LPCDLGTEMPLATE)&Template[0], parent);
	}

	std::string						Chosen;
	std::vector<std::string>	Deleted;

protected:
	BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		Fill (0);
		return TRUE;
	}

	void OnOK (void)
	{
		int index = Selected ();
		if (index >= 0) {
			Chosen = Chats[index].Id;
			CDialog::OnOK ();
		}
	}

	BOOL OnCommand (WPARAM wParam, LPARAM lParam)
	{
		int id = LOWORD (wParam);
		int code = HIWORD (wParam);
		if (id == IDC_H_LIST && code == LBN_DBLCLK) {
			OnOK ();
			return TRUE;
		} else if (id == IDC_H_DELETE && code == BN_CLICKED) {
			int index = Selected ();
			if (index >= 0 && Ask (L"Delete this chat? This cannot be undone.")) {
				if (AssistantChatClass::Delete (Chats[index].Id)) {
					Deleted.push_back (Chats[index].Id);
				} else {
					::MessageBoxW (m_hWnd, L"The chat could not be deleted. Another program may be using its file.", L"Assistant", MB_OK | MB_ICONWARNING);
				}
				Fill (index);
			}
			return TRUE;
		} else if (id == IDC_H_DELETE_ALL && code == BN_CLICKED) {
			if (!Chats.empty () && Ask (L"Delete all saved chats? This cannot be undone.")) {
				for (size_t index = 0; index < Chats.size (); index ++) {
					Deleted.push_back (Chats[index].Id);
				}
				if (AssistantChatClass::Delete_All () > 0) {
					::MessageBoxW (m_hWnd, L"Some chats could not be deleted. Another program may be using their files.", L"Assistant", MB_OK | MB_ICONWARNING);
				}
				Fill (0);
			}
			return TRUE;
		}
		return CDialog::OnCommand (wParam, lParam);
	}

private:
	HWND Item (int id)	{ return ::GetDlgItem (m_hWnd, id); }

	int Selected (void)
	{
		int index = (int)::SendMessage (Item (IDC_H_LIST), LB_GETCURSEL, 0, 0);
		return (index >= 0 && index < (int)Chats.size ()) ? index : -1;
	}

	bool Ask (const wchar_t *question)
	{
		return ::MessageBoxW (m_hWnd, question, L"Assistant", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
	}

	void Fill (int select)
	{
		AssistantChatClass::List_Saved (Chats);
		HWND list = Item (IDC_H_LIST);
		HFONT font = (HFONT)::SendMessage (list, WM_GETFONT, 0, 0);
		HDC dc = ::GetDC (list);
		HGDIOBJ old = ::SelectObject (dc, font);
		int width = 0;
		::SendMessage (list, LB_RESETCONTENT, 0, 0);
		for (size_t index = 0; index < Chats.size (); index ++) {
			const SYSTEMTIME &time = Chats[index].Time;
			wchar_t date[64] = { 0 };
			wchar_t clock[64] = { 0 };
			::GetDateFormatW (LOCALE_USER_DEFAULT, DATE_SHORTDATE, &time, NULL, date, 64);
			::GetTimeFormatW (LOCALE_USER_DEFAULT, TIME_NOSECONDS, &time, NULL, clock, 64);
			std::wstring line = std::wstring (date) + L"  " + clock + ((std::find (OpenNow.begin (), OpenNow.end (), Chats[index].Id) != OpenNow.end ()) ? L"  (open now)  " : L"  ") +
				Utf8_To_Wide (Chats[index].Title) + (Chats[index].Service.empty () ? L"" : L"   [" + Utf8_To_Wide (Chats[index].Service) + L"]");
			::SendMessageW (list, LB_ADDSTRING, 0, (LPARAM)line.c_str ());
			SIZE size = { 0 };
			::GetTextExtentPoint32W (dc, line.c_str (), (int)line.size (), &size);
			width = (size.cx > width) ? size.cx : width;
		}
		::SelectObject (dc, old);
		::ReleaseDC (list, dc);
		::SendMessage (list, LB_SETHORIZONTALEXTENT, width + 8, 0);
		int count = (int)Chats.size ();
		::SendMessage (list, LB_SETCURSEL, (select < count) ? select : count - 1, 0);
		::EnableWindow (Item (IDOK), count > 0);
		::EnableWindow (Item (IDC_H_DELETE), count > 0);
		::EnableWindow (Item (IDC_H_DELETE_ALL), count > 0);
		if (count == 0) {
			::SetFocus (Item (IDCANCEL));
		}
	}

	std::vector<std::string>		OpenNow;
	std::vector<AssistantChatInfo>	Chats;
	std::vector<BYTE>					Template;
};


bool
Assistant_Show_History (CWnd *parent, const std::vector<std::string> &open_now, std::string &open_id, std::vector<std::string> &deleted)
{
	AssistantHistoryDialogClass dialog (parent, open_now);
	bool open = (dialog.DoModal () == IDOK);
	open_id = dialog.Chosen;
	deleted = dialog.Deleted;
	return open;
}
