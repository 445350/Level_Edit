// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#include "stdafx.h"
#include "editorcollabdata.h"
#include "translatedb.h"
#include "translateobj.h"
#include "stringtwiddler.h"
#include "tdbcategory.h"
#include "editableheightfield.h"
#include "heightfieldmgr.h"
#include "heightfieldeditor.h"
#include "heightfieldpage.h"
#include "terrainmaterial.h"
#include "texture.h"
#include "renegadeterrainpatch.h"
#include "filemgr.h"
#include "assetpackagemgr.h"
#include "utils.h"
#include "wwmath.h"

static const unsigned	FIRST_TEXT		= 1000;
static const unsigned	LAST_TEXT		= 999999;
static const unsigned	MAX_TEXT			= 100000;
static const int			MAX_LANGUAGES	= 32;

struct WriterStruct
{
	std::string		Data;

	void	Bytes (const void *data, size_t size)		{ Data.append ((const char *)data, size); }
	void	Number (unsigned value)							{ Bytes (&value, sizeof (value)); }
	void	Text (const char *text)							{ Data.append ((text != NULL) ? text : ""); Data += '\0'; }
};

struct ReaderStruct
{
	ReaderStruct (const std::string &data) : Data (data), Position (0), Ok (true) {}

	void Bytes (void *data, size_t size)
	{
		if (!Ok || Data.size () - Position < size) {
			Ok = false;
			::memset (data, 0, size);
			return ;
		}
		::memcpy (data, Data.data () + Position, size);
		Position += size;
		return ;
	}

	unsigned Number (void)
	{
		unsigned value = 0;
		Bytes (&value, sizeof (value));
		return value;
	}

	std::string Text (void)
	{
		size_t end = Data.find ('\0', Position);
		if (!Ok || end == std::string::npos) {
			Ok = false;
			return std::string ();
		}
		std::string text = Data.substr (Position, end - Position);
		Position = end + 1;
		return text;
	}

	bool Done (void) const		{ return Ok && Position == Data.size (); }

	const std::string &	Data;
	size_t					Position;
	bool						Ok;
};


class TextAccessClass : public TDBObjClass
{
public:
	static DynamicVectorClass<WideStringClass> &	Strings (TDBObjClass *text)	{ return text->*(&TextAccessClass::TranslatedStrings); }
	static StringClass &									English (TDBObjClass *text)	{ return text->*(&TextAccessClass::EnglishString); }
};

TDBObjClass *
CollabText::Find (unsigned id)
{
	if (id < FIRST_TEXT || id - FIRST_TEXT >= (unsigned)TranslateDBClass::Get_Object_Count ()) {
		return NULL;
	}
	return TranslateDBClass::Get_Object (id - FIRST_TEXT);
}

std::string
CollabText::Name (TDBObjClass *text)
{
	return (const char *)text->TDBObjClass::Get_ID_Desc ();
}

std::string
CollabText::Save (TDBObjClass *text)
{
	WriterStruct out;
	StringTwiddlerClass *group = text->As_StringTwiddlerClass ();
	out.Number ((group != NULL) ? 1 : 0);
	out.Text (text->TDBObjClass::Get_ID_Desc ());
	out.Number (text->TDBObjClass::Get_Category_ID ());
	if (group != NULL) {
		out.Number (group->Get_String_Count ());
		for (int index = 0; index < group->Get_String_Count (); index ++) {
			out.Number (((const StringTwiddlerClass *)group)->Get_String (index));
		}
		return out.Data;
	}
	out.Text (TextAccessClass::English (text));
	out.Number (text->Get_Sound_ID ());
	out.Text (text->Get_Animation_Name ());
	DynamicVectorClass<WideStringClass> &strings = TextAccessClass::Strings (text);
	out.Number (strings.Count ());
	for (int index = 0; index < strings.Count (); index ++) {
		int length = strings[index].Get_Length ();
		out.Number (length);
		if (length > 0) {
			out.Bytes ((const WCHAR *)strings[index], length * sizeof (WCHAR));
		}
	}
	return out.Data;
}

