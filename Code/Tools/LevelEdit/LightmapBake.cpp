// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "lightmapbake.h"
#include "editorbatch.h"
#include "leveledit.h"
#include "pscene.h"
#include "physlist.h"
#include "lightphys.h"
#include "light.h"
#include "physcoltest.h"
#include "wwparallel.h"
#include "staticphys.h"
#include "rendobj.h"
#include "mesh.h"
#include "hlod.h"
#include "meshmdl.h"
#include "texture.h"
#include "textureloader.h"
#include "dx8wrapper.h"
#include "_assetmgr.h"
#include "assetmgr.h"
#include "editortextures.h"
#include <d3dx8.h>
#include <shlobj.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <unordered_map>

#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

using namespace MeshEdit;

namespace
{

const u32 FLAG_HIDDEN		= 0x1000;
const u32 FLAG_GEOMETRY		= 0x00FF0000;
const u32 FLAG_PRELIT		= 0x0F000000;
const u32 PRELIT_UNLIT		= 0x01000000;
const u32 PRELIT_VERTEX		= 0x02000000;
const u32 PRELIT_PASS		= 0x04000000;
const u32 PRELIT_TEXTURE	= 0x08000000;

const double PI2 = 6.28318530717959;
const int PAD = 2;

u32	U32 (const std::vector<u8> &d, size_t at)		{ u32 v = 0; if (at + 4 <= d.size ()) ::memcpy (&v, &d[at], 4); return v; }
float	F32 (const std::vector<u8> &d, size_t at)		{ float v = 0; if (at + 4 <= d.size ()) ::memcpy (&v, &d[at], 4); return v; }
void	Put (std::vector<u8> &d, u32 v)					{ const u8 *p = (const u8 *)&v; d.insert (d.end (), p, p + 4); }
void	Put_F (std::vector<u8> &d, double v)			{ float f = (float)v; const u8 *p = (const u8 *)&f; d.insert (d.end (), p, p + 4); }
void	Set (std::vector<u8> &d, size_t at, u32 v)	{ if (at + 4 <= d.size ()) ::memcpy (&d[at], &v, 4); }

u8
Byte_Of (double value)
{
	return (u8)std::max (0.0, std::min (255.0, ::floor (value * 255.0 + 0.5)));
}

std::string
Num (double value)
{
	char text[64];
	::sprintf (text, "%.9g", value);
	return text;
}

bool
Is_Material_Chunk (u32 id)
{
	return id == 0x28 || id == 0x29 || id == 0x2A || id == 0x30 || id == 0x38;
}

struct OptionsStruct
{
	double	Texel;
	int		Page;
	int		Samples;
	int		SkyRays;
	double	SkyRange;
	double	SunSize;
	bool		Shadows;
	double	Angle;
	double	Bounce;
	int		Bounces;
	bool		Leaves;
};

struct LightStruct
{
	float							X, Y, Z;
	LightStruct (void) : X (0), Y (0), Z (0) {}
	LightStruct (const Vec3 &v) : X ((float)v.X), Y ((float)v.Y), Z ((float)v.Z) {}
	operator Vec3 (void) const { return Vec3 (X, Y, Z); }
};

struct ChartStruct
{
	int							Mesh;
	Vec3							U, V, Origin;
	double						Scale;
	std::vector<u32>			Faces;
	int							W, H;
	int							Page, X, Y;
	std::vector<LightStruct>	Light;
	std::vector<u8>			Covered;
	ChartStruct (void) : Mesh (0), Scale (1), W (0), H (0), Page (0), X (0), Y (0) {}
};

struct LitMeshStruct
{
	int							Top;
	std::string					Name;
	bool							FromVertexBlock;
	std::vector<Chunk>		Materials;
	std::vector<u32>			Tri;
	std::vector<Vec3>			P, N;
	std::vector<Vec3>			Ambient, Diffuse, Emissive;
	std::vector<int>			FaceChart;
	std::vector<LightClass *>	Lights;
	std::vector<Vec3>			VertexLight;
	Vec3							Min, Max;
};


void
Unlit_From_Vertex_Block (const Chunk &block, bool painted, std::vector<Chunk> &out)
{
	out = block.Children;
	for (size_t k = 0; k < out.size (); k ++) {
		if (out[k].Id == 0x2A) {
			for (size_t m = 0; m < out[k].Children.size (); m ++) {
				Chunk *info = out[k].Children[m].Find (0x2D);
				if (info != NULL && info->Data.size () >= 32) {
					Set (info->Data, 4, 0x00FFFFFF);
					Set (info->Data, 8, 0x00FFFFFF);
					Set (info->Data, 16, 0);
				}
			}
		} else if (out[k].Id == 0x38) {
			Chunk *dcg = out[k].Find (0x3B);
			if (dcg != NULL && !painted) {
				bool alpha = false;
				for (size_t v = 0; v + 4 <= dcg->Data.size (); v += 4) {
					dcg->Data[v] = dcg->Data[v + 1] = dcg->Data[v + 2] = 255;
					alpha = alpha || dcg->Data[v + 3] != 255;
				}
				if (!alpha) {
					out[k].Remove (0x3B);
				}
			}
		}
	}
}

bool
Has_Lightmap_Texture (const Chunk &m)
{
	for (u32 id = 0x25; id <= 0x26; id ++) {
		const Chunk *block = m.Find (id);
		const Chunk *list = block != NULL ? block->Find (0x30) : NULL;
		for (size_t k = 0; list != NULL && k < list->Children.size (); k ++) {
			const Chunk *name = list->Children[k].Find (0x32);
			if (name != NULL && std::find (name->Data.begin (), name->Data.end (), (u8)'+') != name->Data.end ()) {
				return true;
			}
		}
	}
	return false;
}

bool
Is_Backdrop (const ModelClass &model, const Chunk &m)
{
	const Chunk *header = m.Find (0x1F);
	if (header == NULL || (U32 (header->Data, 4) & FLAG_PRELIT) == 0 || m.Find (0x23) != NULL || Has_Lightmap_Texture (m)) {
		return false;
	}
	std::vector<int> tops = model.Mesh_Indices ();
	for (size_t k = 0; k < tops.size (); k ++) {
		if (Has_Lightmap_Texture (model.Top[tops[k]])) {
			return true;
		}
	}
	return false;
}

bool
Read_Mesh (const ModelClass &model, int top, bool strip, LitMeshStruct &mesh, std::string &why)
{
	const Chunk &m = model.Top[top];
	const Chunk *header = m.Find (0x1F);
	const Chunk *tris = m.Find (0x20);
	const Chunk *pos = m.Find (0x02);
	const Chunk *norm = m.Find (0x03);
	mesh.Top = top;
	mesh.Name = model.Mesh_Name (top);
	mesh.FromVertexBlock = false;
	if (header == NULL || tris == NULL || pos == NULL || norm == NULL || header->Data.size () < 116) {
		why = "no geometry";
		return false;
	}
	u32 attrs = U32 (header->Data, 4);
	u32 nt = U32 (header->Data, 40);
	u32 nv = U32 (header->Data, 44);
	if (attrs & FLAG_HIDDEN) {
		why = "hidden";
		return false;
	}
	if (attrs & FLAG_GEOMETRY) {
		why = "skinned or facing the camera";
		return false;
	}
	if (nt == 0 || pos->Data.size () != nv * 12 || norm->Data.size () != nv * 12 || tris->Data.size () != nt * 32) {
		why = "odd geometry";
		return false;
	}
	for (size_t k = 0; k < m.Children.size (); k ++) {
		u32 id = m.Children[k].Id;
		if (!(id == 0x02 || id == 0x03 || id == 0x0C || id == 0x0E || id == 0x1F || id == 0x20 || id == 0x22 || id == 0x90 ||
				(id >= 0x23 && id <= 0x26) || Is_Material_Chunk (id)))
		{
			why = "has data this tool does not know";
			return false;
		}
	}

	if (attrs & FLAG_PRELIT) {
		if (m.Find (0x23) != NULL) {
			mesh.Materials = m.Find (0x23)->Children;
		} else if (Is_Backdrop (model, m)) {
			why = "a backdrop with its own fixed colours";
			return false;
		} else if (strip && m.Find (0x24) != NULL) {
			Unlit_From_Vertex_Block (*m.Find (0x24), !Has_Lightmap_Texture (m), mesh.Materials);
			mesh.FromVertexBlock = true;
		} else {
			why = "already lightmapped (strip=true replaces it)";
			return false;
		}
	} else {
		for (size_t k = 0; k < m.Children.size (); k ++) {
			if (Is_Material_Chunk (m.Children[k].Id)) {
				mesh.Materials.push_back (m.Children[k]);
			}
		}
	}

	std::vector<Vec3> amb, dif, emi;
	const Chunk *shaders = NULL;
	const Chunk *first_pass = NULL;
	const Chunk *colours = NULL;
	for (size_t k = 0; k < mesh.Materials.size (); k ++) {
		const Chunk &c = mesh.Materials[k];
		if (c.Id == 0x2A) {
			for (size_t j = 0; j < c.Children.size (); j ++) {
				const Chunk *info = c.Children[j].Find (0x2D);
				Vec3 a (1, 1, 1), d (1, 1, 1), e;
				if (info != NULL && info->Data.size () >= 32) {
					const std::vector<u8> &b = info->Data;
					a = Vec3 (b[4], b[5], b[6]) * (1.0 / 255);
					d = Vec3 (b[8], b[9], b[10]) * (1.0 / 255);
					e = Vec3 (b[16], b[17], b[18]) * (1.0 / 255);
				}
				amb.push_back (a);
				dif.push_back (d);
				emi.push_back (e);
			}
		} else if (c.Id == 0x29) {
			shaders = &c;
		} else if (c.Id == 0x38) {
			if (first_pass == NULL) {
				first_pass = &c;
			}
			const Chunk *dcg = c.Find (0x3B);
			if (dcg != NULL && colours == NULL && dcg->Data.size () == nv * 4) {
				colours = dcg;
			}
			int stages = 0;
			for (size_t j = 0; j < c.Children.size (); j ++) {
				const Chunk &s = c.Children[j];
				if (s.Id == 0x48) {
					stages ++;
					for (size_t q = 0; q < s.Children.size (); q ++) {
						if (s.Children[q].Id != 0x49 && s.Children[q].Id != 0x4A) {
							why = "texture data this tool does not know";
							return false;
						}
					}
				} else if (!(s.Id == 0x39 || s.Id == 0x3A || s.Id == 0x3B || s.Id == 0x3C || s.Id == 0x3E)) {
					why = "material data this tool does not know";
					return false;
				}
			}
			if (stages > 1) {
				why = "uses both texture stages already";
				return false;
			}
		}
	}
	if (shaders == NULL || first_pass == NULL || amb.empty () || first_pass->Find (0x39) == NULL || first_pass->Find (0x48) == NULL) {
		why = "no texture or material";
		return false;
	}
	bool lit = false;
	for (size_t s = 0; s + 16 <= shaders->Data.size (); s += 16) {
		lit = lit || shaders->Data[s + 5] != 0;
	}
	if (!lit) {
		why = "its shader takes no light";
		return false;
	}

	Mat world = model.Mesh_World (top);
	mesh.P.resize (nv);
	mesh.N.resize (nv);
	mesh.Ambient.resize (nv);
	mesh.Diffuse.resize (nv);
	mesh.Emissive.resize (nv);
	mesh.Min = Vec3 (1e30, 1e30, 1e30);
	mesh.Max = Vec3 (-1e30, -1e30, -1e30);
	const Chunk *ids = first_pass->Find (0x39);
	for (u32 v = 0; v < nv; v ++) {
		Vec3 p = world.Point (Vec3 (F32 (pos->Data, v * 12), F32 (pos->Data, v * 12 + 4), F32 (pos->Data, v * 12 + 8)));
		mesh.P[v] = p;
		mesh.N[v] = world.Direction (Vec3 (F32 (norm->Data, v * 12), F32 (norm->Data, v * 12 + 4), F32 (norm->Data, v * 12 + 8))).Normalized ();
		mesh.Min = Vec3 (std::min (mesh.Min.X, p.X), std::min (mesh.Min.Y, p.Y), std::min (mesh.Min.Z, p.Z));
		mesh.Max = Vec3 (std::max (mesh.Max.X, p.X), std::max (mesh.Max.Y, p.Y), std::max (mesh.Max.Z, p.Z));
		u32 id = U32 (ids->Data, ids->Data.size () == nv * 4 ? v * 4 : 0);
		id = std::min (id, (u32)amb.size () - 1);
		mesh.Emissive[v] = emi[id];
		if (colours != NULL) {
			mesh.Ambient[v] = mesh.Diffuse[v] = Vec3 (colours->Data[v * 4], colours->Data[v * 4 + 1], colours->Data[v * 4 + 2]) * (1.0 / 255);
		} else {
			mesh.Ambient[v] = amb[id];
			mesh.Diffuse[v] = dif[id];
		}
	}
	mesh.Tri.resize (nt * 3);
	for (u32 f = 0; f < nt; f ++) {
		for (int k = 0; k < 3; k ++) {
			u32 v = U32 (tris->Data, f * 32 + k * 4);
			if (v >= nv) {
				why = "odd geometry";
				return false;
			}
			mesh.Tri[f * 3 + k] = v;
		}
	}
	mesh.FaceChart.assign (nt, -1);
	return true;
}

struct EdgeKey
{
	Vec3 A, B;
	static bool Less (const Vec3 &a, const Vec3 &b)		{ return a.X != b.X ? a.X < b.X : (a.Y != b.Y ? a.Y < b.Y : a.Z < b.Z); }
	bool operator < (const EdgeKey &o) const				{ return Less (A, o.A) || (!Less (o.A, A) && Less (B, o.B)); }
};

Vec3
Snap (const Vec3 &p)
{
	const double STEP = 0.002;
	return Vec3 (::floor (p.X / STEP + 0.5), ::floor (p.Y / STEP + 0.5), ::floor (p.Z / STEP + 0.5));
}

double
Cross_2D (double ax, double ay, double bx, double by, double cx, double cy)
{
	return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
}

void
Side_Axes (const Vec3 &n, Vec3 &a, Vec3 &b)
{
	a = Cross (::fabs (n.Z) > 0.9 ? Vec3 (1, 0, 0) : Vec3 (0, 0, 1), n).Normalized ();
	b = Cross (n, a);
}

void
Face_Texels (const LitMeshStruct &mesh, const ChartStruct &chart, u32 face, double x[3], double y[3])
{
	for (int k = 0; k < 3; k ++) {
		Vec3 d = mesh.P[mesh.Tri[face * 3 + k]] - chart.Origin;
		x[k] = Dot (d, chart.U) * chart.Scale + PAD;
		y[k] = Dot (d, chart.V) * chart.Scale + PAD;
	}
}

void
Fit_Chart (const LitMeshStruct &mesh, ChartStruct &chart, const Vec3 &normal, const OptionsStruct &options)
{
	Vec3 u0, v0;
	Side_Axes (normal, u0, v0);
	double best = 1e30;
	double low_u = 0, low_v = 0, size_u = 0, size_v = 0;
	for (int step = 0; step < 18; step ++) {
		double angle = step * PI2 / 72;
		Vec3 u = u0 * ::cos (angle) + v0 * ::sin (angle);
		Vec3 v = v0 * ::cos (angle) - u0 * ::sin (angle);
		double mn[2] = { 1e30, 1e30 }, mx[2] = { -1e30, -1e30 };
		for (size_t f = 0; f < chart.Faces.size (); f ++) {
			for (int k = 0; k < 3; k ++) {
				const Vec3 &p = mesh.P[mesh.Tri[chart.Faces[f] * 3 + k]];
				double a = Dot (p, u), b = Dot (p, v);
				mn[0] = std::min (mn[0], a); mx[0] = std::max (mx[0], a);
				mn[1] = std::min (mn[1], b); mx[1] = std::max (mx[1], b);
			}
		}
		double area = (mx[0] - mn[0] + options.Texel) * (mx[1] - mn[1] + options.Texel);
		if (area < best * 0.98) {
			best = area;
			chart.U = u;
			chart.V = v;
			low_u = mn[0]; low_v = mn[1];
			size_u = mx[0] - mn[0]; size_v = mx[1] - mn[1];
		}
	}
	chart.Origin = chart.U * low_u + chart.V * low_v;
	chart.Scale = 1.0 / options.Texel;
	double room = options.Page - PAD * 2 - 2;
	double longest = std::max (size_u, size_v) * chart.Scale;
	if (longest > room) {
		chart.Scale *= room / longest;
	}
	chart.W = (int)::ceil (size_u * chart.Scale) + 1 + PAD * 2;
	chart.H = (int)::ceil (size_v * chart.Scale) + 1 + PAD * 2;
}

void
Cut_Mesh (LitMeshStruct &mesh, int mesh_index, const OptionsStruct &options, std::vector<ChartStruct> &charts)
{
	u32 nt = (u32)mesh.Tri.size () / 3;
	std::vector<Vec3> normal (nt);
	std::vector<std::pair<double, u32> > order (nt);
	std::map<EdgeKey, std::vector<u32> > edges;
	for (u32 f = 0; f < nt; f ++) {
		const Vec3 &a = mesh.P[mesh.Tri[f * 3]], &b = mesh.P[mesh.Tri[f * 3 + 1]], &c = mesh.P[mesh.Tri[f * 3 + 2]];
		Vec3 n = Cross (b - a, c - a);
		double length = n.Length ();
		normal[f] = length > 1e-12 ? n * (1 / length) : mesh.N[mesh.Tri[f * 3]];
		order[f] = std::make_pair (-length, f);
		for (int k = 0; k < 3; k ++) {
			EdgeKey key;
			key.A = Snap (mesh.P[mesh.Tri[f * 3 + k]]);
			key.B = Snap (mesh.P[mesh.Tri[f * 3 + (k + 1) % 3]]);
			if (EdgeKey::Less (key.B, key.A)) {
				std::swap (key.A, key.B);
			}
			edges[key].push_back (f);
		}
	}
	std::sort (order.begin (), order.end ());
	std::vector<std::vector<u32> > beside (nt);
	for (std::map<EdgeKey, std::vector<u32> >::iterator it = edges.begin (); it != edges.end (); ++ it) {
		for (size_t i = 0; i < it->second.size (); i ++) {
			for (size_t j = 0; j < it->second.size (); j ++) {
				if (i != j) {
					beside[it->second[i]].push_back (it->second[j]);
				}
			}
		}
	}

	double limit = ::cos (options.Angle * PI2 / 360);
	double room = (options.Page - PAD * 2 - 2) * options.Texel;
	bool again = true;
	while (again) {
		again = false;
		for (u32 seed_index = 0; seed_index < nt; seed_index ++) {
			u32 seed = order[seed_index].second;
			if (mesh.FaceChart[seed] >= 0) {
				continue;
			}
			ChartStruct chart;
			chart.Mesh = mesh_index;
			int number = (int)charts.size ();
			Vec3 n = normal[seed];
			Vec3 u, v;
			Side_Axes (n, u, v);
			double mn[2] = { 1e30, 1e30 }, mx[2] = { -1e30, -1e30 };
			std::vector<u32> queue (1, seed);
			mesh.FaceChart[seed] = number;
			for (size_t at = 0; at < queue.size (); at ++) {
				u32 f = queue[at];
				chart.Faces.push_back (f);
				for (int k = 0; k < 3; k ++) {
					const Vec3 &p = mesh.P[mesh.Tri[f * 3 + k]];
					mn[0] = std::min (mn[0], Dot (p, u)); mx[0] = std::max (mx[0], Dot (p, u));
					mn[1] = std::min (mn[1], Dot (p, v)); mx[1] = std::max (mx[1], Dot (p, v));
				}
				for (size_t j = 0; j < beside[f].size (); j ++) {
					u32 g = beside[f][j];
					if (mesh.FaceChart[g] >= 0 || Dot (normal[g], n) < limit) {
						continue;
					}
					double low[2] = { mn[0], mn[1] }, high[2] = { mx[0], mx[1] };
					for (int k = 0; k < 3; k ++) {
						const Vec3 &p = mesh.P[mesh.Tri[g * 3 + k]];
						low[0] = std::min (low[0], Dot (p, u)); high[0] = std::max (high[0], Dot (p, u));
						low[1] = std::min (low[1], Dot (p, v)); high[1] = std::max (high[1], Dot (p, v));
					}
					if (std::max (high[0] - low[0], high[1] - low[1]) > room) {
						continue;
					}
					mn[0] = low[0]; mn[1] = low[1]; mx[0] = high[0]; mx[1] = high[1];
					mesh.FaceChart[g] = number;
					queue.push_back (g);
				}
			}
			Fit_Chart (mesh, chart, n, options);

			std::vector<u8> taken ((size_t)chart.W * chart.H, 0);
			std::vector<u32> keep;
			for (size_t i = 0; i < chart.Faces.size (); i ++) {
				u32 f = chart.Faces[i];
				double x[3], y[3];
				Face_Texels (mesh, chart, f, x, y);
				double area = Cross_2D (x[0], y[0], x[1], y[1], x[2], y[2]);
				double sign = area < 0 ? -1 : 1;
				double e = 1e-6 * ::fabs (area);
				int x0 = std::max (0, (int)std::min (x[0], std::min (x[1], x[2]))), x1 = std::min (chart.W - 1, (int)std::max (x[0], std::max (x[1], x[2])));
				int y0 = std::max (0, (int)std::min (y[0], std::min (y[1], y[2]))), y1 = std::min (chart.H - 1, (int)std::max (y[0], std::max (y[1], y[2])));
				std::vector<size_t> mine;
				bool clash = false;
				for (int ty = y0; ty <= y1 && !clash; ty ++) {
					for (int tx = x0; tx <= x1; tx ++) {
						double px = tx + 0.5, py = ty + 0.5;
						if (Cross_2D (x[1], y[1], x[2], y[2], px, py) * sign > e &&
							 Cross_2D (x[2], y[2], x[0], y[0], px, py) * sign > e &&
							 Cross_2D (x[0], y[0], x[1], y[1], px, py) * sign > e)
						{
							size_t at = (size_t)ty * chart.W + tx;
							if (taken[at]) {
								clash = true;
								break;
							}
							mine.push_back (at);
						}
					}
				}
				if (clash && i > 0) {
					mesh.FaceChart[f] = -1;
					again = true;
					continue;
				}
				keep.push_back (f);
				for (size_t j = 0; j < mine.size (); j ++) {
					taken[mine[j]] = 1;
				}
			}
			if (keep.size () != chart.Faces.size ()) {
				chart.Faces = keep;
				Fit_Chart (mesh, chart, n, options);
			}
			charts.push_back (chart);
		}
	}
}

struct PageStruct
{
	std::vector<int>	Top;
	int					Misses;
};

struct TallerFirst
{
	const std::vector<ChartStruct> *Charts;
	bool operator () (int a, int b) const
	{
		const ChartStruct &x = (*Charts)[a], &y = (*Charts)[b];
		return x.Mesh != y.Mesh ? x.Mesh < y.Mesh : (x.H != y.H ? x.H > y.H : a < b);
	}
};

int
Pack (std::vector<ChartStruct> &charts, int size)
{
	std::vector<int> order (charts.size ());
	for (size_t i = 0; i < order.size (); i ++) {
		order[i] = (int)i;
	}
	TallerFirst taller;
	taller.Charts = &charts;
	std::sort (order.begin (), order.end (), taller);
	std::vector<PageStruct> pages;
	for (size_t i = 0; i < order.size (); i ++) {
		ChartStruct &chart = charts[order[i]];
		bool placed = false;
		for (size_t p = 0; !placed; p ++) {
			if (p == pages.size ()) {
				PageStruct page;
				page.Top.assign (size, 0);
				page.Misses = 0;
				pages.push_back (page);
			}
			PageStruct &page = pages[p];
			if (page.Misses > 200) {
				continue;
			}
			int best = size + 1, best_x = 0;
			for (int x = 0; x + chart.W <= size; x ++) {
				int top = 0;
				for (int k = 0; k < chart.W && top < best; k ++) {
					top = std::max (top, page.Top[x + k]);
				}
				if (top < best) {
					best = top;
					best_x = x;
				}
			}
			if (best + chart.H <= size) {
				chart.Page = (int)p;
				chart.X = best_x;
				chart.Y = best;
				for (int k = 0; k < chart.W; k ++) {
					page.Top[best_x + k] = best + chart.H;
				}
				placed = true;
			} else {
				page.Misses ++;
			}
		}
	}
	return (int)pages.size ();
}

struct RandomStruct
{
	u32 State;
	RandomStruct (u32 seed) : State ((seed + 1) * 2654435761u) { if (State == 0) State = 1; }
	double Next (void)
	{
		State ^= State << 13;
		State ^= State >> 17;
		State ^= State << 5;
		return State * (1.0 / 4294967296.0);
	}
};

struct HoleStruct
{
	float		U[3], V[3];
	int		Image;
	bool		Blended;
};

struct TreeNodeStruct
{
	float		Min[3], Max[3];
	int		First;
	int		Count;
};

struct RayTriStruct
{
	float		A[3], E1[3], E2[3];
	int		Hole;
	bool		OneSided;
};

struct RayMeshStruct
{
	std::vector<RayTriStruct>		Tris;
	std::vector<HoleStruct>			Holes;
	std::vector<TreeNodeStruct>	Nodes;
};

struct RayObjectStruct
{
	RayMeshStruct *	Mesh;
	RenderObjClass *	Object;
	float					Back[3][4];
	float					World[3][4];
	float					Min[3], Max[3];
};

struct AlphaImageStruct
{
	int						W, H;
	std::vector<u8>		Alpha;
	bool						Clamp;
	AlphaImageStruct (void) : W (0), H (0), Clamp (false) {}
};

struct CellStruct
{
	int						Count;
	int						Mesh[4];
	u32						Face[4];
	Vec3						Weight[4];
	Vec3						Direct, DirectAmbient, Out, Next;
	CellStruct (void) : Count (0) {}
};

struct SceneStruct
{
	LightClass *	Sun;
	Vec3				Ambient;
	std::unordered_map<MeshModelClass *, RayMeshStruct>	RayMeshes;
	std::vector<RayObjectStruct>		RayObjects;
	std::vector<TreeNodeStruct>		RayNodes;
	int				HoleMeshes;
	std::vector<AlphaImageStruct>		Images;
	double			CellSize;
	std::unordered_map<unsigned long long, int>		CellIndex;
	std::vector<CellStruct>				Cells;
	SceneStruct (void) : HoleMeshes (0), Sun (NULL), CellSize (0) {}
};

Vector3	To_Engine (const Vec3 &v)			{ return Vector3 ((float)v.X, (float)v.Y, (float)v.Z); }
Vec3		From_Engine (const Vector3 &v)	{ return Vec3 (v.X, v.Y, v.Z); }

bool
Is_Hole (const SceneStruct &scene, const HoleStruct &hole, double b, double g, const Vec3 &p)
{
	const AlphaImageStruct &image = scene.Images[hole.Image];
	double u = hole.U[0] + (hole.U[1] - hole.U[0]) * b + (hole.U[2] - hole.U[0]) * g;
	double v = hole.V[0] + (hole.V[1] - hole.V[0]) * b + (hole.V[2] - hole.V[0]) * g;
	if (image.Clamp) {
		u = std::max (0.0, std::min (0.9999, u));
		v = std::max (0.0, std::min (0.9999, v));
	} else {
		u -= ::floor (u);
		v -= ::floor (v);
	}
	int x = std::max (0, std::min (image.W - 1, (int)(u * image.W))), y = std::max (0, std::min (image.H - 1, (int)(v * image.H)));
	int needed = 96;
	if (hole.Blended) {
		double grain = ::sin (p.X * 127.1 + p.Y * 311.7 + p.Z * 74.7) * 43758.5453;
		needed = 1 + (int)((grain - ::floor (grain)) * 254);
	}
	return image.Alpha[(size_t)y * image.W + x] < needed;
}

struct ItemBoxStruct
{
	float Min[3], Max[3];
};

double
Half_Area (const float *low, const float *high)
{
	double x = high[0] - low[0], y = high[1] - low[1], z = high[2] - low[2];
	return x < 0 ? 0 : x * y + y * z + z * x;
}

void
Grow (float *low, float *high, const ItemBoxStruct &box)
{
	for (int k = 0; k < 3; k ++) {
		low[k] = std::min (low[k], box.Min[k]);
		high[k] = std::max (high[k], box.Max[k]);
	}
}

void
Make_Tree (const std::vector<ItemBoxStruct> &boxes, std::vector<int> &order, std::vector<TreeNodeStruct> &nodes)
{
	const int BINS = 12;
	order.resize (boxes.size ());
	for (size_t k = 0; k < order.size (); k ++) {
		order[k] = (int)k;
	}
	nodes.clear ();
	if (boxes.empty ()) {
		return;
	}
	TreeNodeStruct root;
	root.First = 0;
	root.Count = (int)boxes.size ();
	nodes.push_back (root);
	for (size_t at = 0; at < nodes.size (); at ++) {
		TreeNodeStruct node = nodes[at];
		float low[3] = { 1e30f, 1e30f, 1e30f }, high[3] = { -1e30f, -1e30f, -1e30f };
		for (int k = 0; k < 3; k ++) {
			node.Min[k] = 1e30f;
			node.Max[k] = -1e30f;
		}
		for (int i = node.First; i < node.First + node.Count; i ++) {
			const ItemBoxStruct &box = boxes[order[i]];
			Grow (node.Min, node.Max, box);
			for (int k = 0; k < 3; k ++) {
				low[k] = std::min (low[k], box.Min[k] + box.Max[k]);
				high[k] = std::max (high[k], box.Min[k] + box.Max[k]);
			}
		}
		int axis = 0;
		for (int k = 1; k < 3; k ++) {
			if (high[k] - low[k] > high[axis] - low[axis]) {
				axis = k;
			}
		}
		if (node.Count > 2 && high[axis] - low[axis] > 1e-6f) {
			ItemBoxStruct bin[BINS];
			int count[BINS] = { 0 };
			for (int b = 0; b < BINS; b ++) {
				for (int k = 0; k < 3; k ++) {
					bin[b].Min[k] = 1e30f;
					bin[b].Max[k] = -1e30f;
				}
			}
			float scale = BINS * 0.9999f / (high[axis] - low[axis]);
			for (int i = node.First; i < node.First + node.Count; i ++) {
				const ItemBoxStruct &box = boxes[order[i]];
				int b = (int)((box.Min[axis] + box.Max[axis] - low[axis]) * scale);
				Grow (bin[b].Min, bin[b].Max, box);
				count[b] ++;
			}
			double best = 1e300;
			int cut = -1;
			for (int c = 1; c < BINS; c ++) {
				float l[2][3], h[2][3];
				int n[2] = { 0, 0 };
				for (int k = 0; k < 3; k ++) {
					l[0][k] = l[1][k] = 1e30f;
					h[0][k] = h[1][k] = -1e30f;
				}
				for (int b = 0; b < BINS; b ++) {
					int side = b < c ? 0 : 1;
					if (count[b] > 0) {
						Grow (l[side], h[side], bin[b]);
						n[side] += count[b];
					}
				}
				if (n[0] == 0 || n[1] == 0) {
					continue;
				}
				double cost = Half_Area (l[0], h[0]) * n[0] + Half_Area (l[1], h[1]) * n[1];
				if (cost < best) {
					best = cost;
					cut = c;
				}
			}
			double whole = Half_Area (node.Min, node.Max);
			if (cut > 0 && (node.Count > 8 || best + whole * 0.5 < whole * node.Count)) {
				int middle = node.First;
				for (int i = node.First; i < node.First + node.Count; i ++) {
					const ItemBoxStruct &box = boxes[order[i]];
					if ((int)((box.Min[axis] + box.Max[axis] - low[axis]) * scale) < cut) {
						std::swap (order[i], order[middle ++]);
					}
				}
				TreeNodeStruct left, right;
				left.First = node.First;
				left.Count = middle - node.First;
				right.First = middle;
				right.Count = node.First + node.Count - middle;
				node.First = (int)nodes.size ();
				node.Count = 0;
				nodes.push_back (left);
				nodes.push_back (right);
			}
		}
		for (int k = 0; k < 3; k ++) {
			float more = 1e-4f + 2e-6f * std::max (::fabsf (node.Min[k]), ::fabsf (node.Max[k]));
			node.Min[k] -= more;
			node.Max[k] += more;
		}
		nodes[at] = node;
	}
	return;
}

struct RayStruct
{
	float		P[3], D[3], Over[3];
	void Set (const float *p, const float *d)
	{
		for (int k = 0; k < 3; k ++) {
			P[k] = p[k];
			D[k] = d[k];
			Over[k] = 1.0f / (::fabsf (d[k]) > 1e-20f ? d[k] : 1e-20f);
		}
	}
};

inline float
Enter (const RayStruct &ray, const TreeNodeStruct &node, float best)
{
	float in = 0, out = best;
	for (int k = 0; k < 3; k ++) {
		float a = (node.Min[k] - ray.P[k]) * ray.Over[k], b = (node.Max[k] - ray.P[k]) * ray.Over[k];
		in = std::max (in, std::min (a, b));
		out = std::min (out, std::max (a, b));
	}
	return in <= out ? in : 1e30f;
}

struct HitStruct
{
	float		Best;
	Vec3		Normal;
	bool		Any;
	bool		Found;
	bool		Back;
};

void
Trace_Mesh (const SceneStruct &scene, const RayObjectStruct &object, const Vec3 &from, const Vec3 &way, HitStruct &hit)
{
	float p[3], d[3];
	const float (*m)[4] = object.Back;
	for (int k = 0; k < 3; k ++) {
		p[k] = (float)(m[k][0] * from.X + m[k][1] * from.Y + m[k][2] * from.Z + m[k][3]);
		d[k] = (float)(m[k][0] * way.X + m[k][1] * way.Y + m[k][2] * way.Z);
	}
	RayStruct ray;
	ray.Set (p, d);
	const RayMeshStruct &mesh = *object.Mesh;
	int stack[96], depth = 0;
	if (Enter (ray, mesh.Nodes[0], hit.Best) >= 1e30f) {
		return;
	}
	stack[depth ++] = 0;
	while (depth > 0) {
		const TreeNodeStruct &node = mesh.Nodes[stack[-- depth]];
		if (node.Count == 0) {
			float a = Enter (ray, mesh.Nodes[node.First], hit.Best), b = Enter (ray, mesh.Nodes[node.First + 1], hit.Best);
			int near_one = a <= b ? 0 : 1;
			if (std::max (a, b) < 1e30f && depth < 94) {
				stack[depth ++] = node.First + 1 - near_one;
			}
			if (std::min (a, b) < 1e30f) {
				stack[depth ++] = node.First + near_one;
			}
			continue;
		}
		for (int i = node.First; i < node.First + node.Count; i ++) {
			const RayTriStruct &tri = mesh.Tris[i];
			const float *e1 = tri.E1, *e2 = tri.E2;
			float q[3] = { d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0] };
			float det = e1[0] * q[0] + e1[1] * q[1] + e1[2] * q[2];
			if (det == 0) {
				continue;
			}
			float over = 1.0f / det;
			float s[3] = { p[0] - tri.A[0], p[1] - tri.A[1], p[2] - tri.A[2] };
			float b = (s[0] * q[0] + s[1] * q[1] + s[2] * q[2]) * over;
			if (!(b >= -1e-5f && b <= 1.00001f)) {
				continue;
			}
			float c[3] = { s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0] };
			float g = (d[0] * c[0] + d[1] * c[1] + d[2] * c[2]) * over;
			if (!(g >= -1e-5f && b + g <= 1.00001f)) {
				continue;
			}
			float at = (e2[0] * c[0] + e2[1] * c[1] + e2[2] * c[2]) * over;
			if (!(at >= 0 && at < hit.Best)) {
				continue;
			}
			if (tri.Hole >= 0 && Is_Hole (scene, mesh.Holes[tri.Hole], b, g, from + way * at)) {
				continue;
			}
			hit.Best = at;
			hit.Found = true;
			hit.Back = tri.OneSided && det < 0;
			if (hit.Any) {
				return;
			}
			double n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
			const float (*w)[4] = object.World;
			hit.Normal = Vec3 (w[0][0] * n[0] + w[0][1] * n[1] + w[0][2] * n[2], w[1][0] * n[0] + w[1][1] * n[1] + w[1][2] * n[2], w[2][0] * n[0] + w[2][1] * n[1] + w[2][2] * n[2]);
		}
	}
	return;
}

