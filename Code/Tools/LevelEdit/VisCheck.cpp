// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "VisCheck.h"
#include "sceneeditor.h"
#include "utils.h"
#include "leveleditdoc.h"
#include "pathfind.h"
#include "pathfindsector.h"
#include "physcoltest.h"
#include "collisiongroups.h"
#include "vistable.h"
#include "phys.h"
#include "rendobj.h"
#include "wwmath.h"
#include <algorithm>
#include <math.h>
#include <stdio.h>


static const float	VIS_CHECK_EYE_HEIGHT		= 1.7F;
static const float	VIS_CHECK_HEAD_HEIGHT	= 1.95F;
static const float	VIS_CHECK_DISTANCE		= 3.1F;
static const float	VIS_CHECK_HIGH_TILT		= 35.0F;


static bool
Vis_Check_Find_Floor (const Vector3 &top, float bottom_z, Vector3 *floor)
{
	CastResultStruct res;
	LineSegClass ray (top, Vector3 (top.X, top.Y, bottom_z));
	PhysRayCollisionTestClass raytest (ray, &res, GAME_COLLISION_GROUP, COLLISION_TYPE_PHYSICAL);
	raytest.CheckDynamicObjs = false;
	::Get_Scene_Editor ()->Cast_Ray (raytest);
	if (res.Fraction >= 1.0F || res.StartBad || res.Normal.Z < 0.5F) {
		return false;
	}

	ray.Compute_Point (res.Fraction, floor);
	return true;
}


int
Vis_Check_Build_Poses (float spacing, float offset, std::vector<VisCheckPoseStruct> &poses, int &sector_count)
{
	DynamicVectorClass<PathfindSectorClass *> sectors;
	PathfindClass::Get_Instance ()->Get_Sector_List (sectors);
	sector_count = sectors.Count ();

	std::unordered_map<long long, int> seen;
	int walk_points = 0;
	for (int index = 0; index < sectors.Count (); index ++) {
		const AABoxClass &box = sectors[index]->Get_Bounding_Box ();
		int nx = WWMath::Max (1, (int)(2.0F * box.Extent.X / spacing + 0.5F));
		int ny = WWMath::Max (1, (int)(2.0F * box.Extent.Y / spacing + 0.5F));
		for (int ix = 0; ix < nx; ix ++) {
			for (int iy = 0; iy < ny; iy ++) {
				float x = box.Center.X - box.Extent.X + (ix + offset) * (2.0F * box.Extent.X / nx);
				float y = box.Center.Y - box.Extent.Y + (iy + offset) * (2.0F * box.Extent.Y / ny);
				Vector3 floor;
				if (!Vis_Check_Find_Floor (Vector3 (x, y, box.Center.Z + box.Extent.Z), box.Center.Z - box.Extent.Z - 1.0F, &floor)) {
					continue;
				}

				long long key = ((long long)::floorf (floor.X / spacing) & 0xFFFFF) |
									 (((long long)::floorf (floor.Y / spacing) & 0xFFFFF) << 20) |
									 (((long long)::floorf (floor.Z / 2.0F) & 0xFFFFF) << 40);
				if (seen.find (key) != seen.end ()) {
					continue;
				}

				seen[key] = 1;
				walk_points ++;
				for (int kind = 0; kind < VIS_CHECK_CAMERAS_PER_SPOT; kind ++) {
					VisCheckPoseStruct pose;
					pose.Feet = floor;
					pose.Kind = kind;
					poses.push_back (pose);
				}
			}
		}
	}

	return walk_points;
}


static Vector3
Vis_Check_Camera_Direction (int kind)
{
	int heading = (kind - 1) % 8;
	int tilt = (kind - 1) / 8;
	float yaw = (float)heading * (WWMATH_PI / 4.0F);
	float elev = (tilt == 0) ? 0.0F : DEG_TO_RADF (VIS_CHECK_HIGH_TILT);
	return Vector3 (::cosf (yaw) * ::cosf (elev), ::sinf (yaw) * ::cosf (elev), ::sinf (elev));
}

