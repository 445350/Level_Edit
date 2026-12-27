// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#include "stdafx.h"
#include "uiscale.h"
#include "AssistantTabs.h"
#include "AssistantPage.h"
#include "MainDialogBar.h"
#include "dialogtemplate.h"

using namespace AssistantNet;


BEGIN_MESSAGE_MAP (AssistantTabsClass, CDialog)
	ON_WM_SIZE ()
	ON_WM_DESTROY ()
	ON_WM_DRAWITEM ()
END_MESSAGE_MAP ()


AssistantTabsClass::AssistantTabsClass (CWnd *parent_wnd)
	:	CDialog (),
		Active (-1),
		Restoring (false),
		Marked (false),
		CloseAsked (NULL),
		CloseAskedAt (0),
		Names (MAX_TABS)
{
	Ssh_Is_Open ();
	DialogTemplateClass dlg (Template, WS_CHILD | WS_CLIPCHILDREN | DS_CONTROL, 200, 300, L"");
	CreateIndirect ((LPCDLGTEMPLATE)&Template[0], parent_wnd);
	return ;
}


AssistantTabsClass::~AssistantTabsClass (void)
{
	if (m_hWnd != NULL) {
		DestroyWindow ();
	}
	for (size_t index = 0; index < Tabs.size (); index ++) {
		delete Tabs[index].Page;
	}
	return ;
}


static void
Tip_Info (TOOLINFOW &info, HWND dialog, HWND button, const wchar_t *text)
{
	::memset (&info, 0, sizeof (info));
	info.cbSize = TTTOOLINFOW_V1_SIZE;
	info.uFlags = TTF_IDISHWND;
	info.hwnd = dialog;
	info.uId = (UINT_PTR)button;
	info.lpszText = const_cast<wchar_t *> (text);
	return ;
}


BOOL
AssistantTabsClass::OnInitDialog (void)
{
	CDialog::OnInitDialog ();
	ModifyStyleEx (0, WS_EX_CONTROLPARENT);

	HFONT font = (HFONT)::SendMessage (m_hWnd, WM_GETFONT, 0, 0);
	HINSTANCE instance = ::AfxGetInstanceHandle ();
	BOOL tips = Tips.Create (this, TTS_ALWAYSTIP | TTS_NOPREFIX);
	if (tips) {
		Tips.SendMessage (TTM_SETMAXTIPWIDTH, 0, Ui_Scale (300));
		Tips.Activate (TRUE);
	}
	for (int id = IDC_T_TAB; id <= IDC_T_CLOSE; id ++) {
		const wchar_t *name = (id == IDC_T_ADD) ? L"New chat in its own tab" :
			((id == IDC_T_CLOSE) ? L"Close this tab (the chat stays in History)" : L"");
		HWND button = ::CreateWindowExW (0, L"BUTTON", name, BS_OWNERDRAW | WS_CHILD, 0, 0, 10, 10, m_hWnd,
			(HMENU)(INT_PTR)id, instance, NULL);
		::SendMessage (button, WM_SETFONT, (WPARAM)font, FALSE);
		if (tips) {
			TOOLINFOW info;
			Tip_Info (info, m_hWnd, button, name);
			Tips.SendMessage (TTM_ADDTOOLW, 0, (LPARAM)&info);
		}
	}
	Restore ();
	return TRUE;
}


int
AssistantTabsClass::Find (const AssistantPageClass *page) const
{
	for (size_t index = 0; index < Tabs.size (); index ++) {
		if (Tabs[index].Page == page) {
			return (int)index;
		}
	}
	return -1;
}


AssistantPageClass *
AssistantTabsClass::Add_Tab (void)
{
	if (Tabs.size () >= MAX_TABS) {
		return NULL;
	}
	TabStruct tab;
	tab.Page = new AssistantPageClass (this, Tabs.empty ());
	tab.Unseen = false;
	Tabs.push_back (tab);
	return tab.Page;
}


