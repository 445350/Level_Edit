// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "EditorLibrarySearch.h"
#include "AssetLibrary.h"
#include "AssistantNet.h"
#include "EditorLibrary.h"
#include "EditorLibraryShare.h"
#include "resource.h"
#include <commctrl.h>
#include <math.h>
#include <stdio.h>
#include <string>
#include <vector>

extern bool Is_Hidden_Run (void);

using namespace AssistantNet;


static const char * const	TYPES[] = { "Buildings", "Vehicles", "Weapons", "Props", "Textures", "Sounds", "Levels", "Characters", "Mods", "Demos", "Tools" };


static std::string
Number_Text (double number)
{
	char text[400];
	::sprintf (text, "%.0f", number);
	return text;
}


static std::string
Count_Text (size_t count, const char *one, const char *more)
{
	return Number_Text ((double)count) + " " + ((count == 1) ? one : more);
}


static std::string
Size_Text (double bytes)
{
	char text[400];
	if (bytes >= 1024.0 * 1024.0) {
		::sprintf (text, "%.1f MB", bytes / (1024.0 * 1024.0));
	} else {
		::sprintf (text, "%.0f KB", ::ceil (bytes / 1024.0));
	}
	return text;
}


static std::string
Lines_Of (const std::string &text)
{
	std::string result;
	size_t start = 0;
	while (start < text.size () && result.size () < 6000) {
		size_t end = text.find ('\n', start);
		end = (end == std::string::npos) ? text.size () : end;
		result += AssetLibrary::Clean (text.substr (start, end - start), 1000) + "\r\n";
		start = end + 1;
	}
	return result;
}


class LibrarySearchDialogClass : public CDialog
{
public:
	LibrarySearchDialogClass (CWnd *parent) : CDialog (IDD_LIBRARY_SEARCH, parent), Page (1), Pages (1) {}

protected:
	enum { MESSAGE_START = WM_APP + 71 };

	int Ask (const std::string &utf8)
	{
		return ::MessageBoxW (m_hWnd, Utf8_To_Wide (utf8).c_str (), L"Find Packages", MB_YESNO | MB_ICONQUESTION);
	}

	void Tell (const std::string &utf8, bool good = false)
	{
		::MessageBoxW (m_hWnd, Utf8_To_Wide (utf8).c_str (), L"Find Packages",
			MB_OK | (::Is_Hidden_Run () ? MB_ICONQUESTION : (good ? MB_ICONINFORMATION : MB_ICONEXCLAMATION)));
	}

	void Put (int control, const std::string &utf8)
	{
		::SetWindowTextW (GetDlgItem (control)->m_hWnd, Utf8_To_Wide (utf8).c_str ());
	}

	HWND List (void)	{ return GetDlgItem (IDC_LFP_LIST)->m_hWnd; }

	void Cell (int row, int column, const std::string &utf8)
	{
		std::wstring text = Utf8_To_Wide (AssetLibrary::Clean (utf8, 200));
		LVITEMW cell = { 0 };
		cell.mask = LVIF_TEXT;
		cell.iItem = row;
		cell.iSubItem = column;
		cell.pszText = (wchar_t *)text.c_str ();
		::SendMessageW (List (), (column == 0) ? LVM_INSERTITEMW : LVM_SETITEMTEXTW, (column == 0) ? 0 : row, (LPARAM)&cell);
	}

	int Chosen (void)
	{
		int row = ListView_GetNextItem (List (), -1, LVNI_SELECTED);
		return (row >= 0 && row < (int)Found.size ()) ? row : -1;
	}

	void Show_Buttons (void)
	{
		int row = Chosen ();
		GetDlgItem (IDC_LFP_DETAILS)->EnableWindow (row >= 0);
		GetDlgItem (IDC_LFP_INSTALL)->EnableWindow (row >= 0 && Found[row].Downloadable);
		GetDlgItem (IDC_LFP_PREVIOUS)->EnableWindow (Page > 1);
		GetDlgItem (IDC_LFP_NEXT)->EnableWindow (Page < Pages);
	}