bool
Trace (const SceneStruct &scene, const Vec3 &from, const Vec3 &to, Vec3 *place, Vec3 *normal, bool *back)
{
	Vec3 way = to - from;
	if (scene.RayNodes.empty () || way.Length () < 1e-6) {
		return false;
	}
	HitStruct hit;
	hit.Best = 1;
	hit.Any = place == NULL;
	hit.Found = false;
	hit.Back = false;
	float p[3] = { (float)from.X, (float)from.Y, (float)from.Z }, d[3] = { (float)way.X, (float)way.Y, (float)way.Z };
	RayStruct ray;
	ray.Set (p, d);
	int stack[96], depth = 0;
	stack[depth ++] = 0;
	while (depth > 0) {
		const TreeNodeStruct &node = scene.RayNodes[stack[-- depth]];
		if (Enter (ray, node, hit.Best) >= 1e30f) {
			continue;
		}
		if (node.Count == 0) {
			float a = Enter (ray, scene.RayNodes[node.First], hit.Best), b = Enter (ray, scene.RayNodes[node.First + 1], hit.Best);
			int near_one = a <= b ? 0 : 1;
			if (std::max (a, b) < 1e30f && depth < 94) {
				stack[depth ++] = node.First + 1 - near_one;
			}
			if (std::min (a, b) < 1e30f) {
				stack[depth ++] = node.First + near_one;
			}
			continue;
		}
		for (int i = node.First; i < node.First + node.Count; i ++) {
			const RayObjectStruct &object = scene.RayObjects[i];
			if (object.Mesh != NULL) {
				Trace_Mesh (scene, object, from, way, hit);
			} else {
				CastResultStruct result;
				RayCollisionTestClass test (LineSegClass (To_Engine (from), To_Engine (to)), &result, COLLISION_TYPE_PROJECTILE);
				if (object.Object->Cast_Ray (test) && result.Fraction < hit.Best) {
					hit.Best = result.Fraction;
					hit.Normal = From_Engine (result.Normal);
					hit.Back = false;
					hit.Found = true;
				}
			}
			if (hit.Found && hit.Any) {
				return true;
			}
		}
	}
	if (hit.Found && place != NULL) {
		*place = from + way * hit.Best;
		*normal = hit.Normal.Normalized ();
		*back = hit.Back;
	}
	return hit.Found;
}

