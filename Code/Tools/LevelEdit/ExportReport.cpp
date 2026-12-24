// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "exportreport.h"
#include "editorcommands.h"
#include "leveledit.h"
#include "utils.h"
#include "editorsafety.h"
#include <map>

namespace
{

const size_t	NAMES_SHOWN = 15;

std::string
Count_Text (size_t count, const char *one, const char *many)
{
	char text[64];
	::sprintf (text, "%u %s", (unsigned int)count, (count == 1) ? one : many);
	return text;
}

std::string
Size_Text (double bytes)
{
	char text[64];
	if (bytes < 1024.0 * 1024.0) {
		::sprintf (text, "%.0f KB", (bytes + 1023.0) / 1024.0);
	} else {
		::sprintf (text, "%.1f MB", bytes / (1024.0 * 1024.0));
	}
	return text;
}

void
Line (const std::string &text)
{
	::Output_Message ((text + "\r\n").c_str ());
	return ;
}

}


std::string
Export_Error_Text (DWORD error, LPCTSTR path)
{
	DWORD attributes = ::GetFileAttributes (path);
	switch (error)
	{
		case ERROR_SHARING_VIOLATION:
		case ERROR_LOCK_VIOLATION:
		case ERROR_USER_MAPPED_FILE:
			return "it is in use by another program. Close that program and export again";

		case ERROR_ACCESS_DENIED:
			if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
				return "there is a folder with that name";
			}
			if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY) != 0) {
				return "it is read-only. Clear the read-only mark or export to another file";
			}
			return "Windows does not allow it. Export to another folder";

		case ERROR_FILE_NOT_FOUND:
		case ERROR_PATH_NOT_FOUND:
		case ERROR_INVALID_NAME:
			return "the folder does not exist or the name is not valid";

		case ERROR_DISK_FULL:
		case ERROR_HANDLE_DISK_FULL:
			return "the disk is full";
	}

	char reason[512] = { 0 };
	::FormatMessage (FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, error,
		0, reason, sizeof (reason) - 1, NULL);
	CString text = reason;
	text.TrimRight (" .\r\n");
	char number[32];
	::sprintf (number, " (error %lu)", error);
	return std::string (text.IsEmpty () ? "Windows gave no reason" : (LPCTSTR)text) + number;
}


std::string
Export_Target_Problem (LPCTSTR path)
{
	DWORD attributes = ::GetFileAttributes (path);
	if (attributes == INVALID_FILE_ATTRIBUTES) {
		CString folder = ::Strip_Filename_From_Path (path);
		DWORD folder_attributes = ::GetFileAttributes (folder);
		if (folder_attributes == INVALID_FILE_ATTRIBUTES || (folder_attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
			return "the folder " + std::string ((LPCTSTR)folder) + " does not exist";
		}
		return std::string ();
	}
	if ((attributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY)) != 0) {
		return Export_Error_Text (ERROR_ACCESS_DENIED, path);
	}

	HANDLE file = ::CreateFile (path, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
		OPEN_EXISTING, 0, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return Export_Error_Text (::GetLastError (), path);
	}
	::CloseHandle (file);
	return std::string ();
}


void
ExportReportClass::Reset (LPCTSTR file)
{
	(*this) = ExportReportClass ();
	File = file;
	return ;
}


void
ExportReportClass::Fail (const std::string &reason)
{
	if (Error.empty ()) {
		Error = reason;
	}
	return ;
}


void
ExportReportClass::Add_Missing (const std::string &name, const std::string &why)
{
	NameStruct entry = { name, why, 0 };
	Missing.push_back (entry);
	return ;
}


void
ExportReportClass::Add_Packed (const std::string &name, const std::string &archive, size_t bytes)
{
	NameStruct entry = { name, archive, bytes };
	Packed.push_back (entry);
	return ;
}


