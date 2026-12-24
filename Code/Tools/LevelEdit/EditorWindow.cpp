// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include <afxpriv.h>
#include "EditorWindow.h"
#include "EditorVersion.h"
#include "editorcommands.h"
#include "leveledit.h"
#include "uiscale.h"
#include "utils.h"
#include "resource.h"

#include <algorithm>
#include <set>

extern CLevelEditApp	theApp;
extern bool				Is_ProcMap_Batch_Mode (void);


static const char *	WINDOW_SECTION		= "Window";
static const char *	PLACEMENT_VALUE	= "Placement";
static const int		MIN_WIDTH			= 640;
static const int		MIN_HEIGHT			= 480;
static const int		GRIP_WIDTH			= 100;
static const int		GRIP_HEIGHT			= 24;

struct PlacementStruct
{
	RECT		Rect;
	bool		Maximized;
	int		Dpi;
};


static int
Clamp_Int (int value, int low, int high)
{
	return max (low, min (value, high));
}


static bool
Parse_Placement (const char *text, PlacementStruct &placement)
{
	int maximized = 0;
	RECT &rect = placement.Rect;
	if (::sscanf (text, "%ld,%ld,%ld,%ld,%d,%d", &rect.left, &rect.top, &rect.right, &rect.bottom, &maximized, &placement.Dpi) != 6) {
		return false;
	}

	placement.Maximized = (maximized != 0);
	const int limit = 100000;
	return rect.left > -limit && rect.top > -limit && rect.right < limit && rect.bottom < limit &&
		rect.right - rect.left >= 100 && rect.bottom - rect.top >= 50 && placement.Dpi >= 48 && placement.Dpi <= 960;
}


static void
Fit_Placement (PlacementStruct &placement, const std::vector<RECT> &areas, int dpi)
{
	RECT &rect = placement.Rect;
	int width = ::MulDiv (rect.right - rect.left, dpi, placement.Dpi);
	int height = ::MulDiv (rect.bottom - rect.top, dpi, placement.Dpi);
	width = max (width, ::MulDiv (MIN_WIDTH, dpi, 96));
	height = max (height, ::MulDiv (MIN_HEIGHT, dpi, 96));
	placement.Dpi = dpi;
	if (areas.empty ()) {
		rect.right = rect.left + width;
		rect.bottom = rect.top + height;
		return ;
	}

	int grip_width = min (::MulDiv (GRIP_WIDTH, dpi, 96), width);
	int grip_height = ::MulDiv (GRIP_HEIGHT, dpi, 96);
	RECT title = { rect.left, rect.top, rect.left + width, rect.top + grip_height };
	RECT all = areas[0];
	bool in_reach = false;
	size_t nearest = 0;
	double nearest_distance = -1;
	for (size_t index = 0; index < areas.size (); index ++) {
		const RECT &area = areas[index];
		RECT part = { 0 };
		if (::IntersectRect (&part, &title, &area) && part.right - part.left >= grip_width && part.bottom - part.top >= grip_height / 2) {
			in_reach = true;
		}
		::UnionRect (&all, &all, &area);

		double center_x = rect.left + width / 2.0;
		double center_y = rect.top + height / 2.0;
		double x = center_x - max ((double)area.left, min (center_x, (double)area.right));
		double y = center_y - max ((double)area.top, min (center_y, (double)area.bottom));
		double distance = x * x + y * y;
		if (nearest_distance < 0 || distance < nearest_distance) {
			nearest_distance = distance;
			nearest = index;
		}
	}

	if (in_reach) {

		if (rect.left + width > all.right || rect.top + height > all.bottom) {
			width = min (width, (int)(all.right - all.left));
			height = min (height, (int)(all.bottom - all.top));
		}
	} else {
		const RECT &area = areas[nearest];
		width = min (width, (int)(area.right - area.left));
		height = min (height, (int)(area.bottom - area.top));
		rect.left = Clamp_Int (rect.left, area.left, area.right - width);
		rect.top = Clamp_Int (rect.top, area.top, area.bottom - height);
	}
	rect.right = rect.left + width;
	rect.bottom = rect.top + height;
	return ;
}


static BOOL CALLBACK
Add_Monitor_Area (HMONITOR monitor, HDC, LPRECT, LPARAM param)
{
	MONITORINFO info = { sizeof (info) };
	if (::GetMonitorInfo (monitor, &info)) {
		((std::vector<RECT> *)param)->push_back (info.rcWork);
	}
	return TRUE;
}


