// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_LEVEL_CHECK_H
#define __EDITOR_LEVEL_CHECK_H

#include <string>
#include <vector>

struct LevelProblemStruct;

void			Editor_Level_Check_For_Game (std::vector<LevelProblemStruct> &problems);

std::string	Editor_Menu_Path (unsigned int command_id, const char *if_not_found);

#endif
