// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#ifndef LEVELEDIT_MONITOR_H
#define LEVELEDIT_MONITOR_H

#include "scripts.h"

void Monitor_Script_Created(const char *name, ScriptImpClass *script);
void Monitor_Script_Destroyed(ScriptClass *script);
void Monitor_Commands(void);
void Monitor_Unload(void);

#endif
