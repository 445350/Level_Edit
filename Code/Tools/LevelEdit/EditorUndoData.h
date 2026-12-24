// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_UNDO_DATA_H
#define __EDITOR_UNDO_DATA_H

#include <string>
#include <vector>
#include "bittype.h"

class PresetClass;
class DefinitionClass;

enum
{
	UNDO_DATA_SETTING = 0,
	UNDO_DATA_CONVERSATION
};

int				EditorUndoData_Setting_Count (void);
void				EditorUndoData_Conversations (std::vector<uint32> &ids);

std::string		EditorUndoData_Save (int kind, uint32 id, bool comparing);

bool				EditorUndoData_Load (int kind, uint32 id, bool exists, const std::string &data);

std::string		EditorUndoData_Save_Preset (PresetClass *preset);
bool				EditorUndoData_Load_Preset (uint32 id, const std::string &data, std::string &error);
void				EditorUndoData_Presets_Loaded (void);

std::string		EditorUndoData_Save_Definition (DefinitionClass *definition);
bool				EditorUndoData_Load_Definition (DefinitionClass *definition, const std::string &data);

std::string		EditorUndoData_Save_Static (void);
bool				EditorUndoData_Load_Static (const std::string &data);

#endif
