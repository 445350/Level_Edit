// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_LIGHTMAP_H
#define __EDITOR_LIGHTMAP_H

#include <string>
#include <vector>

bool	EditorLightmap_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);

std::string	EditorLightmap_Out_Of_Date (void);

void	EditorLightmap_Show_Window (void);

#endif