Vector3
Vis_Check_Camera_Point (const Vector3 &feet, int kind)
{
	if (kind == 0) {
		return feet + Vector3 (0, 0, VIS_CHECK_EYE_HEIGHT);
	}

	Vector3 head = feet + Vector3 (0, 0, VIS_CHECK_HEAD_HEIGHT);
	Vector3 dir = Vis_Check_Camera_Direction (kind);
	Vector3 end = head + dir * VIS_CHECK_DISTANCE;

	CastResultStruct res;
	LineSegClass ray (head, end);
	PhysRayCollisionTestClass raytest (ray, &res, GAME_COLLISION_GROUP, COLLISION_TYPE_CAMERA);
	raytest.CheckDynamicObjs = false;
	::Get_Scene_Editor ()->Cast_Ray (raytest);
	float dist = VIS_CHECK_DISTANCE;
	if (res.Fraction < 1.0F) {
		dist = res.Fraction * VIS_CHECK_DISTANCE - 0.25F;
		if (dist < 0.0F) {
			dist = 0.0F;
		}
	}

	dist = (dist > 0.1F) ? (dist - 0.1F) : 0.0F;
	return head + dir * dist;
}


Matrix3D
Vis_Check_View_Transform (const VisCheckPoseStruct &pose)
{
	Vector3 head = pose.Feet + Vector3 (0, 0, VIS_CHECK_HEAD_HEIGHT);
	Vector3 from;
	if (pose.Kind == 0) {
		from = head + Vector3 (-6.0F, 0, 3.0F);
	} else {
		Vector3 dir = Vis_Check_Camera_Direction (pose.Kind);
		from = head + Vector3 (dir.X * 6.0F, dir.Y * 6.0F, 3.0F);
	}

	Matrix3D tm (1);
	tm.Look_At (from, pose.Feet + Vector3 (0, 0, 1.0F), 0);
	return tm;
}


const char *
Vis_Check_Kind_Name (int kind)
{
	if (kind == 0) {
		return "first person";
	}
	return (kind <= 8) ? "third person" : "third person, high";
}


int
Vis_Check_Total_Bits (void)
{
	int total = 0;
	int sector_count = ::Get_Scene_Editor ()->Get_Vis_Table_Count ();
	for (int sector = 0; sector < sector_count; sector ++) {
		VisTableClass *table = ::Get_Scene_Editor ()->Get_Vis_Table (sector);
		if (table != NULL) {
			total += table->Count_True_Bits ();
			table->Release_Ref ();
		}
	}

	return total;
}


void
VisCheckIdMapClass::Build (void)
{
	Objects.clear ();
	Cells.clear ();

	RefPhysListIterator iterator = ::Get_Scene_Editor ()->Get_Static_Object_Iterator ();
	for (iterator.First (); !iterator.Is_Done (); iterator.Next ()) {
		PhysClass *obj = iterator.Peek_Obj ();
		Objects[obj->Get_Vis_Object_ID ()] = obj;
	}

	DynamicVectorClass<int> cell_ids;
	DynamicVectorClass<AABoxClass> cell_boxes;
	::Get_Scene_Editor ()->Get_Dynamic_Vis_Cells (cell_ids, cell_boxes);
	for (int index = 0; index < cell_ids.Count (); index ++) {
		Cells[cell_ids[index]] = cell_boxes[index];
	}

	return ;
}

PhysClass *
VisCheckIdMapClass::Find_Object (int vis_id) const
{
	std::unordered_map<int, PhysClass *>::const_iterator it = Objects.find (vis_id);
	return (it != Objects.end ()) ? it->second : NULL;
}

bool
VisCheckIdMapClass::Find_Cell (int vis_id, AABoxClass *box) const
{
	std::unordered_map<int, AABoxClass>::const_iterator it = Cells.find (vis_id);
	if (it == Cells.end ()) {
		return false;
	}

	if (box != NULL) {
		*box = it->second;
	}
	return true;
}


