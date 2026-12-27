// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#if defined(_MSC_VER)
#pragma once
#endif
#ifndef __EDITOR_CINEMATICS_H
#define __EDITOR_CINEMATICS_H

#include <string>
#include <vector>

bool	EditorCinematics_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);

#endif