bool
CollabText::Apply (unsigned id, const std::string *data, unsigned &twin)
{
	twin = 0;
	if (id < FIRST_TEXT || id > LAST_TEXT) {
		return false;
	}
	TDBObjClass *text = Find (id);
	if (data == NULL) {
		if (text != NULL) {
			TranslateDBClass::Remove_Object (id - FIRST_TEXT);
		}
		return true;
	}

	ReaderStruct in (*data);
	bool is_group = (in.Number () != 0);
	std::string name = in.Text ();
	unsigned category = in.Number ();
	std::vector<unsigned> list;
	std::vector<WideStringClass> strings;
	std::string english, animation;
	unsigned sound = 0;
	if (is_group) {
		for (unsigned count = in.Number (); count > 0 && in.Ok; count --) {
			list.push_back (in.Number ());
		}
	} else {
		english = in.Text ();
		sound = in.Number ();
		animation = in.Text ();
		unsigned count = in.Number ();
		in.Ok = in.Ok && (count <= MAX_LANGUAGES);
		for (; count > 0 && in.Ok; count --) {
			unsigned length = in.Number ();
			if (length > MAX_TEXT) {
				return false;
			}
			std::vector<WCHAR> letters (length + 1, 0);
			in.Bytes (&letters[0], length * sizeof (WCHAR));
			strings.push_back (WideStringClass (&letters[0]));
		}
	}
	if (!in.Done ()) {
		return false;
	}

	if (text != NULL && ((text->As_StringTwiddlerClass () != NULL) != is_group || Name (text) != name)) {
		TranslateDBClass::Remove_Object (id - FIRST_TEXT);
		text = NULL;
	}
	bool is_new = (text == NULL);
	if (is_new) {
		TDBObjClass *other = TranslateDBClass::Find_Object (name.c_str ());
		twin = (other != NULL) ? other->Get_ID () : 0;
		text = is_group ? new StringTwiddlerClass : new TDBObjClass;
		text->Set_ID (id);
		text->Set_ID_Desc (name.c_str ());
	}
	text->Set_Category_ID (category);
	if (is_group) {
		StringTwiddlerClass *group = text->As_StringTwiddlerClass ();
		group->Reset_String_List ();
		for (size_t index = 0; index < list.size (); index ++) {
			group->Add_String (list[index]);
		}
	} else {
		text->Set_Sound_ID (sound);
		text->Set_Animation_Name (animation.c_str ());
		DynamicVectorClass<WideStringClass> &all = TextAccessClass::Strings (text);
		all.Delete_All ();
		for (size_t index = 0; index < strings.size (); index ++) {
			all.Add (strings[index]);
		}
		TextAccessClass::English (text) = english.c_str ();
	}
	if (is_new) {
		TranslateDBClass::Add_Object (text);
	}
	return true;
}

int
CollabText::Category_Index (unsigned id)
{
	for (int index = 0; index < TranslateDBClass::Get_Category_Count (); index ++) {
		if (TranslateDBClass::Get_Category (index)->Get_ID () == id) {
			return index;
		}
	}
	return -1;
}

bool
CollabText::Apply_Category (unsigned id, const std::string *name)
{
	int index = Category_Index (id);
	if (name == NULL) {
		if (index > 0) {
			TranslateDBClass::Remove_Category (index);
		}
		return true;
	}
	if (index >= 0) {
		TranslateDBClass::Get_Category (index)->Set_Name (name->c_str ());
	} else {
		TDBCategoryClass *category = new TDBCategoryClass;
		category->Set_ID (id);
		category->Set_Name (name->c_str ());
		TranslateDBClass::Add_Category (category, false);
	}
	return true;
}

static const unsigned	FLOAT_ONE	= 0x3F800000;

static void
Pack (WriterStruct &out, const std::vector<unsigned> &values)
{
	bool same = true;
	for (size_t index = 1; index < values.size () && same; index ++) {
		same = (values[index] == values[0]);
	}
	char kind = same ? 0 : 1;
	out.Bytes (&kind, 1);
	out.Bytes (&values[0], (same ? 1 : values.size ()) * sizeof (unsigned));
	return ;
}

static void
Unpack (ReaderStruct &in, std::vector<unsigned> &values)
{
	char kind = 0;
	in.Bytes (&kind, 1);
	if (kind != 0) {
		in.Bytes (&values[0], values.size () * sizeof (unsigned));
	} else {
		std::fill (values.begin (), values.end (), in.Number ());
	}
	return ;
}

