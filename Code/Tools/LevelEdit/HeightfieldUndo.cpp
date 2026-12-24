// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.



#include "stdafx.h"
#include "heightfieldundo.h"
#include "undomgr.h"
#include "editableheightfield.h"
#include "heightfieldmgr.h"
#include "heightfieldeditor.h"
#include "heightfieldpage.h"
#include "editorcollab.h"
#include "editorcollabdata.h"
#include "terrainmaterial.h"
#include "renegadeterrainpatch.h"
#include "staticphys.h"
#include "physcoltest.h"
#include "collisiongroups.h"
#include "sceneeditor.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "leveleditview.h"
#include "mousemgr.h"
#include "utils.h"
#include <map>
#include <new>
#include <set>
#include <string>
#include <vector>


static const int			SQUARE				= CollabGroundClass::SQUARE;
static const int			SLOTS					= CollabGroundClass::TEXTURES;
static const int			CHANNEL_HEIGHT		= 0;
static const int			CHANNEL_WEIGHT		= 1;
static const int			CHANNEL_HOLES		= CHANNEL_WEIGHT + SLOTS;
static const int			CHANNELS				= CHANNEL_HOLES + 1;
static const unsigned	BYTES_PER_POINT	= 200;
static const int			DEFAULT_LIMIT		= 128;


class HeightfieldAccessClass
{
public:

	struct MaterialStruct
	{
		MaterialStruct (void) : Exists (false), Metres (0), Mirrored (false), Surface (0) {}

		bool operator== (const MaterialStruct &other) const
		{
			return Exists == other.Exists && Texture == other.Texture && Metres == other.Metres &&
					Mirrored == other.Mirrored && Surface == other.Surface;
		}

		bool				Exists;
		std::string		Texture;
		float				Metres;
		bool				Mirrored;
		int				Surface;
	};

	static int			Points_X (EditableHeightfieldClass *field)		{ return field->GridPointsX; }
	static int			Points_Y (EditableHeightfieldClass *field)		{ return field->GridPointsY; }
	static size_t		Memory (EditableHeightfieldClass *field)			{ return (size_t)field->GridPointCount * BYTES_PER_POINT; }

	static std::string
	Save (EditableHeightfieldClass *field, int square, int channel)
	{
		unsigned values[SQUARE * SQUARE];
		int count = 0;
		bool same = true;
		int x0, y0, x1, y1;
		Get_Area (field, square, x0, y0, x1, y1);
		for (int y = y0; y <= y1; y ++) {
			for (int x = x0; x <= x1; x ++) {
				unsigned value = 0;
				if (channel != CHANNEL_HOLES) {
					::memcpy (&value, Peek_Value (field, x, y, channel), sizeof (value));
				} else if (field->Is_Valid_Quad (x, y)) {
					value = field->QuadFlags[y * (field->GridPointsX - 1) + x];
				}
				same = same && (count == 0 || value == values[0]);
				values[count ++] = value;
			}
		}
		return std::string ((const char *)values, (same ? 1 : count) * sizeof (unsigned));
	}

	static void
	Load (EditableHeightfieldClass *field, int square, int channel, const std::string &data)
	{
		const char *from = data.data ();
		size_t step = (data.size () > sizeof (unsigned)) ? sizeof (unsigned) : 0;
		int x0, y0, x1, y1;
		Get_Area (field, square, x0, y0, x1, y1);
		for (int y = y0; y <= y1; y ++) {
			for (int x = x0; x <= x1; x ++) {
				unsigned value = 0;
				::memcpy (&value, from, sizeof (value));
				from += step;
				if (channel != CHANNEL_HOLES) {
					::memcpy (Peek_Value (field, x, y, channel), &value, sizeof (value));
				} else if (field->Is_Valid_Quad (x, y)) {
					field->QuadFlags[y * (field->GridPointsX - 1) + x] = (uint8)value;
				}
			}
		}
		return ;
	}