bool
Blocked (const SceneStruct &scene, const Vec3 &from, const Vec3 &to)
{
	return Trace (scene, from, to, NULL, NULL, NULL);
}

void
Add_Light (const SceneStruct &scene, LightClass *light, const Vec3 &p, const Vec3 &n, const Vec3 &face, const OptionsStruct &options, RandomStruct &random, Vec3 &ambient, Vec3 &diffuse)
{
	Vector3 pos = To_Engine (p);
	if (!light->Is_Within_Attenuation_Radius (pos)) {
		return;
	}
	Vector3 a, d;
	light->Compute_Lighting (pos, To_Engine (n), &a, &d);
	if (a.X + a.Y + a.Z + d.X + d.Y + d.Z <= 0) {
		return;
	}
	if (options.Shadows) {
		Vec3 to;
		Vec3 start = p + face * 0.04;
		if (light->Get_Type () == LightClass::DIRECTIONAL) {
			Vec3 dir = From_Engine (light->Get_Transform ().Get_Z_Vector ()) * -1.0;
			if (options.SunSize > 0) {
				Vec3 s, t;
				Side_Axes (dir, s, t);
				double r = ::sqrt (random.Next ()) * ::tan (options.SunSize * PI2 / 720);
				double angle = random.Next () * PI2;
				dir = (dir + s * (r * ::cos (angle)) + t * (r * ::sin (angle))).Normalized ();
			}
			to = start + dir * light->Get_Attenuation_Range ();
		} else {
			to = From_Engine (light->Get_Position ());
		}
		if (Blocked (scene, start, to)) {
			return;
		}
	}
	ambient = ambient + From_Engine (a);
	diffuse = diffuse + From_Engine (d);
}