void
AssistantTabsClass::Activate (int index)
{
	if (index < 0 || index >= (int)Tabs.size ()) {
		return ;
	}
	AssistantPageClass *page = Tabs[index].Page;
	bool focus = ::GetFocus () != NULL && ::IsChild (m_hWnd, ::GetFocus ());
	Active = index;
	Tabs[index].Unseen = false;
	Layout ();
	page->Load_Waiting_Chat ();
	page->ShowWindow (SW_SHOWNA);
	if (focus) {
		page->Focus_Message ();
	}
	for (size_t other = 0; other < Tabs.size (); other ++) {
		if ((int)other != index) {
			Tabs[other].Page->ShowWindow (SW_HIDE);
		}
	}
	Update_Names ();
	Remember ();
	return ;
}


void
AssistantTabsClass::Step (int direction)
{
	int count = (int)Tabs.size ();
	if (count > 1) {
		Activate ((Active + direction + count) % count);
	}
	return ;
}


void
AssistantTabsClass::Close_Tab (int index)
{
	if (index < 0 || index >= (int)Tabs.size ()) {
		return ;
	}
	AssistantPageClass *page = Tabs[index].Page;
	if (page->Is_Busy ()) {
		Activate (index);
		page->Say_Status ("The assistant is still working here. Press Stop first.");
		return ;
	}
	if (page->Has_Unsent () && (CloseAsked != page || ::GetTickCount () - CloseAskedAt > 10000)) {
		Activate (index);
		CloseAsked = page;
		CloseAskedAt = ::GetTickCount ();
		page->Say_Status ("This tab has an unsent message. Close it again to throw that away.");
		return ;
	}
	CloseAsked = NULL;

	bool focus = ::GetFocus () != NULL && ::IsChild (m_hWnd, ::GetFocus ());
	if (Tabs.size () == 1) {
		Add_Tab ();
	}
	int next = Active;
	if (index < Active || (index == Active && Active == (int)Tabs.size () - 1)) {
		next --;
	}
	Tabs.erase (Tabs.begin () + index);
	Activate (next);
	if (focus) {
		Tabs[Active].Page->Focus_Message ();
	}
	page->DestroyWindow ();
	delete page;
	Page_Changed (Tabs[Active].Page);
	return ;
}


void
AssistantTabsClass::Restore (void)
{
	Restoring = true;
	std::vector<AssistantChatInfo> open;
	int front = 0;
	if (AssistantPageClass::Chats_Are_Kept ()) {
		std::vector<AssistantChatInfo> saved;
		AssistantChatClass::List_Saved (saved);
		std::string active;
		std::vector<std::string> ids;
		AssistantSettingsClass::Load_Open_Chats (ids, active);
		for (size_t index = 0; index < ids.size () && open.size () < MAX_TABS; index ++) {
			for (size_t chat = 0; chat < saved.size (); chat ++) {
				if (saved[chat].Id == ids[index]) {
					front = (ids[index] == active) ? (int)open.size () : front;
					open.push_back (saved[chat]);
					break;
				}
			}
		}
		if (open.empty () && !saved.empty ()) {
			open.push_back (saved[0]);
		}
	}
	if (open.empty ()) {
		Add_Tab ();
	}
	for (size_t index = 0; index < open.size (); index ++) {
		Add_Tab ()->Open_Later (open[index], open.size () > 1);
	}
	Restoring = false;
	Activate (front);
	return ;
}


void
AssistantTabsClass::Remember (void)
{
	if (Restoring || !AssistantPageClass::Chats_Are_Kept ()) {
		return ;
	}
	std::vector<std::string> ids;
	std::string active;
	std::string all;
	for (size_t index = 0; index < Tabs.size (); index ++) {
		std::string id = Tabs[index].Page->Saved_Chat_Id ();
		if (!id.empty ()) {
			ids.push_back (id);
			active = ((int)index == Active) ? id : active;
			all += id + "|";
		}
	}
	all += active;
	if (all != Remembered) {
		Remembered = all;
		AssistantSettingsClass::Save_Open_Chats (ids, active);
	}
	return ;
}


void
AssistantTabsClass::Page_Changed (AssistantPageClass *page)
{
	if (Find (page) < 0) {
		return ;
	}
	Update_Names ();
	Remember ();
	bool question = Any_Question ();
	if (question != Marked) {
		Marked = question;
		MainDialogBarClass *bar = dynamic_cast<MainDialogBarClass *> (GetParent ());
		if (bar != NULL) {
			bar->Mark_Assistant (question);
		}
	}
	return ;
}


