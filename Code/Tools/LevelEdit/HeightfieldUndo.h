// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.



#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __HEIGHTFIELD_UNDO_H
#define __HEIGHTFIELD_UNDO_H

class EditableHeightfieldClass;
class PhysClass;
class Vector3;
struct CastResultStruct;


class HeightfieldUndoClass
{
public:

	enum
	{
		HEIGHTS	= 1,
		WEIGHTS	= 2,
		HOLES		= 4
	};

	static void								Begin_Stroke (const char *name);
	static void								End_Stroke (void);
	static void								Interrupt_Stroke (void);
	static const char *					Get_Brush_Name (void);

	static void								Before_Change (EditableHeightfieldClass *field, int parts, int min_x, int min_y, int max_x, int max_y);
	static void								Before_Material (EditableHeightfieldClass *field, int slot);

	static EditableHeightfieldClass *	Create (const char *bitmap, float width, float height, float density, float scale, CString &error);
	static void								Delete (EditableHeightfieldClass *field);

	static void								Forget_Square (EditableHeightfieldClass *field, int square);
	static void								Forget_Material (EditableHeightfieldClass *field, int slot);
	static void								Forget_Field (EditableHeightfieldClass *field);

	static bool								Is_Kept (EditableHeightfieldClass *field);
	static void								Forget_Kept (EditableHeightfieldClass *field);

	static void								Reset (void);

	static EditableHeightfieldClass *	Get_Brush_Target (PhysClass *hit, const Vector3 &start, const Vector3 &end, CastResultStruct &result);
	static void								Choose (EditableHeightfieldClass *field);
	static EditableHeightfieldClass *	Get_Chosen (void)									{ return Chosen; }

	static CString							Get_Name (EditableHeightfieldClass *field);

private:
	friend class TerrainStepClass;
	friend class UndoHeightfieldStepClass;

	static bool								In_Level (EditableHeightfieldClass *field);
	static void								Add_Reference (EditableHeightfieldClass *field);
	static void								Release_Reference (EditableHeightfieldClass *field);
	static void								Put_In_Level (EditableHeightfieldClass *field, int index);
	static void								Take_From_Level (EditableHeightfieldClass *field);
	static bool								Cast_Ray (EditableHeightfieldClass *field, const Vector3 &start, const Vector3 &end, CastResultStruct &result);
	static void								Limit_Memory (void);
	static void								Too_Big (void);
	static void								Remove_Empty_Steps (void);

	static EditableHeightfieldClass *	Chosen;
};


class HeightfieldStrokeClass
{
public:
	HeightfieldStrokeClass (const char *name)		{ HeightfieldUndoClass::Begin_Stroke (name); }
	~HeightfieldStrokeClass (void)					{ HeightfieldUndoClass::End_Stroke (); }

private:
	HeightfieldStrokeClass (const HeightfieldStrokeClass &);
	void operator= (const HeightfieldStrokeClass &);
};


#endif
