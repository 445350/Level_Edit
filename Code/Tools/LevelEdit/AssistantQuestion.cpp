// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#include "stdafx.h"
#include "uiscale.h"
#include "AssistantQuestion.h"

using namespace AssistantNet;


static const wchar_t *TYPED_LABEL = L"Answer with what I typed below";


AssistantQuestionClass::AssistantQuestionClass (void)
	:	Opened (false),
		Chosen (0),
		OpenedAt (0),
		Text (NULL),
		Font (NULL),
		Bold (NULL)
{
	return ;
}


AssistantQuestionClass::~AssistantQuestionClass (void)
{
	if (m_hWnd != NULL) {
		DestroyWindow ();
	}
	if (Bold != NULL) {
		::DeleteObject (Bold);
	}
	return ;
}


bool
AssistantQuestionClass::Create (CWnd *parent, HFONT font)
{
	Font = font;
	LOGFONT info = { 0 };
	::GetObject ((font != NULL) ? font : (HFONT)::GetStockObject (DEFAULT_GUI_FONT), sizeof (info), &info);
	info.lfWeight = FW_BOLD;
	Bold = ::CreateFontIndirect (&info);

	LPCTSTR name = ::AfxRegisterWndClass (0, ::LoadCursor (NULL, IDC_ARROW));
	if (!CWnd::CreateEx (WS_EX_CONTROLPARENT, name, "", WS_CHILD | WS_CLIPCHILDREN, CRect (0, 0, 10, 10), parent, 0)) {
		return false;
	}

	HINSTANCE instance = ::AfxGetInstanceHandle ();
	Text = ::CreateWindowExW (0, L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_CHILD | WS_VISIBLE,
		0, 0, 10, 10, m_hWnd, (HMENU)(INT_PTR)TEXT_ID, instance, NULL);
	::SendMessage (Text, WM_SETFONT, (WPARAM)Font, FALSE);
	::SendMessage (Text, EM_SETLIMITTEXT, 0, 0);
	for (int id = FIRST_BUTTON; id <= TYPED_BUTTON; id ++) {
		HWND button = ::CreateWindowExW (0, L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP | WS_CHILD, 0, 0, 10, 10, m_hWnd,
			(HMENU)(INT_PTR)id, instance, NULL);
		::SendMessage (button, WM_SETFONT, (WPARAM)Font, FALSE);
	}
	return true;
}


static std::wstring
Plain_Label (const std::wstring &text)
{
	std::wstring plain;
	for (size_t index = 0; index < text.size (); index ++) {
		plain += text[index];
		if (text[index] == L'&') {
			plain += L'&';
		}
	}
	return plain;
}


static std::wstring
Edit_Text (const std::string &utf8)
{
	std::wstring text = Utf8_To_Wide (utf8);
	std::wstring lines;
	for (size_t index = 0; index < text.size (); index ++) {
		if (text[index] == L'\n' && (index == 0 || text[index - 1] != L'\r')) {
			lines += L'\r';
		}
		lines += text[index];
	}
	return lines;
}


void
AssistantQuestionClass::Open (const AssistantQuestion &question)
{
	Current = question;
	if (Current.Choices.size () > ASSISTANT_MAX_CHOICES) {
		Current.Choices.resize (ASSISTANT_MAX_CHOICES);
	}
	Opened = true;
	Chosen = 0;
	OpenedAt = ::GetTickCount ();
	::SetWindowTextW (Text, Edit_Text (Current.Text).c_str ());
	for (int id = FIRST_BUTTON; id <= TYPED_BUTTON; id ++) {
		HWND button = ::GetDlgItem (m_hWnd, id);
		bool used = (id == TYPED_BUTTON) ? Current.TakesText : (id - FIRST_BUTTON < (int)Current.Choices.size ());
		std::wstring label = used ? Plain_Label (Label (id)) : std::wstring ();
		std::wstring more = used ? Plain_Label (Description (id)) : std::wstring ();
		::SetWindowTextW (button, (more.empty () ? label : label + L": " + more).c_str ());
		::ShowWindow (button, used ? SW_SHOWNA : SW_HIDE);
	}
	ShowWindow (SW_SHOWNA);
	return ;
}