void
AssistantTabsClass::Page_Finished (AssistantPageClass *page)
{
	int index = Find (page);
	if (index >= 0) {
		Tabs[index].Unseen = (index != Active);
	}
	Page_Changed (page);
	return ;
}


void
AssistantTabsClass::Settings_Saved (AssistantPageClass *page)
{
	for (size_t index = 0; index < Tabs.size (); index ++) {
		if (Tabs[index].Page != page) {
			Tabs[index].Page->Reload_Settings ();
		}
	}
	return ;
}


void
AssistantTabsClass::Show_History (AssistantPageClass *page)
{
	std::vector<std::string> ids;
	for (size_t index = 0; index < Tabs.size (); index ++) {
		std::string id = Tabs[index].Page->Saved_Chat_Id ();
		if (!id.empty ()) {
			ids.push_back (id);
		}
	}
	std::string open_id;
	std::vector<std::string> deleted;
	bool open = Assistant_Show_History (page, ids, open_id, deleted);
	for (size_t gone = 0; gone < deleted.size (); gone ++) {
		for (size_t index = 0; index < Tabs.size (); index ++) {
			if (Tabs[index].Page->Saved_Chat_Id () == deleted[gone]) {
				Tabs[index].Page->Start_Over ();
			}
		}
	}
	if (open) {
		for (size_t index = 0; index < Tabs.size (); index ++) {
			if (Tabs[index].Page->Saved_Chat_Id () == open_id) {
				Activate ((int)index);
				return ;
			}
		}
		if (!page->Saved_Chat_Id ().empty ()) {
			AssistantPageClass *added = Add_Tab ();
			page = (added != NULL) ? added : page;
		}
		Activate (Find (page));
		page->Open_Chat (open_id, false);
	}
	return ;
}


void
AssistantTabsClass::Level_Changed_By (AssistantPageClass *page)
{
	for (size_t index = 0; index < Tabs.size (); index ++) {
		if (Tabs[index].Page != page && Tabs[index].Page->Is_Busy ()) {
			Tabs[index].Page->Set_Mixed ();
		}
	}
	return ;
}


bool
AssistantTabsClass::Any_Question (void) const
{
	for (size_t index = 0; index < Tabs.size (); index ++) {
		if (Tabs[index].Page->Has_Question ()) {
			return true;
		}
	}
	return false;
}


bool
AssistantTabsClass::Others_Busy (const AssistantPageClass *page) const
{
	for (size_t index = 0; index < Tabs.size (); index ++) {
		if (Tabs[index].Page != page && Tabs[index].Page->Is_Busy ()) {
			return true;
		}
	}
	return false;
}


bool
AssistantTabsClass::Other_Ssh_Busy (AssistantPageClass *page) const
{
	for (size_t index = 0; index < Tabs.size (); index ++) {
		if (Tabs[index].Page != page && Tabs[index].Page->Is_Busy () && page->Needs_Other_Tunnel (*Tabs[index].Page)) {
			return true;
		}
	}
	return false;
}


void
AssistantTabsClass::Add_Files (const std::vector<std::wstring> &paths)
{
	Tabs[Active].Page->Add_Files (paths);
	return ;
}


void
AssistantTabsClass::Update_Names (void)
{
	for (int index = 0; index < MAX_TABS; index ++) {
		HWND button = ::GetDlgItem (m_hWnd, IDC_T_TAB + index);
		bool used = index < (int)Tabs.size ();
		if (used) {
			AssistantPageClass *page = Tabs[index].Page;
			std::string name = page->Title ();
			name += page->Has_Question () ? " (has a question for you)" : (page->Is_Busy () ? " (working)" : (Tabs[index].Unseen ? " (new reply)" : ""));
			name += (index == Active) ? " (in front)" : "";
			std::wstring text = Utf8_To_Wide (name);
			if (Names[index] != text) {
				Names[index] = text;
				::SetWindowTextW (button, text.c_str ());
				if (Tips.m_hWnd != NULL) {
					TOOLINFOW info;
					Tip_Info (info, m_hWnd, button, text.c_str ());
					Tips.SendMessage (TTM_UPDATETIPTEXTW, 0, (LPARAM)&info);
				}
				::InvalidateRect (button, NULL, TRUE);
			}
		}
		if (((::GetWindowLong (button, GWL_STYLE) & WS_VISIBLE) != 0) != used) {
			::ShowWindow (button, used ? SW_SHOWNA : SW_HIDE);
		}
	}
	return ;
}