	static MaterialStruct
	Save_Material (EditableHeightfieldClass *field, int slot)
	{
		MaterialStruct values;
		TerrainMaterialClass *material = field->Peek_Material (slot);
		if (material != NULL) {
			values.Exists		= true;
			values.Texture		= material->Get_Texture_Name ();
			values.Metres		= material->Get_Meters_Per_Tile ();
			values.Mirrored	= material->Are_UVs_Mirrored ();
			values.Surface		= material->Get_Surface_Type ();
		}
		return values;
	}

	static void
	Load_Material (EditableHeightfieldClass *field, int slot, const MaterialStruct &values)
	{
		TerrainMaterialClass *material = NULL;
		if (values.Exists) {
			material = new TerrainMaterialClass;
			if (!values.Texture.empty ()) {
				material->Set_Texture (values.Texture.c_str ());
			}
			material->Set_Meters_Per_Tile (values.Metres);
			material->Mirror_UVs (values.Mirrored);
			material->Set_Surface_Type (values.Surface);
		}
		field->Set_Material (slot, material);
		if (field == HeightfieldEditorClass::Get_Current_Heightfield ()) {
			HeightfieldEditorClass::Set_Material (slot, material);
			if (HeightfieldPageClass::Get_Instance () != NULL) {
				HeightfieldPageClass::Get_Instance ()->Update_Material_Button (slot);
			}
		}
		REF_PTR_RELEASE (material);
		return ;
	}

	static void
	Share (EditableHeightfieldClass *field, int square)
	{
		int x0, y0, x1, y1;
		Get_Area (field, square, x0, y0, x1, y1);
		EditorCollabClass::Ground_Changed (field, x0, y0, x1, y1);
		return ;
	}

	static int
	Patch_Count (EditableHeightfieldClass *field)
	{
		return field->PatchesX * field->PatchesY;
	}

	static StaticPhysClass *
	Peek_Patch (EditableHeightfieldClass *field, int index)
	{
		return field->PhysObjGrid[index];
	}

	static bool
	Has_Patch (EditableHeightfieldClass *field, PhysClass *patch)
	{
		for (int index = 0; index < Patch_Count (field); index ++) {
			if (field->PhysObjGrid[index] == patch) {
				return true;
			}
		}
		return false;
	}

private:

	static void
	Get_Area (EditableHeightfieldClass *field, int square, int &x0, int &y0, int &x1, int &y1)
	{
		int columns = (field->GridPointsX + SQUARE - 1) / SQUARE;
		x0 = (square % columns) * SQUARE;
		y0 = (square / columns) * SQUARE;
		x1 = min (x0 + SQUARE, field->GridPointsX) - 1;
		y1 = min (y0 + SQUARE, field->GridPointsY) - 1;
		return ;
	}

	static float *
	Peek_Value (EditableHeightfieldClass *field, int x, int y, int channel)
	{
		int index = field->Grid_Index (x, y);
		return (channel == CHANNEL_HEIGHT) ? &field->Grid[index].Z : &field->TextureWeights[channel - CHANNEL_WEIGHT][index];
	}
};


class TerrainStepClass : public UndoBufferClass
{
public:
	TerrainStepClass (EditableHeightfieldClass *field);
	virtual ~TerrainStepClass (void);

	EditableHeightfieldClass *	Peek_Field (void) const				{ return Field; }
	void								Forget_Field (void)					{ Field = NULL; }
	virtual size_t					Get_Memory (void) const				{ return 0; }
	virtual void					Forget_Square (int square)			{ }
	virtual void					Forget_Material (int slot)			{ }

	virtual bool					Is_No_Op (void) const				{ return Get_Node_Count () == 0; }
	virtual void					Forget_Node (NodeClass *node)		{ }

	static std::set<TerrainStepClass *>	All;

protected:
	EditableHeightfieldClass *	Field;
};

std::set<TerrainStepClass *>	TerrainStepClass::All;


class UndoGroundStepClass : public TerrainStepClass
{
public:
	UndoGroundStepClass (EditableHeightfieldClass *field) : TerrainStepClass (field), Memory (0) {}

	void								Capture (int square, int channel);
	void								Capture_Material (int slot);
	void								Drop_Unchanged (void);