unsigned long long
Cell_Key (const Vec3 &p, const Vec3 &n, double size)
{
	int axis = ::fabs (n.X) > ::fabs (n.Y) ? (::fabs (n.X) > ::fabs (n.Z) ? 0 : 2) : (::fabs (n.Y) > ::fabs (n.Z) ? 1 : 2);
	unsigned long long side = axis * 2 + (n[axis] < 0 ? 1 : 0);
	unsigned long long x = (unsigned long long)((long long)::floor (p.X / size) + 500000);
	unsigned long long y = (unsigned long long)((long long)::floor (p.Y / size) + 500000);
	unsigned long long z = (unsigned long long)((long long)::floor (p.Z / size) + 500000);
	return side | ((x & 0xFFFFF) << 3) | ((y & 0xFFFFF) << 23) | ((z & 0xFFFFF) << 43);
}

Vec3
Given_Back (const SceneStruct &scene, const OptionsStruct &options, const Vec3 &p, const Vec3 &n)
{
	static const double shift[4] = { 0, 0.5, -0.5, 1 };
	for (int k = 0; k < 4; k ++) {
		std::unordered_map<unsigned long long, int>::const_iterator it = scene.CellIndex.find (Cell_Key (p + n * (shift[k] * scene.CellSize), n, scene.CellSize));
		if (it != scene.CellIndex.end ()) {
			return scene.Cells[it->second].Out;
		}
	}
	return scene.Ambient * (options.Bounce * 0.5);
}

Vec3
Gather (const SceneStruct &scene, const Vec3 &p, const Vec3 &face, const OptionsStruct &options, RandomStruct &random, int *backs)
{
	if (options.SkyRays <= 0) {
		return scene.Ambient;
	}
	Vec3 s, t, sum;
	Side_Axes (face, s, t);
	double turn = random.Next (), shift = random.Next ();
	Vec3 start = p + face * 0.04;
	for (int k = 0; k < options.SkyRays; k ++) {
		double u = (k + shift) / options.SkyRays;
		double angle = PI2 * (k * 0.618033988749895 + turn);
		double r = ::sqrt (u);
		Vec3 dir = s * (r * ::cos (angle)) + t * (r * ::sin (angle)) + face * ::sqrt (std::max (0.0, 1 - u));
		Vec3 hit, normal;
		bool back = false;
		if (!Trace (scene, start, start + dir * options.SkyRange, &hit, &normal, &back)) {
			sum = sum + scene.Ambient;
		} else if (options.Bounce > 0) {
			if (back && backs != NULL) {
				(*backs) ++;
			}
			if (Dot (normal, dir) > 0) {
				normal = normal * -1.0;
			}
			sum = sum + Given_Back (scene, options, hit, normal);
		}
	}
	return sum * (1.0 / options.SkyRays);
}

Vec3
Shade (const Vec3 &ambient, const Vec3 &diffuse, const Vec3 &ma, const Vec3 &md, const Vec3 &me)
{
	double r[3];
	for (int k = 0; k < 3; k ++) {
		double a = std::max (0.0, std::min (1.0, ambient[k]));
		double d = std::max (0.0, std::min (1.0, diffuse[k]));
		r[k] = std::min (1.0, a * ma[k] + d * md[k] + me[k]);
	}
	return Vec3 (r[0], r[1], r[2]);
}

void
Light_Point (const LitMeshStruct &mesh, const SceneStruct &scene, const OptionsStruct &options, const Vec3 &p, const Vec3 &n, const Vec3 &face, RandomStruct &random, Vec3 &ambient, Vec3 &diffuse)
{
	if (scene.Sun != NULL) {
		Add_Light (scene, scene.Sun, p, n, face, options, random, ambient, diffuse);
	}
	for (size_t k = 0; k < mesh.Lights.size (); k ++) {
		Add_Light (scene, mesh.Lights[k], p, n, face, options, random, ambient, diffuse);
	}
}

struct PlaceStruct
{
	Vec3	P, N, Face, Ambient, Diffuse, Emissive;
};

void
Get_Place (const LitMeshStruct &mesh, u32 face, const Vec3 &w, PlaceStruct &place)
{
	const u32 *v = &mesh.Tri[face * 3];
	place.P = mesh.P[v[0]] * w.X + mesh.P[v[1]] * w.Y + mesh.P[v[2]] * w.Z;
	place.N = (mesh.N[v[0]] * w.X + mesh.N[v[1]] * w.Y + mesh.N[v[2]] * w.Z).Normalized ();
	place.Face = Cross (mesh.P[v[1]] - mesh.P[v[0]], mesh.P[v[2]] - mesh.P[v[0]]).Normalized ();
	if (Dot (place.Face, place.N) < 0) {
		place.Face = place.Face * -1.0;
	}
	place.Ambient = mesh.Ambient[v[0]] * w.X + mesh.Ambient[v[1]] * w.Y + mesh.Ambient[v[2]] * w.Z;
	place.Diffuse = mesh.Diffuse[v[0]] * w.X + mesh.Diffuse[v[1]] * w.Y + mesh.Diffuse[v[2]] * w.Z;
	place.Emissive = mesh.Emissive[v[0]] * w.X + mesh.Emissive[v[1]] * w.Y + mesh.Emissive[v[2]] * w.Z;
}

