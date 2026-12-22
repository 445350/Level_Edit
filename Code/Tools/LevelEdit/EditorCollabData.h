// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_COLLAB_DATA_H
#define __EDITOR_COLLAB_DATA_H

#include <set>
#include <string>
#include "vector3.h"

class TDBObjClass;
class EditableHeightfieldClass;
class TerrainMaterialClass;

namespace CollabText
{
	TDBObjClass *	Find (unsigned id);
	std::string		Save (TDBObjClass *text);
	std::string		Name (TDBObjClass *text);

	bool				Apply (unsigned id, const std::string *data, unsigned &twin);

	int				Category_Index (unsigned id);
	bool				Apply_Category (unsigned id, const std::string *name);
}

class CollabGroundClass
{
public:
	enum { SQUARE = 16, TEXTURES = 10 };

	static int							Square_Count (EditableHeightfieldClass *field);
	static Vector3						Square_Center (EditableHeightfieldClass *field, int square);
	static void							Squares_At (EditableHeightfieldClass *field, int min_x, int min_y, int max_x, int max_y, std::set<int> &squares);

	static bool							Save_Square (EditableHeightfieldClass *field, int square, std::string &data);
	static bool							Apply_Square (EditableHeightfieldClass *field, int square, const std::string *data);

	static void							Refresh (EditableHeightfieldClass *field, const std::set<int> &squares, bool all_textures);

	static std::string				Save_Size (EditableHeightfieldClass *field);
	static bool							Same_Size (EditableHeightfieldClass *field, const std::string &data)		{ return Save_Size (field) == data; }
	static EditableHeightfieldClass *	Create (const std::string &data);

	static bool							Save_Texture (EditableHeightfieldClass *field, int slot, std::string &data, std::string &name);
	static bool							Apply_Texture (EditableHeightfieldClass *field, int slot, const std::string &data);
	static void							Clear_Texture (EditableHeightfieldClass *field, int slot);
	static void							Localize_Texture (EditableHeightfieldClass *field, int slot);
	static void							Reload_Texture (EditableHeightfieldClass *field, int slot);

private:
	static void							Set_Texture (EditableHeightfieldClass *field, int slot, TerrainMaterialClass *material);
};

#endif