	virtual size_t					Get_Memory (void) const				{ return Memory; }
	virtual void					Forget_Square (int square);
	virtual void					Forget_Material (int slot)			{ Materials.erase (slot); }

	virtual void					Restore_State (void);
	virtual UndoBufferClass *	Create_Inverse (void) const;
	virtual int						Get_Node_Count (void) const		{ return (Field != NULL) ? (int)(Pieces.size () + Materials.size ()) : 0; }

private:
	void								Measure (void);

	std::map<int, std::string>	Pieces;
	std::map<int, HeightfieldAccessClass::MaterialStruct>	Materials;
	size_t							Memory;
};


class UndoHeightfieldStepClass : public TerrainStepClass
{
public:
	UndoHeightfieldStepClass (EditableHeightfieldClass *field, bool in_level);

	virtual void					Restore_State (void);
	virtual UndoBufferClass *	Create_Inverse (void) const;
	virtual int						Get_Node_Count (void) const		{ return (Field != NULL) ? 1 : 0; }

private:
	bool								InLevel;
	int								Index;
};


EditableHeightfieldClass *		HeightfieldUndoClass::Chosen = NULL;

static UndoGroundStepClass *	Step				= NULL;
static std::vector<unsigned>	Captured;
static std::string				StrokeName;
static bool							StrokeOpen		= false;
static bool							StrokeLost		= false;
static bool							StrokeBlocked	= false;
static EditableHeightfieldClass *	StrokeField	= NULL;

static std::map<EditableHeightfieldClass *, int>	References;


TerrainStepClass::TerrainStepClass (EditableHeightfieldClass *field) :
	Field (field)
{
	All.insert (this);
	HeightfieldUndoClass::Add_Reference (Field);
	return ;
}

TerrainStepClass::~TerrainStepClass (void)
{
	All.erase (this);
	if (Field != NULL) {
		HeightfieldUndoClass::Release_Reference (Field);
	}
	return ;
}


void
UndoGroundStepClass::Capture (int square, int channel)
{
	Pieces[square * CHANNELS + channel] = HeightfieldAccessClass::Save (Field, square, channel);
	return ;
}

void
UndoGroundStepClass::Capture_Material (int slot)
{
	if (Materials.count (slot) == 0) {
		Materials[slot] = HeightfieldAccessClass::Save_Material (Field, slot);
	}
	return ;
}

void
UndoGroundStepClass::Drop_Unchanged (void)
{
	std::map<int, std::string>::iterator piece = Pieces.begin ();
	while (piece != Pieces.end ()) {
		if (piece->second == HeightfieldAccessClass::Save (Field, piece->first / CHANNELS, piece->first % CHANNELS)) {
			Pieces.erase (piece ++);
		} else {
			++ piece;
		}
	}

	for (int slot = 0; slot < SLOTS; slot ++) {
		if (Materials.count (slot) != 0 && Materials[slot] == HeightfieldAccessClass::Save_Material (Field, slot)) {
			Materials.erase (slot);
		}
	}
	Measure ();
	return ;
}

void
UndoGroundStepClass::Measure (void)
{
	Memory = Pieces.size () * 64;
	std::map<int, std::string>::iterator piece;
	for (piece = Pieces.begin (); piece != Pieces.end (); ++ piece) {
		Memory += (piece->second.size () > sizeof (unsigned)) ? piece->second.size () : 0;
	}
	return ;
}

void
UndoGroundStepClass::Forget_Square (int square)
{
	std::map<int, std::string>::iterator first = Pieces.lower_bound (square * CHANNELS);
	std::map<int, std::string>::iterator last = Pieces.lower_bound ((square + 1) * CHANNELS);
	Pieces.erase (first, last);
	return ;
}

