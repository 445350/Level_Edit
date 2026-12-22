// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorfootprint.h"
#include "editorcommands.h"
#include "node.h"
#include "buildingnode.h"
#include "sceneeditor.h"
#include "building.h"
#include "combatphysobserver.h"
#include "doors.h"
#include "staticphys.h"
#include "pscene.h"
#include "rendobj.h"
#include "mesh.h"
#include "meshmdl.h"
#include "aabox.h"
#include "obbox.h"
#include "mover.h"
#include "castres.h"
#include "collisiongroups.h"
#include <math.h>
#include <stdio.h>
#include <vector>
#include <algorithm>

namespace
{

inline double Min_Of (double a, double b)	{ return (a < b) ? a : b; }
inline double Max_Of (double a, double b)	{ return (a > b) ? a : b; }

struct PointStruct
{
	double	X;
	double	Y;
	bool operator < (const PointStruct &other) const	{ return (X < other.X) || (X == other.X && Y < other.Y); }
};

struct GeometryStruct
{
	GeometryStruct (void) : ZMin (1e30), ZMax (-1e30), Parts (0) {}
	std::vector<PointStruct>	Points;
	double							ZMin;
	double							ZMax;
	int								Parts;

	void Add (const Vector3 &point)
	{
		PointStruct p = { point.X, point.Y };
		Points.push_back (p);
		ZMin = Min_Of (ZMin, (double)point.Z);
		ZMax = Max_Of (ZMax, (double)point.Z);
	}
};

void
Add_Box (const Matrix3D &tm, const AABoxClass &box, GeometryStruct &geometry)
{
	for (int corner = 0; corner < 8; corner ++) {
		Vector3 local (	box.Center.X + ((corner & 1) ? box.Extent.X : -box.Extent.X),
								box.Center.Y + ((corner & 2) ? box.Extent.Y : -box.Extent.Y),
								box.Center.Z + ((corner & 4) ? box.Extent.Z : -box.Extent.Z));
		Vector3 world;
		Matrix3D::Transform_Vector (tm, local, &world);
		geometry.Add (world);
	}
	return ;
}

void
Add_Model (RenderObjClass *model, GeometryStruct &geometry, int depth)
{
	if (model == NULL || depth > 8) {
		return ;
	}

	if (model->Class_ID () == RenderObjClass::CLASSID_MESH) {
		MeshModelClass *mesh = ((MeshClass *)model)->Peek_Model ();
		if (mesh != NULL && mesh->Get_Vertex_Count () > 0) {
			const Matrix3D &tm = model->Get_Transform ();
			Vector3 *vertices = mesh->Get_Vertex_Array ();
			int count = mesh->Get_Vertex_Count ();
			for (int index = 0; index < count; index ++) {
				Vector3 world;
				Matrix3D::Transform_Vector (tm, vertices[index], &world);
				geometry.Add (world);
			}
			geometry.Parts ++;
			return ;
		}
	}

	int count = model->Get_Num_Sub_Objects ();
	if (count > 0) {
		for (int index = 0; index < count; index ++) {
			RenderObjClass *sub = model->Get_Sub_Object (index);
			if (sub != NULL) {
				Add_Model (sub, geometry, depth + 1);
				sub->Release_Ref ();
			}
		}
		return ;
	}

	AABoxClass box;
	model->Get_Obj_Space_Bounding_Box (box);
	Add_Box (model->Get_Transform (), box, geometry);
	geometry.Parts ++;
	return ;
}

double
Cross (const PointStruct &o, const PointStruct &a, const PointStruct &b)
{
	return (a.X - o.X) * (b.Y - o.Y) - (a.Y - o.Y) * (b.X - o.X);
}

std::vector<PointStruct>
Hull (std::vector<PointStruct> points)
{
	std::sort (points.begin (), points.end ());
	points.erase (std::unique (points.begin (), points.end (), [] (const PointStruct &a, const PointStruct &b) {
		return a.X == b.X && a.Y == b.Y;
	}), points.end ());
	if (points.size () < 3) {
		return points;
	}
	std::vector<PointStruct> hull (points.size () * 2);
	size_t k = 0;
	for (size_t index = 0; index < points.size (); index ++) {
		while (k >= 2 && Cross (hull[k - 2], hull[k - 1], points[index]) <= 0) {
			k --;
		}
		hull[k ++] = points[index];
	}
	for (size_t index = points.size () - 1, lower = k + 1; index > 0; index --) {
		while (k >= lower && Cross (hull[k - 2], hull[k - 1], points[index - 1]) <= 0) {
			k --;
		}
		hull[k ++] = points[index - 1];
	}
	hull.resize (k - 1);
	return hull;
}

struct RectStruct
{
	double	CX, CY;
	double	UX, UY;
	double	VX, VY;
	double	HalfU;
	double	HalfV;
};

RectStruct
Min_Rect (const std::vector<PointStruct> &hull)
{
	RectStruct best = { 0, 0, 1, 0, 0, 1, 0, 0 };
	double best_area = -1;
	size_t count = hull.size ();
	if (count == 1) {
		best.CX = hull[0].X;
		best.CY = hull[0].Y;
		return best;
	}
	for (size_t index = 0; index < count; index ++) {
		const PointStruct &a = hull[index];
		const PointStruct &b = hull[(index + 1) % count];
		double dx = b.X - a.X;
		double dy = b.Y - a.Y;
		double length = ::sqrt (dx * dx + dy * dy);
		if (length < 1e-6) {
			continue;
		}
		double ux = dx / length, uy = dy / length;
		double vx = -uy, vy = ux;
		double umin = 1e30, umax = -1e30, vmin = 1e30, vmax = -1e30;
		for (size_t p = 0; p < count; p ++) {
			double u = hull[p].X * ux + hull[p].Y * uy;
			double v = hull[p].X * vx + hull[p].Y * vy;
			umin = Min_Of (umin, u);	umax = Max_Of (umax, u);
			vmin = Min_Of (vmin, v);	vmax = Max_Of (vmax, v);
		}
		double area = (umax - umin) * (vmax - vmin);
		if (best_area < 0 || area < best_area - 1e-6) {
			best_area = area;
			double cu = (umin + umax) / 2, cv = (vmin + vmax) / 2;
			best.CX = cu * ux + cv * vx;
			best.CY = cu * uy + cv * vy;
			best.UX = ux;	best.UY = uy;
			best.VX = vx;	best.VY = vy;
			best.HalfU = (umax - umin) / 2;
			best.HalfV = (vmax - vmin) / 2;
		}
	}

	if (best.HalfV > best.HalfU + 1e-6) {
		std::swap (best.HalfU, best.HalfV);
		double ux = best.VX, uy = best.VY;
		best.UX = ux;	best.UY = uy;
	}
	double angle = ::atan2 (best.UY, best.UX);
	if (angle < -1e-9 || angle >= 3.14159265358979 - 1e-9) {
		best.UX = -best.UX;
		best.UY = -best.UY;
	}
	best.VX = -best.UY;
	best.VY = best.UX;
	return best;
}

double
Angle_Deg (double x, double y)
{
	double angle = ::atan2 (y, x) * 180.0 / 3.14159265358979;
	return (angle < 0) ? angle + 360.0 : angle;
}

const char *
Compass (double x, double y)
{
	static const char *names[] = { "east", "north-east", "north", "north-west", "west", "south-west", "south", "south-east" };
	int index = (int)::floor ((Angle_Deg (x, y) + 22.5) / 45.0) % 8;
	return names[index];
}

double
Round (double value, double step)
{
	double rounded = ::floor (value / step + 0.5) * step;
	return (rounded == 0) ? 0 : rounded;
}

void
Point_2 (JsonWriterClass &json, const char *key, double x, double y)
{
	json.Begin_Array (key);
	json.Number (NULL, Round (x, 0.01));
	json.Number (NULL, Round (y, 0.01));
	json.End_Array ();
	return ;
}

void
Point_3 (JsonWriterClass &json, const char *key, double x, double y, double z)
{
	json.Begin_Array (key);
	json.Number (NULL, Round (x, 0.01));
	json.Number (NULL, Round (y, 0.01));
	json.Number (NULL, Round (z, 0.01));
	json.End_Array ();
	return ;
}

void
Side_Normal (const RectStruct &rect, int side, double &x, double &y)
{
	double sign = (side < 2) ? 1.0 : -1.0;
	if ((side & 1) == 0) {
		x = rect.UX * sign;	y = rect.UY * sign;
	} else {
		x = rect.VX * sign;	y = rect.VY * sign;
	}
	return ;
}

struct DoorStruct
{
	Vector3	Position;
	bool		Vehicle;
	int		Side;
};

bool
Open_Sky (const Vector3 &point, double top_z)
{
	Vector3 start = point;
	Vector3 end (point.X, point.Y, (float)Max_Of (top_z + 2.0, point.Z + 2.0));
	CastResultStruct result;
	return (MoverClass::Cast_Ray (result, start, end, GAME_COLLISION_GROUP) == NULL);
}

bool
Door_Outward (DoorPhysClass *door, const RectStruct &rect, double top_z, Vector3 &position, double &ox, double &oy)
{
	const DoorPhysDefClass *def = door->Get_DoorPhysDef ();
	if (def == NULL) {
		return false;
	}
	OBBoxClass zone1;
	OBBoxClass zone2;
	OBBoxClass::Transform (door->Get_Transform (), def->Get_Trigger_Zone1 (), &zone1);
	OBBoxClass::Transform (door->Get_Transform (), def->Get_Trigger_Zone2 (), &zone2);
	double ax = zone2.Center.X - zone1.Center.X;
	double ay = zone2.Center.Y - zone1.Center.Y;
	double length = ::sqrt (ax * ax + ay * ay);
	if (length < 0.5) {
		return false;
	}
	ax /= length;
	ay /= length;

	position.X = (zone1.Center.X + zone2.Center.X) / 2;
	position.Y = (zone1.Center.Y + zone2.Center.Y) / 2;

	bool open1 = Open_Sky (zone1.Center + Vector3 (0, 0, 0.5F), top_z);
	bool open2 = Open_Sky (zone2.Center + Vector3 (0, 0, 0.5F), top_z);
	double sign = 1.0;
	if (open1 != open2) {
		sign = open2 ? 1.0 : -1.0;
	} else {

		double d1 = (zone1.Center.X - rect.CX) * (zone1.Center.X - rect.CX) + (zone1.Center.Y - rect.CY) * (zone1.Center.Y - rect.CY);
		double d2 = (zone2.Center.X - rect.CX) * (zone2.Center.X - rect.CX) + (zone2.Center.Y - rect.CY) * (zone2.Center.Y - rect.CY);
		sign = (d2 >= d1) ? 1.0 : -1.0;
	}
	ox = ax * sign;
	oy = ay * sign;
	return true;
}

void
Add_Building (BuildingGameObj *building, GeometryStruct &geometry)
{
	GeometryStruct exterior;
	GeometryStruct other;
	SphereClass sphere;
	building->Get_Collection_Sphere (&sphere);

	for (int pass = 0; pass < 2 && exterior.Parts == 0 && other.Parts == 0; pass ++) {
		RefPhysListIterator iterator = ::Get_Scene_Editor ()->Get_Static_Object_Iterator ();
		for (iterator.First (); !iterator.Is_Done (); iterator.Next ()) {
			StaticPhysClass *object = iterator.Peek_Obj ()->As_StaticPhysClass ();
			if (object == NULL || object->Peek_Model () == NULL || object->As_DoorPhysClass () != NULL) {
				continue;
			}
			const char *name = object->Peek_Model ()->Get_Name ();
			bool mine = false;
			if (pass == 0) {

				CombatPhysObserverClass *observer = (CombatPhysObserverClass *)object->Get_Observer ();
				mine = (observer != NULL && observer->As_BuildingGameObj () == building);
			} else if (name != NULL && building->Name_Prefix_Matches_This_Building (name)) {

				Vector3 center = object->Peek_Model ()->Get_Bounding_Box ().Center;
				mine = (center - sphere.Center).Length2 () <= sphere.Radius * sphere.Radius;
			}
			if (mine) {
				bool is_exterior = (name != NULL && BuildingGameObj::Is_Exterior_Mesh_Name (name));
				Add_Model (object->Peek_Model (), is_exterior ? exterior : other, 0);
			}
		}
	}

	geometry = (exterior.Parts > 0) ? exterior : other;
	return ;
}

}