void
AssistantQuestionClass::Close (void)
{
	Opened = false;
	ShowWindow (SW_HIDE);
	return ;
}


void
AssistantQuestionClass::Set_Typed (bool typed)
{
	HWND button = Typed_Button ();
	if ((::IsWindowEnabled (button) != FALSE) != typed) {
		::EnableWindow (button, typed);
		::InvalidateRect (button, NULL, TRUE);
	}
	return ;
}


std::wstring
AssistantQuestionClass::Label (int id) const
{
	if (id == TYPED_BUTTON) {
		return TYPED_LABEL;
	}
	int index = id - FIRST_BUTTON;
	return (index >= 0 && index < (int)Current.Choices.size ()) ? Utf8_To_Wide (Current.Choices[index].Label) : std::wstring ();
}


std::wstring
AssistantQuestionClass::Description (int id) const
{
	int index = id - FIRST_BUTTON;
	return (index >= 0 && index < (int)Current.Choices.size ()) ? Utf8_To_Wide (Current.Choices[index].Description) : std::wstring ();
}


int
AssistantQuestionClass::Measure (HFONT font, const std::wstring &text, int width) const
{
	HDC dc = ::GetDC (m_hWnd);
	HGDIOBJ old = ::SelectObject (dc, font);
	RECT rect = { 0, 0, (width > 1) ? width : 1, 0 };
	::DrawTextW (dc, text.c_str (), -1, &rect, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL | DT_EXPANDTABS);
	::SelectObject (dc, old);
	::ReleaseDC (m_hWnd, dc);
	return rect.bottom;
}


int
AssistantQuestionClass::Height_For (int width, int limit)
{
	return Arrange (width, limit, false);
}


void
AssistantQuestionClass::Place (int x, int y, int width, int height)
{
	MoveWindow (x, y, width, height, TRUE);
	Arrange (width, height, true);
	Invalidate (TRUE);
	return ;
}


int
AssistantQuestionClass::Arrange (int width, int height, bool move)
{
	const int margin = Ui_Scale (8);
	const int gap = Ui_Scale (4);
	const int pad = Ui_Scale (5);
	const int inner = width - margin * 2;
	const int line = Measure (Font, L"Wg", 1000);

	int wanted = Measure (Font, Utf8_To_Wide (Current.Text), inner - Ui_Scale (4)) + 2;
	int heights[TYPED_BUTTON - FIRST_BUTTON + 1] = { 0 };
	int buttons = 0;
	for (int pass = 0; pass < 2; pass ++) {
		buttons = 0;
		for (int id = FIRST_BUTTON; id <= TYPED_BUTTON; id ++) {
			std::wstring label = Label (id);
			std::wstring more = Description (id);
			int &tall = heights[id - FIRST_BUTTON];
			tall = 0;
			if (label.empty () || (id == TYPED_BUTTON && !Current.TakesText)) {
				continue;
			}
			tall = pad * 2 + ((pass == 0) ? Measure (Bold, label, inner - pad * 4) : line);
			if (pass == 0 && !more.empty ()) {
				tall += Measure (Font, more, inner - pad * 4);
			}
			buttons += tall + gap;
		}
		if (margin * 2 + buttons + ((wanted < line * 3) ? wanted : line * 3) <= height) {
			break;
		}
	}

	int text = height - margin * 2 - buttons;
	text = (text > wanted) ? wanted : ((text < line) ? line : text);
	int total = margin * 2 + text + buttons;
	if (!move) {
		return total;
	}

	bool scroll = text < wanted;
	::ShowScrollBar (Text, SB_VERT, scroll);
	::MoveWindow (Text, margin, margin, inner, text, TRUE);
	int top = margin + text + gap;
	for (int id = FIRST_BUTTON; id <= TYPED_BUTTON; id ++) {
		int tall = heights[id - FIRST_BUTTON];
		if (tall > 0) {
			::MoveWindow (::GetDlgItem (m_hWnd, id), margin, top, inner, tall, TRUE);
			top += tall + gap;
		}
	}
	return total;
}


