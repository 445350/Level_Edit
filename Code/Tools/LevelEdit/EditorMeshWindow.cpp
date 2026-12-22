// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "uiscale.h"
#include "editormeshcommands.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "sceneeditor.h"
#include "utils.h"
#include "node.h"
#include "nodetypes.h"
#include "groupmgr.h"
#include <string>
#include <vector>

namespace
{

enum
{
	ID_MESH_OPEN_SELECTED	= EDITOR_MESH_FIRST_ID,
	ID_MESH_WINDOW,
	ID_MESH_CUT,
	ID_MESH_SPLIT,
	ID_MESH_DELETE_FACES,
	ID_MESH_UNDO,
	ID_MESH_REDO,
	ID_MESH_SAVE,
	ID_MESH_SAVE_AS,
	ID_MESH_CLOSE,
	ID_MESH_HELP,
	ID_MESH_LAST
};

const char *MENU_TITLE = "&Mesh";

HWND	Window = NULL;
HWND	Output = NULL;
HWND	Input = NULL;
WNDPROC	InputProc = NULL;
std::vector<std::string>	History;
int	HistoryPos = 0;

enum { CTL_OUTPUT = 100, CTL_INPUT, CTL_RUN, CTL_BUTTON_FIRST = 200 };

struct ButtonStruct
{
	const char *	Label;
	int				Command;
};

const ButtonStruct Buttons[] =
{
	{ "Open selected terrain",	ID_MESH_OPEN_SELECTED },
	{ "Cut selection",			ID_MESH_CUT },
	{ "Split selection",		ID_MESH_SPLIT },
	{ "Undo",					ID_MESH_UNDO },
	{ "Redo",					ID_MESH_REDO },
	{ "Save",					ID_MESH_SAVE },
	{ "Help",					ID_MESH_HELP },
};
const int ButtonCount = sizeof (Buttons) / sizeof (Buttons[0]);

bool
Has_Level (void)
{
	return ::Get_Current_Document () != NULL && ::Get_Scene_Editor () != NULL;
}

void
Append_Output (const std::string &text)
{
	if (Output == NULL) {
		return;
	}
	std::string crlf;
	for (size_t index = 0; index < text.size (); index ++) {
		if (text[index] == '\n' && (index == 0 || text[index - 1] != '\r')) {
			crlf += '\r';
		}
		crlf += text[index];
	}
	crlf += "\r\n";
	int length = ::GetWindowTextLength (Output);
	if (length > 200000) {
		::SetWindowText (Output, "");
		length = 0;
	}
	::SendMessage (Output, EM_SETSEL, length, length);
	::SendMessage (Output, EM_REPLACESEL, FALSE, (LPARAM)crlf.c_str ());
}

std::string
Readable (const std::string &json)
{
	std::string out;
	int depth = 0;
	bool in_string = false;
	for (size_t index = 0; index < json.size (); index ++) {
		char ch = json[index];
		out += ch;
		if (in_string) {
			if (ch == '\\' && index + 1 < json.size ()) {
				out += json[++ index];
			} else if (ch == '"') {
				in_string = false;
			}
			continue;
		}
		if (ch == '"') {
			in_string = true;
		} else if (ch == '{' || ch == '[') {
			depth ++;
		} else if (ch == '}' || ch == ']') {
			depth --;
		} else if (ch == ',' && depth == 1) {
			out += "\n  ";
		}
	}
	return out;
}

bool
Run (const std::string &line, bool show_result = true)
{
	std::string result;
	std::string error;
	Append_Output ("> " + line);
	bool ok = EditorMesh_Run_Line (line.c_str (), result, error);
	if (ok) {
		if (show_result) {
			Append_Output (Readable (result));
		}
	} else {
		Append_Output ("error: " + error);
		if (Window == NULL) {
			::AfxMessageBox (error.c_str (), MB_ICONWARNING);
		}
	}
	if (ok && Window == NULL && show_result) {
		::Refresh_Main_View ();
	}
	return ok;
}

std::string
Selection_Region (void)
{
	SelectionMgrClass &selection = ::Get_Scene_Editor ()->Get_Selection_Mgr ();
	if (selection.Get_Count () == 1 && selection.Get_At (0)->Get_Type () == NODE_TYPE_ZONE) {
		char text[64];
		::sprintf (text, "shape=zone zone=%u", (unsigned)selection.Get_At (0)->Get_ID ());
		return text;
	}
	return "shape=selection";
}

void
Open_Selected (void)
{
	SelectionMgrClass &selection = ::Get_Scene_Editor ()->Get_Selection_Mgr ();
	for (int index = 0; index < selection.Get_Count (); index ++) {
		NodeClass *node = selection.Get_At (index);
		if (node->Get_Type () == NODE_TYPE_TERRAIN || node->Get_Type () == NODE_TYPE_TERRAIN_SECTION) {
			char text[64];
			::sprintf (text, "mesh-open node=%u", (unsigned)node->Get_ID ());
			std::string line = text;
			if (EditorMesh_Is_Modified ()) {
				if (::AfxMessageBox ("The open model has unsaved changes. Drop them?", MB_YESNO | MB_ICONQUESTION) != IDYES) {
					return;
				}
				line += " discard=true";
			}
			Run (line);
			return;
		}
	}
	::AfxMessageBox ("Select a terrain object (or one of its sections) first.", MB_ICONINFORMATION);
}

void
Save_As (void)
{
	CFileDialog dialog (FALSE, "w3d", (EditorMesh_Model_Name () + ".w3d").c_str (),
		OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT | OFN_EXPLORER, "W3D models (*.w3d)|*.w3d||", ::AfxGetMainWnd ());
	if (dialog.DoModal () != IDOK) {
		return;
	}
	std::string path = (LPCTSTR)dialog.GetPathName ();
	std::string name = (LPCTSTR)dialog.GetFileTitle ();
	std::string line = "mesh-save \"file=" + path + "\"";
	if (::_stricmp (name.c_str (), EditorMesh_Model_Name ().c_str ()) != 0 &&
		 ::AfxMessageBox (("Rename the model inside to " + name + " too? The game finds models by file name.").c_str (), MB_YESNO | MB_ICONQUESTION) == IDYES)
	{
		line += " rename=" + name;
	}
	Run (line);
}

void
Close_Model (void)
{
	std::string line = "mesh-close";
	if (EditorMesh_Is_Modified ()) {
		if (::AfxMessageBox ("Drop the unsaved changes to the model?", MB_YESNO | MB_ICONQUESTION) != IDYES) {
			return;
		}
		line += " discard=true";
	}
	Run (line);
}

void Show_Window (void);

bool
Do_Command (UINT id)
{
	switch (id) {
		case ID_MESH_OPEN_SELECTED:	Open_Selected ();									return true;
		case ID_MESH_WINDOW:			Show_Window ();										return true;
		case ID_MESH_CUT:				Run ("mesh-cut " + Selection_Region ());		return true;
		case ID_MESH_SPLIT:			Run ("mesh-split into=PART " + Selection_Region ());	return true;
		case ID_MESH_DELETE_FACES:	Run ("mesh-delete-faces " + Selection_Region ());	return true;
		case ID_MESH_UNDO:			Run ("mesh-undo");									return true;
		case ID_MESH_REDO:			Run ("mesh-redo");									return true;
		case ID_MESH_SAVE:			Run ("mesh-save");									return true;
		case ID_MESH_SAVE_AS:		Save_As ();												return true;
		case ID_MESH_CLOSE:			Close_Model ();										return true;
		case ID_MESH_HELP:
			Show_Window ();
			Append_Output (EditorMesh_Help_Text ());
			return true;
	}
	return false;
}

void
Layout (void)
{
	RECT rect;
	::GetClientRect (Window, &rect);
	int width = rect.right - rect.left;
	int height = rect.bottom - rect.top;
	const int pad = Ui_Scale (6);
	const int row = Ui_Scale (26);
	const int run_width = Ui_Scale (70);
	int button_width = (width - pad * (ButtonCount + 1)) / ButtonCount;
	for (int index = 0; index < ButtonCount; index ++) {
		::MoveWindow (::GetDlgItem (Window, CTL_BUTTON_FIRST + index), pad + index * (button_width + pad), pad, button_width, row, TRUE);
	}
	int top = pad * 2 + row;
	::MoveWindow (Output, pad, top, width - pad * 2, height - top - row - pad * 2, TRUE);
	::MoveWindow (Input, pad, height - row - pad, width - pad * 3 - run_width, row, TRUE);
	::MoveWindow (::GetDlgItem (Window, CTL_RUN), width - pad - run_width, height - row - pad, run_width, row, TRUE);
}

void
Run_Input (void)
{
	char buffer[4096];
	::GetWindowText (Input, buffer, sizeof (buffer));
	std::string line = buffer;
	size_t first = line.find_first_not_of (" \t");
	if (first == std::string::npos) {
		return;
	}
	line = line.substr (first);
	if (line.compare (0, 5, "mesh-") != 0) {
		line = "mesh-" + line;
	}
	History.push_back (line);
	HistoryPos = (int)History.size ();
	::SetWindowText (Input, "");
	Run (line);
}

LRESULT CALLBACK
Input_Proc (HWND wnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	if (message == WM_KEYDOWN) {
		if (wparam == VK_RETURN) {
			Run_Input ();
			return 0;
		}
		if ((wparam == VK_UP || wparam == VK_DOWN) && !History.empty ()) {
			HistoryPos += (wparam == VK_UP) ? -1 : 1;
			HistoryPos = max (0, min ((int)History.size (), HistoryPos));
			::SetWindowText (Input, HistoryPos < (int)History.size () ? History[HistoryPos].c_str () : "");
			::SendMessage (Input, EM_SETSEL, 0x7FFF, 0x7FFF);
			return 0;
		}
	} else if (message == WM_CHAR && (wparam == '\r' || wparam == '\n')) {
		return 0;
	} else if (message == WM_GETDLGCODE) {
		return DLGC_WANTALLKEYS | ::CallWindowProc (InputProc, wnd, message, wparam, lparam);
	}
	return ::CallWindowProc (InputProc, wnd, message, wparam, lparam);
}

LRESULT CALLBACK
Window_Proc (HWND wnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	switch (message) {
		case WM_SIZE:
			if (Output != NULL) {
				Layout ();
			}
			return 0;

		case WM_COMMAND:
		{
			int id = LOWORD (wparam);
			if (id == CTL_RUN) {
				Run_Input ();
			} else if (id >= CTL_BUTTON_FIRST && id < CTL_BUTTON_FIRST + ButtonCount) {
				if (Has_Level ()) {
					Do_Command (Buttons[id - CTL_BUTTON_FIRST].Command);
				}
			}
			::SetFocus (Input);
			return 0;
		}

		case WM_ACTIVATE:
			if (LOWORD (wparam) != WA_INACTIVE && Input != NULL) {
				::SetFocus (Input);
			}
			return 0;

		case WM_CLOSE:
			::ShowWindow (wnd, SW_HIDE);
			return 0;

		case WM_DESTROY:
			Window = Output = Input = NULL;
			return 0;
	}
	return ::DefWindowProc (wnd, message, wparam, lparam);
}

void
Show_Window (void)
{
	if (Window != NULL) {
		::ShowWindow (Window, SW_SHOW);
		::SetForegroundWindow (Window);
		return;
	}
	HINSTANCE instance = ::AfxGetInstanceHandle ();
	static bool registered = false;
	if (!registered) {
		WNDCLASS wc = { 0 };
		wc.lpfnWndProc = Window_Proc;
		wc.hInstance = instance;
		wc.hCursor = ::LoadCursor (NULL, IDC_ARROW);
		wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
		wc.lpszClassName = "RenegadeMeshTools";
		::RegisterClass (&wc);
		registered = true;
	}
	HWND owner = ::AfxGetMainWnd () != NULL ? ::AfxGetMainWnd ()->m_hWnd : NULL;
	Window = ::CreateWindowEx (WS_EX_TOOLWINDOW, "RenegadeMeshTools", "Mesh Tools",
		WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, Ui_Scale (820), Ui_Scale (520), owner, NULL, instance, NULL);
	if (Window == NULL) {
		return;
	}
	HFONT font = (HFONT)::GetStockObject (DEFAULT_GUI_FONT);
	HFONT fixed = ::CreateFont (-Ui_Scale (13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, FIXED_PITCH, "Consolas");
	for (int index = 0; index < ButtonCount; index ++) {
		HWND button = ::CreateWindow ("BUTTON", Buttons[index].Label, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
			0, 0, 10, 10, Window, (HMENU)(INT_PTR)(CTL_BUTTON_FIRST + index), instance, NULL);
		::SendMessage (button, WM_SETFONT, (WPARAM)font, TRUE);
	}
	Output = ::CreateWindowEx (WS_EX_CLIENTEDGE, "EDIT", "",
		WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL,
		0, 0, 10, 10, Window, (HMENU)CTL_OUTPUT, instance, NULL);
	Input = ::CreateWindowEx (WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
		0, 0, 10, 10, Window, (HMENU)CTL_INPUT, instance, NULL);
	HWND run = ::CreateWindow ("BUTTON", "Run", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
		0, 0, 10, 10, Window, (HMENU)CTL_RUN, instance, NULL);
	::SendMessage (Output, WM_SETFONT, (WPARAM)(fixed != NULL ? fixed : font), TRUE);
	::SendMessage (Input, WM_SETFONT, (WPARAM)(fixed != NULL ? fixed : font), TRUE);
	::SendMessage (run, WM_SETFONT, (WPARAM)font, TRUE);
	InputProc = (WNDPROC)::SetWindowLongPtr (Input, GWLP_WNDPROC, (LONG_PTR)Input_Proc);
	Layout ();
	Append_Output ("Mesh Tools: type a mesh command (\"mesh-\" is optional) and press Enter; Up/Down recall earlier lines.\n"
		"Start with Open selected terrain, or: open node=<terrain object id>.  help lists every command.\n"
		"Cut/Split selection use the selected zone, or the box around the selected objects.");
	::ShowWindow (Window, SW_SHOW);
	::SetFocus (Input);
}

}


void
EditorMesh_Ensure_Menu (void)
{
	CWnd *main = ::AfxGetMainWnd ();
	if (main == NULL || main->m_hWnd == NULL) {
		return;
	}
	HMENU bar = ::GetMenu (main->m_hWnd);
	if (bar == NULL) {
		return;
	}
	int count = ::GetMenuItemCount (bar);
	for (int index = 0; index < count; index ++) {
		char text[64] = { 0 };
		::GetMenuString (bar, index, text, sizeof (text), MF_BYPOSITION);
		if (::strcmp (text, MENU_TITLE) == 0) {
			return;
		}
	}
	HMENU popup = ::CreatePopupMenu ();
	::AppendMenu (popup, MF_STRING, ID_MESH_WINDOW, "Mesh &Tools...");
	::AppendMenu (popup, MF_SEPARATOR, 0, NULL);
	::AppendMenu (popup, MF_STRING, ID_MESH_OPEN_SELECTED, "&Open Selected Terrain Model");
	::AppendMenu (popup, MF_STRING, ID_MESH_CUT, "&Cut Away Selection\tzone or objects' box");
	::AppendMenu (popup, MF_STRING, ID_MESH_SPLIT, "S&plit Selection Into New Mesh");
	::AppendMenu (popup, MF_STRING, ID_MESH_DELETE_FACES, "&Delete Triangles In Selection");
	::AppendMenu (popup, MF_SEPARATOR, 0, NULL);
	::AppendMenu (popup, MF_STRING, ID_MESH_UNDO, "&Undo Mesh Edit");
	::AppendMenu (popup, MF_STRING, ID_MESH_REDO, "&Redo Mesh Edit");
	::AppendMenu (popup, MF_SEPARATOR, 0, NULL);
	::AppendMenu (popup, MF_STRING, ID_MESH_SAVE, "&Save Model");
	::AppendMenu (popup, MF_STRING, ID_MESH_SAVE_AS, "Save Model &As...");
	::AppendMenu (popup, MF_STRING, ID_MESH_CLOSE, "C&lose Model");
	::AppendMenu (popup, MF_SEPARATOR, 0, NULL);
	::AppendMenu (popup, MF_STRING, ID_MESH_HELP, "Mesh Command &Help");

	int position = count > 0 ? count - 1 : 0;
	::InsertMenu (bar, position, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)popup, MENU_TITLE);
	::DrawMenuBar (main->m_hWnd);
}