bool
EditorFootprint_Describe (NodeClass *node, JsonWriterClass &json, bool brief, std::string &error)
{
	if (node == NULL || ::Get_Scene_Editor () == NULL) {
		error = "no object";
		return false;
	}

	GeometryStruct geometry;
	const char *source = "model";
	if (node->Get_Type () == NODE_TYPE_BUILDING) {
		BuildingGameObj *building = static_cast<BuildingNodeClass *> (node)->Get_Building ();
		if (building != NULL) {
			Add_Building (building, geometry);
			source = "building meshes";
		}
	}
	if (geometry.Parts == 0) {
		Add_Model (node->Peek_Render_Obj (), geometry, 0);
		for (int index = 0; index < node->Get_Sub_Node_Count (); index ++) {
			NodeClass *sub = node->Get_Sub_Node (index);
			if (sub != NULL) {
				Add_Model (sub->Peek_Render_Obj (), geometry, 0);
			}
		}
		source = "model";
	}
	if (geometry.Parts == 0 || geometry.Points.empty ()) {
		error = "this object has no geometry to measure (footprints work for buildings, tiles, terrain and objects with a model)";
		return false;
	}

	RectStruct rect = Min_Rect (Hull (geometry.Points));

	std::vector<DoorStruct> doors;
	int side_doors[4] = { 0, 0, 0, 0 };
	int vehicle_side = -1;

	const double margin = Min_Of (4.0, Min_Of (rect.HalfU, rect.HalfV) * 0.5);
	RefPhysListIterator iterator = ::Get_Scene_Editor ()->Get_Static_Object_Iterator ();
	for (iterator.First (); !iterator.Is_Done (); iterator.Next ()) {
		DoorPhysClass *door = iterator.Peek_Obj ()->As_DoorPhysClass ();
		if (door == NULL || door->Peek_Model () == NULL) {
			continue;
		}
		Vector3 position = door->Peek_Model ()->Get_Bounding_Box ().Center;
		double dx = position.X - rect.CX, dy = position.Y - rect.CY;
		double u = dx * rect.UX + dy * rect.UY;
		double v = dx * rect.VX + dy * rect.VY;
		if (::fabs (u) > rect.HalfU + margin || ::fabs (v) > rect.HalfV + margin ||
			 position.Z < geometry.ZMin - margin || position.Z > geometry.ZMax + margin)
		{
			continue;
		}

		int side = 0;
		double ox = 0, oy = 0;
		if (Door_Outward (door, rect, geometry.ZMax, position, ox, oy)) {
			double best = -2;
			for (int index = 0; index < 4; index ++) {
				double nx, ny;
				Side_Normal (rect, index, nx, ny);
				double dot = nx * ox + ny * oy;
				if (dot > best) {
					best = dot;
					side = index;
				}
			}
		} else {
			double gaps[4] = { rect.HalfU - u, rect.HalfV - v, rect.HalfU + u, rect.HalfV + v };
			for (int index = 1; index < 4; index ++) {
				if (gaps[index] < gaps[side]) {
					side = index;
				}
			}
		}
		DoorStruct entry;
		entry.Position = position;
		entry.Vehicle = (door->Get_DoorPhysDef () != NULL && door->Get_DoorPhysDef ()->Is_Vehicle_Door ());
		entry.Side = side;
		doors.push_back (entry);
		side_doors[side] ++;
		if (entry.Vehicle && vehicle_side < 0) {
			vehicle_side = side;
		}
	}

	const bool too_big = (rect.HalfU * 2 > 150.0);
	int front = too_big ? -1 : vehicle_side;
	int tied = -1;
	if (front < 0 && !too_big && !doors.empty ()) {
		front = 0;
		for (int index = 1; index < 4; index ++) {
			if (side_doors[index] > side_doors[front]) {
				front = index;
			}
		}
		for (int index = 0; index < 4; index ++) {
			if (index != front && side_doors[index] == side_doors[front]) {
				tied = index;
				break;
			}
		}
	}

	json.Begin_Object ();
	json.Unsigned ("id", node->Get_ID ());
	json.String ("from", source);
	Point_3 (json, "center", rect.CX, rect.CY, (geometry.ZMin + geometry.ZMax) / 2);
	json.Begin_Array ("size");
	json.Number (NULL, Round (rect.HalfU * 2, 0.01));
	json.Number (NULL, Round (rect.HalfV * 2, 0.01));
	json.Number (NULL, Round (geometry.ZMax - geometry.ZMin, 0.01));
	json.End_Array ();
	json.Number ("base_z", Round (geometry.ZMin, 0.01));
	json.Number ("top_z", Round (geometry.ZMax, 0.01));
	Point_2 (json, "long_axis", rect.UX, rect.UY);
	json.Number ("long_axis_deg", Round (Angle_Deg (rect.UX, rect.UY), 0.1));

	json.Begin_Array ("corners");
	static const int corner_signs[4][2] = { { 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } };
	for (int index = 0; index < 4; index ++) {
		double su = corner_signs[index][0] * rect.HalfU, sv = corner_signs[index][1] * rect.HalfV;
		json.Begin_Array ();
		json.Number (NULL, Round (rect.CX + su * rect.UX + sv * rect.VX, 0.01));
		json.Number (NULL, Round (rect.CY + su * rect.UY + sv * rect.VY, 0.01));
		json.End_Array ();
	}
	json.End_Array ();

	if (front >= 0) {
		double nx, ny;
		Side_Normal (rect, front, nx, ny);
		double half = ((front & 1) == 0) ? rect.HalfU : rect.HalfV;
		json.Begin_Object ("front");
		Point_2 (json, "outward", nx, ny);
		json.Number ("outward_deg", Round (Angle_Deg (nx, ny), 0.1));
		json.String ("compass", Compass (nx, ny));
		Point_2 (json, "middle", rect.CX + nx * half, rect.CY + ny * half);
		if (vehicle_side >= 0) {
			json.String ("why", "vehicle door");
		} else if (tied >= 0) {
			double tx, ty;
			Side_Normal (rect, tied, tx, ty);
			std::string why = "unsure: as many doors on the ";
			why += Compass (tx, ty);
			why += " side";
			json.String ("why", why.c_str ());
		} else {
			json.String ("why", "most doors");
		}
		json.End_Object ();
	} else {
		json.Raw ("front", "null");
	}
	json.Integer ("doors", (int)doors.size ());

	if (!brief) {
		json.Begin_Array ("sides");
		for (int side = 0; side < 4; side ++) {
			double nx, ny;
			Side_Normal (rect, side, nx, ny);
			double half = ((side & 1) == 0) ? rect.HalfU : rect.HalfV;
			double along = ((side & 1) == 0) ? rect.HalfV : rect.HalfU;
			json.Begin_Object ();
			Point_2 (json, "outward", nx, ny);
			json.String ("compass", Compass (nx, ny));
			Point_2 (json, "middle", rect.CX + nx * half, rect.CY + ny * half);
			json.Number ("length", Round (along * 2, 0.01));
			json.Integer ("doors", side_doors[side]);
			json.End_Object ();
		}
		json.End_Array ();

		json.Begin_Array ("door_list");
		for (size_t index = 0; index < doors.size () && index < 40; index ++) {
			double nx, ny;
			Side_Normal (rect, doors[index].Side, nx, ny);
			json.Begin_Object ();
			Point_3 (json, "position", doors[index].Position.X, doors[index].Position.Y, doors[index].Position.Z);
			json.String ("side", Compass (nx, ny));
			json.Bool ("vehicle", doors[index].Vehicle);
			json.End_Object ();
		}
		json.End_Array ();
		json.String ("note", "compass names take +Y as north and +X as east; outward vectors are exact");
	}

	json.End_Object ();
	return true;
}
