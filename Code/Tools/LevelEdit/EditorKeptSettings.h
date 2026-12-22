// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_KEPT_SETTINGS_H
#define __EDITOR_KEPT_SETTINGS_H

#include <map>

class DefinitionClass;

void			EditorKeptSettings_Install (void);

void			EditorKeptSettings_Copy (const DefinitionClass *source, DefinitionClass *target);

void			EditorKeptSettings_Remap (DefinitionClass *definition, const std::map<int, int> &ids);

#endif