static bool
Is_Placement_Used (void)
{
	return !::Is_Hidden_Run () && !::Is_Background_Run () && !::Is_Unattended_Run () && !::Is_ProcMap_Batch_Mode ();
}


static void
Offset_By_Taskbar (RECT &rect, int direction)
{
	MONITORINFO monitor = { sizeof (monitor) };
	if (::GetMonitorInfo (::MonitorFromRect (&rect, MONITOR_DEFAULTTONEAREST), &monitor)) {
		::OffsetRect (&rect, direction * (monitor.rcWork.left - monitor.rcMonitor.left), direction * (monitor.rcWork.top - monitor.rcMonitor.top));
	}
	return ;
}


static PlacementStruct	StartPlacement;
static bool					IsStartPending = false;

void
EditorWindow_Restore_Placement (CFrameWnd *frame)
{
	PlacementStruct &placement = StartPlacement;
	std::vector<RECT> areas;
	::EnumDisplayMonitors (NULL, NULL, Add_Monitor_Area, (LPARAM)&areas);
	if (Is_Placement_Used () && Parse_Placement (theApp.GetProfileString (WINDOW_SECTION, PLACEMENT_VALUE), placement)) {
		Fit_Placement (placement, areas, ::Ui_Dpi ());
	} else {

		RECT area = { 0 };
		::SystemParametersInfo (SPI_GETWORKAREA, 0, &area, 0);
		::InflateRect (&area, -(area.right - area.left) / 8, -(area.bottom - area.top) / 8);
		placement.Rect = area;
		placement.Maximized = true;
		placement.Dpi = ::Ui_Dpi ();
	}

	const RECT &rect = placement.Rect;
	::SetWindowPos (frame->m_hWnd, NULL, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);

	int wanted = placement.Maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
	int asked = theApp.m_nCmdShow;
	if (Is_Placement_Used () && asked != SW_SHOWMINIMIZED && asked != SW_MINIMIZE && asked != SW_SHOWMINNOACTIVE && asked != SW_FORCEMINIMIZE) {
		theApp.m_nCmdShow = wanted;
	}
	frame->ShowWindow (wanted);
	IsStartPending = true;
	return ;
}


