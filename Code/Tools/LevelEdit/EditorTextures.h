// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_TEXTURES_H
#define __EDITOR_TEXTURES_H

#include <string>

void	EditorTextures_Start (void);
void	EditorTextures_Stop (void);

void	EditorTextures_Forget (const std::string &file_name);

bool	EditorTextures_Check (const std::string &path, std::string &warning);

#endif