void
UndoGroundStepClass::Restore_State (void)
{
	if (Get_Node_Count () == 0) {
		return ;
	}

	std::map<int, HeightfieldAccessClass::MaterialStruct>::iterator material;
	for (material = Materials.begin (); material != Materials.end (); ++ material) {
		HeightfieldAccessClass::Load_Material (Field, material->first, material->second);
	}

	std::set<int> squares;
	std::map<int, std::string>::iterator piece;
	for (piece = Pieces.begin (); piece != Pieces.end (); ++ piece) {
		int square	= piece->first / CHANNELS;
		int channel	= piece->first % CHANNELS;
		HeightfieldAccessClass::Load (Field, square, channel, piece->second);
		if (squares.insert (square).second) {
			HeightfieldAccessClass::Share (Field, square);
		}

		int slot = channel - CHANNEL_WEIGHT;
		if (slot >= 0 && slot < SLOTS && Field->Peek_Material (slot) == NULL && piece->second != std::string (sizeof (unsigned), '\0')) {
			HeightfieldAccessClass::MaterialStruct empty;
			empty.Exists = true;
			empty.Metres = 10.0F;
			HeightfieldAccessClass::Load_Material (Field, slot, empty);
		}
	}

	CollabGroundClass::Refresh (Field, squares, !Materials.empty ());
	::Set_Modified (true);
	::Refresh_Main_View ();
	return ;
}

UndoBufferClass *
UndoGroundStepClass::Create_Inverse (void) const
{
	if (Field == NULL) {
		return NULL;
	}

	UndoGroundStepClass *inverse = new UndoGroundStepClass (Field);
	try {
		std::map<int, std::string>::const_iterator piece;
		for (piece = Pieces.begin (); piece != Pieces.end (); ++ piece) {
			inverse->Capture (piece->first / CHANNELS, piece->first % CHANNELS);
		}
		std::map<int, HeightfieldAccessClass::MaterialStruct>::const_iterator material;
		for (material = Materials.begin (); material != Materials.end (); ++ material) {
			inverse->Capture_Material (material->first);
		}
	} catch (const std::bad_alloc &) {
		SAFE_DELETE (inverse);
		::Output_Message ("There is not enough memory to put this terrain change back afterwards.\r\n");
		return NULL;
	}
	inverse->Measure ();
	Copy_Identity (inverse);
	return inverse;
}


UndoHeightfieldStepClass::UndoHeightfieldStepClass (EditableHeightfieldClass *field, bool in_level) :
	TerrainStepClass (field),
	InLevel (in_level),
	Index (HeightfieldMgrClass::Get_Heightfield_Count ())
{
	for (int index = 0; index < HeightfieldMgrClass::Get_Heightfield_Count (); index ++) {
		if (HeightfieldMgrClass::Get_Heightfield (index) == field) {
			Index = index;
		}
	}
	return ;
}

void
UndoHeightfieldStepClass::Restore_State (void)
{
	if (Field == NULL || InLevel == HeightfieldUndoClass::In_Level (Field)) {
		return ;
	}

	CLevelEditView::Allow_Repaint (false);
	if (InLevel) {
		HeightfieldUndoClass::Put_In_Level (Field, Index);
	} else {
		HeightfieldUndoClass::Take_From_Level (Field);
	}
	::Set_Modified (true);
	::Refresh_Main_View ();
	CLevelEditView::Allow_Repaint (true);
	return ;
}

UndoBufferClass *
UndoHeightfieldStepClass::Create_Inverse (void) const
{
	if (Field == NULL) {
		return NULL;
	}

	UndoHeightfieldStepClass *inverse = new UndoHeightfieldStepClass (Field, HeightfieldUndoClass::In_Level (Field));
	if (!inverse->InLevel) {
		inverse->Index = Index;
	}
	Copy_Identity (inverse);
	return inverse;
}


void
HeightfieldUndoClass::Begin_Stroke (const char *name)
{
	End_Stroke ();
	StrokeName	= name;
	StrokeOpen	= true;
	return ;
}

void
HeightfieldUndoClass::End_Stroke (void)
{
	StrokeOpen		= false;
	StrokeLost		= false;
	StrokeBlocked	= false;
	StrokeField		= NULL;
	if (Step == NULL) {
		return ;
	}

	UndoGroundStepClass *step = Step;
	Step = NULL;
	Captured.clear ();
	step->Drop_Unchanged ();
	if (step->Get_Node_Count () == 0) {
		SAFE_DELETE (step);
		return ;
	}

	step->Set_Name (StrokeName.c_str ());
	::Set_Modified (true);
	if (::Get_Scene_Editor ()->Get_Undo_Mgr ().Push_Step (step)) {
		Limit_Memory ();
	}
	::Get_Scene_Editor ()->Update_Toolbars ();
	return ;
}