void
Make_Cells (const std::vector<LitMeshStruct> &meshes, const OptionsStruct &options, SceneStruct &scene)
{
	double area = 0;
	for (size_t m = 0; m < meshes.size (); m ++) {
		const LitMeshStruct &mesh = meshes[m];
		for (size_t k = 0; k + 2 < mesh.Tri.size (); k += 3) {
			area += Cross (mesh.P[mesh.Tri[k + 1]] - mesh.P[mesh.Tri[k]], mesh.P[mesh.Tri[k + 2]] - mesh.P[mesh.Tri[k]]).Length () * 0.5;
		}
	}
	scene.CellSize = std::max (std::max (1.0, std::min (4.0, options.Texel * 3)), ::sqrt (area / 200000));
	for (size_t m = 0; m < meshes.size (); m ++) {
		const LitMeshStruct &mesh = meshes[m];
		for (u32 f = 0; f < mesh.Tri.size () / 3; f ++) {
			const Vec3 &a = mesh.P[mesh.Tri[f * 3]], &b = mesh.P[mesh.Tri[f * 3 + 1]], &c = mesh.P[mesh.Tri[f * 3 + 2]];
			double side = std::max ((b - a).Length (), std::max ((c - a).Length (), (c - b).Length ()));
			int n = std::max (1, std::min (400, (int)::ceil (side / (scene.CellSize * 0.6))));
			for (int i = 0; i < n; i ++) {
				for (int j = 0; j < (n - i) * 2 - 1; j ++) {
					int k = j / 2;
					double third = (j & 1) ? 2.0 / 3 : 1.0 / 3;
					double wb = (i + third) / n, wc = (k + third) / n;
					Vec3 weight (1 - wb - wc, wb, wc);
					PlaceStruct place;
					Get_Place (mesh, f, weight, place);
					if (place.Face.Length () < 0.5) {
						continue;
					}
					std::pair<std::unordered_map<unsigned long long, int>::iterator, bool> added =
						scene.CellIndex.insert (std::make_pair (Cell_Key (place.P, place.Face, scene.CellSize), (int)scene.Cells.size ()));
					if (added.second) {
						scene.Cells.push_back (CellStruct ());
					}
					CellStruct &cell = scene.Cells[added.first->second];
					if (cell.Count < 4) {
						cell.Mesh[cell.Count] = (int)m;
						cell.Face[cell.Count] = f;
						cell.Weight[cell.Count] = weight;
						cell.Count ++;
					}
				}
			}
		}
	}
}

void
Light_Cell (const std::vector<LitMeshStruct> &meshes, const OptionsStruct &options, const SceneStruct &scene, CellStruct &cell, u32 seed)
{
	RandomStruct random (seed);
	Vec3 out, ambient, diffuse;
	for (int k = 0; k < cell.Count; k ++) {
		PlaceStruct place;
		Get_Place (meshes[cell.Mesh[k]], cell.Face[k], cell.Weight[k], place);
		Light_Point (meshes[cell.Mesh[k]], scene, options, place.P, place.N, place.Face, random, ambient, diffuse);
	}
	cell.DirectAmbient = ambient * (1.0 / cell.Count);
	cell.Direct = diffuse * (1.0 / cell.Count);
	cell.Out = Vec3 ();
}

void
Bounce_Cell (const std::vector<LitMeshStruct> &meshes, const OptionsStruct &options, const SceneStruct &scene, CellStruct &cell, u32 seed)
{
	RandomStruct random (seed);
	Vec3 round;
	PlaceStruct place;
	int places = std::min (cell.Count, 2);
	for (int k = 0; k < places; k ++) {
		Get_Place (meshes[cell.Mesh[k]], cell.Face[k], cell.Weight[k], place);
		round = round + Gather (scene, place.P, place.Face, options, random, NULL) * (1.0 / places);
	}
	cell.Next = Shade (cell.DirectAmbient + round, cell.Direct, place.Ambient, place.Diffuse, place.Emissive) * options.Bounce;
}

int
Load_Alpha (TextureClass *texture, SceneStruct &scene)
{
	if (!texture->Is_Initialized ()) {
		TextureLoader::Request_Foreground_Loading (texture);
	}
	if (texture->Peek_DX8_Texture () == NULL) {
		return -1;
	}
	IDirect3DSurface8 *from = NULL, *to = NULL;
	AlphaImageStruct image;
	D3DSURFACE_DESC desc;
	bool holes = false;
	if (SUCCEEDED (texture->Peek_DX8_Texture ()->GetSurfaceLevel (0, &from)) && SUCCEEDED (from->GetDesc (&desc))) {
		image.W = std::min (256, (int)desc.Width);
		image.H = std::min (256, (int)desc.Height);
		D3DLOCKED_RECT lock;
		if (SUCCEEDED (DX8Wrapper::_Get_D3D_Device8 ()->CreateImageSurface (image.W, image.H, D3DFMT_A8R8G8B8, &to)) &&
			 SUCCEEDED (::D3DXLoadSurfaceFromSurface (to, NULL, NULL, from, NULL, NULL, D3DX_FILTER_TRIANGLE, 0)) &&
			 SUCCEEDED (to->LockRect (&lock, NULL, D3DLOCK_READONLY)))
		{
			image.Alpha.resize ((size_t)image.W * image.H);
			for (int y = 0; y < image.H; y ++) {
				for (int x = 0; x < image.W; x ++) {
					u8 alpha = ((const u8 *)lock.pBits)[y * lock.Pitch + x * 4 + 3];
					image.Alpha[(size_t)y * image.W + x] = alpha;
					holes = holes || alpha < 240;
				}
			}
			to->UnlockRect ();
		}
	}
	if (to != NULL) {
		to->Release ();
	}
	if (from != NULL) {
		from->Release ();
	}
	if (!holes) {
		return -1;
	}
	image.Clamp = texture->Get_U_Addr_Mode () == TextureClass::TEXTURE_ADDRESS_CLAMP;
	scene.Images.push_back (image);
	return (int)scene.Images.size () - 1;
}

void
Read_Ray_Mesh (MeshModelClass *model, bool leaves, SceneStruct &scene, std::map<TextureClass *, int> &images, RayMeshStruct &mesh)
{
	const Vector2 *uv = NULL;
	int pass = 0, stage = 0;
	for (int k = 0; k < model->Get_Pass_Count () * 2 && uv == NULL && leaves; k ++) {
		TextureClass *texture = model->Peek_Texture (0, k / 2, k & 1);
		if (texture != NULL && ::strchr (texture->Get_Texture_Name ().Peek_Buffer (), '+') == NULL) {
			pass = k / 2;
			stage = k & 1;
			uv = model->Get_UV_Array (pass, stage);
		}
	}
	const TriIndex *polys = model->Get_Polygon_Array ();
	const Vector3 *points = model->Get_Vertex_Array ();
	std::vector<RayTriStruct> tris;
	std::vector<ItemBoxStruct> boxes;
	for (int k = 0; k < (int)model->Get_Polygon_Count (); k ++) {
		RayTriStruct tri;
		ItemBoxStruct box;
		tri.Hole = -1;
		tri.OneSided = !model->Get_Flag (MeshModelClass::TWO_SIDED) && model->Get_Shader (k, 0).Get_Cull_Mode () != ShaderClass::CULL_MODE_DISABLE;
		const Vector3 &a = points[polys[k][0]], &b = points[polys[k][1]], &c = points[polys[k][2]];
		for (int axis = 0; axis < 3; axis ++) {
			tri.A[axis] = a[axis];
			tri.E1[axis] = b[axis] - a[axis];
			tri.E2[axis] = c[axis] - a[axis];
			box.Min[axis] = std::min (a[axis], std::min (b[axis], c[axis]));
			box.Max[axis] = std::max (a[axis], std::max (b[axis], c[axis]));
		}
		if (uv != NULL) {
			ShaderClass shader = model->Get_Shader (k, pass);
			TextureClass *texture = model->Peek_Texture (k, pass, stage);
			if (texture != NULL && (shader.Get_Alpha_Test () != ShaderClass::ALPHATEST_DISABLE || shader.Get_Dst_Blend_Func () == ShaderClass::DSTBLEND_ONE_MINUS_SRC_ALPHA)) {
				std::map<TextureClass *, int>::iterator it = images.find (texture);
				if (it == images.end ()) {
					it = images.insert (std::make_pair (texture, Load_Alpha (texture, scene))).first;
				}
				if (it->second >= 0) {
					HoleStruct hole;
					hole.Image = it->second;
					hole.Blended = shader.Get_Alpha_Test () == ShaderClass::ALPHATEST_DISABLE;
					for (int corner = 0; corner < 3; corner ++) {
						hole.U[corner] = uv[polys[k][corner]].X;
						hole.V[corner] = uv[polys[k][corner]].Y;
					}
					tri.Hole = (int)mesh.Holes.size ();
					tri.OneSided = false;
					mesh.Holes.push_back (hole);
				}
			}
		}
		tris.push_back (tri);
		boxes.push_back (box);
	}
	std::vector<int> order;
	Make_Tree (boxes, order, mesh.Nodes);
	mesh.Tris.reserve (order.size ());
	for (size_t k = 0; k < order.size (); k ++) {
		mesh.Tris.push_back (tris[order[k]]);
	}
	return;
}

void
Add_Ray_Object (RenderObjClass *object, bool leaves, SceneStruct &scene, std::map<TextureClass *, int> &images)
{
	if (object == NULL) {
		return;
	}
	if (object->Class_ID () == RenderObjClass::CLASSID_HLOD) {
		HLodClass *lod = (HLodClass *)object;
		int top = lod->Get_Lod_Count () - 1;
		for (int k = 0; top >= 0 && k < lod->Get_Lod_Model_Count (top); k ++) {
			RenderObjClass *part = lod->Get_Lod_Model (top, k);
			if (part != NULL) {
				Add_Ray_Object (part, leaves, scene, images);
				part->Release_Ref ();
			}
		}
		for (int k = 0; k < lod->Get_Additional_Model_Count (); k ++) {
			Add_Ray_Object (lod->Peek_Additional_Model (k), leaves, scene, images);
		}
		return;
	}
	RayObjectStruct entry;
	::memset (&entry, 0, sizeof (entry));
	entry.Object = object;
	if (object->Class_ID () == RenderObjClass::CLASSID_MESH) {
		MeshModelClass *model = ((MeshClass *)object)->Peek_Model ();
		if (model == NULL || model->Get_Polygon_Count () == 0 || (object->Get_Collision_Type () & COLLISION_TYPE_PROJECTILE) == 0 || object->Is_Animation_Hidden ()) {
			return;
		}
		if (!model->Get_Flag (MeshModelClass::ALIGNED) && !model->Get_Flag (MeshModelClass::ORIENTED)) {
			std::unordered_map<MeshModelClass *, RayMeshStruct>::iterator it = scene.RayMeshes.find (model);
			if (it == scene.RayMeshes.end ()) {
				it = scene.RayMeshes.insert (std::make_pair (model, RayMeshStruct ())).first;
				Read_Ray_Mesh (model, leaves && !model->Get_Flag (MeshModelClass::SKIN), scene, images, it->second);
			}
			entry.Mesh = &it->second;
			scene.HoleMeshes += entry.Mesh->Holes.empty () ? 0 : 1;
			Matrix3D world = object->Get_Transform (), back;
			world.Get_Orthogonal_Inverse (back);
			for (int row = 0; row < 3; row ++) {
				for (int column = 0; column < 4; column ++) {
					entry.World[row][column] = world[row][column];
					entry.Back[row][column] = back[row][column];
				}
			}
		}
	}
	AABoxClass box = object->Get_Bounding_Box ();
	for (int k = 0; k < 3; k ++) {
		entry.Min[k] = box.Center[k] - box.Extent[k];
		entry.Max[k] = box.Center[k] + box.Extent[k];
	}
	if (entry.Mesh != NULL) {
		const TreeNodeStruct &root = entry.Mesh->Nodes[0];
		for (int k = 0; k < 3; k ++) {
			entry.Min[k] = entry.Max[k] = entry.World[k][3];
			for (int axis = 0; axis < 3; axis ++) {
				float a = entry.World[k][axis] * root.Min[axis], b = entry.World[k][axis] * root.Max[axis];
				entry.Min[k] += std::min (a, b);
				entry.Max[k] += std::max (a, b);
			}
		}
	}
	scene.RayObjects.push_back (entry);
	return;
}