void
EditorWindow_Finish_Restore (CFrameWnd *frame)
{
	if (!IsStartPending) {
		return ;
	}
	IsStartPending = false;

	WINDOWPLACEMENT info = { sizeof (info) };
	::GetWindowPlacement (frame->m_hWnd, &info);
	info.flags = StartPlacement.Maximized ? WPF_RESTORETOMAXIMIZED : 0;
	info.showCmd = ::IsIconic (frame->m_hWnd) ? SW_SHOWMINIMIZED : (::IsZoomed (frame->m_hWnd) ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
	info.rcNormalPosition = StartPlacement.Rect;
	Offset_By_Taskbar (info.rcNormalPosition, -1);
	::SetWindowPlacement (frame->m_hWnd, &info);
	return ;
}


void
EditorWindow_Save_Placement (CFrameWnd *frame)
{
	WINDOWPLACEMENT info = { sizeof (info) };
	if (!Is_Placement_Used () || !::GetWindowPlacement (frame->m_hWnd, &info)) {
		return ;
	}

	bool minimized = (::IsIconic (frame->m_hWnd) != FALSE);
	bool maximized = (::IsZoomed (frame->m_hWnd) != FALSE) || (minimized && (info.flags & WPF_RESTORETOMAXIMIZED) != 0);
	RECT rect = info.rcNormalPosition;
	if (!minimized && !maximized) {
		::GetWindowRect (frame->m_hWnd, &rect);
	} else {
		Offset_By_Taskbar (rect, 1);
	}

	CString text;
	text.Format ("%ld,%ld,%ld,%ld,%d,%d", rect.left, rect.top, rect.right, rect.bottom, maximized ? 1 : 0, ::Ui_Dpi ());
	theApp.WriteProfileString (WINDOW_SECTION, PLACEMENT_VALUE, text);
	return ;
}


bool
EditorWindow_Is_Text_Box (HWND window)
{
	char name[32] = { 0 };
	if (window == NULL || ::GetClassName (window, name, sizeof (name)) == 0) {
		return false;
	}
	return ::lstrcmpi (name, "Edit") == 0 || ::strnicmp (name, "RichEdit", 8) == 0;
}


bool
EditorWindow_Is_Text_Key (MSG *message)
{
	UINT id = message->message;
	if (id < WM_KEYFIRST || id > WM_KEYLAST || !EditorWindow_Is_Text_Box (message->hwnd)) {
		return false;
	}

	bool read_only = (::GetWindowLong (message->hwnd, GWL_STYLE) & ES_READONLY) != 0;
	if (id == WM_CHAR || id == WM_DEADCHAR) {
		return !read_only;
	}
	if (id != WM_KEYDOWN && id != WM_SYSKEYDOWN) {
		return false;
	}

	bool ctrl = (::GetKeyState (VK_CONTROL) < 0);
	bool alt = (::GetKeyState (VK_MENU) < 0);
	bool shift = (::GetKeyState (VK_SHIFT) < 0);
	WPARAM key = message->wParam;

	bool moves = (key == VK_LEFT || key == VK_RIGHT || key == VK_UP || key == VK_DOWN || key == VK_HOME || key == VK_END ||
		key == VK_PRIOR || key == VK_NEXT);
	if (moves) {
		return !alt;
	}
	if (ctrl && !alt && !shift && (key == 'A' || key == 'C' || key == VK_INSERT)) {

		if (key == 'A') {
			::SendMessage (message->hwnd, EM_SETSEL, 0, -1);
		}
		return true;
	}
	if (read_only) {
		return false;
	}

	if (ctrl && alt) {
		return (::GetKeyState (VK_RMENU) < 0);
	}
	if (ctrl) {
		return key == 'Z' || key == 'Y' || (!shift && (key == 'X' || key == 'V')) || key == VK_BACK || key == VK_DELETE;
	}
	if (alt) {
		return key == VK_BACK;
	}
	if (key == VK_ESCAPE) {

		char parent[32] = { 0 };
		::GetClassName (::GetParent (message->hwnd), parent, sizeof (parent));
		return ::lstrcmpi (parent, "SysTreeView32") == 0 || ::lstrcmpi (parent, "SysListView32") == 0;
	}
	return !(key >= VK_F1 && key <= VK_F24);
}


static bool
Is_Somebody_There (void)
{
	CWnd *main_wnd = ::AfxGetMainWnd ();
	if (main_wnd == NULL || main_wnd->m_hWnd == NULL || ::Is_Silent_Mode ()) {
		return false;
	}
	if (::Is_Hidden_Run ()) {
		return ::GetEnvironmentVariableA ("LEVELEDIT_TEST_DIALOGS", NULL, 0) > 0;
	}

	return ::Is_Background_Run () ? !::IsIconic (main_wnd->m_hWnd) : !::Is_Unattended_Run ();
}


void
EditorWindow_Notify (LPCTSTR title, LPCTSTR text, bool is_error)
{
	CString line = text;
	line.Replace ("\r\n\r\n", " ");
	line.Replace ("\r\n", " ");
	::Output_Message (line + "\r\n");

	if (Is_Somebody_There ()) {
		UINT icon = is_error ? MB_ICONEXCLAMATION : MB_ICONINFORMATION;
		::MessageBox (::AfxGetMainWnd ()->m_hWnd, text, title, MB_OK | (::Is_Hidden_Run () ? MB_ICONQUESTION : icon));
	}
	return ;
}


struct ShortcutStruct
{
	UINT		ID;
	CString	Menu;
	CString	Command;
	CString	Keys;
	CString	MainKey;
};


static CString
Get_Key_Name (const ACCEL &accel)
{
	static const struct { WORD Key; const char *Name; } NAMES[] =
	{
		{ VK_ADD, "Num +" }, { VK_SUBTRACT, "Num -" }, { VK_MULTIPLY, "Num *" }, { VK_DIVIDE, "Num /" }, { VK_DECIMAL, "Num ." },
		{ VK_BACK, "Backspace" }, { VK_DELETE, "Delete" }, { VK_INSERT, "Insert" }, { VK_ESCAPE, "Esc" }, { VK_RETURN, "Enter" },
		{ VK_SPACE, "Space" }, { VK_TAB, "Tab" }, { VK_HOME, "Home" }, { VK_END, "End" }, { VK_PRIOR, "Page Up" }, { VK_NEXT, "Page Down" },
		{ VK_LEFT, "Left" }, { VK_RIGHT, "Right" }, { VK_UP, "Up" }, { VK_DOWN, "Down" }, { VK_PAUSE, "Pause" }
	};

	CString text;
	if (accel.fVirt & FCONTROL) {
		text += "Ctrl+";
	}
	if (accel.fVirt & FALT) {
		text += "Alt+";
	}
	if (accel.fVirt & FSHIFT) {
		text += "Shift+";
	}

	if ((accel.fVirt & FVIRTKEY) == 0) {
		return text + (accel.key == '+' ? CString ("Plus") : (accel.key == '-' ? CString ("Minus") : CString ((char)accel.key)));
	}
	for (int index = 0; index < sizeof (NAMES) / sizeof (NAMES[0]); index ++) {
		if (NAMES[index].Key == accel.key) {
			return text + NAMES[index].Name;
		}
	}

	CString name;
	if (accel.key >= VK_F1 && accel.key <= VK_F24) {
		name.Format ("F%d", accel.key - VK_F1 + 1);
	} else if (accel.key >= VK_NUMPAD0 && accel.key <= VK_NUMPAD9) {
		name.Format ("Num %d", accel.key - VK_NUMPAD0);
	} else {
		UINT letter = ::MapVirtualKey (accel.key, MAPVK_VK_TO_CHAR) & 0x7FFF;
		if (letter > ' ') {
			name = CString ((char)letter);
		} else {
			name.Format ("key %d", accel.key);
		}
	}
	return text + name;
}


static CString
Clean_Menu_Text (CString text)
{
	int tab = text.Find ('\t');
	if (tab >= 0) {
		text = text.Left (tab);
	}
	text.Replace ("&&", "\001");
	text.Remove ('&');
	text.Replace ("\001", "&");
	if (text.Right (3) == "...") {
		text = text.Left (text.GetLength () - 3);
	}
	return text;
}


static void
Find_Menu_Commands (HMENU menu, const CString &path, const std::vector<ACCEL> &keys, std::vector<ShortcutStruct> &list, std::set<UINT> &done)
{
	int count = ::GetMenuItemCount (menu);
	for (int index = 0; index < count; index ++) {
		char buffer[256] = { 0 };
		::GetMenuString (menu, index, buffer, sizeof (buffer), MF_BYPOSITION);
		CString text = Clean_Menu_Text (buffer);

		HMENU popup = ::GetSubMenu (menu, index);
		if (popup != NULL) {
			Find_Menu_Commands (popup, path.IsEmpty () ? text : path + " > " + text, keys, list, done);
			continue;
		}

		UINT id = ::GetMenuItemID (menu, index);
		if (id == 0 || id == (UINT)-1 || done.count (id) != 0) {
			continue;
		}
		for (size_t key_index = 0; key_index < keys.size (); key_index ++) {
			if (keys[key_index].cmd == id) {
				ShortcutStruct shortcut;
				shortcut.ID = id;
				shortcut.Menu = path;
				shortcut.Command = text;
				if (::strchr (buffer, '\t') != NULL) {
					shortcut.MainKey = ::strchr (buffer, '\t') + 1;
				}
				list.push_back (shortcut);
				done.insert (id);
				break;
			}
		}
	}
	return ;
}


static void
Get_Shortcuts (std::vector<ShortcutStruct> &list)
{
	CFrameWnd *frame = (CFrameWnd *)::AfxGetMainWnd ();
	HACCEL table = (frame != NULL) ? frame->GetDefaultAccelerator () : NULL;
	int count = (table != NULL) ? ::CopyAcceleratorTable (table, NULL, 0) : 0;
	if (count <= 0) {
		return ;
	}
	std::vector<ACCEL> keys (count);
	::CopyAcceleratorTable (table, &keys[0], count);

	std::set<UINT> done;
#ifdef PUBLIC_EDITOR_VER
	HMENU loaded = ::LoadMenu (::AfxGetResourceHandle (), MAKEINTRESOURCE (IDR_MAINFRAME2));
#else
	HMENU loaded = ::LoadMenu (::AfxGetResourceHandle (), MAKEINTRESOURCE (IDR_MAINFRAME));
#endif
	if (loaded != NULL) {
		Find_Menu_Commands (loaded, "", keys, list, done);
		::DestroyMenu (loaded);
	}
	if (::GetMenu (frame->m_hWnd) != NULL) {
		Find_Menu_Commands (::GetMenu (frame->m_hWnd), "", keys, list, done);
	}

	for (int index = 0; index < count; index ++) {
		UINT id = keys[index].cmd;
		if (done.count (id) != 0) {
			continue;
		}
		done.insert (id);

		CString text;
		text.LoadString (id);
		int line = text.Find ('\n');
		if (line >= 0) {
			text = text.Mid (line + 1);
		}
		int bracket = text.ReverseFind ('(');
		if (bracket > 0 && text.Right (1) == ")") {
			text = text.Left (bracket);
		}
		text.TrimRight (" .");

		AFX_CMDHANDLERINFO handler = { 0 };
		if (text.IsEmpty ()) {
			if (!frame->OnCmdMsg (id, CN_COMMAND, NULL, &handler)) {
				continue;
			}
			text.Format ("Command %u", id);
		}

		ShortcutStruct shortcut;
		shortcut.ID = id;
		shortcut.Menu = "(not in a menu)";
		shortcut.Command = text;
		list.push_back (shortcut);
	}

	for (size_t item = 0; item < list.size (); item ++) {
		for (int index = 0; index < count; index ++) {
			if (keys[index].cmd == list[item].ID) {
				CString name = Get_Key_Name (keys[index]);
				CString &text = list[item].Keys;
				if (text.IsEmpty ()) {
					text = name;
				} else {
					text = (name == list[item].MainKey) ? name + " or " + text : text + " or " + name;
				}
			}
		}
	}
	return ;
}


class ShortcutsDialogClass : public CDialog
{
public:
	ShortcutsDialogClass (CWnd *parent) : CDialog (IDD_SHORTCUTS, parent) {}

protected:
	virtual BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		CListCtrl *list = (CListCtrl *)GetDlgItem (IDC_SHORTCUTS_LIST);
		ListView_SetExtendedListViewStyle (list->m_hWnd, LVS_EX_FULLROWSELECT);

		CRect rect;
		list->GetClientRect (&rect);
		int width = rect.Width () - ::GetSystemMetrics (SM_CXVSCROLL);
		list->InsertColumn (0, "Command", LVCFMT_LEFT, width * 42 / 100);
		list->InsertColumn (1, "Keys", LVCFMT_LEFT, width * 33 / 100);
		list->InsertColumn (2, "Menu", LVCFMT_LEFT, width * 25 / 100);

		std::vector<ShortcutStruct> shortcuts;
		Get_Shortcuts (shortcuts);
		for (size_t index = 0; index < shortcuts.size (); index ++) {
			int item = list->InsertItem ((int)index, shortcuts[index].Command);
			list->SetItemText (item, 1, shortcuts[index].Keys);
			list->SetItemText (item, 2, shortcuts[index].Menu);
		}
		return TRUE;
	}
};


