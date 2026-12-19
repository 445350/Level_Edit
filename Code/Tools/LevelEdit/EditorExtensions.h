// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_EXTENSIONS_H
#define __EDITOR_EXTENSIONS_H

#include <string>
#include <vector>

class CCmdUI;


void		Editor_Extensions_Init_Early (void);
void		Editor_Extensions_After_Startup (void);
void		Editor_Extensions_On_Idle (void);
void		Editor_Extensions_Shutdown (void);
bool		Editor_Extensions_Is_Value_Switch (const char *param);
bool		Editor_Extensions_Is_Flag_Switch (const char *param);
void		Editor_Extensions_On_Command (UINT id);
void		Editor_Extensions_On_Update_Command (CCmdUI *cmd_ui);

float		Editor_Grid_Snap_Size (void);
float		Editor_Angle_Snap_Radians (void);

bool		Editor_Capture_Pending (void);
void		Editor_Capture_Back_Buffer (void);
bool		Editor_Capture_Next_Frame (const char *path, std::string &error);


struct LevelProblemStruct
{
	enum SEVERITY { ERROR_LEVEL = 0, WARNING_LEVEL, INFO_LEVEL };

	int				severity;
	unsigned int	node_id;
	std::string		node_name;
	std::string		check;
	std::string		message;
};

class LevelCheckerClass
{
public:
	static void			Run (std::vector<LevelProblemStruct> &problems);
	static std::string	To_Json (const std::vector<LevelProblemStruct> &problems);
	static std::string	To_Text (const std::vector<LevelProblemStruct> &problems);
	static const char *	Severity_Name (int severity);
};


#endif
