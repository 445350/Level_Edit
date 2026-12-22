// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_PRESET_COMMANDS_H
#define __EDITOR_PRESET_COMMANDS_H

#include <map>
#include <string>
#include <vector>
#include "bittype.h"

class PresetClass;
class DefinitionClass;
class ParameterClass;
class JsonWriterClass;

bool			EditorPreset_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);
bool			EditorPresetFiles_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);

bool			Preset_Get_Definition_Id (ParameterClass *parameter, int &id);
bool			Preset_Set_Definition_Id (ParameterClass *parameter, int id);
bool			Preset_Parameter_To_Text (ParameterClass *parameter, std::string &text);
bool			Preset_Text_To_Parameter (ParameterClass *parameter, const std::string &text, std::string &error);
void			Preset_Parameter_Json (JsonWriterClass &json, int index, ParameterClass *parameter);
const char *	Preset_Parameter_Type_Name (ParameterClass *parameter);
const char *	Preset_Class_Name (uint32 class_id);

int			Preset_Undo_Count (void);
int			Preset_Undo_Object_Steps (void);
int			Preset_Redo_Count (void);
void			Preset_Physics_Json (JsonWriterClass &json, PresetClass *preset);
uint32		Preset_New_Id (uint32 class_id, bool temporary);
bool			Preset_Id_Is_Free (uint32 id);
void			Preset_Made (const std::vector<uint32> &ids);
bool			Preset_Is_Physics (DefinitionClass *definition);
void			Preset_Library_Changed (const std::vector<uint32> &ids, const std::string &backup);
void			Preset_Library_Undone (const std::string &backup);
void			Preset_Own_Definitions (PresetClass *preset, std::vector<DefinitionClass *> &list);

void			Preset_Remap_Definition_Ids (DefinitionClass *definition, const std::map<int, int> &ids);
bool			Preset_Tidy_File_Value (std::string &value, std::string &warning, std::string &error);

bool			Preset_W3d_Summary (const std::string &file, const std::string &file_name, std::string &text, std::string &error);

#endif
