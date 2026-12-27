// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#if defined(_MSC_VER)
#pragma once
#endif
#ifndef __LIGHTMAP_BAKE_H
#define __LIGHTMAP_BAKE_H

#include "meshedit.h"

bool	Lightmap_Bake (MeshEdit::ModelClass &model, const MeshEdit::MeshParams &params, const std::string &folder, const std::string &model_name, std::string &result, std::string &error);

void	Lightmap_Set_Progress (bool (*callback) (const char *stage, double fraction));

struct LightmapInfoStruct
{
	int	Baked, Other, Plain, Unusable;
	LightmapInfoStruct (void) : Baked (0), Other (0), Plain (0), Unusable (0) {}
};
void	Lightmap_Info (const MeshEdit::ModelClass &model, LightmapInfoStruct &info);

#endif
