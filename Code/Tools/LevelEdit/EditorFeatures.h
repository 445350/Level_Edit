// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#ifndef __EDITORFEATURES_H
#define __EDITORFEATURES_H

#include <string>
#include <vector>

class CameraClass;
class AABoxClass;

void		Editor_Features_On_Command (UINT id);
bool		Editor_Features_On_Update_Command (CCmdUI *cmd_ui);
void		Editor_Features_Update_Vis_Camera (CCmdUI *cmd_ui);

bool		Editor_Features_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);

void		Editor_Features_On_Level_Changed (LPCTSTR path);
void		Editor_Features_On_Level_Saved (LPCTSTR path);

void		Editor_Features_Pre_Render (CameraClass *camera);
void		Editor_Features_Render (CameraClass *camera);
void		Editor_Features_Post_Render (CameraClass *camera);

void		Editor_Features_Set_Raw_Sectors (const std::vector<AABoxClass> &boxes);

#endif