static bool
Good_Floats (const std::vector<unsigned> &values, float low, float high)
{
	for (size_t index = 0; index < values.size (); index ++) {
		float value = 0;
		::memcpy (&value, &values[index], sizeof (value));
		if (!(value >= low && value <= high)) {
			return false;
		}
	}
	return true;
}

struct SquareStruct
{
	SquareStruct (int square, int points_x, int points_y)
	{
		int columns = (points_x + CollabGroundClass::SQUARE - 1) / CollabGroundClass::SQUARE;
		X0 = (square % columns) * CollabGroundClass::SQUARE;
		Y0 = (square / columns) * CollabGroundClass::SQUARE;
		X1 = min (X0 + CollabGroundClass::SQUARE, points_x) - 1;
		Y1 = min (Y0 + CollabGroundClass::SQUARE, points_y) - 1;
	}

	int	Count (void) const		{ return (X1 - X0 + 1) * (Y1 - Y0 + 1); }

	int	X0, Y0, X1, Y1;
};

int
CollabGroundClass::Square_Count (EditableHeightfieldClass *field)
{
	return ((field->GridPointsX + SQUARE - 1) / SQUARE) * ((field->GridPointsY + SQUARE - 1) / SQUARE);
}

Vector3
CollabGroundClass::Square_Center (EditableHeightfieldClass *field, int square)
{
	SquareStruct at (square, field->GridPointsX, field->GridPointsY);
	return field->Grid[field->Grid_Index ((at.X0 + at.X1) / 2, (at.Y0 + at.Y1) / 2)];
}

void
CollabGroundClass::Squares_At (EditableHeightfieldClass *field, int min_x, int min_y, int max_x, int max_y, std::set<int> &squares)
{
	int columns = (field->GridPointsX + SQUARE - 1) / SQUARE;
	min_x = max (min_x, 0) / SQUARE;
	min_y = max (min_y, 0) / SQUARE;
	max_x = min (max_x, field->GridPointsX - 1) / SQUARE;
	max_y = min (max_y, field->GridPointsY - 1) / SQUARE;
	for (int y = min_y; y <= max_y; y ++) {
		for (int x = min_x; x <= max_x; x ++) {
			squares.insert (y * columns + x);
		}
	}
	return ;
}

bool
CollabGroundClass::Save_Square (EditableHeightfieldClass *field, int square, std::string &data)
{
	SquareStruct at (square, field->GridPointsX, field->GridPointsY);
	std::vector<unsigned> values (at.Count ());
	WriterStruct out;
	bool plain = true;
	for (int layer = -1; layer <= TEXTURES; layer ++) {
		size_t next = 0;
		for (int y = at.Y0; y <= at.Y1; y ++) {
			for (int x = at.X0; x <= at.X1; x ++) {
				unsigned &value = values[next ++];
				if (layer == TEXTURES) {
					value = field->Is_Valid_Quad (x, y) ? field->QuadFlags[y * (field->GridPointsX - 1) + x] : 0;
				} else {
					int index = field->Grid_Index (x, y);
					::memcpy (&value, (layer < 0) ? &field->Grid[index].Z : &field->TextureWeights[layer][index], sizeof (value));
				}
				plain = plain && (value == ((layer == 0) ? FLOAT_ONE : 0));
			}
		}
		Pack (out, values);
	}
	data.swap (out.Data);
	return !plain;
}