bool
EditorMesh_On_Command (UINT id)
{
	if (id < EDITOR_MESH_FIRST_ID || id >= (UINT)ID_MESH_LAST) {
		return false;
	}
	if (!Has_Level () && id != ID_MESH_WINDOW && id != ID_MESH_HELP) {
		return true;
	}
	return Do_Command (id);
}

bool
EditorMesh_On_Update_Command (CCmdUI *cmd_ui)
{
	UINT id = cmd_ui->m_nID;
	if (id < EDITOR_MESH_FIRST_ID || id >= (UINT)ID_MESH_LAST) {
		return false;
	}
	bool level = Has_Level ();
	bool open = EditorMesh_Is_Open ();
	bool selected = level && ::Get_Scene_Editor ()->Get_Selection_Mgr ().Get_Count () > 0;
	BOOL enable = TRUE;
	switch (id) {
		case ID_MESH_OPEN_SELECTED:	enable = selected;									break;
		case ID_MESH_CUT:
		case ID_MESH_SPLIT:
		case ID_MESH_DELETE_FACES:		enable = open && selected;							break;
		case ID_MESH_UNDO:				enable = EditorMesh_Can_Undo ();					break;
		case ID_MESH_REDO:				enable = EditorMesh_Can_Redo ();					break;
		case ID_MESH_SAVE:
		case ID_MESH_SAVE_AS:
		case ID_MESH_CLOSE:				enable = open;											break;
	}
	cmd_ui->Enable (enable);
	return true;
}
