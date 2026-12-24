// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_SAFETY_H
#define __EDITOR_SAFETY_H

#include "rawfile.h"
#include <string>
#include <vector>


class SafeSaveFileClass : public RawFileClass
{
public:
	SafeSaveFileClass (LPCTSTR final_path, bool keep_backup = true);
	virtual ~SafeSaveFileClass (void);

	bool				Is_Open (void) const		{ return m_Handle != INVALID_HANDLE_VALUE; }
	virtual int		Write (void const *buffer, int size);
	virtual int		Seek (int pos, int dir = SEEK_CUR);
	virtual int		Size (void);

	bool				Commit (bool report_errors = true);

	void				Abort (void);

	DWORD				Get_Error (void) const	{ return m_Error; }
	LPCTSTR			Get_Final_Path (void) const	{ return m_FinalPath; }

private:
	enum { BLOCK_SIZE = 1024 * 1024 };

	bool				Reserve (int size);
	void				Write_Blocks (void);
	int				Write_To_Disk (void const *buffer, int size);
	void				Free_Blocks (void);

	CString			m_FinalPath;
	CString			m_TempPath;
	HANDLE			m_Handle;
	DWORD				m_Error;
	bool				m_KeepBackup;
	bool				m_Committed;

	std::vector<BYTE *>	m_Blocks;
	bool				m_InMemory;
	int				m_Position;
	int				m_Length;
	int				m_Written;
	int				m_MemoryLimit;
	int				m_DiskLimit;
};


class EditorSafetyClass
{
public:

	static void			Initialize (void);

	static void			Startup_Recovery_Check (void);

	static void			On_Idle (void);

	static void			Shutdown (void);

	static void			On_Level_Saved (LPCTSTR path);
	static void			On_Level_Changed (LPCTSTR path);

	static bool			Autosave_Now (bool force = false);

	static void			Remember_Output (LPCTSTR message);

	static void			Report_File_Error (LPCTSTR what, LPCTSTR path, DWORD error);

	static void			Report_Message (LPCTSTR message, LPCTSTR title, UINT flags, HWND owner = NULL);

	static CString		Get_User_Folder (LPCTSTR sub_folder);

	static int			Get_Autosave_Minutes (void);
	static void			Set_Autosave_Minutes (int minutes);
	static bool			Get_Keep_Backups (void);
	static void			Set_Keep_Backups (bool onoff);

	static LONG			Write_Crash_Report (EXCEPTION_POINTERS *info);
	static LONG			Write_Crash_Report_Now (EXCEPTION_POINTERS *info);

	static CString		Get_Last_Autosave_Path (void)	{ return AutosavePath.IsEmpty () ? PresetsPath : AutosavePath; }

private:
	static CString		Make_Autosave_Path (void);
	static void			Write_Session_File (void);
	static bool			Autosave_Presets (void);
	static void			Delete_Autosave (CString &path);

	static CString		SessionFilePath;
	static CString		AutosavePath;
	static CString		PresetsPath;
	static unsigned	PresetsVersion;
	static CString		LevelPath;
	static DWORD		LastAutosaveTick;
	static DWORD		LastChangeTick;
	static bool			Initialized;
};


bool			Is_Process_Running (DWORD pid, const CString &exe_path);
CString		Read_Session_Value (const CString &text, LPCTSTR key);


class EditorToolRunClass
{
public:
	EditorToolRunClass (void)	{ if (Depth ++ == 0) { Notes.clear (); } }
	~EditorToolRunClass (void)	{ Depth --; }

	static bool						Is_Running (void)		{ return Depth > 0; }

	static bool						Is_Quiet (void);

	static void						Add_Note (LPCTSTR note);
	static const std::vector<std::string> &	Get_Notes (void)		{ return Notes; }
	static void						Clear_Notes (void)	{ Notes.clear (); }

private:
	static int						Depth;
	static std::vector<std::string>	Notes;
};


#endif