void
AssistantTabsClass::Layout (void)
{
	if (Active < 0 || Active >= (int)Tabs.size () || ::GetDlgItem (m_hWnd, IDC_T_CLOSE) == NULL) {
		return ;
	}
	CRect rect;
	GetClientRect (&rect);
	const int margin = Ui_Scale (4);
	const int gap = Ui_Scale (2);
	const int high = Ui_Scale (21);
	const int small_button = Ui_Scale (20);
	const int count = (int)Tabs.size ();

	int width = rect.Width () - margin * 2 - small_button - gap;
	int per_row = (width + gap) / (Ui_Scale (84) + gap);
	per_row = (per_row < 1) ? 1 : ((per_row > count) ? count : per_row);
	int wide = (width + gap) / per_row - gap;
	wide = (wide > Ui_Scale (170)) ? Ui_Scale (170) : ((wide < small_button * 2) ? small_button * 2 : wide);
	int rows = (count + per_row - 1) / per_row;
	int left = margin;
	int top = margin;
	for (int index = 0; index < count; index ++) {
		left = margin + (index % per_row) * (wide + gap);
		top = margin + (index / per_row) * (high + gap);
		int close = (index == Active) ? small_button : 0;
		::MoveWindow (::GetDlgItem (m_hWnd, IDC_T_TAB + index), left, top, wide - close, high, TRUE);
		if (index == Active) {
			::MoveWindow (::GetDlgItem (m_hWnd, IDC_T_CLOSE), left + wide - close, top, close, high, TRUE);
		}
	}
	::MoveWindow (::GetDlgItem (m_hWnd, IDC_T_ADD), left + wide + gap, top, small_button, high, TRUE);
	::ShowWindow (::GetDlgItem (m_hWnd, IDC_T_CLOSE), SW_SHOWNA);
	::ShowWindow (::GetDlgItem (m_hWnd, IDC_T_ADD), (count < MAX_TABS) ? SW_SHOWNA : SW_HIDE);

	int below = margin + rows * (high + gap) - gap;
	CWnd *page = Tabs[Active].Page;
	page->MoveWindow (0, below, rect.Width (), (rect.Height () > below) ? rect.Height () - below : 0, TRUE);
	CRect strip (0, 0, rect.Width (), below);
	RedrawWindow (&strip, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
	return ;
}


void
AssistantTabsClass::OnSize (UINT type, int cx, int cy)
{
	CDialog::OnSize (type, cx, cy);
	Layout ();
	if (Active >= 0 && Active < (int)Tabs.size ()) {
		Tabs[Active].Page->RedrawWindow (NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
	}
	return ;
}


void
AssistantTabsClass::OnDrawItem (int id, LPDRAWITEMSTRUCT item)
{
	const DRAWITEMSTRUCT &draw = *item;
	RECT rect = draw.rcItem;
	int index = id - IDC_T_TAB;
	bool tab = index >= 0 && index < (int)Tabs.size ();
	bool front = id == IDC_T_CLOSE || (tab && index == Active);
	bool question = tab && Tabs[index].Page->Has_Question ();
	bool busy = tab && Tabs[index].Page->Is_Busy ();
	bool pressed = (draw.itemState & ODS_SELECTED) != 0;

	::FillRect (draw.hDC, &rect, ::GetSysColorBrush ((front && !pressed) ? COLOR_WINDOW : COLOR_BTNFACE));
	HBRUSH edge = ::GetSysColorBrush (COLOR_BTNSHADOW);
	RECT line = { rect.left, rect.top, rect.right, rect.top + 1 };
	::FillRect (draw.hDC, &line, edge);
	line.top = rect.bottom - 1;
	line.bottom = rect.bottom;
	::FillRect (draw.hDC, &line, edge);
	if (id != IDC_T_CLOSE) {
		RECT side = { rect.left, rect.top, rect.left + 1, rect.bottom };
		::FillRect (draw.hDC, &side, edge);
	}
	if (!(tab && front)) {
		RECT side = { rect.right - 1, rect.top, rect.right, rect.bottom };
		::FillRect (draw.hDC, &side, edge);
	}
	if (front) {
		RECT mark = { rect.left, rect.top, rect.right, rect.top + Ui_Scale (2) };
		::FillRect (draw.hDC, &mark, ::GetSysColorBrush (COLOR_HIGHLIGHT));
	}

	HGDIOBJ old_font = ::SelectObject (draw.hDC, (HFONT)::SendMessage (draw.hwndItem, WM_GETFONT, 0, 0));
	::SetBkMode (draw.hDC, TRANSPARENT);
	::SetTextColor (draw.hDC, ::GetSysColor (front ? COLOR_WINDOWTEXT : COLOR_BTNTEXT));
	if (!tab) {
		::DrawTextW (draw.hDC, (id == IDC_T_CLOSE) ? L"\x00D7" : L"+", 1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	} else {
		RECT text = { rect.left + Ui_Scale (5), rect.top, rect.right - Ui_Scale (3), rect.bottom };
		if (question || busy || Tabs[index].Unseen) {
			int size = Ui_Scale (question ? 13 : 8);
			int top = (rect.top + rect.bottom - size) / 2;
			RECT box = { text.left, top, text.left + size, top + size };
			if (question) {
				::FillRect (draw.hDC, &box, ::GetSysColorBrush (COLOR_HIGHLIGHT));
				COLORREF color = ::SetTextColor (draw.hDC, ::GetSysColor (COLOR_HIGHLIGHTTEXT));
				::DrawTextW (draw.hDC, L"?", 1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
				::SetTextColor (draw.hDC, color);
			} else {
				HPEN pen = ::CreatePen (PS_SOLID, Ui_Scale (2), ::GetSysColor (COLOR_HIGHLIGHT));
				HGDIOBJ old_pen = ::SelectObject (draw.hDC, pen);
				HGDIOBJ old_brush = ::SelectObject (draw.hDC, busy ? (HBRUSH)::GetStockObject (NULL_BRUSH) : ::GetSysColorBrush (COLOR_HIGHLIGHT));
				::Ellipse (draw.hDC, box.left, box.top, box.right, box.bottom);
				::SelectObject (draw.hDC, old_brush);
				::SelectObject (draw.hDC, old_pen);
				::DeleteObject (pen);
			}
			text.left = box.right + Ui_Scale (4);
		}
		::DrawTextW (draw.hDC, Utf8_To_Wide (Tabs[index].Page->Title ()).c_str (), -1, &text,
			DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
	}
	::SelectObject (draw.hDC, old_font);
	return ;
}


BOOL
AssistantTabsClass::OnCommand (WPARAM wParam, LPARAM lParam)
{
	int id = LOWORD (wParam);
	if (HIWORD (wParam) == BN_CLICKED && lParam != 0) {
		if (id >= IDC_T_TAB && id <= IDC_T_TAB_LAST) {
			Activate (id - IDC_T_TAB);
			return TRUE;
		} else if (id == IDC_T_ADD) {
			if (Add_Tab () != NULL) {
				Activate ((int)Tabs.size () - 1);
			}
			return TRUE;
		} else if (id == IDC_T_CLOSE) {
			Close_Tab (Active);
			return TRUE;
		}
	}
	return CDialog::OnCommand (wParam, lParam);
}


BOOL
AssistantTabsClass::PreTranslateMessage (MSG *msg)
{
	if (Tips.m_hWnd != NULL && msg->message >= WM_MOUSEFIRST && msg->message <= WM_MOUSELAST) {
		Tips.RelayEvent (msg);
	}
	if (msg->message == WM_MBUTTONUP && ::GetParent (msg->hwnd) == m_hWnd) {
		int index = ::GetDlgCtrlID (msg->hwnd) - IDC_T_TAB;
		if (index >= 0 && index < (int)Tabs.size ()) {
			Close_Tab (index);
			return TRUE;
		}
	}
	return CDialog::PreTranslateMessage (msg);
}


void
AssistantTabsClass::OnDestroy (void)
{
	Remember ();
	for (size_t index = 0; index < Tabs.size (); index ++) {
		Tabs[index].Page->Begin_Closing ();
	}
	CDialog::OnDestroy ();
	return ;
}


void
AssistantTabsClass::PostNcDestroy (void)
{
	Ssh_Close ();
	CDialog::PostNcDestroy ();
	return ;
}