static void
Vis_Check_Poses
(
	const std::vector<VisCheckPoseStruct> &	poses,
	const int *										indices,
	int												count,
	std::vector<VisCheckResultStruct> &		results,
	const VisCheckIdMapClass &					ids,
	int												resolution
)
{
	if (count <= 0) {
		return ;
	}

	PhysicsSceneClass::VisCheckJobStruct *jobs = new PhysicsSceneClass::VisCheckJobStruct[count];
	for (int index = 0; index < count; index ++) {
		const VisCheckPoseStruct &pose = poses[indices[index]];
		jobs[index].SamplePoint = Vis_Check_Camera_Point (pose.Feet, pose.Kind);
	}

	::Get_Scene_Editor ()->Check_Vis_Batch (jobs, count, resolution);

	for (int index = 0; index < count; index ++) {
		const PhysicsSceneClass::VisCheckJobStruct &job = jobs[index];
		VisCheckResultStruct &result = results[indices[index]];
		result = VisCheckResultStruct ();
		result.Camera		= job.SamplePoint;
		result.Sector		= job.VisSectorId;
		result.Rejected	= job.Rejected;
		for (int bit = 0; bit < job.MissingIds.Count (); bit ++) {
			int id = job.MissingIds[bit];
			if (ids.Find_Object (id) != NULL) {
				result.ObjectIds.push_back (id);
			} else if (ids.Find_Cell (id, NULL)) {
				result.CellIds.push_back (id);
			}
		}
		result.MissingObjects	= (int)result.ObjectIds.size ();
		result.MissingCells		= (int)result.CellIds.size ();
	}

	delete [] jobs;
	return ;
}


void
VisCheckRunClass::Init (const std::vector<VisCheckPoseStruct> &poses, int resolution)
{
	Poses				= poses;
	Results.clear ();
	Results.resize (Poses.size ());
	Resolution		= resolution;
	Next				= 0;
	NoSector			= 0;
	Rejected			= 0;
	BadPoses			= 0;
	BadObjectPoses	= 0;
	BadCellPoses	= 0;
	Last_Bad_Pose	= -1;
	Ids.Build ();
	return ;
}

bool
VisCheckRunClass::Step (int max_poses)
{
	int count = WWMath::Min (max_poses, (int)Poses.size () - Next);
	Last_Bad_Pose = -1;
	if (count > 0) {
		std::vector<int> indices (count);
		for (int index = 0; index < count; index ++) {
			indices[index] = Next + index;
		}

		Vis_Check_Poses (Poses, &indices[0], count, Results, Ids, Resolution);

		for (int index = Next; index < Next + count; index ++) {
			const VisCheckResultStruct &result = Results[index];
			NoSector				+= (result.Sector == -1) ? 1 : 0;
			Rejected				+= (result.Sector != -1 && result.Rejected) ? 1 : 0;
			BadPoses				+= result.Is_Bad () ? 1 : 0;
			BadObjectPoses		+= (result.MissingObjects > 0) ? 1 : 0;
			BadCellPoses		+= (result.MissingCells > 0) ? 1 : 0;
			if (result.Is_Bad ()) {
				Last_Bad_Pose = index;
			}
		}
		Next += count;
	}

	return Is_Done ();
}


void
VisCheckFixClass::Init (const VisCheckRunClass &run)
{
	Poses			= run.Poses;
	Results		= run.Results;
	Ids			= &run.Ids;
	Resolution	= run.Resolution;
	Phase			= 0;
	RecheckNext	= 0;
	Rounds		= 0;
	Rejected		= 0;
	Added.clear ();
	Failing.clear ();
	Recheck.clear ();
	for (int index = 0; index < run.Get_Done (); index ++) {
		if (Results[index].Is_Bad ()) {
			Failing.push_back (index);
		}
	}

	return ;
}

void
VisCheckFixClass::Choose_And_Sample (void)
{
	const int PER_SECTOR = 4;
	const float MIN_APART = 6.0F;

	std::vector<int> order (Failing);
	std::stable_sort (order.begin (), order.end (), [this] (int a, int b) {
		int wa = Results[a].MissingObjects * 4 + Results[a].MissingCells;
		int wb = Results[b].MissingObjects * 4 + Results[b].MissingCells;
		return wa > wb;
	});

	std::unordered_map<int, std::vector<Vector3> > chosen;
	std::vector<Vector3> points;
	for (size_t index = 0; index < order.size (); index ++) {
		const VisCheckResultStruct &result = Results[order[index]];
		std::vector<Vector3> &picked = chosen[result.Sector];
		if ((int)picked.size () >= PER_SECTOR) {
			continue;
		}

		bool far_enough = true;
		for (size_t p = 0; p < picked.size () && far_enough; p ++) {
			far_enough = ((picked[p] - result.Camera).Length () >= MIN_APART);
		}
		if (far_enough || picked.empty ()) {
			picked.push_back (result.Camera);
			points.push_back (result.Camera);
		}
	}

	Pending.swap (points);
	PendingNext = 0;

	std::vector<int> keep;
	Recheck.clear ();
	for (size_t index = 0; index < Failing.size (); index ++) {
		if (chosen.find (Results[Failing[index]].Sector) != chosen.end ()) {
			Recheck.push_back (Failing[index]);
		} else {
			keep.push_back (Failing[index]);
		}
	}
	Failing.swap (keep);
	RecheckNext = 0;
	Rounds ++;
	return ;
}

