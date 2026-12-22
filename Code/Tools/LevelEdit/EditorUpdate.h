// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_UPDATE_H
#define __EDITOR_UPDATE_H

void		EditorUpdate_After_Startup (void);
void		EditorUpdate_On_Idle (void);
void		EditorUpdate_On_Frame_Closing (LPCTSTR level_path);
void		EditorUpdate_On_Exit (void);

void		EditorUpdate_Show (void);

bool		EditorUpdate_Close_And_Install (void);

#endif