void
HeightfieldUndoClass::Interrupt_Stroke (void)
{
	bool pressed = StrokeOpen || StrokeBlocked;
	End_Stroke ();
	StrokeBlocked = pressed;
	return ;
}


const char *
HeightfieldUndoClass::Get_Brush_Name (void)
{
	switch (HeightfieldEditorClass::Get_Mode ())
	{
		case HeightfieldEditorClass::MODE_DEFORM_SMOOTH:				return "Smooth Terrain";
		case HeightfieldEditorClass::MODE_DEFORM_SMOOTH_FOUNDATION:	return "Flatten Terrain";
		case HeightfieldEditorClass::MODE_QUAD_CUTOUT:					return "Cut Out Terrain";
		case HeightfieldEditorClass::MODE_TEXTURING:						return "Paint Terrain";
		default:																		break;
	}
	return "Shape Terrain";
}


void
HeightfieldUndoClass::Before_Change (EditableHeightfieldClass *field, int parts, int min_x, int min_y, int max_x, int max_y)
{
	::Set_Modified (true);
	if (StrokeLost || !In_Level (field)) {
		return ;
	}

	if (!StrokeOpen) {
		Begin_Stroke (Get_Brush_Name ());
	} else if (Step != NULL && Step->Peek_Field () != field) {
		Begin_Stroke (std::string (StrokeName).c_str ());
	}

	unsigned channels = 0;
	if (parts & HEIGHTS) {
		channels |= 1 << CHANNEL_HEIGHT;
	}
	if (parts & WEIGHTS) {
		channels |= ((1 << SLOTS) - 1) << CHANNEL_WEIGHT;
	}
	if (parts & HOLES) {
		channels |= 1 << CHANNEL_HOLES;
	}

	int points_x	= HeightfieldAccessClass::Points_X (field);
	int points_y	= HeightfieldAccessClass::Points_Y (field);
	int columns		= (points_x + SQUARE - 1) / SQUARE;
	int rows			= (points_y + SQUARE - 1) / SQUARE;
	try {
		if (Step == NULL) {
			Step = new UndoGroundStepClass (field);
		}
		Captured.resize (columns * rows, 0);
		for (int y = max (min_y, 0) / SQUARE; y <= min (max_y, points_y - 1) / SQUARE; y ++) {
			for (int x = max (min_x, 0) / SQUARE; x <= min (max_x, points_x - 1) / SQUARE; x ++) {
				unsigned &done = Captured[y * columns + x];
				for (int channel = 0; channel < CHANNELS; channel ++) {
					if ((channels & ~done) & (1 << channel)) {
						Step->Capture (y * columns + x, channel);
						done |= 1 << channel;
					}
				}
			}
		}
	} catch (const std::bad_alloc &) {
		SAFE_DELETE (Step);
		Captured.clear ();
		StrokeLost = true;
		Too_Big ();
	}
	return ;
}


void
HeightfieldUndoClass::Before_Material (EditableHeightfieldClass *field, int slot)
{
	if (field == NULL || slot < 0 || slot >= SLOTS) {
		return ;
	}

	if (Step != NULL && Step->Peek_Field () != field) {
		Begin_Stroke (std::string (StrokeName).c_str ());
	}
	if (Step == NULL) {
		Step = new UndoGroundStepClass (field);
	}
	Step->Capture_Material (slot);
	return ;
}


