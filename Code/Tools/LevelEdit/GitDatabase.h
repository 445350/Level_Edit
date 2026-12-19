// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __GIT_DATABASE_H
#define __GIT_DATABASE_H

#include "mixfiledatabase.h"
#include <string>


class GitDatabaseClass : public MixFileDatabaseClass
{
public:
	GitDatabaseClass (void);
	virtual ~GitDatabaseClass (void)	{}

	static bool			Is_Enabled (void);
	static bool			Get_Setting (const char *name, bool default_value);
	static void			Set_Setting (const char *name, bool value);
	static CString		Get_Text_Setting (const char *name);
	static void			Set_Text_Setting (const char *name, const char *value);

	static bool			Remote_Command (const char *operation, std::string &report);

	static void			Settings_Init (CWnd *dialog);
	static void			Settings_Save (CWnd *dialog);
	static bool			Settings_Command (CWnd *dialog, UINT id);

	bool				Open_Database (LPCTSTR ini_filename, LPCTSTR username = NULL, LPCTSTR password = NULL);

	bool				Add_File (LPCTSTR local_filename, LPCTSTR comment = NULL);
	bool				Check_In (LPCTSTR local_filename, LPCTSTR comment = NULL);
	bool				Check_Out (LPCTSTR local_filename, bool get_locally = true);
	bool				Undo_Check_Out (LPCTSTR local_filename);

	bool				Check_Out_Ex (LPCTSTR local_filename, HWND parent_wnd)	{ return Check_Out (local_filename, true); }
	bool				Check_In_Ex (LPCTSTR local_filename, HWND parent_wnd)		{ return Check_In (local_filename); }
	bool				Retry_Check_Out (LPCTSTR local_filename, int attempts = 1, int delay = 250);
	bool				Retry_Check_In (LPCTSTR local_filename, int attempts = 1, int delay = 250);

	FILE_STATUS		Get_File_Status (LPCTSTR local_filename, StringClass *checked_out_user_name = NULL);

	bool				Is_Active (void) const	{ return !m_RepoRoot.empty (); }

protected:
	bool				Run_Git (const std::string &args, std::string *output = NULL, DWORD *exit_code = NULL, DWORD timeout_ms = 60000);
	static std::string	Ssh_Command (void);
	bool				Relative_Path (LPCTSTR local_filename, std::string &relative);
	static std::string	Quote (const std::string &text);

	std::string		m_RepoRoot;
	bool				m_Commit;
	bool				m_Locks;
};


#endif
