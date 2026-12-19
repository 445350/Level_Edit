// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#ifndef VISCHECK_H
#define VISCHECK_H

#include "vector3.h"
#include "matrix3d.h"
#include "aabox.h"
#include <vector>
#include <unordered_map>

class PhysClass;


struct VisCheckPoseStruct
{
	Vector3	Feet;
	int		Kind;
};

enum
{
	VIS_CHECK_CAMERAS_PER_SPOT	= 17
};

int		Vis_Check_Build_Poses (float spacing, float offset, std::vector<VisCheckPoseStruct> &poses, int &sector_count);
Vector3	Vis_Check_Camera_Point (const Vector3 &feet, int kind);
Matrix3D	Vis_Check_View_Transform (const VisCheckPoseStruct &pose);
int		Vis_Check_Total_Bits (void);
const char *Vis_Check_Kind_Name (int kind);


class VisCheckIdMapClass
{
public:
	void			Build (void);
	PhysClass *	Find_Object (int vis_id) const;
	bool			Find_Cell (int vis_id, AABoxClass *box) const;

private:
	std::unordered_map<int, PhysClass *>	Objects;
	std::unordered_map<int, AABoxClass>		Cells;
};


struct VisCheckResultStruct
{
	VisCheckResultStruct (void) : Camera (0, 0, 0), Sector (-1), Rejected (false), MissingObjects (0), MissingCells (0) {}
	Vector3				Camera;
	int					Sector;
	bool					Rejected;
	int					MissingObjects;
	int					MissingCells;
	std::vector<int>	ObjectIds;
	std::vector<int>	CellIds;

	bool	Is_Bad (void) const	{ return (MissingObjects > 0) || (MissingCells > 0); }
};


class VisCheckRunClass
{
public:
	VisCheckRunClass (void) : Resolution (0), Next (0), NoSector (0), Rejected (0), BadPoses (0), BadObjectPoses (0), BadCellPoses (0), Last_Bad_Pose (-1) {}

	void		Init (const std::vector<VisCheckPoseStruct> &poses, int resolution);
	bool		Step (int max_poses);
	bool		Is_Done (void) const				{ return Next >= (int)Poses.size (); }
	int		Get_Done (void) const			{ return Next; }
	int		Get_Total (void) const			{ return (int)Poses.size (); }

	std::vector<VisCheckPoseStruct>		Poses;
	std::vector<VisCheckResultStruct>	Results;
	VisCheckIdMapClass						Ids;
	int		Resolution;
	int		Next;
	int		NoSector;
	int		Rejected;
	int		BadPoses;
	int		BadObjectPoses;
	int		BadCellPoses;
	int		Last_Bad_Pose;
};


class VisCheckFixClass
{
public:
	VisCheckFixClass (void) : Rejected (0), Ids (NULL), Resolution (0), Phase (0), RecheckNext (0), Rounds (0), PendingNext (0) {}

	void		Init (const VisCheckRunClass &run);
	bool		Step (int max_poses);
	int		Get_Remaining (void) const		{ return (int)Failing.size (); }
	int		Get_Rounds (void) const			{ return Rounds; }

	std::vector<Vector3>		Added;
	int							Rejected;

private:
	void		Choose_And_Sample (void);

	std::vector<VisCheckPoseStruct>		Poses;
	std::vector<VisCheckResultStruct>	Results;
	std::vector<int>							Failing;
	std::vector<int>							Recheck;
	const VisCheckIdMapClass *			Ids;
	std::vector<Vector3>						Pending;
	int		PendingNext;
	int		Resolution;
	int		Phase;
	int		RecheckNext;
	int		Rounds;
};


CString	Vis_Check_Fix_File (void);
int		Vis_Check_Append_Fix_Points (const std::vector<Vector3> &points);
int		Vis_Check_Render_Fix_Points (void);


#endif