EditableHeightfieldClass *
HeightfieldUndoClass::Create (const char *bitmap, float width, float height, float density, float scale, CString &error)
{
	if (!(width >= 2 && height >= 2 && density >= 0.25F && width <= 4000 && height <= 4000)) {
		error = "The width and height must be 2 to 4000 metres, with at least 0.25 metres between points.";
		return NULL;
	}
	if ((width / density) * (height / density) > 4000000.0F) {
		error = "That is more than 4 million grid points. Use more metres between points.";
		return NULL;
	}

	bool has_bitmap = (bitmap != NULL && bitmap[0] != 0);
	if (has_bitmap) {
		HBITMAP test = (HBITMAP)::LoadImage (NULL, bitmap, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION);
		if (test == NULL) {
			error.Format ("The heightmap could not be read; it must be a Windows bitmap (.bmp): %s", bitmap);
			return NULL;
		}
		::DeleteObject (test);
	}

	End_Stroke ();
	EditableHeightfieldClass *field = NULL;
	if (has_bitmap) {
		field = HeightfieldMgrClass::Create_Heightfield (bitmap, width, height, density, scale);
	} else {
		field = HeightfieldMgrClass::Create_Heightfield (width, height, density);
	}
	field->Assign_Unique_IDs ();
	if (Chosen != NULL) {
		Choose (field);
	}

	UndoHeightfieldStepClass *step = new UndoHeightfieldStepClass (field, false);
	step->Set_Name ("Create Heightfield");
	::Set_Modified (true);
	::Get_Scene_Editor ()->Get_Undo_Mgr ().Push_Step (step);
	Limit_Memory ();
	::Get_Scene_Editor ()->Update_Toolbars ();
	return field;
}


void
HeightfieldUndoClass::Delete (EditableHeightfieldClass *field)
{
	if (!In_Level (field)) {
		return ;
	}

	End_Stroke ();
	UndoHeightfieldStepClass *step = new UndoHeightfieldStepClass (field, true);
	step->Set_Name ("Delete Heightfield");
	Take_From_Level (field);
	::Set_Modified (true);
	::Get_Scene_Editor ()->Get_Undo_Mgr ().Push_Step (step);
	Limit_Memory ();
	::Refresh_Main_View ();
	::Get_Scene_Editor ()->Update_Toolbars ();
	return ;
}


bool
HeightfieldUndoClass::In_Level (EditableHeightfieldClass *field)
{
	for (int index = 0; index < HeightfieldMgrClass::Get_Heightfield_Count (); index ++) {
		if (HeightfieldMgrClass::Get_Heightfield (index) == field) {
			return true;
		}
	}
	return false;
}


bool
HeightfieldUndoClass::Is_Kept (EditableHeightfieldClass *field)
{
	return References.count (field) != 0 && !In_Level (field);
}

void
HeightfieldUndoClass::Forget_Kept (EditableHeightfieldClass *field)
{
	if (Is_Kept (field)) {
		Forget_Field (field);
		delete field;
	}
	return ;
}


void
HeightfieldUndoClass::Add_Reference (EditableHeightfieldClass *field)
{
	References[field] ++;
	return ;
}

void
HeightfieldUndoClass::Release_Reference (EditableHeightfieldClass *field)
{
	std::map<EditableHeightfieldClass *, int>::iterator item = References.find (field);
	if (item != References.end () && -- item->second == 0) {
		References.erase (item);

		if (!In_Level (field)) {
			delete field;
		}
	}
	return ;
}


void
HeightfieldUndoClass::Put_In_Level (EditableHeightfieldClass *field, int index)
{
	for (int patch = 0; patch < HeightfieldAccessClass::Patch_Count (field); patch ++) {
		::Get_Scene_Editor ()->Add_Static_Object (HeightfieldAccessClass::Peek_Patch (field, patch));
	}
	HeightfieldMgrClass::Insert_Heightfield (field, index);
	HeightfieldEditorClass::Set_Current_Heightfield (field);
	::Get_Scene_Editor ()->Update_Lighting ();
	return ;
}

void
HeightfieldUndoClass::Take_From_Level (EditableHeightfieldClass *field)
{
	if (Chosen == field) {
		Chosen = NULL;
	}
	for (int patch = 0; patch < HeightfieldAccessClass::Patch_Count (field); patch ++) {
		::Get_Scene_Editor ()->Remove_Object (HeightfieldAccessClass::Peek_Patch (field, patch));
	}
	HeightfieldMgrClass::Take_Heightfield (field);
	return ;
}