bool
CollabGroundClass::Apply_Square (EditableHeightfieldClass *field, int square, const std::string *data)
{
	if (square < 0 || square >= Square_Count (field)) {
		return false;
	}
	SquareStruct at (square, field->GridPointsX, field->GridPointsY);
	std::vector<std::vector<unsigned> > layers (TEXTURES + 2, std::vector<unsigned> (at.Count (), 0));
	if (data == NULL) {
		std::fill (layers[1].begin (), layers[1].end (), FLOAT_ONE);
	} else {
		ReaderStruct in (*data);
		for (size_t layer = 0; layer < layers.size (); layer ++) {
			Unpack (in, layers[layer]);
			if (layer <= TEXTURES && !Good_Floats (layers[layer], -1000000.0F, 1000000.0F)) {
				return false;
			}
		}
		if (!in.Done ()) {
			return false;
		}
	}
	size_t next = 0;
	for (int y = at.Y0; y <= at.Y1; y ++) {
		for (int x = at.X0; x <= at.X1; x ++, next ++) {
			int index = field->Grid_Index (x, y);
			::memcpy (&field->Grid[index].Z, &layers[0][next], sizeof (float));
			for (int slot = 0; slot < TEXTURES; slot ++) {
				::memcpy (&field->TextureWeights[slot][index], &layers[slot + 1][next], sizeof (float));
			}
			if (field->Is_Valid_Quad (x, y)) {
				field->QuadFlags[y * (field->GridPointsX - 1) + x] = (uint8)layers[TEXTURES + 1][next];
			}
		}
	}
	for (int slot = 0; slot < TEXTURES; slot ++) {
		bool used = false;
		for (size_t index = 0; index < layers[slot + 1].size () && !used; index ++) {
			used = (layers[slot + 1][index] != 0);
		}
		if (used && field->MaterialList[slot] == NULL) {
			field->MaterialList[slot] = new TerrainMaterialClass;
		}
	}
	return true;
}

void
CollabGroundClass::Refresh (EditableHeightfieldClass *field, const std::set<int> &squares, bool all_textures)
{
	int last_x = field->GridPointsX - 1;
	int last_y = field->GridPointsY - 1;
	int quads_x = field->PatchGridPointsX - 1;
	int quads_y = field->PatchGridPointsY - 1;
	std::set<std::pair<int, int> > patches;
	for (std::set<int>::const_iterator square = squares.begin (); square != squares.end (); ++ square) {
		SquareStruct at (*square, field->GridPointsX, field->GridPointsY);
		int x0 = max (at.X0 - 1, 0), y0 = max (at.Y0 - 1, 0);
		int x1 = min (at.X1 + 1, last_x), y1 = min (at.Y1 + 1, last_y);
		field->Update_Normals (x0, y0, x1, y1);
		for (int y = max (y0 - 1, 0) / quads_y; y <= min (y1 / quads_y, field->PatchesY - 1); y ++) {
			for (int x = max (x0 - 1, 0) / quads_x; x <= min (x1 / quads_x, field->PatchesX - 1); x ++) {
				patches.insert (std::make_pair (x, y));
			}
		}
	}
	for (std::set<std::pair<int, int> >::iterator patch = patches.begin (); patch != patches.end (); ++ patch) {
		int x = patch->first * quads_x + 1;
		int y = patch->second * quads_y + 1;
		field->Update_Patch_Pos_And_Normals (x, y, x, y);
		if (!all_textures) {
			field->Update_Texture_Quad_List (x, y, x, y);
		}
	}
	if (all_textures) {
		field->Update_Texture_Quad_List (0, 0, last_x, last_y);
	}
	return ;
}

std::string
CollabGroundClass::Save_Size (EditableHeightfieldClass *field)
{
	WriterStruct out;
	out.Number (field->PatchesX);
	out.Number (field->PatchesY);
	out.Bytes (&field->Density, sizeof (field->Density));
	return out.Data;
}

EditableHeightfieldClass *
CollabGroundClass::Create (const std::string &data)
{
	ReaderStruct in (data);
	unsigned patches_x = in.Number ();
	unsigned patches_y = in.Number ();
	float density = 0;
	in.Bytes (&density, sizeof (density));
	if (!in.Done () || patches_x - 1 >= 1000 || patches_y - 1 >= 1000 || patches_x * patches_y > 2000 || !(density >= 0.01F && density <= 1000.0F)) {
		return NULL;
	}
	EditableHeightfieldClass *current = HeightfieldEditorClass::Get_Current_Heightfield ();
	EditableHeightfieldClass *field = HeightfieldMgrClass::Create_Heightfield ((patches_x * 64 + 0.5F) * density, (patches_y * 64 + 0.5F) * density, density);
	field->Assign_Unique_IDs ();
	if (current != NULL) {
		HeightfieldEditorClass::Set_Current_Heightfield (current);
	}
	return field;
}

static bool
Is_Foreign (const std::string &name)
{
	return name.find (':') != std::string::npos || name.compare (0, 1, "\\") == 0;
}

