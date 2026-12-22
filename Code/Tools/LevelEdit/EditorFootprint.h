// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_FOOTPRINT_H
#define __EDITOR_FOOTPRINT_H

#include <string>

class NodeClass;
class JsonWriterClass;

bool	EditorFootprint_Describe (NodeClass *node, JsonWriterClass &json, bool brief, std::string &error);

#endif