	void Search (int page)
	{
		std::string words = Words;
		std::string type = Type;
		if (page == 0) {
			wchar_t typed[256] = { 0 };
			::GetWindowTextW (GetDlgItem (IDC_LFP_WORDS)->m_hWnd, typed, 255);
			int chosen = (int)::SendMessageW (GetDlgItem (IDC_LFP_TYPE)->m_hWnd, CB_GETCURSEL, 0, 0);
			words = Wide_To_Utf8 (typed);
			type = (chosen > 0) ? TYPES[chosen - 1] : "";
			page = 1;
		}
		AJson result;
		std::string error;
		bool ok = false;
		{
			CWaitCursor wait_cursor;
			ok = AssetLibrary::Find_Packages (words, type, page, result, error);
		}
		if (!ok) {
			if (Found.empty ()) {
				Put (IDC_LFP_COUNT, "");
			}
			Tell (error);
			return ;
		}

		Words = words;
		Type = type;
		Found.clear ();
		ListView_DeleteAllItems (List ());
		Put (IDC_LFP_TEXT, "");
		const AJson *list = result.Get ("packages");
		for (size_t index = 0; list != NULL && index < list->Items.size () && index < 500; index ++) {
			const AJson &package = list->Items[index];
			FoundStruct found;
			found.Id = package.Get_String ("id");
			found.Downloadable = package.Get_Bool ("downloadable");
			int row = (int)Found.size ();
			Found.push_back (found);
			Cell (row, 0, package.Get_String ("name"));
			Cell (row, 1, package.Get_String ("type"));
			Cell (row, 2, package.Get_String ("author"));
			Cell (row, 3, package.Get_String ("rights"));
			Cell (row, 4, Size_Text (package.Get_Number ("bytes")));
		}
		Page = (int)result.Get_Number ("page", page);
		Pages = (int)result.Get_Number ("pages", 1);
		size_t total = (size_t)result.Get_Number ("total", (double)Found.size ());
		std::string text = Count_Text (total, "package", "packages");
		if (total == 0) {
			text = (Words.empty () && Type.empty ()) ? "This library has no packages yet." : "Nothing was found. Try fewer or other words, or All types.";
		} else if (Pages > 1) {
			text += ", page " + Number_Text (Page) + " of " + Number_Text (Pages);
		}
		Put (IDC_LFP_COUNT, text);
		Show_Buttons ();
	}

	void Show_Details (void)
	{
		int row = Chosen ();
		if (row < 0) {
			return ;
		}
		AJson package;
		std::string error;
		bool ok = false;
		{
			CWaitCursor wait_cursor;
			ok = AssetLibrary::Package (Found[row].Id, package, error);
		}
		if (!ok) {
			Tell (error);
			return ;
		}
		std::string text = AssetLibrary::Clean (package.Get_String ("name"), 200) + ", version " + Number_Text (package.Get_Number ("version")) +
			"\r\nAuthor: " + AssetLibrary::Clean (package.Get_String ("author"), 200) +
			"\r\nRights: " + AssetLibrary::Clean (package.Get_String ("rights"), 200);
		std::string licence = AssetLibrary::Clean (package.Get_String ("licence"), 200);
		text += licence.empty () ? std::string ("\r\n") : " (" + licence + ")\r\n";
		text += Lines_Of (package.Get_String ("rights_note"));
		std::string summary = Lines_Of (package.Get_String ("summary"));
		std::string description = Lines_Of (package.Get_String ("description"));
		text += summary.empty () ? summary : "\r\n" + summary;
		text += description.empty () ? description : "\r\n" + description;
		text += Names_Of (package, "missing", "", "It lacks");
		text += Names_Of (package, "presets", "name", "Presets");
		text += Names_Of (package, "files", "path", "Files");
		Put (IDC_LFP_TEXT, text);
	}

	static std::string Names_Of (const AJson &package, const char *list_name, const char *key, const char *title)
	{
		const AJson *list = package.Get (list_name);
		if (list == NULL || !list->Is_Array () || list->Items.empty ()) {
			return std::string ();
		}
		std::string text = "\r\n" + std::string (title) + " (" + Number_Text ((double)list->Items.size ()) + "):\r\n";
		for (size_t index = 0; index < list->Items.size () && index < 200; index ++) {
			const AJson &item = list->Items[index];
			text += "  " + AssetLibrary::Clean (item.Is_String () ? item.String : item.Get_String (key), 250) + "\r\n";
		}
		if (list->Items.size () > 200) {
			text += "  and " + Number_Text ((double)list->Items.size () - 200) + " more\r\n";
		}
		return text;
	}

	void Install (void)
	{
		int row = Chosen ();
		if (row < 0) {
			return ;
		}
		AssetLibrary::PlanStruct plan;
		std::string error;
		bool ok = false;
		{
			CWaitCursor wait_cursor;
			ok = AssetLibrary::Plan (Found[row].Id, 0, plan, error) && EditorLibrary_Can_Install (plan, error);
		}
		if (!ok) {
			Tell (error);
			return ;
		}
		if (Ask ("Install this package from the online library into the mod?\n\n" + plan.Question () + EditorLibraryShare_Question ()) != IDYES) {
			return ;
		}
		AJson result;
		{
			CWaitCursor wait_cursor;
			AssetLibrary::FetchStruct fetch;
			ok = AssetLibrary::Fetch (plan, fetch, error) && EditorLibrary_Import (plan, fetch, result, error);
		}
		if (!ok) {
			Tell (error);
			return ;
		}
		Tell (Installed_Text (plan, result), true);
	}

