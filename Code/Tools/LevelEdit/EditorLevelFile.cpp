// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.



#include "stdafx.h"
#include "editorlevelfile.h"
#include "editorchunkids.h"
#include "wwphysids.h"
#include "leveledit.h"
#include "utils.h"
#include "editorsafety.h"


CString	EditorLevelFileClass::LastError;
CString	EditorLevelFileClass::StartLevel;


enum
{
	CHUNKID_LVL_DATA			= 304021447,
	CHUNKID_LIGHT_SOLVE,
};

enum { CHUNK_HEADER_SIZE = 8, MAX_CHUNK_DEPTH = 64 };
static const DWORD SUB_CHUNKS_FLAG = 0x80000000;


static bool
Next_Chunk (const char *bytes, DWORD position, DWORD end, DWORD &id, DWORD &size, bool &has_chunks)
{
	if (end - position < CHUNK_HEADER_SIZE) {
		return false;
	}
	::memcpy (&id, bytes + position, sizeof (id));
	::memcpy (&size, bytes + position + sizeof (id), sizeof (size));
	has_chunks = (size & SUB_CHUNKS_FLAG) != 0;
	size &= ~SUB_CHUNKS_FLAG;
	return size <= end - position - CHUNK_HEADER_SIZE;
}


static bool
Check_Chunks (const char *bytes, DWORD position, DWORD end, int depth)
{
	while (position < end) {
		DWORD id = 0;
		DWORD size = 0;
		bool has_chunks = false;
		if (!Next_Chunk (bytes, position, end, id, size, has_chunks)) {
			return false;
		}
		position += CHUNK_HEADER_SIZE;
		if (has_chunks && depth > 1 && !Check_Chunks (bytes, position, position + size, depth - 1)) {
			return false;
		}
		position += size;
	}

	return true;
}


static bool
Check_Systems (const char *bytes, DWORD position, DWORD end, bool &has_scene, bool &has_settings)
{
	while (position < end) {
		DWORD id = 0;
		DWORD size = 0;
		bool has_chunks = false;
		if (!Next_Chunk (bytes, position, end, id, size, has_chunks) || id == 0) {
			return false;
		}
		position += CHUNK_HEADER_SIZE;
		has_scene		|= (id == PHYSICS_CHUNKID_STATIC_DATA_SUBSYSTEM && size > 0);
		has_settings	|= (id == CHUNKID_EDITOR_SAVELOAD && size > 0);

		bool objects = (id == PHYSICS_CHUNKID_STATIC_DATA_SUBSYSTEM || id == PHYSICS_CHUNKID_STATIC_OBJECTS_SUBSYSTEM || id == CHUNKID_NODEMGR);
		if (has_chunks && !Check_Chunks (bytes, position, position + size, objects ? MAX_CHUNK_DEPTH : 1)) {
			return false;
		}
		position += size;
	}

	return true;
}


bool
EditorLevelFileClass::Check (const char *bytes, DWORD size, CString &why)
{
	if (size == 0) {
		why = "the file is empty (0 bytes)";
		return false;
	}

	DWORD id = 0;
	DWORD chunk_size = 0;
	bool has_chunks = false;
	bool first_whole = Next_Chunk (bytes, 0, size, id, chunk_size, has_chunks);
	bool is_level = (id == CHUNKID_LVL_DATA || id == PHYSICS_CHUNKID_STATIC_DATA_SUBSYSTEM);
	if (!is_level) {
		why = "it is not a level file, or it is damaged";
		return false;
	}

	bool whole = first_whole;
	bool has_scene = false;
	bool has_settings = false;
	if (whole && id == CHUNKID_LVL_DATA) {
		whole = has_chunks && Check_Systems (bytes, CHUNK_HEADER_SIZE, CHUNK_HEADER_SIZE + chunk_size, has_scene, has_settings);

		DWORD position = CHUNK_HEADER_SIZE + chunk_size;
		while (whole && position < size) {
			whole = Next_Chunk (bytes, position, size, id, chunk_size, has_chunks) && id != 0;
			if (whole && id == CHUNKID_LIGHT_SOLVE && has_chunks) {
				bool ignored = false;
				whole = Check_Systems (bytes, position + CHUNK_HEADER_SIZE, position + CHUNK_HEADER_SIZE + chunk_size, ignored, ignored);
			}
			position += CHUNK_HEADER_SIZE + chunk_size;
		}
	} else if (whole) {
		whole = Check_Systems (bytes, 0, size, has_scene, has_settings);
	}

	if (!whole || !has_scene || !has_settings) {
		why = "the file is damaged or cut short, so part of the level is missing";
		return false;
	}

	return true;
}


