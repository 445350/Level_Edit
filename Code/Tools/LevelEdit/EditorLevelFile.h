// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.



#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_LEVEL_FILE_H
#define __EDITOR_LEVEL_FILE_H

#include <vector>


class EditorLevelFileClass
{
public:

	static bool			Read (LPCTSTR path, std::vector<char> &bytes, CString &why);

	static bool			Check (const char *bytes, DWORD size, CString &why);

	static CString		Describe (LPCTSTR path, const CString &why);

	static void			Report (const CString &message);

	static LPCTSTR		Get_Last_Error (void)					{ return LastError; }
	static void			Set_Last_Error (const CString &text)	{ LastError = text; }

	static void			Set_Start_Level (LPCTSTR path)			{ StartLevel = path; }
	static void			Open_Start_Level (void);

	static void			Show_Title (void);

private:
	static CString		LastError;
	static CString		StartLevel;
};


#endif