	static std::string Installed_Text (const AssetLibrary::PlanStruct &plan, const AJson &result)
	{
		const AJson *import = result.Get ("import");
		const AJson *files = (import != NULL) ? import->Get ("files") : NULL;
		const AJson *presets = (import != NULL) ? import->Get ("presets_added") : NULL;
		const AJson *models = (import != NULL) ? import->Get ("models") : NULL;
		const AJson *warnings = (import != NULL) ? import->Get ("warnings") : NULL;
		size_t preset_count = (presets != NULL) ? presets->Items.size () : 0;
		std::string text = "\"" + plan.Name + "\" is installed: " + Count_Text ((files != NULL) ? files->Items.size () : 0, "file", "files");
		if (preset_count > 0) {
			text += " and " + Count_Text (preset_count, "preset", "presets") + ". Save the presets to keep them";
		}
		text += ".";
		if (preset_count == 0 && models != NULL && !models->Items.empty ()) {
			text += "\n\nTo place a model, make a preset and set its ModelName to one of these:";
			for (size_t index = 0; index < models->Items.size () && index < 8; index ++) {
				text += "\n" + models->Items[index].Get_String ("use_as_ModelName");
			}
			if (models->Items.size () > 8) {
				text += "\nand " + Number_Text ((double)models->Items.size () - 8) + " more";
			}
		}
		for (size_t index = 0; warnings != NULL && index < warnings->Items.size () && index < 5; index ++) {
			text += ((index == 0) ? "\n\n" : "\n") + AssetLibrary::Clean (warnings->Items[index].String, 400) + ".";
		}
		const AJson *shared = result.Get ("shared_session");
		if (shared != NULL) {
			text += "\n\n" + shared->Get_String ("message");
		}
		std::string not_noted = result.Get_String ("not_noted");
		return not_noted.empty () ? text : text + "\n\n" + not_noted;
	}

	virtual BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		ListView_SetExtendedListViewStyle (List (), LVS_EX_FULLROWSELECT);
		static const char *titles[] = { "Name", "Type", "Author", "Rights", "Size" };
		static const int widths[] = { 180, 74, 96, 210, 60 };
		CClientDC screen (this);
		for (int index = 0; index < 5; index ++) {
			LVCOLUMNA column = { 0 };
			column.mask = LVCF_TEXT | LVCF_WIDTH;
			column.cx = ::MulDiv (widths[index], screen.GetDeviceCaps (LOGPIXELSX), 96);
			column.pszText = (char *)titles[index];
			::SendMessageA (List (), LVM_INSERTCOLUMNA, index, (LPARAM)&column);
		}
		HWND type = GetDlgItem (IDC_LFP_TYPE)->m_hWnd;
		::SendMessageA (type, CB_ADDSTRING, 0, (LPARAM)"All types");
		for (int entry = 0; entry < (int)(sizeof (TYPES) / sizeof (TYPES[0])); entry ++) {
			::SendMessageA (type, CB_ADDSTRING, 0, (LPARAM)TYPES[entry]);
		}
		::SendMessageA (type, CB_SETCURSEL, 0, 0);
		::SendMessageA (GetDlgItem (IDC_LFP_WORDS)->m_hWnd, EM_LIMITTEXT, 200, 0);
		Put (IDC_LFP_COUNT, "Asking the library...");
		Show_Buttons ();
		PostMessage (MESSAGE_START);
		return TRUE;
	}

	virtual BOOL OnCommand (WPARAM wparam, LPARAM lparam)
	{
		if (LOWORD (wparam) == IDC_LFP_TYPE && HIWORD (wparam) == CBN_SELCHANGE) {
			Search (0);
			return TRUE;
		}
		if (HIWORD (wparam) == BN_CLICKED) {
			switch (LOWORD (wparam)) {
				case IDC_LFP_PREVIOUS:	Search (Page - 1);	return TRUE;
				case IDC_LFP_NEXT:		Search (Page + 1);	return TRUE;
				case IDC_LFP_DETAILS:	Show_Details ();		return TRUE;
				case IDC_LFP_INSTALL:	Install ();				return TRUE;
			}
		}
		return CDialog::OnCommand (wparam, lparam);
	}

	virtual BOOL OnNotify (WPARAM wparam, LPARAM lparam, LRESULT *result)
	{
		NMHDR *header = (NMHDR *)lparam;
		if (wparam == IDC_LFP_LIST && header->code == LVN_ITEMCHANGED) {
			Show_Buttons ();
		} else if (wparam == IDC_LFP_LIST && header->code == NM_DBLCLK) {
			Show_Details ();
			return TRUE;
		}
		return CDialog::OnNotify (wparam, lparam, result);
	}

	virtual LRESULT WindowProc (UINT message, WPARAM wparam, LPARAM lparam)
	{
		if (message == MESSAGE_START) {
			Search (0);
			return 0;
		}
		return CDialog::WindowProc (message, wparam, lparam);
	}

	virtual void OnOK (void)
	{
		Search (0);
		return ;
	}

private:
	struct FoundStruct
	{
		std::string	Id;
		bool			Downloadable;
	};

	std::vector<FoundStruct>	Found;
	std::string						Words;
	std::string						Type;
	int								Page;
	int								Pages;
};


void
EditorLibrarySearch_Show (CWnd *parent)
{
	LibrarySearchDialogClass dialog (parent);
	dialog.DoModal ();
	return ;
}
