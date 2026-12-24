// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.



#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_RECOVERY_H
#define __EDITOR_RECOVERY_H

#include <string>
#include <vector>
#include "bittype.h"


struct RecoveryCopyStruct
{
	RecoveryCopyStruct (void) : HasLevel (false), HasPresets (false)	{ Time.dwLowDateTime = Time.dwHighDateTime = 0; }

	CString		Base;
	CString		Package;
	CString		Level;
	FILETIME		Time;
	bool			HasLevel;
	bool			HasPresets;

	CString		Level_Path (void) const		{ return Base + ".lvl"; }
	CString		Presets_Path (void) const	{ return Base + ".presets"; }
	CString		Info_Path (void) const		{ return Base + ".txt"; }
	CString		Describe_Level (void) const;
	CString		Describe_Time (void) const;
	CString		Describe_Contents (void) const;
};


class EditorRecoveryClass
{
public:

	static void			Preset_Touched (uint32 id);
	static unsigned	Get_Preset_Version (void);
	static bool			Save_Preset_Changes (LPCTSTR path);
	static bool			Load_Preset_Changes (LPCTSTR path, int &count, CString &why);

	static void			Get_Copies (std::vector<RecoveryCopyStruct> &copies);
	static void			Write_Info (LPCTSTR info_path, unsigned long pid, LPCTSTR package, LPCTSTR level,
								LPCTSTR autosave, LPCTSTR presets);
	static bool			Take_Session (const CString &text, RecoveryCopyStruct &copy);
	static bool			Recover (const RecoveryCopyStruct &copy, CString &message);
	static void			Delete_Copy (const RecoveryCopyStruct &copy);
	static void			Clean_Up (const std::vector<CString> &keep_bases);

	static void			On_Level_Saved (void);
	static void			On_Level_Changed (void);
	static void			On_Idle (void);

	static void			Show_Dialog (void);
	static bool			Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);
};


#endif
