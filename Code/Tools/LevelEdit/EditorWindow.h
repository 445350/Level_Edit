// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#ifndef __EDITOR_WINDOW_H
#define __EDITOR_WINDOW_H

#include <string>
#include <vector>

void		EditorWindow_Restore_Placement (CFrameWnd *frame);
void		EditorWindow_Finish_Restore (CFrameWnd *frame);
void		EditorWindow_Save_Placement (CFrameWnd *frame);

bool		EditorWindow_Is_Text_Box (HWND window);
bool		EditorWindow_Is_Text_Key (MSG *message);

void		EditorWindow_Notify (LPCTSTR title, LPCTSTR text, bool is_error);

void		EditorWindow_Show_Shortcuts (CWnd *parent);
CString	EditorWindow_Version_Text (void);

bool		EditorWindow_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);

#endif
