// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#include "stdafx.h"
#include "editorwork.h"
#include "resource.h"
#include "utils.h"
#include "uiscale.h"
#include <commctrl.h>

static const char		WORK_CLASS[]	= "RenegadeLevelEditWork";
static const DWORD	SHOW_AFTER_MS	= 1000;

EditorWorkClass *		EditorWorkClass::Active = NULL;
HWND						EditorWorkClass::StopButton = NULL;


EditorWorkClass::EditorWorkClass (LPCTSTR title)
	:	Outer (Active),
		Title (title),
		Window (NULL),
		Label (NULL),
		Bar (NULL),
		Button (NULL),
		Started (::GetTickCount ()),
		Stopped (false)
{
	Active = this;
	return ;
}


EditorWorkClass::~EditorWorkClass (void)
{
	Active = Outer;
	if (Window != NULL) {
		::DestroyWindow (Window);
	}
	return ;
}


void
EditorWorkClass::Stop (void)
{
	for (EditorWorkClass *work = Active; work != NULL; work = work->Outer) {
		work->Stopped = true;
		if (work->Button != NULL) {
			::SetWindowText (work->Button, "Stopping...");
			::EnableWindow (work->Button, FALSE);
		}
	}
	return ;
}


LRESULT CALLBACK
EditorWorkClass::Window_Proc (HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
	if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD (wparam) == IDCANCEL)) {
		Stop ();
		return 0;
	}
	return ::DefWindowProc (window, message, wparam, lparam);
}


void
EditorWorkClass::Create (void)
{
	HINSTANCE instance = ::AfxGetInstanceHandle ();
	static bool _registered = false;
	if (!_registered) {
		WNDCLASS info = { 0 };
		info.lpfnWndProc = Window_Proc;
		info.hInstance = instance;
		info.hCursor = ::LoadCursor (NULL, IDC_ARROW);
		info.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
		info.lpszClassName = WORK_CLASS;
		_registered = (::RegisterClass (&info) != 0);
	}

	HFONT font = (HFONT)::GetStockObject (DEFAULT_GUI_FONT);
	HDC dc = ::GetDC (NULL);
	HGDIOBJ old = ::SelectObject (dc, font);
	TEXTMETRIC metric = { 0 };
	::GetTextMetrics (dc, &metric);
	::SelectObject (dc, old);
	::ReleaseDC (NULL, dc);
	int line = metric.tmHeight;
	int width = metric.tmAveCharWidth * 62;
	int margin = line;
	int height = margin * 3 + line * 6;

	CWnd *main = ::AfxGetMainWnd ();
	HWND owner = (main != NULL) ? main->m_hWnd : NULL;
	RECT rect = { 0, 0, width, height };
	DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
	::AdjustWindowRect (&rect, style, FALSE);
	int full_width = rect.right - rect.left;
	int full_height = rect.bottom - rect.top;
	RECT place = { 0, 0, ::GetSystemMetrics (SM_CXSCREEN), ::GetSystemMetrics (SM_CYSCREEN) };
	if (owner != NULL && !::IsIconic (owner)) {
		::GetWindowRect (owner, &place);
	}
	Window = ::CreateWindowEx (WS_EX_DLGMODALFRAME, WORK_CLASS, Title, style, (place.left + place.right - full_width) / 2,
		(place.top + place.bottom - full_height) / 2, full_width, full_height, owner, NULL, instance, NULL);
	if (Window == NULL) {
		return ;
	}
	Label = ::CreateWindowEx (0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_NOPREFIX, margin, margin, width - margin * 2, line * 2, Window, NULL, instance, NULL);
	Bar = ::CreateWindowEx (0, PROGRESS_CLASS, "", WS_CHILD | WS_VISIBLE, margin, margin + line * 2 + line / 2, width - margin * 2, line, Window, NULL, instance, NULL);
	int button = metric.tmAveCharWidth * 16;
	Button = ::CreateWindowEx (0, "BUTTON", "Stop", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, width - margin - button, height - margin - line * 2 + line / 4,
		button, line * 2 - line / 4, Window, (HMENU)IDCANCEL, instance, NULL);
	::SendMessage (Label, WM_SETFONT, (WPARAM)font, 0);
	::SendMessage (Button, WM_SETFONT, (WPARAM)font, 0);
	::SendMessage (Bar, PBM_SETRANGE32, 0, 1000);
	if (!::Is_Hidden_Run ()) {
		::ShowWindow (Window, SW_SHOWNOACTIVATE);
		::UpdateWindow (Window);
	}
	return ;
}


bool
EditorWorkClass::Is_Allowed (const MSG &msg) const
{
	if (Window != NULL && (msg.hwnd == Window || ::IsChild (Window, msg.hwnd))) {
		return true;
	}
	bool input = (msg.message >= WM_KEYFIRST && msg.message <= WM_KEYLAST) || (msg.message >= WM_MOUSEFIRST && msg.message <= WM_MOUSELAST) ||
		(msg.message >= WM_NCMOUSEMOVE && msg.message <= WM_NCMBUTTONDBLCLK) || msg.message == WM_COMMAND || msg.message == WM_SYSCOMMAND ||
		msg.message == WM_CLOSE || msg.message == WM_HOTKEY || msg.message == WM_DROPFILES || msg.message == WM_CONTEXTMENU;
	if (StopButton != NULL && msg.hwnd == StopButton) {
		return true;
	}
	return !input && msg.message != WM_TIMER;
}


bool
EditorWorkClass::Step (LPCTSTR text, float fraction)
{
	if (Window == NULL && ::GetTickCount () - Started >= SHOW_AFTER_MS) {
		Create ();
	}
	if (Window != NULL) {
		char old[256] = { 0 };
		::GetWindowText (Label, old, sizeof (old));
		if (::strcmp (old, text) != 0) {
			::SetWindowText (Label, text);
		}
		::SendMessage (Bar, PBM_SETPOS, (WPARAM)(int)(fraction * 1000.0F), 0);
	}

	MSG msg = { 0 };
	while (::PeekMessage (&msg, NULL, 0, 0, PM_REMOVE)) {
		if (msg.message == WM_QUIT) {
			::PostQuitMessage ((int)msg.wParam);
			Stop ();
			break;
		}
		if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE && Window != NULL && (msg.hwnd == Window || ::IsChild (Window, msg.hwnd))) {
			Stop ();
			continue;
		}
		if (Is_Allowed (msg)) {
			::DispatchMessage (&msg);
		}
	}
	return !Stopped;
}
