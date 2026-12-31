// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_MIX_IMPORT_H
#define __EDITOR_MIX_IMPORT_H

#include <string>
#include <vector>

bool			EditorMixImport_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);

bool			EditorMixImport_List (const std::string &path, std::vector<std::string> &names);

bool			EditorMixImport_Is_Map (const std::string &path);

bool			EditorMixImport_Import (const std::string &mix_path, const std::vector<std::string> &companions, const std::string &level_name, bool replace_presets, bool search,
					std::string &result, std::string &summary, std::string &error);

#endif
