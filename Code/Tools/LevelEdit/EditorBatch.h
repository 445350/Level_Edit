// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_BATCH_H
#define __EDITOR_BATCH_H

#include <string>

class Vector3;


class EditorJobsClass
{
public:

	static void			Progress (const char *stage, float fraction);

	static bool			Cancel_Requested (void);
	static bool			Cancel_Signalled (void);
	static void			Request_Cancel (void);
	static void			Clear_Cancel (void);

	static void			Write_Event (const std::string &json_object);
	static void			Set_Events_File (const char *path, const char *cancel_path);
	static bool			Has_Events_File (void);
};


class EditorBatchClass
{
public:

	static bool			Parse_Command_Line (void);
	static bool			Is_Pending (void)			{ return Pending; }
	static bool			Is_Running_Unattended (void)	{ return Unattended; }

	static int			Run_Pending (void);

	static bool			Run_Script (const char *path, int &failed_commands);

	static bool			Run_Command (const char *line, std::string &result, std::string &error);

	static bool			Render_View_To_File (const char *path, const Vector3 *camera_pos, const Vector3 *target, std::string &error);

	static int			Get_Exit_Code (void)		{ return ExitCode; }

	static std::string	Resolve_Path (const std::string &path);

private:
	static bool			Pending;
	static bool			Unattended;
	static bool			KeepOpen;
	static int			ExitCode;
	static std::string	ScriptPath;
	static std::string	OutFolder;
};


#endif