void
HeightfieldUndoClass::Limit_Memory (void)
{
	static size_t limit = 0;
	if (limit == 0) {
		int megabytes = theApp.GetProfileInt ("Editor", "TerrainUndoMB", DEFAULT_LIMIT);
		limit = (size_t)max (1, min (megabytes, 1024)) << 20;
	}

	int dropped = 0;
	for (;;) {
		size_t total = 0;
		std::set<TerrainStepClass *>::iterator step;
		for (step = TerrainStepClass::All.begin (); step != TerrainStepClass::All.end (); ++ step) {
			total += (*step)->Get_Memory ();
		}
		std::map<EditableHeightfieldClass *, int>::iterator item;
		for (item = References.begin (); item != References.end (); ++ item) {
			total += In_Level (item->first) ? 0 : HeightfieldAccessClass::Memory (item->first);
		}
		if (total <= limit || !::Get_Scene_Editor ()->Get_Undo_Mgr ().Drop_Oldest_Step ()) {
			break;
		}
		dropped ++;
	}

	if (dropped > 0) {
		CString message;
		message.Format ("The undo list holds a lot of terrain, so its %d oldest change(s) can't be undone any more.\r\n", dropped);
		::Output_Message (message);
	}
	return ;
}


void
HeightfieldUndoClass::Too_Big (void)
{
	::Get_Scene_Editor ()->Get_Undo_Mgr ().Purge_Buffers ();
	::Get_Scene_Editor ()->Update_Toolbars ();
	::Output_Message ("There is not enough memory to undo this terrain change or the changes before it.\r\n");
	return ;
}


void
HeightfieldUndoClass::Remove_Empty_Steps (void)
{
	std::set<TerrainStepClass *>::iterator step;
	for (step = TerrainStepClass::All.begin (); step != TerrainStepClass::All.end (); ++ step) {
		if ((*step)->Get_Node_Count () == 0 && *step != Step) {

			::Get_Scene_Editor ()->Get_Undo_Mgr ().Forget_Node (NULL);
			::Get_Scene_Editor ()->Update_Toolbars ();
			break;
		}
	}
	return ;
}


void
HeightfieldUndoClass::Forget_Square (EditableHeightfieldClass *field, int square)
{
	std::set<TerrainStepClass *>::iterator step;
	for (step = TerrainStepClass::All.begin (); step != TerrainStepClass::All.end (); ++ step) {
		if ((*step)->Peek_Field () == field) {
			(*step)->Forget_Square (square);
		}
	}
	Remove_Empty_Steps ();
	return ;
}

void
HeightfieldUndoClass::Forget_Material (EditableHeightfieldClass *field, int slot)
{
	std::set<TerrainStepClass *>::iterator step;
	for (step = TerrainStepClass::All.begin (); step != TerrainStepClass::All.end (); ++ step) {
		if ((*step)->Peek_Field () == field) {
			(*step)->Forget_Material (slot);
		}
	}
	Remove_Empty_Steps ();
	return ;
}

void
HeightfieldUndoClass::Forget_Field (EditableHeightfieldClass *field)
{
	if (Chosen == field) {
		Chosen = NULL;
	}
	if (StrokeField == field) {
		StrokeField = NULL;
	}

	std::set<TerrainStepClass *>::iterator step;
	for (step = TerrainStepClass::All.begin (); step != TerrainStepClass::All.end (); ++ step) {
		if ((*step)->Peek_Field () == field) {
			(*step)->Forget_Field ();
		}
	}
	References.erase (field);
	if (Step != NULL && Step->Peek_Field () == NULL) {
		SAFE_DELETE (Step);
		Captured.clear ();
	}
	Remove_Empty_Steps ();
	return ;
}


void
HeightfieldUndoClass::Reset (void)
{
	SAFE_DELETE (Step);
	Captured.clear ();
	StrokeOpen		= false;
	StrokeLost		= false;
	StrokeBlocked	= false;
	StrokeField		= NULL;
	Chosen			= NULL;
	return ;
}