void
ExportReportClass::Output (void) const
{
	if (Has_Failed ()) {
		Line ("Export failed: " + Error + ".");
		return ;
	}

	Line ("Exported " + File + " (" + Count_Text (FileCount, "file", "files") + ", " + Size_Text (Bytes) + ").");

	std::map<std::string, std::string> names;
	std::map<std::string, double> sizes;
	for (size_t index = 0; index < Packed.size (); index ++) {
		std::string &list = names[Packed[index].Text];
		list += (list.empty () ? "" : ", ") + Packed[index].Name;
		sizes[Packed[index].Text] += (double)Packed[index].Bytes;
	}
	for (std::map<std::string, std::string>::iterator entry = names.begin (); entry != names.end (); ++ entry) {
		Line ("  Taken from " + entry->first + " (" + Size_Text (sizes[entry->first]) + "): " + entry->second);
	}
	for (size_t index = 0; index < Notes.size (); index ++) {
		Line ("  " + Notes[index]);
	}
	for (size_t index = 0; index < Missing.size (); index ++) {
		Line ("  Missing: " + Missing[index].Name + (Missing[index].Text.empty () ? "" : " (" + Missing[index].Text + ")"));
	}
	return ;
}


std::string
ExportReportClass::To_Json (void) const
{
	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("file", File.c_str ());
	json.Integer ("files", FileCount);
	json.Integer ("bytes", (int)Bytes);
	if (!Missing.empty ()) {
		json.Begin_Array ("missing");
		for (size_t index = 0; index < Missing.size (); index ++) {
			json.Begin_Object ();
			json.String ("name", Missing[index].Name.c_str ());
			if (!Missing[index].Text.empty ()) {
				json.String ("why", Missing[index].Text.c_str ());
			}
			json.End_Object ();
		}
		json.End_Array ();
	}
	if (!Packed.empty ()) {
		json.Begin_Array ("packed");
		for (size_t index = 0; index < Packed.size (); index ++) {
			json.Begin_Object ();
			json.String ("name", Packed[index].Name.c_str ());
			json.String ("from", Packed[index].Text.c_str ());
			json.Unsigned ("bytes", (unsigned int)Packed[index].Bytes);
			json.End_Object ();
		}
		json.End_Array ();
	}
	if (!Notes.empty ()) {
		json.Begin_Array ("notes");
		for (size_t index = 0; index < Notes.size (); index ++) {
			json.String (NULL, Notes[index].c_str ());
		}
		json.End_Array ();
	}
	json.End_Object ();
	return json.Get_Text ();
}


void
ExportReportClass::Show (void) const
{
	Show (std::vector<ExportReportClass> (1, *this));
	return ;
}


void
ExportReportClass::Show (const std::vector<ExportReportClass> &reports)
{
	if (EditorToolRunClass::Is_Quiet ()) {
		return ;
	}

	std::string text;
	size_t failed = 0;
	size_t missing = 0;
	for (size_t index = 0; index < reports.size (); index ++) {
		if (reports[index].Has_Failed ()) {
			failed ++;
			if (failed <= NAMES_SHOWN) {
				text += reports[index].Error + ".\n\n";
			}
		} else {
			missing += reports[index].Missing.size ();
		}
	}
	if (failed > NAMES_SHOWN) {
		text += "And " + Count_Text (failed - NAMES_SHOWN, "more export", "more exports") + " failed.\n\n";
	}
	if (failed > 0) {
		text = ((reports.size () == 1) ? std::string ("The export failed: ") :
			Count_Text (failed, "level was not exported:\n\n", "levels were not exported:\n\n")) + text;
	}

	if (missing > 0) {
		text += ((failed > 0) ? "The rest was exported, but " : "The export worked, but ") + Count_Text (missing, "file is", "files are") + " missing from it:\n\n";
		size_t shown = 0;
		for (size_t index = 0; index < reports.size (); index ++) {
			if (reports[index].Has_Failed ()) {
				continue;
			}
			for (size_t name = 0; name < reports[index].Missing.size () && shown < NAMES_SHOWN; name ++, shown ++) {
				const NameStruct &entry = reports[index].Missing[name];
				text += "    " + entry.Name + (entry.Text.empty () ? "" : " (" + entry.Text + ")") + "\n";
			}
		}
		if (missing > shown) {
			text += "    and " + Count_Text (missing - shown, "more", "more") + "\n";
		}
		text += "\nPut the files in the mod folder and export again. The output window has the whole list.";
	}

	while (!text.empty () && text[text.size () - 1] == '\n') {
		text.erase (text.size () - 1);
	}
	if (!text.empty ()) {
		HWND window = (::AfxGetMainWnd () != NULL) ? ::AfxGetMainWnd ()->m_hWnd : NULL;
		::MessageBox (window, text.c_str (), "Export", MB_OK | ((failed > 0) ? MB_ICONERROR : MB_ICONWARNING));
	}
	return ;
}
