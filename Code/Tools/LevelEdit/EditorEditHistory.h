// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_EDIT_HISTORY_H
#define __EDITOR_EDIT_HISTORY_H

#include <string>
#include <vector>

class EditorEditHistoryClass
{
public:
	static std::string	Get_Name (bool undo);

	static bool				Do_Step (bool undo, std::string &error);

	static void				On_Menu (bool undo);

	static bool				Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);

private:
	enum KIND { NOTHING = 0, OBJECTS, PRESETS };

	static KIND				Find_Next (bool undo);
};

#endif