void
EditorWindow_Show_Shortcuts (CWnd *parent)
{
	ShortcutsDialogClass dialog (parent);
	dialog.DoModal ();
	return ;
}


CString
EditorWindow_Version_Text (void)
{
	CString text = "Version " EDITOR_VERSION_TEXT;
#if !EDITOR_RELEASE_BUILD
	text += " (development build)";
#endif
	return text;
}


bool
EditorWindow_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = false;
	if (tokens.empty ()) {
		return true;
	}

	if (tokens[0] == "shortcuts") {
		handled = true;
		std::vector<ShortcutStruct> shortcuts;
		Get_Shortcuts (shortcuts);
		result = "[";
		for (size_t index = 0; index < shortcuts.size (); index ++) {
			JsonWriterClass json;
			json.Begin_Object ();
			json.Unsigned ("id", shortcuts[index].ID);
			json.String ("command", shortcuts[index].Command);
			json.String ("keys", shortcuts[index].Keys);
			json.String ("menu", shortcuts[index].Menu);
			json.End_Object ();
			result += (index > 0 ? "," : "") + json.Get_Text ();
		}
		result += "]";
		return true;
	}

	if (tokens[0] == "window-fit" && ::Is_Hidden_Run ()) {
		handled = true;
		PlacementStruct placement;
		if (tokens.size () < 3 || !Parse_Placement (tokens[1].c_str (), placement)) {
			error = "no usable placement";
			return false;
		}
		std::vector<RECT> areas;
		for (size_t index = 3; index < tokens.size (); index ++) {
			RECT area = { 0 };
			if (::sscanf (tokens[index].c_str (), "%ld,%ld,%ld,%ld", &area.left, &area.top, &area.right, &area.bottom) == 4) {
				areas.push_back (area);
			}
		}
		Fit_Placement (placement, areas, ::atoi (tokens[2].c_str ()));
		char text[128] = { 0 };
		::sprintf (text, "[%ld,%ld,%ld,%ld,%s]", placement.Rect.left, placement.Rect.top, placement.Rect.right, placement.Rect.bottom,
			placement.Maximized ? "true" : "false");
		result = text;
		return true;
	}

	return true;
}
