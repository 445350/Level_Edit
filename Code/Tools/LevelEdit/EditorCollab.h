// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_COLLAB_H
#define __EDITOR_COLLAB_H

#include <string>
#include <vector>
#include "bittype.h"
#include "nodetypes.h"
#include "aabox.h"

class NodeClass;
class EditableHeightfieldClass;
class CCmdUI;

struct CollabSessionStruct
{
	std::string	Id;
	std::string	Name;
	std::string	Package;
	std::string	Level;
	std::string	People;
	int			PeopleCount;
	int			Changes;
};

class EditorCollabClass
{
public:
	static bool			Is_Joined (void);
	static void			On_Idle (void);
	static void			Shutdown (void);

	static bool			List_Sessions (const std::string &server, std::vector<CollabSessionStruct> &list, std::string &error);
	static bool			Start_Session (const std::string &server, const std::string &user, const std::string &name, std::string &error);
	static bool			Join_Session (const std::string &server, const std::string &user, const CollabSessionStruct &session, std::string &error);
	static void			Leave_Session (void);

	static std::string	Status_Text (void);

	static void			Ensure_Menu (void);
	static bool			On_Command (UINT id);
	static bool			On_Update_Command (CCmdUI *cmd_ui);

	static bool			Open_Unseen (const std::string &window);

	typedef std::vector<std::vector<std::string> >	HistoryRows;
	static bool			Ask_History (const std::string &verb, const std::string &rest, HistoryRows &rows, std::string &error);
	static std::string	History_Text (const HistoryRows &rows);
	static std::string	Time_Text (const std::string &seconds);
	static std::string	Word (const std::string &text);
	static std::string	Object_Number (int kind, unsigned id);
	static std::vector<std::pair<uint32, std::string> >	Ground_List (void);

	static void			Right_Click (NodeClass *node, CPoint screen);

	static bool			Is_Coloring (void);
	static void			Color_By_Author (bool on);
	static std::string	Color_Text (void);
	static const std::vector<AABoxClass> *	Author_Boxes (int index, Vector3 &color);

	static void			On_Level_Closing (void);

	static bool			Take_Node_ID (NODE_TYPE type, uint32 &id);

	static uint32			Take_Preset_ID (uint32 id);

	static bool				May_Take_Preset_ID (uint32 id);

	static bool				Is_Connected (void);
	static bool				Shares_Texts (void);
	static std::string	Get_Session_Name (void);
	static std::string	Get_User_Name (void);
	static std::vector<std::string>	Get_People (void);

	static bool				Catch_Up (unsigned milliseconds);

	static void				Share_File (const std::string &path);
	static void				Share_Things (const std::vector<uint32> &presets, const std::vector<std::string> &files, const std::vector<uint32> &texts);

	static void				Take_Conflicts (std::vector<std::string> &names);

	static void				Preset_Changed (uint32 id);

	static bool				Get_Preset_Data (uint32 id, std::string &data);
	static bool				Set_Preset_Data (uint32 id, bool exists, std::string &data);
	static void				Preset_Data_Done (void);

	static void				Ground_Changed (EditableHeightfieldClass *field, int min_x, int min_y, int max_x, int max_y);
	static void				Texts_Saved (void);

	static bool			Is_Comparing (void);

	static bool			Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);
};

#endif