void
HeightfieldUndoClass::Choose (EditableHeightfieldClass *field)
{
	Chosen = field;
	if (field != NULL && field != HeightfieldEditorClass::Get_Current_Heightfield ()) {
		HeightfieldEditorClass::Set_Current_Heightfield (field);
	} else {
		HeightfieldPageClass::Update_Field_List ();
	}
	return ;
}


CString
HeightfieldUndoClass::Get_Name (EditableHeightfieldClass *field)
{
	CString name;
	for (int index = 0; index < HeightfieldMgrClass::Get_Heightfield_Count (); index ++) {
		if (HeightfieldMgrClass::Get_Heightfield (index) == field) {
			name.Format ("Heightfield %d (%g x %g m)", index + 1, field->Get_Width (), field->Get_Height ());
		}
	}
	return name;
}


bool
HeightfieldUndoClass::Cast_Ray (EditableHeightfieldClass *field, const Vector3 &start, const Vector3 &end, CastResultStruct &result)
{
	CastResultStruct found;
	LineSegClass ray (start, end);
	PhysRayCollisionTestClass test (ray, &found, DEF_COLLISION_GROUP, COLLISION_TYPE_PHYSICAL | COLLISION_TYPE_PROJECTILE | COLLISION_TYPE_6);
	for (int patch = 0; patch < HeightfieldAccessClass::Patch_Count (field); patch ++) {
		HeightfieldAccessClass::Peek_Patch (field, patch)->Cast_Ray (test);
	}
	if (found.StartBad || found.Fraction >= 1.0F) {
		return false;
	}
	result.Fraction		= found.Fraction;
	result.ContactPoint	= start + (end - start) * found.Fraction;
	return true;
}


EditableHeightfieldClass *
HeightfieldUndoClass::Get_Brush_Target (PhysClass *hit, const Vector3 &start, const Vector3 &end, CastResultStruct &result)
{
	if (!::Get_Mouse_Mgr ()->Is_LButton_Down () && !::Get_Mouse_Mgr ()->Is_RButton_Down ()) {
		return NULL;
	}

	if (::GetCapture () != ::Get_Main_View ()->m_hWnd) {
		End_Stroke ();
		return NULL;
	}
	if (StrokeBlocked) {
		return NULL;
	}

	EditableHeightfieldClass *under_cursor = NULL;
	for (int index = 0; index < HeightfieldMgrClass::Get_Heightfield_Count (); index ++) {
		if (HeightfieldAccessClass::Has_Patch (HeightfieldMgrClass::Get_Heightfield (index), hit)) {
			under_cursor = HeightfieldMgrClass::Get_Heightfield (index);
		}
	}

	EditableHeightfieldClass *field = (StrokeField != NULL) ? StrokeField : (Chosen != NULL) ? Chosen : under_cursor;
	if (field == NULL) {
		return NULL;
	}

	if (field != under_cursor && (field != Chosen || !Cast_Ray (field, start, end, result))) {
		return NULL;
	}

	bool painting = (HeightfieldEditorClass::Get_Mode () == HeightfieldEditorClass::MODE_TEXTURING);
	bool other_texture = false;
	int slot = HeightfieldEditorClass::Get_Current_Texture ();
	EditableHeightfieldClass *current = HeightfieldEditorClass::Get_Current_Heightfield ();
	if (field != current) {
		other_texture = !(HeightfieldAccessClass::Save_Material (field, slot) == HeightfieldAccessClass::Save_Material (current, slot));
		HeightfieldEditorClass::Set_Current_Heightfield (field);
	}

	CString message;
	if (painting && other_texture) {
		message = Get_Name (field) + " has its own textures; the Heightfield tab shows them now. Choose one and click again to paint.\r\n";
	} else if (painting && field->Peek_Material (slot) == NULL) {
		message = "There is no texture in this slot. Use Material Settings on the Heightfield tab first.\r\n";
	}
	if (!message.IsEmpty ()) {
		::Output_Message (message);
		StrokeBlocked = true;
		return NULL;
	}

	StrokeField = field;
	return field;
}