void
Make_Ray_Scene (PhysicsSceneClass *physics, bool leaves, SceneStruct &scene)
{
	std::map<TextureClass *, int> images;
	RefPhysListIterator it = physics->Get_Static_Object_Iterator ();
	for (it.First (); !it.Is_Done (); it.Next ()) {
		PhysClass *object = it.Peek_Obj ();
		if (physics->Do_Groups_Collide (object->Get_Collision_Group (), 0) && !object->Is_Ignore_Me ()) {
			Add_Ray_Object (object->Peek_Model (), leaves, scene, images);
		}
	}
	std::vector<ItemBoxStruct> boxes (scene.RayObjects.size ());
	for (size_t k = 0; k < boxes.size (); k ++) {
		for (int axis = 0; axis < 3; axis ++) {
			boxes[k].Min[axis] = scene.RayObjects[k].Min[axis];
			boxes[k].Max[axis] = scene.RayObjects[k].Max[axis];
		}
	}
	std::vector<int> order;
	Make_Tree (boxes, order, scene.RayNodes);
	std::vector<RayObjectStruct> sorted;
	sorted.reserve (order.size ());
	for (size_t k = 0; k < order.size (); k ++) {
		sorted.push_back (scene.RayObjects[order[k]]);
	}
	scene.RayObjects.swap (sorted);
	return;
}

struct SampleStruct
{
	u32		Face;
	double	A, B, C;
};

void
Light_Chart (const LitMeshStruct &mesh, ChartStruct &chart, const SceneStruct &scene, const OptionsStruct &options, u32 seed)
{
	RandomStruct random (seed);
	int s = options.Samples;
	size_t count = (size_t)chart.W * chart.H;
	std::vector<std::vector<SampleStruct> > samples (count);
	for (size_t i = 0; i < chart.Faces.size (); i ++) {
		u32 f = chart.Faces[i];
		double x[3], y[3];
		Face_Texels (mesh, chart, f, x, y);
		double area = Cross_2D (x[0], y[0], x[1], y[1], x[2], y[2]);
		bool any = false;
		if (::fabs (area) > 1e-9) {
			int x0 = std::max (0, (int)(std::min (x[0], std::min (x[1], x[2])) * s)), x1 = std::min (chart.W * s - 1, (int)(std::max (x[0], std::max (x[1], x[2])) * s));
			int y0 = std::max (0, (int)(std::min (y[0], std::min (y[1], y[2])) * s)), y1 = std::min (chart.H * s - 1, (int)(std::max (y[0], std::max (y[1], y[2])) * s));
			for (int ty = y0; ty <= y1; ty ++) {
				for (int tx = x0; tx <= x1; tx ++) {
					double px = (tx + 0.5) / s, py = (ty + 0.5) / s;
					SampleStruct sample;
					sample.Face = f;
					sample.A = Cross_2D (x[1], y[1], x[2], y[2], px, py) / area;
					sample.B = Cross_2D (x[2], y[2], x[0], y[0], px, py) / area;
					sample.C = 1 - sample.A - sample.B;
					if (sample.A >= 0 && sample.B >= 0 && sample.C >= 0) {
						samples[(size_t)(ty / s) * chart.W + tx / s].push_back (sample);
						any = true;
					}
				}
			}
		}
		if (!any) {
			SampleStruct sample = { f, 1.0 / 3, 1.0 / 3, 1.0 / 3 };
			int tx = std::max (0, std::min (chart.W - 1, (int)((x[0] + x[1] + x[2]) / 3)));
			int ty = std::max (0, std::min (chart.H - 1, (int)((y[0] + y[1] + y[2]) / 3)));
			samples[(size_t)ty * chart.W + tx].push_back (sample);
		}
	}

	chart.Light.assign (count, LightStruct ());
	chart.Covered.assign (count, 0);

	std::vector<Vec3> round (count), facing (count);
	std::vector<u8> buried (count, 0);
	for (size_t t = 0; t < count; t ++) {
		if (!samples[t].empty ()) {
			const SampleStruct &sample = samples[t][samples[t].size () / 2];
			PlaceStruct place;
			Get_Place (mesh, sample.Face, Vec3 (sample.A, sample.B, sample.C), place);
			int backs = 0;
			round[t] = Gather (scene, place.P, place.Face, options, random, &backs);
			buried[t] = backs * 2 > options.SkyRays;
			facing[t] = place.Face;
			chart.Covered[t] = 1;
		}
	}
	for (int y = 0; y < chart.H; y ++) {
		for (int x = 0; x < chart.W; x ++) {
			size_t t = (size_t)y * chart.W + x;
			if (!chart.Covered[t]) {
				continue;
			}
			Vec3 ambient_round;
			double weight = 0;
			for (int dy = -2; dy <= 2; dy ++) {
				for (int dx = -2; dx <= 2; dx ++) {
					int nx = x + dx, ny = y + dy;
					if (nx < 0 || ny < 0 || nx >= chart.W || ny >= chart.H) {
						continue;
					}
					size_t other = (size_t)ny * chart.W + nx;
					if (chart.Covered[other] && buried[other] == buried[t] && Dot (facing[other], facing[t]) > 0.85) {
						ambient_round = ambient_round + round[other];
						weight ++;
					}
				}
			}
			ambient_round = weight > 0 ? ambient_round * (1.0 / weight) : round[t];

			const std::vector<SampleStruct> &list = samples[t];
			Vec3 sum;
			for (size_t k = 0; k < list.size (); k ++) {
				PlaceStruct place;
				Get_Place (mesh, list[k].Face, Vec3 (list[k].A, list[k].B, list[k].C), place);
				Vec3 ambient = ambient_round, diffuse;
				Light_Point (mesh, scene, options, place.P, place.N, place.Face, random, ambient, diffuse);
				sum = sum + Shade (ambient, diffuse, place.Ambient, place.Diffuse, place.Emissive);
			}
			chart.Light[t] = sum * (1.0 / list.size ());
		}
	}

	std::vector<LightStruct> own = chart.Light;
	for (size_t t = 0; t < count; t ++) {
		if (buried[t]) {
			chart.Covered[t] = 0;
			chart.Light[t] = LightStruct ();
		}
	}

	for (int pass = 0; pass < 6; pass ++) {
		std::vector<u8> before = chart.Covered;
		for (int y = 0; y < chart.H; y ++) {
			for (int x = 0; x < chart.W; x ++) {
				size_t at = (size_t)y * chart.W + x;
				if (before[at]) {
					continue;
				}
				Vec3 sum;
				int found = 0;
				for (int dy = -1; dy <= 1; dy ++) {
					for (int dx = -1; dx <= 1; dx ++) {
						int nx = x + dx, ny = y + dy;
						if (nx >= 0 && ny >= 0 && nx < chart.W && ny < chart.H && before[(size_t)ny * chart.W + nx]) {
							sum = sum + chart.Light[(size_t)ny * chart.W + nx];
							found ++;
						}
					}
				}
				if (found > 0) {
					chart.Light[at] = sum * (1.0 / found);
					chart.Covered[at] = 1;
				}
			}
		}
	}
	for (size_t t = 0; t < count; t ++) {
		if (buried[t] && !chart.Covered[t]) {
			chart.Light[t] = own[t];
			chart.Covered[t] = 1;
		}
	}
}

bool
Write_Tga (const std::string &path, const std::vector<u8> &rgb, int size)
{
	std::vector<u8> out (18, 0);
	out[2] = 2;
	out[12] = out[14] = (u8)(size & 255);
	out[13] = out[15] = (u8)(size >> 8);
	out[16] = 24;
	out.reserve (18 + rgb.size ());
	for (int y = size - 1; y >= 0; y --) {
		for (int x = 0; x < size; x ++) {
			const u8 *p = &rgb[((size_t)y * size + x) * 3];
			out.push_back (p[2]);
			out.push_back (p[1]);
			out.push_back (p[0]);
		}
	}
	FILE *file = ::fopen (path.c_str (), "wb");
	if (file == NULL) {
		return false;
	}
	bool ok = ::fwrite (&out[0], 1, out.size (), file) == out.size ();
	return ::fclose (file) == 0 && ok;
}

Chunk
Id_Chunk (u32 id, const std::vector<u32> &ids)
{
	bool same = true;
	for (size_t k = 1; k < ids.size (); k ++) {
		same = same && ids[k] == ids[0];
	}
	std::vector<u8> data;
	for (size_t k = 0; k < (same ? 1 : ids.size ()); k ++) {
		Put (data, ids[k]);
	}
	return Chunk (id, data);
}

Chunk
Texture_Chunk (const std::string &name)
{
	Chunk texture = Chunk::Make_Container (0x31);
	std::vector<u8> text (name.begin (), name.end ());
	text.push_back (0);
	texture.Children.push_back (Chunk (0x32, text));
	std::vector<u8> info;
	Put (info, 0x58);
	Put (info, 1);
	Put (info, 0);
	texture.Children.push_back (Chunk (0x33, info));
	return texture;
}

Chunk *
Find_In (std::vector<Chunk> &list, u32 id)
{
	for (size_t k = 0; k < list.size (); k ++) {
		if (list[k].Id == id) {
			return &list[k];
		}
	}
	return NULL;
}

void
Add_Pages (std::vector<Chunk> &list, const std::vector<std::string> &names)
{
	if (Find_In (list, 0x30) == NULL) {
		size_t at = 0;
		while (at < list.size () && list[at].Id != 0x38) {
			at ++;
		}
		list.insert (list.begin () + at, Chunk::Make_Container (0x30));
	}
	for (size_t k = 0; k < names.size (); k ++) {
		Find_In (list, 0x30)->Children.push_back (Texture_Chunk (names[k]));
	}
}

void
Self_Lit (std::vector<Chunk> &list, bool swap_stages)
{
	Chunk *materials = Find_In (list, 0x2A);
	for (size_t k = 0; k < materials->Children.size (); k ++) {
		Chunk &material = materials->Children[k];
		Chunk *info = material.Find (0x2D);
		if (info != NULL && info->Data.size () >= 32) {
			Set (info->Data, 4, 0);
			Set (info->Data, 8, 0);
			Set (info->Data, 12, 0);
			Set (info->Data, 16, 0x00FFFFFF);
			if (swap_stages) {
				u32 a = U32 (info->Data, 0);
				a = (a & ~0x00FFFF00u) | ((a & 0x00FF0000) >> 8) | ((a & 0x0000FF00) << 8);
				Set (info->Data, 0, a);
			}
		}
		if (swap_stages) {
			for (size_t j = 0; j < material.Children.size (); j ++) {
				u32 &id = material.Children[j].Id;
				id = id == 0x2E ? 0x2F : (id == 0x2F ? 0x2E : id);
			}
		}
	}
	for (size_t k = 0; k < list.size (); k ++) {
		Chunk *colours = list[k].Id == 0x38 ? list[k].Find (0x3B) : NULL;
		for (size_t v = 0; colours != NULL && v + 4 <= colours->Data.size (); v += 4) {
			colours->Data[v] = colours->Data[v + 1] = colours->Data[v + 2] = 255;
		}
	}
}

void
Grow (Chunk &c, const std::vector<u32> &from, u32 nv, size_t each)
{
	if (c.Data.size () != nv * each) {
		return;
	}
	c.Data.resize (from.size () * each);
	for (size_t v = nv; v < from.size (); v ++) {
		::memcpy (&c.Data[v * each], &c.Data[from[v] * each], each);
	}
}

Chunk
Make_Block (u32 id, const std::vector<Chunk> &list)
{
	Chunk block = Chunk::Make_Container (id);
	block.Children = list;
	Chunk *info = block.Find (0x28);
	if (info != NULL && info->Data.size () >= 16) {
		const Chunk *textures = block.Find (0x30);
		Set (info->Data, 0, (u32)block.Count (0x38));
		Set (info->Data, 4, (u32)block.Find (0x2A)->Children.size ());
		Set (info->Data, 8, (u32)block.Find (0x29)->Data.size () / 16);
		Set (info->Data, 12, textures != NULL ? (u32)textures->Children.size () : 0);
	}
	return block;
}