bool
CollabGroundClass::Save_Texture (EditableHeightfieldClass *field, int slot, std::string &data, std::string &name)
{
	TerrainMaterialClass *material = field->MaterialList[slot];
	if (material == NULL || material->Get_Texture_Name ()[0] == 0) {
		return false;
	}
	name = (LPCTSTR)::Get_File_Mgr ()->Make_Relative_Path (material->Get_Texture_Name ());
	if (Is_Foreign (name)) {
		CString path = name.c_str ();
		CString mod = CString ("\\") + AssetPackageMgrClass::Get_Current_Package () + "\\";
		path.MakeLower ();
		mod.MakeLower ();
		int found = path.Find (mod);
		name.erase (0, (found >= 0) ? found + mod.GetLength () : name.find_last_of ("\\:") + 1);
	}
	WriterStruct out;
	float metres = material->Get_Meters_Per_Tile ();
	out.Text (name.c_str ());
	out.Bytes (&metres, sizeof (metres));
	out.Number (material->Are_UVs_Mirrored () ? 1 : 0);
	out.Number (material->Get_Surface_Type ());
	data.swap (out.Data);
	return true;
}

void
CollabGroundClass::Localize_Texture (EditableHeightfieldClass *field, int slot)
{
	TerrainMaterialClass *material = field->MaterialList[slot];
	std::string data, name;
	if (material != NULL && Save_Texture (field, slot, data, name) &&
		Is_Foreign ((LPCTSTR)::Get_File_Mgr ()->Make_Relative_Path (material->Get_Texture_Name ())) &&
		::GetFileAttributes (::Get_File_Mgr ()->Make_Full_Path (material->Get_Texture_Name ())) == INVALID_FILE_ATTRIBUTES)
	{
		Apply_Texture (field, slot, data);
	}
	return ;
}

bool
CollabGroundClass::Apply_Texture (EditableHeightfieldClass *field, int slot, const std::string &data)
{
	ReaderStruct in (data);
	std::string name = in.Text ();
	float metres = 0;
	in.Bytes (&metres, sizeof (metres));
	bool mirrored = (in.Number () != 0);
	unsigned surface = in.Number ();
	if (!in.Done () || name.empty () || name.size () > 259 || !(metres > 0.0001F && metres < 1000000.0F)) {
		return false;
	}
	if (Is_Foreign (name) || name.find ("..") != std::string::npos || ::Is_Network_Path (name.c_str ())) {
		name.erase (0, name.find_last_of ("\\/:") + 1);
		if (name.empty ()) {
			return false;
		}
	}
	CString full = ::Get_File_Mgr ()->Make_Full_Path (name.c_str ());
	TerrainMaterialClass *material = new TerrainMaterialClass;
	material->Set_Texture ((::GetFileAttributes (full) != INVALID_FILE_ATTRIBUTES) ? (LPCTSTR)full : name.c_str ());
	material->Set_Meters_Per_Tile (metres);
	material->Mirror_UVs (mirrored);
	material->Set_Surface_Type ((int)surface);
	Set_Texture (field, slot, material);
	material->Release_Ref ();
	return true;
}

void
CollabGroundClass::Clear_Texture (EditableHeightfieldClass *field, int slot)
{
	TerrainMaterialClass *material = new TerrainMaterialClass;
	Set_Texture (field, slot, material);
	material->Release_Ref ();
	return ;
}

void
CollabGroundClass::Reload_Texture (EditableHeightfieldClass *field, int slot)
{
	TerrainMaterialClass *material = field->MaterialList[slot];
	if (material != NULL && material->Peek_Texture () != NULL) {
		material->Peek_Texture ()->Invalidate ();
	}
	return ;
}

void
CollabGroundClass::Set_Texture (EditableHeightfieldClass *field, int slot, TerrainMaterialClass *material)
{
	field->Set_Material (slot, material);
	if (field == HeightfieldEditorClass::Get_Current_Heightfield ()) {
		HeightfieldEditorClass::Set_Material (slot, material);
		if (HeightfieldPageClass::Get_Instance () != NULL) {
			HeightfieldPageClass::Get_Instance ()->Update_Material_Button (slot);
		}
	}
	return ;
}
