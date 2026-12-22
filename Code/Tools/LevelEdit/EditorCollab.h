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

	static bool			Open_Unseen (bool starting);

	static void			On_Level_Closing (void);

	static bool			Take_Node_ID (NODE_TYPE type, uint32 &id);

	static uint32			Take_Preset_ID (uint32 id);

	static void				Preset_Changed (uint32 id);

	static void				Ground_Changed (EditableHeightfieldClass *field, int min_x, int min_y, int max_x, int max_y);
	static void				Texts_Saved (void);

	static bool			Is_Comparing (void);

	static bool			Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);
};

#endif