bool
VisCheckFixClass::Step (int max_poses)
{
	if (Phase == 0) {
		if (Failing.empty ()) {
			return true;
		}

		Choose_And_Sample ();
		Phase = 2;
		return false;
	}

	if (Phase == 2) {

		int count = WWMath::Min (max_poses, (int)Pending.size () - PendingNext);
		if (count > 0) {
			std::vector<PhysicsSceneClass::VisBatchJobStruct> jobs (count);
			for (int index = 0; index < count; index ++) {
				jobs[index].SamplePoint	= Pending[PendingNext + index];
				jobs[index].Transform	= Matrix3D (Pending[PendingNext + index]);
			}
			::Get_Scene_Editor ()->Update_Vis_Batch (&jobs[0], count);
			for (int index = 0; index < count; index ++) {
				if (jobs[index].Result.Sample_Rejected ()) {
					Rejected ++;
				} else {
					Added.push_back (Pending[PendingNext + index]);
				}
			}
			PendingNext += count;
		}
		if (PendingNext >= (int)Pending.size ()) {
			Pending.clear ();
			Phase = 1;
		}
		return false;
	}

	int count = WWMath::Min (max_poses, (int)Recheck.size () - RecheckNext);
	if (count > 0) {
		Vis_Check_Poses (Poses, &Recheck[RecheckNext], count, Results, *Ids, Resolution);
		RecheckNext += count;
	}

	if (RecheckNext >= (int)Recheck.size ()) {
		for (size_t index = 0; index < Recheck.size (); index ++) {
			if (Results[Recheck[index]].Is_Bad ()) {
				Failing.push_back (Recheck[index]);
			}
		}
		Recheck.clear ();
		Phase = 0;
		return Failing.empty ();
	}

	return false;
}


CString
Vis_Check_Fix_File (void)
{
	CString path;
	CLevelEditDoc *doc = ::Get_Current_Document ();
	if (doc != NULL) {
		path = doc->GetPathName ();
	}
	for (int index = 1; path.IsEmpty () && index < __argc - 1; index ++) {
		if (::lstrcmpi (__argv[index], "-bench") == 0) {
			path = __argv[index + 1];
		}
	}
	if (path.IsEmpty ()) {
		return path;
	}

	int dot = path.ReverseFind ('.');
	int slash = path.ReverseFind ('\\');
	if (dot > slash) {
		path = path.Left (dot);
	}
	path += ".visfix";
	return path;
}

int
Vis_Check_Append_Fix_Points (const std::vector<Vector3> &points)
{
	CString path = Vis_Check_Fix_File ();
	if (path.IsEmpty () || points.empty ()) {
		return 0;
	}

	FILE *file = ::fopen (path, "ab");
	if (file == NULL) {
		return 0;
	}

	for (size_t index = 0; index < points.size (); index ++) {
		::fprintf (file, "%.3f %.3f %.3f\r\n", points[index].X, points[index].Y, points[index].Z);
	}
	::fclose (file);
	return (int)points.size ();
}

int
Vis_Check_Render_Fix_Points (void)
{
	CString path = Vis_Check_Fix_File ();
	if (path.IsEmpty ()) {
		return 0;
	}

	FILE *file = ::fopen (path, "rb");
	if (file == NULL) {
		return 0;
	}

	std::vector<Vector3> points;
	float x = 0, y = 0, z = 0;
	while (::fscanf (file, "%f %f %f", &x, &y, &z) == 3) {
		points.push_back (Vector3 (x, y, z));
	}
	::fclose (file);

	const int WAVE = 256;
	for (size_t start = 0; start < points.size (); start += WAVE) {
		size_t end = WWMath::Min ((int)points.size (), (int)(start + WAVE));
		std::vector<PhysicsSceneClass::VisBatchJobStruct> jobs (end - start);
		for (size_t index = start; index < end; index ++) {
			jobs[index - start].SamplePoint	= points[index];
			jobs[index - start].Transform		= Matrix3D (points[index]);
		}
		::Get_Scene_Editor ()->Update_Vis_Batch (&jobs[0], (int)jobs.size ());
		::General_Pump_Messages ();
	}

	return (int)points.size ();
}