static DWORD
Read_Once (LPCTSTR path, std::vector<char> &bytes, bool &changing)
{
	changing = false;

	HANDLE file = ::CreateFile (path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return ::GetLastError ();
	}

	DWORD error = ERROR_SUCCESS;
	BY_HANDLE_FILE_INFORMATION before = { 0 };
	BY_HANDLE_FILE_INFORMATION after = { 0 };
	if (!::GetFileInformationByHandle (file, &before)) {
		error = ::GetLastError ();
	} else if (before.nFileSizeHigh != 0 || before.nFileSizeLow > 0x7FFFFFFF) {
		error = ERROR_FILE_TOO_LARGE;
	} else {
		DWORD read = 0;
		try {
			bytes.resize (before.nFileSizeLow);
		} catch (...) {
			error = ERROR_NOT_ENOUGH_MEMORY;
		}
		if (error == ERROR_SUCCESS && !bytes.empty () && !::ReadFile (file, &bytes[0], (DWORD)bytes.size (), &read, NULL)) {
			error = ::GetLastError ();
		}
		if (error == ERROR_SUCCESS) {
			changing = (read != bytes.size ()) || !::GetFileInformationByHandle (file, &after) ||
				after.nFileSizeLow != before.nFileSizeLow || after.nFileSizeHigh != before.nFileSizeHigh ||
				::CompareFileTime (&after.ftLastWriteTime, &before.ftLastWriteTime) != 0;
		}
	}

	::CloseHandle (file);
	return error;
}


bool
EditorLevelFileClass::Read (LPCTSTR path, std::vector<char> &bytes, CString &why)
{
	bool changing = false;
	DWORD error = Read_Once (path, bytes, changing);
	if (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION || changing) {
		::Sleep (250);
		error = Read_Once (path, bytes, changing);
	}

	if (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION) {
		why = "it is in use by another program. Close that program and try again";
		return false;
	}
	if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
		why = "the file does not exist";
		return false;
	}
	if (error != ERROR_SUCCESS) {
		char reason[512] = { 0 };
		::FormatMessage (FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, error,
			0, reason, sizeof (reason) - 1, NULL);
		CString text = reason;
		text.TrimRight (" .\r\n");
		why.Format ("%s (error %lu)", (LPCTSTR)text, error);
		return false;
	}
	if (changing) {
		why = "another program is writing it. Wait until that is done and try again";
		return false;
	}

	if (!Check (bytes.empty () ? NULL : &bytes[0], (DWORD)bytes.size (), why)) {
		CString backup = CString (path) + ".bak";
		if (::GetFileAttributes (backup) != INVALID_FILE_ATTRIBUTES) {
			why += ". There is an older copy: " + backup;
		}
		return false;
	}

	return true;
}


CString
EditorLevelFileClass::Describe (LPCTSTR path, const CString &why)
{
	return CString ("Could not open ") + path + ": " + why + ".";
}


void
EditorLevelFileClass::Open_Start_Level (void)
{
	if (!StartLevel.IsEmpty ()) {
		CString path = StartLevel;
		StartLevel.Empty ();
		theApp.OpenDocumentFile (path);
	}
	return ;
}


void
EditorLevelFileClass::Show_Title (void)
{
	CFrameWnd *frame = (CFrameWnd *)::AfxGetMainWnd ();
	if (frame != NULL && ::IsWindow (frame->m_hWnd)) {
		frame->OnUpdateFrameTitle (TRUE);
	}
	return ;
}


void
EditorLevelFileClass::Report (const CString &message)
{
	EditorSafetyClass::Report_Message (message, "Level Editor", MB_ICONERROR | MB_OK);
	return ;
}