void
Replace_Materials (Chunk &m, const std::vector<Chunk> &materials, u32 prelit)
{
	std::vector<Chunk> children;
	std::vector<Chunk> tree;
	for (size_t k = 0; k < m.Children.size (); k ++) {
		u32 id = m.Children[k].Id;
		if (id == 0x90) {
			tree.push_back (m.Children[k]);
		} else if (!((id >= 0x23 && id <= 0x26) || Is_Material_Chunk (id))) {
			children.push_back (m.Children[k]);
			if (id == 0x1F) {
				std::vector<u8> &header = children.back ().Data;
				Set (header, 4, (U32 (header, 4) & ~FLAG_PRELIT) | prelit);
			}
		}
	}
	children.insert (children.end (), materials.begin (), materials.end ());
	children.insert (children.end (), tree.begin (), tree.end ());
	m.Children.swap (children);
}

void
Rebuild_Mesh (Chunk &m, LitMeshStruct &mesh, const std::vector<ChartStruct> &charts, const std::vector<std::string> &pages, int page_size)
{
	Chunk *header = m.Find (0x1F);
	Chunk *tris = m.Find (0x20);
	u32 nv = (u32)mesh.P.size ();
	u32 nt = (u32)mesh.Tri.size () / 3;

	std::map<std::pair<u32, int>, u32> copies;
	std::vector<u32> from (nv);
	std::vector<int> owner (nv, -1);
	for (u32 v = 0; v < nv; v ++) {
		from[v] = v;
	}
	for (u32 f = 0; f < nt; f ++) {
		int chart = mesh.FaceChart[f];
		for (int k = 0; k < 3; k ++) {
			u32 v = mesh.Tri[f * 3 + k];
			if (owner[v] < 0) {
				owner[v] = chart;
			}
			u32 use = v;
			if (owner[v] != chart) {
				std::pair<u32, int> key (v, chart);
				std::map<std::pair<u32, int>, u32>::iterator it = copies.find (key);
				if (it == copies.end ()) {
					use = (u32)from.size ();
					from.push_back (v);
					owner.push_back (chart);
					copies[key] = use;
				} else {
					use = it->second;
				}
			}
			Set (tris->Data, f * 32 + k * 4, use);
		}
	}
	u32 count = (u32)from.size ();
	Set (header->Data, 44, count);
	for (size_t k = 0; k < m.Children.size (); k ++) {
		Chunk &c = m.Children[k];
		if (c.Id == 0x02 || c.Id == 0x03) {
			Grow (c, from, nv, 12);
		} else if (c.Id == 0x0E) {
			Grow (c, from, nv, 8);
		} else if (c.Id == 0x22) {
			Grow (c, from, nv, 4);
		}
	}
	for (size_t k = 0; k < mesh.Materials.size (); k ++) {
		Chunk &pass = mesh.Materials[k];
		if (pass.Id != 0x38) {
			continue;
		}
		for (size_t j = 0; j < pass.Children.size (); j ++) {
			Chunk &c = pass.Children[j];
			if (c.Id == 0x39 || c.Id == 0x3B || c.Id == 0x3C || c.Id == 0x3E) {
				Grow (c, from, nv, 4);
			} else if (c.Id == 0x48 && c.Find (0x4A) != NULL) {
				Grow (*c.Find (0x4A), from, nv, 8);
			}
		}
	}

	std::vector<u8> uv;
	for (u32 v = 0; v < count; v ++) {
		double x = 0, y = 0;
		if (owner[v] >= 0) {
			const ChartStruct &chart = charts[owner[v]];
			Vec3 d = mesh.P[from[v]] - chart.Origin;
			x = chart.X + Dot (d, chart.U) * chart.Scale + PAD;
			y = chart.Y + Dot (d, chart.V) * chart.Scale + PAD;
		}
		Put_F (uv, x / page_size);
		Put_F (uv, 1.0 - y / page_size);
	}
	Chunk *textures = Find_In (mesh.Materials, 0x30);
	u32 base_textures = textures != NULL ? (u32)textures->Children.size () : 0;
	std::map<int, u32> used;
	std::vector<std::string> names;
	std::vector<u32> face_page (nt);
	for (u32 f = 0; f < nt; f ++) {
		int page = charts[mesh.FaceChart[f]].Page;
		if (used.find (page) == used.end ()) {
			used[page] = base_textures + (u32)names.size ();
			names.push_back (pages[page]);
		}
		face_page[f] = used[page];
	}
	Chunk light_stage = Chunk::Make_Container (0x48);
	light_stage.Children.push_back (Id_Chunk (0x49, face_page));
	light_stage.Children.push_back (Chunk (0x4A, uv));

	const std::vector<u8> &shaders = Find_In (mesh.Materials, 0x29)->Data;
	u32 shader_count = (u32)shaders.size () / 16;
	bool blended = false, tested = false;
	const Chunk *first_ids = Find_In (mesh.Materials, 0x38)->Find (0x3A);
	for (size_t k = 0; first_ids != NULL && k + 4 <= first_ids->Data.size (); k += 4) {
		u32 s = U32 (first_ids->Data, k);
		blended = blended || (s < shader_count && shaders[s * 16 + 3] != 0);
		tested = tested || (s < shader_count && shaders[s * 16 + 12] != 0);
	}

	std::vector<Chunk> vertex = mesh.Materials;
	Self_Lit (vertex, false);
	for (size_t k = 0; k < vertex.size (); k ++) {
		if (vertex[k].Id != 0x38) {
			continue;
		}
		std::vector<u8> colour (count * 4, 255);
		Chunk *old = vertex[k].Find (0x3B);
		for (u32 v = 0; v < count; v ++) {
			const Vec3 &light = mesh.VertexLight[from[v]];
			colour[v * 4] = Byte_Of (light.X);
			colour[v * 4 + 1] = Byte_Of (light.Y);
			colour[v * 4 + 2] = Byte_Of (light.Z);
			if (old != NULL && old->Data.size () == count * 4) {
				colour[v * 4 + 3] = old->Data[v * 4 + 3];
			}
		}
		if (old != NULL) {
			old->Data = colour;
		} else {
			vertex[k].Children.push_back (Chunk (0x3B, colour));
		}
	}

	std::vector<Chunk> passes = mesh.Materials;
	Self_Lit (passes, false);
	Add_Pages (passes, names);
	{
		Chunk *materials = Find_In (passes, 0x2A);
		u32 material_count = (u32)materials->Children.size ();
		Chunk material = Chunk::Make_Container (0x2B);
		const u8 name[] = "Lightmap";
		material.Children.push_back (Chunk (0x2C, std::vector<u8> (name, name + 9)));
		std::vector<u8> info;
		Put (info, 0); Put (info, 0); Put (info, 0); Put (info, 0); Put (info, 0x00FFFFFF);
		Put_F (info, 1); Put_F (info, 1); Put_F (info, 0);
		material.Children.push_back (Chunk (0x2D, info));
		materials->Children.push_back (material);
		u8 shader[16] = { 3, 0, 0, 2, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0 };
		if (tested) {
			shader[0] = 2;
		}
		std::vector<u8> &list = Find_In (passes, 0x29)->Data;
		list.insert (list.end (), shader, shader + 16);
		Chunk pass = Chunk::Make_Container (0x38);
		pass.Children.push_back (Id_Chunk (0x39, std::vector<u32> (1, material_count)));
		pass.Children.push_back (Id_Chunk (0x3A, std::vector<u32> (1, shader_count)));
		pass.Children.push_back (light_stage);
		passes.push_back (pass);
	}

	std::vector<Chunk> multi = mesh.Materials;
	Self_Lit (multi, true);
	Add_Pages (multi, names);
	{
		std::vector<u8> &list = Find_In (multi, 0x29)->Data;
		for (size_t s = 0; s + 16 <= list.size (); s += 16) {
			list[s + 8] = 1;
			list[s + 9] = list[s + 10] = 2;
			list[s + 13] = list[s + 14] = 2;
		}
		for (size_t k = 0; k < multi.size (); k ++) {
			for (size_t j = 0; multi[k].Id == 0x38 && j < multi[k].Children.size (); j ++) {
				if (multi[k].Children[j].Id == 0x48) {
					multi[k].Children.insert (multi[k].Children.begin () + j, light_stage);
					break;
				}
			}
		}
	}

	std::vector<Chunk> blocks;
	u32 flags = PRELIT_UNLIT | PRELIT_VERTEX | PRELIT_TEXTURE;
	blocks.push_back (Make_Block (0x23, mesh.Materials));
	blocks.push_back (Make_Block (0x24, vertex));
	if (!blended) {
		blocks.push_back (Make_Block (0x25, passes));
		flags |= PRELIT_PASS;
	}
	blocks.push_back (Make_Block (0x26, multi));
	Replace_Materials (m, blocks, flags);
}

}


static bool (*ProgressCallback) (const char *stage, double fraction) = NULL;

void
Lightmap_Set_Progress (bool (*callback) (const char *stage, double fraction))
{
	ProgressCallback = callback;
}

static bool
Go_On (const char *stage, double fraction)
{
	EditorJobsClass::Progress (stage, (float)(fraction * 100));
	if (ProgressCallback != NULL && !ProgressCallback (stage, fraction)) {
		return false;
	}
	return !EditorJobsClass::Cancel_Requested ();
}


void
Lightmap_Info (const ModelClass &model, LightmapInfoStruct &info)
{
	info = LightmapInfoStruct ();
	std::vector<int> tops = model.Mesh_Indices ();
	for (size_t k = 0; k < tops.size (); k ++) {
		LitMeshStruct mesh;
		std::string why;
		const Chunk &m = model.Top[tops[k]];
		const Chunk *header = m.Find (0x1F);
		bool prelit = header != NULL && (U32 (header->Data, 4) & (PRELIT_VERTEX | PRELIT_PASS | PRELIT_TEXTURE)) != 0;
		if (Is_Backdrop (model, m)) {
			info.Unusable ++;
		} else if (prelit) {
			(m.Find (0x23) != NULL ? info.Baked : info.Other) ++;
		} else if (Read_Mesh (model, tops[k], false, mesh, why)) {
			info.Plain ++;
		} else {
			info.Unusable ++;
		}
	}
}