void
AssistantQuestionClass::Paint (HDC dc)
{
	RECT rect;
	::GetClientRect (m_hWnd, &rect);
	::FillRect (dc, &rect, ::GetSysColorBrush (COLOR_WINDOW));
	HBRUSH border = ::GetSysColorBrush (COLOR_HIGHLIGHT);
	for (int width = Ui_Scale (2); width > 0; width --) {
		::FrameRect (dc, &rect, border);
		::InflateRect (&rect, -1, -1);
	}
	return ;
}


void
AssistantQuestionClass::Draw_Button (const DRAWITEMSTRUCT &draw)
{
	const int pad = Ui_Scale (5);
	RECT rect = draw.rcItem;
	bool pressed = (draw.itemState & ODS_SELECTED) != 0;
	bool disabled = (draw.itemState & ODS_DISABLED) != 0;
	::FillRect (draw.hDC, &rect, ::GetSysColorBrush (pressed ? COLOR_HIGHLIGHT : COLOR_BTNFACE));
	::FrameRect (draw.hDC, &rect, ::GetSysColorBrush (disabled ? COLOR_BTNFACE : COLOR_BTNSHADOW));
	if (draw.itemState & ODS_FOCUS) {
		RECT focus = rect;
		::InflateRect (&focus, -2, -2);
		::DrawFocusRect (draw.hDC, &focus);
	}

	::SetBkMode (draw.hDC, TRANSPARENT);
	::SetTextColor (draw.hDC, ::GetSysColor (disabled ? COLOR_GRAYTEXT : (pressed ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT)));
	std::wstring label = Label ((int)draw.CtlID);
	std::wstring more = Description ((int)draw.CtlID);
	RECT text = { rect.left + pad * 2, rect.top + pad, rect.right - pad * 2, rect.bottom - pad };
	const UINT flags = DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL | DT_END_ELLIPSIS;

	HGDIOBJ old = ::SelectObject (draw.hDC, (draw.CtlID == TYPED_BUTTON) ? Font : Bold);
	int tall = ::DrawTextW (draw.hDC, label.c_str (), -1, &text, flags);
	text.top += tall;
	if (!more.empty () && text.top < text.bottom) {
		::SelectObject (draw.hDC, Font);
		::DrawTextW (draw.hDC, more.c_str (), -1, &text, flags);
	}
	::SelectObject (draw.hDC, old);
	return ;
}


LRESULT
AssistantQuestionClass::WindowProc (UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message) {
		case WM_ERASEBKGND:
			Paint ((HDC)wParam);
			return TRUE;

		case WM_CTLCOLORSTATIC:
			::SetTextColor ((HDC)wParam, ::GetSysColor (COLOR_WINDOWTEXT));
			::SetBkColor ((HDC)wParam, ::GetSysColor (COLOR_WINDOW));
			return (LRESULT)::GetSysColorBrush (COLOR_WINDOW);

		case WM_DRAWITEM:
			Draw_Button (*(const DRAWITEMSTRUCT *)lParam);
			return TRUE;

		case WM_COMMAND:
		{
			int id = LOWORD (wParam);
			if (HIWORD (wParam) == BN_CLICKED && lParam != 0 && id >= FIRST_BUTTON && id <= TYPED_BUTTON) {
				if (Opened && ::GetTickCount () - OpenedAt >= GUARD_MS) {
					Chosen = (id == TYPED_BUTTON) ? -1 : id - FIRST_BUTTON;
					GetParent ()->SendMessage (WM_ASSISTANT_ANSWERED);
				}
				return 0;
			}
			break;
		}
	}
	return CWnd::WindowProc (message, wParam, lParam);
}
