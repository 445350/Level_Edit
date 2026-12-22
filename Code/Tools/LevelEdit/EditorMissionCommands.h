// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#if defined(_MSC_VER)
#pragma once
#endif
#ifndef __EDITOR_MISSION_COMMANDS_H
#define __EDITOR_MISSION_COMMANDS_H

#include <string>
#include <vector>

class NodeClass;
class ScriptableGameObj;

bool	EditorMission_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);
bool	EditorGameTest_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);

bool	EditorMission_Add_Script (NodeClass *node, const std::vector<std::string> &tokens, std::string &result, std::string &error);

bool	EditorMission_Runs_Code (const std::string &command);

bool	EditorMission_List_Files (std::string &result, std::string &error);
bool	EditorMission_Read_File (const std::string &name, int first_line, int line_count, std::string &result, std::string &error);
bool	EditorMission_Search_Files (const std::string &text, bool kit, std::string &result, std::string &error);
bool	EditorMission_Write_File (const std::string &name, const std::string &text, std::string &result, std::string &error);
bool	EditorMission_Edit_File (const std::string &name, const std::string &old_text, const std::string &new_text, std::string &result, std::string &error);

bool	EditorGameTest_Is_Running (void);

ScriptableGameObj *	EditorMission_Game_Object (NodeClass *node);

bool	EditorMission_Prepare_Test_Dll (std::string &dll, bool &has_sources, std::string &error);

namespace MissionFiles
{
	std::string	Lower (std::string text);
	bool			Parse_Int (const std::string &text, int &value);
	std::string	Join (const std::vector<std::string> &tokens, size_t first);
	bool			Exists (const std::string &path);
	std::string	File_Name (const std::string &path);
	std::string	Folder_Of (const std::string &path);
	bool			Read_Whole (const std::string &path, std::string &text);
	bool			Write_Whole (const std::string &path, const std::string &text);
	void			Split_Lines (const std::string &text, std::vector<std::string> &lines);
	std::string	Own_Folder (const char *name);
	void *		Make_Job (void);
}

#endif