bool
Lightmap_Bake (ModelClass &model, const MeshParams &params, const std::string &folder, const std::string &model_name, std::string &result, std::string &error)
{
	OptionsStruct options;
	options.Texel		= params.Number ("texel", 0.5);
	options.Page		= params.Integer ("page", 512);
	options.Samples	= params.Integer ("samples", 3);
	options.SkyRays	= params.Integer ("sky", 24);
	options.SkyRange	= params.Number ("sky_range", 15);
	options.SunSize	= params.Number ("sun_size", 1.0);
	options.Shadows	= params.Bool ("shadows", true);
	options.Angle		= params.Number ("angle", 40);
	options.Bounce		= params.Number ("bounce", 0.75);
	options.Bounces	= params.Integer ("bounces", 5);
	options.Leaves		= params.Bool ("leaves", true);
	bool remove = params.Bool ("remove", false);
	bool strip = params.Bool ("strip", false);
	std::string filter = params.Get ("meshes", "*");
	std::string name = params.Get ("name", model_name.c_str ());
	if (!(options.Texel >= 0.02 && options.Texel <= 20) || options.Samples < 1 || options.Samples > 8 || options.SkyRays < 0 || options.SkyRays > 1024 ||
		 !(options.Page == 128 || options.Page == 256 || options.Page == 512 || options.Page == 1024 || options.Page == 2048))
	{
		error = "texel is 0.02 to 20 metres, page 128 to 2048, samples 1 to 8, sky 0 to 1024 rays";
		return false;
	}
	if (!(options.Bounce >= 0 && options.Bounce <= 0.95) || options.Bounces < 0 || options.Bounces > 20) {
		error = "bounce is 0 to 0.95 (the part of the light a surface gives back), bounces 0 to 20";
		return false;
	}
	std::vector<int> tops;
	if (!model.Select_Meshes (filter, tops, error)) {
		return false;
	}

	std::vector<LitMeshStruct> meshes;
	std::map<std::string, int> skipped;
	for (size_t k = 0; k < tops.size (); k ++) {
		LitMeshStruct mesh;
		std::string why;
		if (Read_Mesh (model, tops[k], strip, mesh, why)) {
			meshes.push_back (mesh);
		} else {
			skipped[why] ++;
		}
	}
	std::string skipped_json = "{";
	for (std::map<std::string, int>::iterator it = skipped.begin (); it != skipped.end (); ++ it) {
		skipped_json += (skipped_json.size () > 1 ? "," : "") + Json_Quote (it->first) + ":" + Num (it->second);
	}
	skipped_json += "}";
	if (meshes.empty ()) {
		error = "none of these meshes can take a lightmap: " + skipped_json;
		return false;
	}
	if (remove) {
		int restored = 0;
		for (size_t k = 0; k < meshes.size (); k ++) {
			Chunk &m = model.Top[meshes[k].Top];
			if (U32 (m.Find (0x1F)->Data, 4) & FLAG_PRELIT) {
				Replace_Materials (m, meshes[k].Materials, 0);
				restored ++;
			}
		}
		result = "{\"lightmaps_removed_from\":" + Num (restored) + ",\"skipped\":" + skipped_json + "}";
		return true;
	}
	if (!model.Has_Placement ()) {
		error = "the model is not placed in the level, so there is no light to bake (mesh-show places it)";
		return false;
	}

	::SHCreateDirectoryEx (NULL, folder.c_str (), NULL);
	if (::GetFileAttributes (folder.c_str ()) == INVALID_FILE_ATTRIBUTES) {
		error = "cannot make the folder for the lightmaps: " + folder;
		return false;
	}

	DWORD start = ::GetTickCount ();
	std::vector<ChartStruct> charts;
	int page_count = 0;
	double used = 0;
	const double MOST = 14e6;
	double wanted = options.Texel;
	for (int turn = 0; ; turn ++) {
		charts.clear ();
		used = 0;
		for (size_t k = 0; k < meshes.size (); k ++) {
			meshes[k].FaceChart.assign (meshes[k].Tri.size () / 3, -1);
			Cut_Mesh (meshes[k], (int)k, options, charts);
		}
		for (size_t k = 0; k < charts.size (); k ++) {
			used += (double)charts[k].W * charts[k].H;
		}
		if (used <= MOST || turn >= 12) {
			break;
		}
		options.Texel *= std::max (1.05, ::sqrt (used / MOST) * 1.02);
	}
	page_count = Pack (charts, options.Page);
	DWORD packed = ::GetTickCount ();
	if (used > MOST) {
		error = "the terrain is too big for lightmaps";
		return false;
	}

	PhysicsSceneClass *physics = PhysicsSceneClass::Get_Instance ();
	physics->Prepare_Threaded_Static_Casts ();
	SceneStruct scene;
	scene.Sun = physics->Get_Sun_Light ();
	scene.Ambient = From_Engine (physics->Get_Ambient_Light ());
	int light_count = 0;
	for (size_t k = 0; k < meshes.size (); k ++) {
		LitMeshStruct &mesh = meshes[k];
		Vec3 centre = (mesh.Min + mesh.Max) * 0.5, extent = (mesh.Max - mesh.Min) * 0.5 + Vec3 (0.1, 0.1, 0.1);
		AABoxClass box (To_Engine (centre), To_Engine (extent));
		NonRefPhysListClass list;
		physics->Collect_Lights (box, true, false, &list);
		for (NonRefPhysListIterator it (&list); !it.Is_Done (); it.Next ()) {
			LightPhysClass *light = it.Peek_Obj ()->As_LightPhysClass ();
			if (light != NULL && light->Peek_Model () != NULL && light->Peek_Model ()->Class_ID () == RenderObjClass::CLASSID_LIGHT) {
				mesh.Lights.push_back ((LightClass *)light->Peek_Model ());
				light_count ++;
			}
		}
		mesh.VertexLight.resize (mesh.P.size ());
	}

	Make_Ray_Scene (physics, options.Leaves, scene);

	double total = 0, done = 0;
	for (size_t k = 0; k < charts.size (); k ++) {
		total += (double)charts[k].W * charts[k].H;
	}
	bool bounced = options.Bounce > 0 && options.Bounces > 0 && options.SkyRays > 0;
	double cell_work = 0;
	if (bounced) {
		Make_Cells (meshes, options, scene);
		cell_work = (double)scene.Cells.size ();
		total += cell_work * (options.Bounces * 2 + 0.5);
		for (int round = 0; round <= options.Bounces; round ++) {
			const int GROUP = 4096;
			for (int first = 0; first < (int)scene.Cells.size (); first += GROUP) {
				int last = std::min (first + GROUP, (int)scene.Cells.size ());
				if (!Go_On ("bounced light", done / total)) {
					REF_PTR_RELEASE (scene.Sun);
					error = "cancelled; nothing was changed";
					return false;
				}
				WWParallel::For (first, last, [&] (int k, int) {
					if (round == 0) {
						Light_Cell (meshes, options, scene, scene.Cells[k], (u32)k * 7 + 1);
					} else {
						Bounce_Cell (meshes, options, scene, scene.Cells[k], (u32)k * 7 + 1 + round);
					}
				});
				done += (last - first) * (round == 0 ? 0.5 : 2.0);
			}
			for (size_t k = 0; k < scene.Cells.size (); k ++) {
				CellStruct &cell = scene.Cells[k];
				if (round == 0) {
					PlaceStruct place;
					Get_Place (meshes[cell.Mesh[0]], cell.Face[0], cell.Weight[0], place);
					cell.Out = Shade (cell.DirectAmbient, cell.Direct, place.Ambient, place.Diffuse, place.Emissive) * options.Bounce;
				} else {
					cell.Out = cell.Next;
				}
			}
		}
	}
	if (!bounced) {
		options.Bounce = 0;
	}

	std::vector<std::pair<int, int> > jobs;
	for (size_t k = 0; k < charts.size (); k ++) {
		jobs.push_back (std::make_pair (-charts[k].W * charts[k].H, (int)k));
	}
	std::sort (jobs.begin (), jobs.end ());
	for (int first = 0; first < (int)jobs.size (); ) {
		if (!Go_On ("lightmaps", done / total)) {
			REF_PTR_RELEASE (scene.Sun);
			error = "cancelled; nothing was changed";
			return false;
		}
		int last = first;
		double work = 0;
		while (last < (int)jobs.size () && (work < total * 0.01 || last - first < WWParallel::Get_Thread_Count ())) {
			work -= jobs[last ++].first;
		}
		WWParallel::For (first, last, [&] (int job, int) {
			ChartStruct &chart = charts[jobs[job].second];
			Light_Chart (meshes[chart.Mesh], chart, scene, options, (u32)jobs[job].second);
		});
		done += work;
		first = last;
	}
	WWParallel::For (0, (int)meshes.size (), [&] (int k, int) {
		LitMeshStruct &mesh = meshes[k];
		RandomStruct random (k + 77777);
		for (size_t v = 0; v < mesh.P.size (); v ++) {
			Vec3 p = mesh.P[v] + mesh.N[v] * 0.1;
			Vec3 ambient = Gather (scene, p, mesh.N[v], options, random, NULL), diffuse;
			Light_Point (mesh, scene, options, p, mesh.N[v], mesh.N[v], random, ambient, diffuse);
			mesh.VertexLight[v] = Shade (ambient, diffuse, mesh.Ambient[v], mesh.Diffuse[v], mesh.Emissive[v]);
		}
	});
	REF_PTR_RELEASE (scene.Sun);
	DWORD lit = ::GetTickCount ();

	std::vector<std::string> names;
	std::string textures_json = "[";
	for (int page = 0; page < page_count; page ++) {
		std::vector<u8> rgb ((size_t)options.Page * options.Page * 3, 0);
		std::vector<u8> filled ((size_t)options.Page * options.Page, 0);
		Vec3 mean;
		double mean_count = 0;
		for (size_t k = 0; k < charts.size (); k ++) {
			const ChartStruct &chart = charts[k];
			if (chart.Page != page) {
				continue;
			}
			for (int y = 0; y < chart.H; y ++) {
				for (int x = 0; x < chart.W; x ++) {
					size_t from = (size_t)y * chart.W + x;
					if (chart.Covered[from]) {
						size_t to = (size_t)(chart.Y + y) * options.Page + chart.X + x;
						rgb[to * 3] = Byte_Of (chart.Light[from].X);
						rgb[to * 3 + 1] = Byte_Of (chart.Light[from].Y);
						rgb[to * 3 + 2] = Byte_Of (chart.Light[from].Z);
						filled[to] = 1;
						mean = mean + chart.Light[from];
						mean_count ++;
					}
				}
			}
		}
		mean = mean * (1.0 / std::max (1.0, mean_count));
		for (size_t t = 0; t < filled.size (); t ++) {
			if (!filled[t]) {
				rgb[t * 3] = Byte_Of (mean.X);
				rgb[t * 3 + 1] = Byte_Of (mean.Y);
				rgb[t * 3 + 2] = Byte_Of (mean.Z);
			}
		}
		std::string file = name + "+" + Num (page) + ".tga";
		if (!Write_Tga (folder + "\\" + file, rgb, options.Page)) {
			error = "cannot write " + folder + "\\" + file;
			return false;
		}
		names.push_back (file);
		EditorTextures_Forget (file);
		TextureClass *texture = WW3DAssetManager::Get_Instance ()->Texture_Hash ().Get (StringClass (file.c_str ()));
		if (texture != NULL) {
			texture->Set_Full_Path ((folder + "\\" + file).c_str ());
			texture->Invalidate ();
		}
		textures_json += (page ? "," : "") + Json_Quote (file);
	}
	textures_json += "]";

	size_t before = 0, after = 0, faces = 0;
	int stripped = 0;
	for (size_t k = 0; k < meshes.size (); k ++) {
		before += meshes[k].P.size ();
		faces += meshes[k].Tri.size () / 3;
		stripped += meshes[k].FromVertexBlock ? 1 : 0;
		Chunk &m = model.Top[meshes[k].Top];
		Rebuild_Mesh (m, meshes[k], charts, names, options.Page);
		after += U32 (m.Find (0x1F)->Data, 44);
	}

	result = "{\"meshes\":" + Num ((double)meshes.size ()) + ",\"skipped\":" + skipped_json + ",\"triangles\":" + Num ((double)faces) +
		",\"vertices_before\":" + Num ((double)before) + ",\"vertices_after\":" + Num ((double)after) +
		",\"pieces\":" + Num ((double)charts.size ()) + ",\"pages\":" + Num (page_count) + ",\"page_size\":" + Num (options.Page) +
		",\"filled_percent\":" + Num (::floor (used * 1000 / ((double)page_count * options.Page * options.Page)) / 10) +
		",\"meshes_with_holes\":" + Num ((double)scene.HoleMeshes) + ",\"bounce_cells\":" + Num ((double)scene.Cells.size ()) +
		",\"texel\":" + Num (options.Texel) + (options.Texel > wanted ? ",\"texel_note\":\"bigger than asked for, so this large terrain fits\"" : "") +
		",\"light_links\":" + Num (light_count) + ",\"stock_lightmaps_replaced\":" + Num (stripped) +
		",\"unwrap_ms\":" + Num (packed - start) + ",\"light_ms\":" + Num (lit - packed) + ",\"write_ms\":" + Num (::GetTickCount () - lit) +
		",\"threads\":" + Num (WWParallel::Get_Thread_Count ()) + ",\"textures\":" + textures_json + "}";
	return true;
}
