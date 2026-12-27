// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "MeshEdit.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <algorithm>
#include <set>

#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

namespace MeshEdit
{

static const double PI = 3.14159265358979323846;

static std::string
Lower (const std::string &text)
{
	std::string out = text;
	for (size_t index = 0; index < out.size (); index ++) {
		out[index] = (char)::tolower ((unsigned char)out[index]);
	}
	return out;
}

static std::string
Num (double value)
{
	char buffer[64];
	if (::fabs (value - ::floor (value + 0.5)) < 1e-9 && ::fabs (value) < 1e15) {
		::sprintf (buffer, "%.0f", value);
	} else {
		::sprintf (buffer, "%.4f", value);
	}
	return buffer;
}

static std::string
Fixed_String (const std::vector<u8> &data, size_t offset, size_t size)
{
	std::string out;
	for (size_t index = offset; index < offset + size && index < data.size (); index ++) {
		if (data[index] == 0) {
			break;
		}
		out += (char)data[index];
	}
	return out;
}

static void
Set_Fixed_String (std::vector<u8> &data, size_t offset, size_t size, const std::string &text)
{
	if (data.size () < offset + size) {
		data.resize (offset + size, 0);
	}
	for (size_t index = 0; index < size; index ++) {
		data[offset + index] = (index < text.size () && index + 1 < size) ? (u8)text[index] : 0;
	}
}

static u32
Get_U32 (const std::vector<u8> &data, size_t offset)
{
	u32 value = 0;
	if (offset + 4 <= data.size ()) {
		::memcpy (&value, &data[offset], 4);
	}
	return value;
}

static void
Set_U32 (std::vector<u8> &data, size_t offset, u32 value)
{
	if (offset + 4 > data.size ()) {
		data.resize (offset + 4, 0);
	}
	::memcpy (&data[offset], &value, 4);
}

static float
Get_F32 (const std::vector<u8> &data, size_t offset)
{
	float value = 0;
	::memcpy (&value, &data[offset], 4);
	return value;
}

static void
Set_F32 (std::vector<u8> &data, size_t offset, double value)
{
	float f = (float)value;
	::memcpy (&data[offset], &f, 4);
}

static void
Append_U32 (std::vector<u8> &data, u32 value)
{
	const u8 *p = (const u8 *)&value;
	data.insert (data.end (), p, p + 4);
}

static void
Append_F32 (std::vector<u8> &data, double value)
{
	float f = (float)value;
	const u8 *p = (const u8 *)&f;
	data.insert (data.end (), p, p + 4);
}

enum
{
	FLAG_PHYS			= 0x10,
	FLAG_PROJ			= 0x20,
	FLAG_VIS				= 0x40,
	FLAG_CAM				= 0x80,
	FLAG_VEH				= 0x100,
	FLAG_COLLISION		= 0xFF0,
	FLAG_HIDDEN			= 0x1000,
	FLAG_TWO_SIDED		= 0x2000,
	FLAG_CAST_SHADOW	= 0x8000,
	FLAG_GEOMETRY		= 0x00FF0000,
	FLAG_PRELIT			= 0x0F000000
};

static const char *SurfaceNames[] =
{
	"light_metal", "heavy_metal", "water", "sand", "dirt", "mud", "grass", "wood", "concrete", "flesh",
	"rock", "snow", "ice", "default", "glass", "cloth", "tiberium_field", "foliage_permeable",
	"glass_permeable", "ice_permeable", "cloth_permeable", "electrical", "flammable", "steam",
	"electrical_permeable", "flammable_permeable", "steam_permeable", "water_permeable",
	"tiberium_water", "tiberium_water_permeable", "underwater_dirt", "underwater_tiberium_dirt"
};
static const int SurfaceCount = sizeof (SurfaceNames) / sizeof (SurfaceNames[0]);

static std::string
Surface_Name (u32 type)
{
	return type < (u32)SurfaceCount ? SurfaceNames[type] : Num (type);
}

static bool
Parse_Surface (const std::string &text, u32 &type, std::string &error)
{
	std::string name = Lower (text);
	for (size_t index = 0; index < name.size (); index ++) {
		if (name[index] == ' ' || name[index] == '-') {
			name[index] = '_';
		}
	}
	for (int index = 0; index < SurfaceCount; index ++) {
		if (name == SurfaceNames[index]) {
			type = (u32)index;
			return true;
		}
	}
	char *end = NULL;
	long value = ::strtol (name.c_str (), &end, 10);
	if (!name.empty () && end != NULL && *end == 0 && value >= 0 && value < SurfaceCount) {
		type = (u32)value;
		return true;
	}
	error = "unknown surface '" + text + "' (dirt, grass, concrete, rock, sand, wood, light_metal, heavy_metal, water, ...)";
	return false;
}

static std::string
Collision_Names (u32 attrs)
{
	std::string out;
	static const struct { u32 Bit; const char *Name; } names[] =
	{
		{ FLAG_PHYS, "phys" }, { FLAG_PROJ, "proj" }, { FLAG_VIS, "vis" }, { FLAG_CAM, "cam" }, { FLAG_VEH, "veh" }
	};
	for (int index = 0; index < 5; index ++) {
		if (attrs & names[index].Bit) {
			out += (out.empty () ? "" : ",");
			out += names[index].Name;
		}
	}
	return out;
}

static bool
Parse_Collision (const std::string &text, u32 &bits, std::string &error)
{
	bits = 0;
	std::string list = Lower (text);
	if (list == "none" || list.empty ()) {
		return true;
	}
	if (list == "all") {
		bits = FLAG_PHYS | FLAG_PROJ | FLAG_VIS | FLAG_CAM | FLAG_VEH;
		return true;
	}
	size_t pos = 0;
	while (pos <= list.size ()) {
		size_t comma = list.find (',', pos);
		std::string item = list.substr (pos, comma == std::string::npos ? std::string::npos : comma - pos);
		if (item == "phys" || item == "physical") {
			bits |= FLAG_PHYS;
		} else if (item == "proj" || item == "projectile") {
			bits |= FLAG_PROJ;
		} else if (item == "vis") {
			bits |= FLAG_VIS;
		} else if (item == "cam" || item == "camera") {
			bits |= FLAG_CAM;
		} else if (item == "veh" || item == "vehicle") {
			bits |= FLAG_VEH;
		} else if (!item.empty ()) {
			error = "unknown collision type '" + item + "' (phys, proj, vis, cam, veh, all, none)";
			return false;
		}
		if (comma == std::string::npos) {
			break;
		}
		pos = comma + 1;
	}
	return true;
}

enum ChannelKind { CK_POS, CK_NORMAL, CK_SHADE, CK_FLOAT, CK_BYTE, CK_NEAREST };

struct Channel
{
	Chunk *			C;
	int				Size;
	ChannelKind		Kind;
	u32				Id;
};

struct Face
{
	u32		V[3];
	u32		Parent;
	bool		Flag;
	Face (void) : Parent (0), Flag (false) { V[0] = V[1] = V[2] = 0; }
	Face (u32 a, u32 b, u32 c, u32 parent, bool flag = false) : Parent (parent), Flag (flag) { V[0] = a; V[1] = b; V[2] = c; }
};

class MeshView
{
public:
	MeshView (void) : M (NULL), Header (NULL), TriChunk (NULL), TopIndex (-1), OpenCount (0), NormalIndex (-1) {}

	bool		Open (ModelClass &model, int top_index, std::string &error);
	u32		Count (void) const		{ return (u32)P.size (); }
	bool		Grew (void) const			{ return P.size () != OpenCount; }
	void		Drop_New_Vertices (void)
	{
		for (size_t index = 0; index < VCh.size (); index ++) {
			VCh[index].C->Data.resize (OpenCount * VCh[index].Size);
		}
		P.resize (OpenCount);
	}
	u32		Lerp (u32 i, u32 j, double t);
	u32		Attributes (void) const	{ return Get_U32 (Header->Data, 4); }
	void		World_Bounds (Vec3 &mn, Vec3 &mx) const;
	Vec3		Face_Normal (const Face &face, double *area = NULL) const;
	u32		Surface (const Face &face) const	{ return Get_U32 (OldTris, face.Parent * 32 + 12); }
	int		Commit (void);

	Vec3		Get_Normal (u32 v) const;
	void		Set_Normal (u32 v, const Vec3 &n);

	Chunk *						M;
	Chunk *						Header;
	Chunk *						TriChunk;
	int							TopIndex;
	size_t						OpenCount;
	std::string					Name;
	Mat							World;
	Mat							Inv;
	std::vector<Channel>		VCh;
	std::vector<Channel>		FCh;
	std::vector<Vec3>			P;
	std::vector<Face>			Faces;
	std::vector<u8>			OldTris;
	std::vector<std::vector<u8> >	OldF;
	int							NormalIndex;
	bool							Has_Normals (void) const	{ return NormalIndex >= 0; }
};

static bool
Is_Prelit_Container (u32 id)
{
	return id >= 0x23 && id <= 0x26;
}

bool
MeshView::Open (ModelClass &model, int top_index, std::string &error)
{
	M = &model.Top[top_index];
	TopIndex = top_index;
	Name = model.Mesh_Name (top_index);
	Header = M->Find (0x1F);
	TriChunk = M->Find (0x20);
	Chunk *pos = M->Find (0x02);
	if (Header == NULL || TriChunk == NULL || pos == NULL || Header->Data.size () < 116) {
		error = Name + ": the mesh has no header, vertices or triangles";
		return false;
	}
	u32 attrs = Get_U32 (Header->Data, 4);
	u32 geometry = attrs & FLAG_GEOMETRY;
	if (geometry != 0) {
		error = Name + ": skinned and camera-aligned meshes cannot be edited";
		return false;
	}
	u32 nt = Get_U32 (Header->Data, 40);
	u32 nv = Get_U32 (Header->Data, 44);
	if (pos->Data.size () != (size_t)nv * 12 || TriChunk->Data.size () != (size_t)nt * 32) {
		error = Name + ": the vertex or triangle count does not match the header";
		return false;
	}

	World = model.Mesh_World (top_index);
	Inv = World.Inverse ();
	VCh.clear ();
	FCh.clear ();

	std::vector<Chunk *> holders;
	holders.push_back (M);
	for (size_t index = 0; index < M->Children.size (); index ++) {
		Chunk &c = M->Children[index];
		switch (c.Id)
		{
			case 0x02: { Channel ch = { &c, 12, CK_POS, c.Id }; VCh.push_back (ch); break; }
			case 0x03: { Channel ch = { &c, 12, CK_NORMAL, c.Id }; if (c.Data.size () == (size_t)nv * 12) { VCh.push_back (ch); } else { error = Name + ": odd normals chunk"; return false; } break; }
			case 0x22: { Channel ch = { &c, 4, CK_SHADE, c.Id }; if (c.Data.size () == (size_t)nv * 4) { VCh.push_back (ch); } else { error = Name + ": odd shade index chunk"; return false; } break; }
			case 0x0E: { Channel ch = { &c, 8, CK_NEAREST, c.Id }; if (c.Data.size () == (size_t)nv * 8) { VCh.push_back (ch); } else { error = Name + ": odd vertex influence chunk"; return false; } break; }
			case 0x0C: case 0x1F: case 0x20: case 0x28: case 0x29: case 0x2A: case 0x30: case 0x90:
				break;
			case 0x23: case 0x24: case 0x25: case 0x26:
				holders.push_back (&c);
				break;
			case 0x38:
				break;
			default:
			{
				char text[128];
				::sprintf (text, "%s: has a chunk this editor does not know (0x%X), so it is left alone", Name.c_str (), c.Id);
				error = text;
				return false;
			}
		}
	}

	for (size_t h = 0; h < holders.size (); h ++) {
		Chunk *holder = holders[h];
		for (size_t index = 0; index < holder->Children.size (); index ++) {
			Chunk &pass = holder->Children[index];
			if (pass.Id != 0x38) {
				if (holder != M && pass.Id != 0x28 && pass.Id != 0x29 && pass.Id != 0x2A && pass.Id != 0x30) {
					char text[128];
					::sprintf (text, "%s: unknown chunk 0x%X in a material block", Name.c_str (), pass.Id);
					error = text;
					return false;
				}
				continue;
			}
			for (size_t k = 0; k < pass.Children.size (); k ++) {
				Chunk &c = pass.Children[k];
				size_t size = c.Data.size ();
				if (c.Id == 0x39) {
					if (size == (size_t)nv * 4 && nv != 1) { Channel ch = { &c, 4, CK_NEAREST, c.Id }; VCh.push_back (ch); }
					else if (size != 4) { error = Name + ": odd vertex material IDs"; return false; }
				} else if (c.Id == 0x3A) {
					if (size == (size_t)nt * 4 && nt != 1) { Channel ch = { &c, 4, CK_NEAREST, c.Id }; FCh.push_back (ch); }
					else if (size != 4) { error = Name + ": odd shader IDs"; return false; }
				} else if (c.Id == 0x3B || c.Id == 0x3C || c.Id == 0x3E) {
					if (size == (size_t)nv * 4) { Channel ch = { &c, 4, CK_BYTE, c.Id }; VCh.push_back (ch); }
					else { error = Name + ": odd vertex colours"; return false; }
				} else if (c.Id == 0x48) {
					for (size_t m = 0; m < c.Children.size (); m ++) {
						Chunk &s = c.Children[m];
						size_t ssize = s.Data.size ();
						if (s.Id == 0x49) {
							if (ssize == (size_t)nt * 4 && nt != 1) { Channel ch = { &s, 4, CK_NEAREST, s.Id }; FCh.push_back (ch); }
							else if (ssize != 4) { error = Name + ": odd texture IDs"; return false; }
						} else if (s.Id == 0x4A) {
							if (ssize == (size_t)nv * 8) { Channel ch = { &s, 8, CK_FLOAT, s.Id }; VCh.push_back (ch); }
							else { error = Name + ": odd texture coordinates"; return false; }
						} else {
							char text[128];
							::sprintf (text, "%s: texture stage chunk 0x%X is not supported", Name.c_str (), s.Id);
							error = text;
							return false;
						}
					}
				} else {
					char text[128];
					::sprintf (text, "%s: material pass chunk 0x%X is not supported", Name.c_str (), c.Id);
					error = text;
					return false;
				}
			}
		}
	}

	NormalIndex = -1;
	for (size_t index = 0; index < VCh.size (); index ++) {
		if (VCh[index].Kind == CK_NORMAL) {
			NormalIndex = (int)index;
		}
	}

	P.resize (nv);
	OpenCount = nv;
	for (u32 v = 0; v < nv; v ++) {
		Vec3 local (Get_F32 (pos->Data, v * 12), Get_F32 (pos->Data, v * 12 + 4), Get_F32 (pos->Data, v * 12 + 8));
		P[v] = World.Point (local);
	}
	OldTris = TriChunk->Data;
	Faces.resize (nt);
	for (u32 f = 0; f < nt; f ++) {
		Faces[f] = Face (Get_U32 (OldTris, f * 32), Get_U32 (OldTris, f * 32 + 4), Get_U32 (OldTris, f * 32 + 8), f);
		for (int k = 0; k < 3; k ++) {
			if (Faces[f].V[k] >= nv) {
				error = Name + ": a triangle uses a vertex that does not exist";
				return false;
			}
		}
	}
	OldF.clear ();
	for (size_t index = 0; index < FCh.size (); index ++) {
		OldF.push_back (FCh[index].C->Data);
	}
	return true;
}

u32
MeshView::Lerp (u32 i, u32 j, double t)
{
	u32 n = (u32)P.size ();
	P.push_back (MeshEdit::Lerp (P[i], P[j], t));
	for (size_t index = 0; index < VCh.size (); index ++) {
		Channel &ch = VCh[index];
		std::vector<u8> &d = ch.C->Data;
		size_t a = (size_t)i * ch.Size;
		size_t b = (size_t)j * ch.Size;
		size_t at = d.size ();
		d.resize (at + ch.Size);
		switch (ch.Kind)
		{
			case CK_POS:
				break;
			case CK_SHADE:
				::memcpy (&d[at], &n, 4);
				break;
			case CK_NORMAL:
			case CK_FLOAT:
			{
				int count = ch.Size / 4;
				double values[4];
				double len = 0;
				for (int k = 0; k < count; k ++) {
					double va = Get_F32 (d, a + k * 4);
					double vb = Get_F32 (d, b + k * 4);
					values[k] = va + (vb - va) * t;
					len += values[k] * values[k];
				}
				len = ::sqrt (len);
				for (int k = 0; k < count; k ++) {
					Set_F32 (d, at + k * 4, (ch.Kind == CK_NORMAL && len > 1e-9) ? values[k] / len : values[k]);
				}
				break;
			}
			case CK_BYTE:
				for (int k = 0; k < ch.Size; k ++) {
					double value = d[a + k] + (d[b + k] - (double)d[a + k]) * t;
					d[at + k] = (u8)std::max (0.0, std::min (255.0, ::floor (value + 0.5)));
				}
				break;
			case CK_NEAREST:
				::memcpy (&d[at], &d[t < 0.5 ? a : b], ch.Size);
				break;
		}
	}
	return n;
}

void
MeshView::World_Bounds (Vec3 &mn, Vec3 &mx) const
{
	mn = Vec3 (1e30, 1e30, 1e30);
	mx = Vec3 (-1e30, -1e30, -1e30);
	for (size_t index = 0; index < P.size (); index ++) {
		const Vec3 &p = P[index];
		mn = Vec3 (std::min (mn.X, p.X), std::min (mn.Y, p.Y), std::min (mn.Z, p.Z));
		mx = Vec3 (std::max (mx.X, p.X), std::max (mx.Y, p.Y), std::max (mx.Z, p.Z));
	}
}

Vec3
MeshView::Face_Normal (const Face &face, double *area) const
{
	Vec3 n = Cross (P[face.V[1]] - P[face.V[0]], P[face.V[2]] - P[face.V[0]]);
	double len = n.Length ();
	if (area != NULL) {
		*area = len * 0.5;
	}
	return len > 1e-12 ? n * (1.0 / len) : Vec3 (0, 0, 1);
}

Vec3
MeshView::Get_Normal (u32 v) const
{
	if (NormalIndex < 0) {
		return Vec3 (0, 0, 1);
	}
	const std::vector<u8> &d = VCh[NormalIndex].C->Data;
	Vec3 local (Get_F32 (d, v * 12), Get_F32 (d, v * 12 + 4), Get_F32 (d, v * 12 + 8));
	return World.Direction (local).Normalized ();
}

void
MeshView::Set_Normal (u32 v, const Vec3 &n)
{
	if (NormalIndex < 0) {
		return;
	}
	Vec3 local (	World.M[0][0] * n.X + World.M[1][0] * n.Y + World.M[2][0] * n.Z,
						World.M[0][1] * n.X + World.M[1][1] * n.Y + World.M[2][1] * n.Z,
						World.M[0][2] * n.X + World.M[1][2] * n.Y + World.M[2][2] * n.Z);
	local = local.Normalized ();
	std::vector<u8> &d = VCh[NormalIndex].C->Data;
	Set_F32 (d, v * 12, local.X);
	Set_F32 (d, v * 12 + 4, local.Y);
	Set_F32 (d, v * 12 + 8, local.Z);
}

struct KeyLess
{
	bool operator () (const Vec3 &a, const Vec3 &b) const
	{
		if (a.X != b.X) return a.X < b.X;
		if (a.Y != b.Y) return a.Y < b.Y;
		return a.Z < b.Z;
	}
};

static Vec3
Quantize (const Vec3 &p, double step)
{
	return Vec3 (::floor (p.X / step + 0.5) * step, ::floor (p.Y / step + 0.5) * step, ::floor (p.Z / step + 0.5) * step);
}

int
MeshView::Commit (void)
{
	std::vector<Face> faces;
	for (size_t index = 0; index < Faces.size (); index ++) {
		const Face &f = Faces[index];
		if (f.V[0] == f.V[1] || f.V[1] == f.V[2] || f.V[0] == f.V[2]) {
			continue;
		}
		double area = 0;
		Face_Normal (f, &area);
		if (area < 1e-10) {
			continue;
		}
		faces.push_back (f);
	}

	u32 nv_old = (u32)P.size ();
	std::vector<int> remap (nv_old, -1);
	std::vector<u32> used;
	for (size_t index = 0; index < faces.size (); index ++) {
		for (int k = 0; k < 3; k ++) {
			u32 v = faces[index].V[k];
			if (remap[v] < 0) {
				remap[v] = (int)used.size ();
				used.push_back (v);
			}
		}
	}
	std::sort (used.begin (), used.end ());
	for (size_t index = 0; index < used.size (); index ++) {
		remap[used[index]] = (int)index;
	}
	u32 nv = (u32)used.size ();
	u32 nt = (u32)faces.size ();

	std::vector<Vec3> local (nv);
	for (u32 v = 0; v < nv; v ++) {
		local[v] = Inv.Point (P[used[v]]);
	}

	for (size_t index = 0; index < VCh.size (); index ++) {
		Channel &ch = VCh[index];
		std::vector<u8> out ((size_t)nv * ch.Size);
		if (ch.Kind == CK_POS) {
			for (u32 v = 0; v < nv; v ++) {
				Set_F32 (out, v * 12, local[v].X);
				Set_F32 (out, v * 12 + 4, local[v].Y);
				Set_F32 (out, v * 12 + 8, local[v].Z);
			}
		} else if (ch.Kind != CK_SHADE) {
			for (u32 v = 0; v < nv; v ++) {
				::memcpy (&out[(size_t)v * ch.Size], &ch.C->Data[(size_t)used[v] * ch.Size], ch.Size);
			}
		} else {
			std::map<Vec3, u32, KeyLess> first;
			for (u32 v = 0; v < nv; v ++) {
				Vec3 key = Quantize (local[v], 1e-5);
				std::map<Vec3, u32, KeyLess>::iterator it = first.find (key);
				u32 master = v;
				if (it == first.end ()) {
					first[key] = v;
				} else {
					master = it->second;
				}
				::memcpy (&out[(size_t)v * 4], &master, 4);
			}
		}
		ch.C->Data.swap (out);
	}

	std::vector<u8> tris ((size_t)nt * 32);
	for (u32 f = 0; f < nt; f ++) {
		const Face &face = faces[f];
		::memcpy (&tris[f * 32], &OldTris[face.Parent * 32], 32);
		u32 a = (u32)remap[face.V[0]];
		u32 b = (u32)remap[face.V[1]];
		u32 c = (u32)remap[face.V[2]];
		Set_U32 (tris, f * 32, a);
		Set_U32 (tris, f * 32 + 4, b);
		Set_U32 (tris, f * 32 + 8, c);
		Vec3 n = Cross (local[b] - local[a], local[c] - local[a]).Normalized ();
		Set_F32 (tris, f * 32 + 16, n.X);
		Set_F32 (tris, f * 32 + 20, n.Y);
		Set_F32 (tris, f * 32 + 24, n.Z);
		Set_F32 (tris, f * 32 + 28, Dot (n, local[a]));
	}
	TriChunk->Data.swap (tris);

	for (size_t index = 0; index < FCh.size (); index ++) {
		Channel &ch = FCh[index];
		std::vector<u8> out ((size_t)nt * ch.Size);
		for (u32 f = 0; f < nt; f ++) {
			::memcpy (&out[(size_t)f * ch.Size], &OldF[index][(size_t)faces[f].Parent * ch.Size], ch.Size);
		}
		ch.C->Data.swap (out);
	}

	std::vector<u8> &h = Header->Data;
	Set_U32 (h, 40, nt);
	Set_U32 (h, 44, nv);
	Vec3 mn (0, 0, 0), mx (0, 0, 0);
	if (nv > 0) {
		mn = mx = local[0];
		for (u32 v = 1; v < nv; v ++) {
			mn = Vec3 (std::min (mn.X, local[v].X), std::min (mn.Y, local[v].Y), std::min (mn.Z, local[v].Z));
			mx = Vec3 (std::max (mx.X, local[v].X), std::max (mx.Y, local[v].Y), std::max (mx.Z, local[v].Z));
		}
	}
	Vec3 center = (mn + mx) * 0.5;
	double radius = 0;
	for (u32 v = 0; v < nv; v ++) {
		radius = std::max (radius, (local[v] - center).Length ());
	}
	Set_F32 (h, 76, mn.X); Set_F32 (h, 80, mn.Y); Set_F32 (h, 84, mn.Z);
	Set_F32 (h, 88, mx.X); Set_F32 (h, 92, mx.Y); Set_F32 (h, 96, mx.Z);
	Set_F32 (h, 100, center.X); Set_F32 (h, 104, center.Y); Set_F32 (h, 108, center.Z);
	Set_F32 (h, 112, radius);

	std::vector<Vec3> world (nv);
	for (u32 v = 0; v < nv; v ++) {
		world[v] = P[used[v]];
	}
	P.swap (world);
	OldTris = TriChunk->Data;
	Faces.resize (nt);
	for (u32 f = 0; f < nt; f ++) {
		Faces[f] = Face (Get_U32 (OldTris, f * 32), Get_U32 (OldTris, f * 32 + 4), Get_U32 (OldTris, f * 32 + 8), f);
	}
	for (size_t index = 0; index < FCh.size (); index ++) {
		OldF[index] = FCh[index].C->Data;
	}

	if (M->Find (0x90) != NULL) {
		M->Remove (0x90);
		Header = TriChunk = NULL;
		VCh.clear ();
		FCh.clear ();
		NormalIndex = -1;
	}
	return (int)nt;
}

class ResultWriter
{
public:
	ResultWriter (void) : First (true) { Text = "{"; }
	void	Raw (const char *key, const std::string &json)
	{
		Text += First ? "" : ",";
		First = false;
		Text += Json_Quote (key) + ":" + json;
	}
	void	Number (const char *key, double value)						{ Raw (key, Num (value)); }
	void	String (const char *key, const std::string &value)		{ Raw (key, Json_Quote (value)); }
	void	Bool (const char *key, bool value)							{ Raw (key, value ? "true" : "false"); }
	std::string	Done (void)													{ return Text + "}"; }
private:
	std::string	Text;
	bool			First;
};

static std::string
Json_String_List (const std::vector<std::string> &items)
{
	std::string out = "[";
	for (size_t index = 0; index < items.size (); index ++) {
		out += (index ? "," : "") + Json_Quote (items[index]);
	}
	return out + "]";
}

static bool Ray_Triangle (const Vec3 &o, const Vec3 &d, const Vec3 &a, const Vec3 &b, const Vec3 &c, double &t);
static ModelClass *Current_Model = NULL;

class Room_Solid : public SolidClass
{
public:
	struct Tri { Vec3 A, B, C, N; };
	struct Direction
	{
		Vec3								D, U, V;
		double							MinU, MinV, Cell;
		int								NU, NV;
		std::vector<std::vector<int> >	Cells;
	};

	std::vector<Tri>			Tris;
	std::vector<Direction>	Dirs;
	double						Reach;
	double						Need;
	Vec3							Min, Max;

	struct Key
	{
		long long X, Y, Z;
		bool operator < (const Key &o) const { return X != o.X ? X < o.X : (Y != o.Y ? Y < o.Y : Z < o.Z); }
	};
	mutable std::map<Key, bool>	Cache;

	Room_Solid (void) : Reach (300), Need (0.75), Min (1e30, 1e30, 1e30), Max (-1e30, -1e30, -1e30) {}

	void Add (const Vec3 &a, const Vec3 &b, const Vec3 &c)
	{
		Vec3 n = Cross (b - a, c - a);
		double len = n.Length ();
		if (len < 1e-9) {
			return;
		}
		Tri tri = { a, b, c, n * (1.0 / len) };
		Tris.push_back (tri);
		const Vec3 *p[3] = { &a, &b, &c };
		for (int k = 0; k < 3; k ++) {
			Min = Vec3 (std::min (Min.X, p[k]->X), std::min (Min.Y, p[k]->Y), std::min (Min.Z, p[k]->Z));
			Max = Vec3 (std::max (Max.X, p[k]->X), std::max (Max.Y, p[k]->Y), std::max (Max.Z, p[k]->Z));
		}
	}

	void Build (double tilt_degrees)
	{
		std::vector<Vec3> dirs;
		dirs.push_back (Vec3 (0, 0, 1));
		double t = tilt_degrees * PI / 180.0;
		for (int k = 0; k < 8; k ++) {
			double a = k * PI / 4.0 + PI / 8.0;
			dirs.push_back (Vec3 (::cos (a) * ::cos (t), ::sin (a) * ::cos (t), ::sin (t)));
		}
		for (size_t d = 0; d < dirs.size (); d ++) {
			Direction dir;
			dir.D = dirs[d];
			Vec3 helper = ::fabs (dir.D.Z) < 0.9 ? Vec3 (0, 0, 1) : Vec3 (1, 0, 0);
			dir.U = Cross (dir.D, helper).Normalized ();
			dir.V = Cross (dir.D, dir.U);
			double mnu = 1e30, mnv = 1e30, mxu = -1e30, mxv = -1e30;
			for (size_t i = 0; i < Tris.size (); i ++) {
				const Vec3 *p[3] = { &Tris[i].A, &Tris[i].B, &Tris[i].C };
				for (int k = 0; k < 3; k ++) {
					double u = Dot (*p[k], dir.U), v = Dot (*p[k], dir.V);
					mnu = std::min (mnu, u); mxu = std::max (mxu, u);
					mnv = std::min (mnv, v); mxv = std::max (mxv, v);
				}
			}
			dir.Cell = std::max (0.5, std::max (mxu - mnu, mxv - mnv) / 256.0);
			dir.MinU = mnu;
			dir.MinV = mnv;
			dir.NU = std::max (1, (int)((mxu - mnu) / dir.Cell) + 1);
			dir.NV = std::max (1, (int)((mxv - mnv) / dir.Cell) + 1);
			dir.Cells.assign ((size_t)dir.NU * dir.NV, std::vector<int> ());
			for (size_t i = 0; i < Tris.size (); i ++) {
				const Vec3 *p[3] = { &Tris[i].A, &Tris[i].B, &Tris[i].C };
				double a0 = 1e30, b0 = 1e30, a1 = -1e30, b1 = -1e30;
				for (int k = 0; k < 3; k ++) {
					double u = Dot (*p[k], dir.U), v = Dot (*p[k], dir.V);
					a0 = std::min (a0, u); a1 = std::max (a1, u);
					b0 = std::min (b0, v); b1 = std::max (b1, v);
				}
				int u0 = (int)((a0 - dir.MinU) / dir.Cell), u1 = (int)((a1 - dir.MinU) / dir.Cell);
				int v0 = (int)((b0 - dir.MinV) / dir.Cell), v1 = (int)((b1 - dir.MinV) / dir.Cell);
				for (int u = std::max (0, u0); u <= std::min (dir.NU - 1, u1); u ++) {
					for (int v = std::max (0, v0); v <= std::min (dir.NV - 1, v1); v ++) {
						dir.Cells[(size_t)u * dir.NV + v].push_back ((int)i);
					}
				}
			}
			Dirs.push_back (dir);
		}
	}

	int Cast (const Vec3 &p, const Direction &dir) const
	{
		int u = (int)((Dot (p, dir.U) - dir.MinU) / dir.Cell);
		int v = (int)((Dot (p, dir.V) - dir.MinV) / dir.Cell);
		if (u < 0 || v < 0 || u >= dir.NU || v >= dir.NV) {
			return 0;
		}
		const std::vector<int> &cell = dir.Cells[(size_t)u * dir.NV + v];
		double best = Reach;
		int hit = -1;
		for (size_t k = 0; k < cell.size (); k ++) {
			const Tri &tri = Tris[cell[k]];
			double t = 0;
			if (Ray_Triangle (p, dir.D, tri.A, tri.B, tri.C, t) && t > 1e-3 && t < best) {
				best = t;
				hit = cell[k];
			}
		}
		if (hit < 0) {
			return 0;
		}
		return Dot (dir.D, Tris[hit].N) < 0 ? 1 : -1;
	}

	virtual bool Contains (const Vec3 &p) const
	{
		Key key = { (long long)::floor (p.X * 1000.0 + 0.5), (long long)::floor (p.Y * 1000.0 + 0.5), (long long)::floor (p.Z * 1000.0 + 0.5) };
		std::map<Key, bool>::const_iterator found = Cache.find (key);
		if (found != Cache.end ()) {
			return found->second;
		}
		int hits = 0;
		bool up = false;
		for (size_t d = 0; d < Dirs.size (); d ++) {
			if (Cast (p, Dirs[d]) != 0) {
				hits ++;
				up = up || d == 0;
			}
		}
		bool in = up && hits >= (int)::ceil (Need * Dirs.size () - 1e-9);
		if (Cache.size () < 4000000) {
			Cache[key] = in;
		}
		return in;
	}
};

static void
Add_Model_To_Solid (ModelClass &model, const std::vector<int> &meshes, Room_Solid &solid, bool collision_only)
{
	for (size_t index = 0; index < meshes.size (); index ++) {
		MeshView view;
		std::string why;
		if (!view.Open (model, meshes[index], why)) {
			continue;
		}
		if (collision_only && (view.Attributes () & 0x00000FF0) == 0) {
			continue;
		}
		for (size_t f = 0; f < view.Faces.size (); f ++) {
			const Face &face = view.Faces[f];
			solid.Add (view.P[face.V[0]], view.P[face.V[1]], view.P[face.V[2]]);
		}
	}
}

bool
Build_Solid_Region (const MeshParams &params, HostClass &host, Region &region, std::string &error)
{
	if (Current_Model == NULL) {
		error = "shape=inside needs an open model";
		return false;
	}
	std::string meshes = params.Get ("solid");
	std::string proxies = params.Get ("solid_proxies");
	if (meshes.empty () && proxies.empty ()) {
		error = "shape=inside needs solid=<meshes of the building> and/or solid_proxies=<proxy names, e.g. MGPWR_INT*>";
		return false;
	}
	bool collision_only = params.Bool ("solid_collision_only", false);
	std::shared_ptr<Room_Solid> solid (new Room_Solid);
	solid->Need = std::max (0.1, std::min (1.0, params.Number ("enclosed", 0.75)));
	solid->Reach = params.Number ("reach", 300);
	std::vector<std::string> used;
	if (!meshes.empty ()) {
		std::vector<int> list;
		if (!Current_Model->Select_Meshes (meshes, list, error)) {
			return false;
		}
		Add_Model_To_Solid (*Current_Model, list, *solid, collision_only);
		for (size_t index = 0; index < list.size (); index ++) {
			solid->Names.push_back (Current_Model->Mesh_Name (list[index]));
		}
	}
	if (!proxies.empty ()) {
		std::vector<ModelClass::ProxyStruct> all = Current_Model->Proxies ();
		std::vector<std::string> patterns;
		size_t start = 0;
		for (;;) {
			size_t comma = proxies.find (',', start);
			patterns.push_back (proxies.substr (start, comma == std::string::npos ? std::string::npos : comma - start));
			if (comma == std::string::npos) {
				break;
			}
			start = comma + 1;
		}
		int found = 0;
		for (size_t index = 0; index < all.size (); index ++) {
			bool match = false;
			for (size_t k = 0; k < patterns.size () && !match; k ++) {
				match = Wild_Match (patterns[k].c_str (), all[index].Name.c_str ());
			}
			if (!match) {
				continue;
			}
			found ++;
			std::vector<u8> data;
			std::string why;
			std::string file = Lower (all[index].Name) + ".w3d";
			ModelClass other;
			if (!host.Read_File (file, data, why) || !other.Load (data, why)) {
				error = "proxy " + all[index].Name + ": " + why;
				return false;
			}
			other.Set_Placement (all[index].World);
			Add_Model_To_Solid (other, other.Mesh_Indices (), *solid, collision_only);
			used.push_back (all[index].Name);
		}
		if (found == 0) {
			error = "no proxy matches '" + proxies + "' (mesh-proxies lists them)";
			return false;
		}
	}
	if (solid->Tris.empty ()) {
		error = "the solid has no triangles";
		return false;
	}
	solid->Build (params.Number ("tilt", 10));
	double grow = params.Number ("grow", 0.5);
	region.Solid = solid;
	region.Min = solid->Min - Vec3 (grow, grow, grow);
	region.Max = solid->Max + Vec3 (grow, grow, grow);
	region.Description = "inside";
	if (!used.empty ()) {
		std::string names;
		for (size_t index = 0; index < used.size (); index ++) {
			names += (index ? "," : "") + used[index];
		}
		region.Description += " (proxies " + names + ")";
	}
	return true;
}

static bool
Open_Views (ModelClass &model, const MeshParams &params, const Region *region, double margin,
				std::vector<MeshView> &views, std::vector<std::string> &skipped, std::string &error)
{
	std::vector<int> meshes;
	if (!model.Select_Meshes (params.Get ("meshes", params.Get ("mesh", "*").c_str ()), meshes, error)) {
		return false;
	}
	bool include_hidden = params.Bool ("include_hidden", true);
	views.clear ();
	views.reserve (meshes.size ());
	for (size_t index = 0; index < meshes.size (); index ++) {
		MeshView view;
		std::string why;
		if (!view.Open (model, meshes[index], why)) {
			skipped.push_back (why);
			continue;
		}
		if (!include_hidden && (view.Attributes () & FLAG_HIDDEN)) {
			continue;
		}
		if (region != NULL && region->Solid &&
			 std::find (region->Solid->Names.begin (), region->Solid->Names.end (), view.Name) != region->Solid->Names.end ())
		{
			continue;
		}
		if (region != NULL) {
			Vec3 mn, mx;
			view.World_Bounds (mn, mx);
			mn = mn - Vec3 (margin, margin, margin);
			mx = mx + Vec3 (margin, margin, margin);
			if (region->Box_Outside (mn, mx)) {
				continue;
			}
		}
		views.push_back (view);
	}
	return true;
}

static void
Remove_Empty_Meshes (ModelClass &model, const std::vector<std::string> &names)
{
	for (size_t index = 0; index < names.size (); index ++) {
		int top = model.Find_Mesh (names[index]);
		if (top >= 0) {
			model.Top.erase (model.Top.begin () + top);
			model.Detach_Mesh (names[index]);
		}
	}
}

static std::string
Unique_Mesh_Name (const ModelClass &model, const std::string &base)
{
	std::string stem = base.substr (0, 12);
	if (model.Find_Mesh (stem) < 0 && !stem.empty ()) {
		return stem;
	}
	for (int index = 1; index < 1000; index ++) {
		char buffer[32];
		::sprintf (buffer, "%s%02d", stem.substr (0, 11).c_str (), index);
		if (model.Find_Mesh (buffer) < 0) {
			return buffer;
		}
	}
	return stem;
}

static bool
Valid_Mesh_Name (const std::string &name, std::string &error)
{
	if (name.empty () || name.size () > 15) {
		error = "mesh names are 1 to 15 characters";
		return false;
	}
	if (name.find_first_of (". \t\"") != std::string::npos) {
		error = "mesh names cannot contain dots, spaces or quotes";
		return false;
	}
	return true;
}

struct EdgeKey
{
	u32 A, B;
	int Plane;
	bool operator < (const EdgeKey &o) const
	{
		if (A != o.A) return A < o.A;
		if (B != o.B) return B < o.B;
		return Plane < o.Plane;
	}
};

class Clipper
{
public:
	Clipper (MeshView &view) : View (view) {}

	void Split (const std::vector<u32> &poly, const Plane &plane, int plane_id, std::vector<u32> &inside, std::vector<u32> &outside)
	{
		inside.clear ();
		outside.clear ();
		size_t n = poly.size ();
		std::vector<double> d (n);
		for (size_t k = 0; k < n; k ++) {
			d[k] = plane.Distance (View.P[poly[k]]);
			if (::fabs (d[k]) < 1e-7) {
				d[k] = 0;
			}
		}
		for (size_t k = 0; k < n; k ++) {
			u32 i = poly[k];
			u32 j = poly[(k + 1) % n];
			double di = d[k];
			double dj = d[(k + 1) % n];
			if (di <= 0) {
				inside.push_back (i);
			}
			if (di >= 0) {
				outside.push_back (i);
			}
			if ((di < 0 && dj > 0) || (di > 0 && dj < 0)) {
				u32 lo = i, hi = j;
				double dlo = di, dhi = dj;
				const Vec3 &pi = View.P[i];
				const Vec3 &pj = View.P[j];
				if (KeyLess () (pj, pi)) {
					lo = j; hi = i; dlo = dj; dhi = di;
				}
				EdgeKey key = { std::min (i, j), std::max (i, j), plane_id };
				std::map<EdgeKey, u32>::iterator it = Cache.find (key);
				u32 m;
				if (it != Cache.end ()) {
					m = it->second;
				} else {
					m = View.Lerp (lo, hi, dlo / (dlo - dhi));
					Cache[key] = m;
				}
				inside.push_back (m);
				outside.push_back (m);
			}
		}
	}

	MeshView &					View;
	std::map<EdgeKey, u32>	Cache;
};

static void
Emit_Fan (const std::vector<u32> &poly, u32 parent, bool flag, std::vector<Face> &out)
{
	for (size_t k = 1; k + 1 < poly.size (); k ++) {
		out.push_back (Face (poly[0], poly[k], poly[k + 1], parent, flag));
	}
}

static double SplitSteepCos = -1;
static int
Clip_View (MeshView &view, const Region &region, int mode, int &plane_ids)
{
	int changed = 0;
	Clipper clipper (view);
	if (region.All) {
		if (mode == 0) {
			changed = (int)view.Faces.size ();
			view.Faces.clear ();
		} else if (mode == 2) {
			for (size_t index = 0; index < view.Faces.size (); index ++) {
				view.Faces[index].Flag = true;
			}
		}
		return changed;
	}

	for (size_t piece = 0; piece < region.Pieces.size (); piece ++) {
		const std::vector<Plane> &planes = region.Pieces[piece];
		int base_id = plane_ids;
		plane_ids += (int)planes.size ();
		std::vector<Face> out;
		out.reserve (view.Faces.size () + 64);
		for (size_t index = 0; index < view.Faces.size (); index ++) {
			Face face = view.Faces[index];
			if (mode == 2 && face.Flag) {
				out.push_back (face);
				continue;
			}
			bool outside = false;
			bool all_on = true;
			for (size_t p = 0; p < planes.size () && !outside; p ++) {
				double d0 = planes[p].Distance (view.P[face.V[0]]);
				double d1 = planes[p].Distance (view.P[face.V[1]]);
				double d2 = planes[p].Distance (view.P[face.V[2]]);
				outside = d0 >= -1e-7 && d1 >= -1e-7 && d2 >= -1e-7 && (d0 > 1e-7 || d1 > 1e-7 || d2 > 1e-7);
			}
			(void)all_on;
			if (outside) {
				if (mode == 1) {
					changed ++;
				} else {
					out.push_back (face);
				}
				continue;
			}
			std::vector<u32> poly (face.V, face.V + 3);
			std::vector<u32> inside, outer;
			bool any_split = false;
			for (size_t p = 0; p < planes.size () && poly.size () >= 3; p ++) {
				clipper.Split (poly, planes[p], base_id + (int)p, inside, outer);
				bool on_plane = inside.size () >= 3 && outer.size () >= 3 && inside.size () == poly.size () && outer.size () == poly.size ();
				if (on_plane) {
					continue;
				}
				if (outer.size () >= 3) {
					any_split = true;
					if (mode != 1) {
						Emit_Fan (outer, face.Parent, false, out);
					}
				}
				poly = inside;
			}
			if (poly.size () >= 3) {
				if (mode == 0) {
					changed ++;
				} else if (mode == 1) {
					Emit_Fan (poly, face.Parent, false, out);
					if (any_split) {
						changed ++;
					}
				} else {
					Emit_Fan (poly, face.Parent, true, out);
					changed ++;
				}
			} else if (any_split && mode == 1) {
				changed ++;
			}
		}
		view.Faces.swap (out);
	}
	if (mode == 2 && SplitSteepCos >= 0) {
		changed = 0;
		for (size_t index = 0; index < view.Faces.size (); index ++) {
			Face &face = view.Faces[index];
			if (face.Flag) {
				Vec3 n = view.Face_Normal (face);
				if (::fabs (n.Z) > SplitSteepCos) {
					face.Flag = false;
				} else {
					changed ++;
				}
			}
		}
	}
	return changed;
}

static double
Weight (const Region &region, const Vec3 &p, double falloff, const std::string &curve)
{
	double d = region.Distance (p);
	if (d <= 1e-6) {
		return 1.0;
	}
	if (falloff <= 0 || d >= falloff) {
		return 0.0;
	}
	double t = 1.0 - d / falloff;
	if (curve == "linear") {
		return t;
	}
	if (curve == "sharp") {
		return t * t;
	}
	if (curve == "round") {
		return ::sqrt (1.0 - (1.0 - t) * (1.0 - t));
	}
	return t * t * (3.0 - 2.0 * t);
}

struct GroupRef
{
	int		View;
	u32		Vertex;
};

class Groups
{
public:
	void Build (std::vector<MeshView> &views, double step)
	{
		Step = step;
		Of.resize (views.size ());
		for (size_t v = 0; v < views.size (); v ++) {
			MeshView &view = views[v];
			Of[v].resize (view.P.size ());
			for (u32 i = 0; i < view.P.size (); i ++) {
				Vec3 key = Quantize (view.P[i], step);
				std::map<Vec3, int, KeyLess>::iterator it = Index.find (key);
				int g;
				if (it == Index.end ()) {
					g = (int)Pos.size ();
					Index[key] = g;
					Pos.push_back (view.P[i]);
					Members.push_back (std::vector<GroupRef> ());
				} else {
					g = it->second;
				}
				GroupRef ref = { (int)v, i };
				Members[g].push_back (ref);
				Of[v][i] = g;
			}
		}
	}

	void Neighbours (const std::vector<MeshView> &views, std::vector<std::vector<int> > &out) const
	{
		out.assign (Pos.size (), std::vector<int> ());
		for (size_t v = 0; v < views.size (); v ++) {
			const MeshView &view = views[v];
			for (size_t f = 0; f < view.Faces.size (); f ++) {
				for (int k = 0; k < 3; k ++) {
					int a = Of[v][view.Faces[f].V[k]];
					int b = Of[v][view.Faces[f].V[(k + 1) % 3]];
					if (a != b) {
						out[a].push_back (b);
						out[b].push_back (a);
					}
				}
			}
		}
		for (size_t g = 0; g < out.size (); g ++) {
			std::sort (out[g].begin (), out[g].end ());
			out[g].erase (std::unique (out[g].begin (), out[g].end ()), out[g].end ());
		}
	}

	double											Step;
	std::map<Vec3, int, KeyLess>				Index;
	std::vector<Vec3>								Pos;
	std::vector<std::vector<GroupRef> >		Members;
	std::vector<std::vector<int> >			Of;
};

static void
Recompute_Normals (std::vector<MeshView> &views, Groups &groups, const std::vector<bool> &moved, double angle_degrees)
{
	double cos_limit = ::cos (angle_degrees * PI / 180.0);
	size_t gcount = groups.Pos.size ();

	struct FaceRef { int View; u32 Face; };
	std::vector<std::vector<FaceRef> > faces_of (gcount);
	std::vector<std::vector<Vec3> > normals (views.size ());
	std::vector<std::vector<double> > areas (views.size ());
	std::vector<bool> touched (gcount, false);
	for (size_t v = 0; v < views.size (); v ++) {
		MeshView &view = views[v];
		normals[v].resize (view.Faces.size ());
		areas[v].resize (view.Faces.size ());
		for (u32 f = 0; f < view.Faces.size (); f ++) {
			normals[v][f] = view.Face_Normal (view.Faces[f], &areas[v][f]);
			bool any = false;
			for (int k = 0; k < 3; k ++) {
				int g = groups.Of[v][view.Faces[f].V[k]];
				FaceRef ref = { (int)v, f };
				faces_of[g].push_back (ref);
				any = any || moved[g];
			}
			if (any) {
				for (int k = 0; k < 3; k ++) {
					touched[groups.Of[v][view.Faces[f].V[k]]] = true;
				}
			}
		}
	}

	for (size_t v = 0; v < views.size (); v ++) {
		MeshView &view = views[v];
		if (!view.Has_Normals ()) {
			continue;
		}
		std::vector<Vec3> own (view.P.size (), Vec3 (0, 0, 0));
		for (u32 f = 0; f < view.Faces.size (); f ++) {
			for (int k = 0; k < 3; k ++) {
				own[view.Faces[f].V[k]] = own[view.Faces[f].V[k]] + normals[v][f] * areas[v][f];
			}
		}
		for (u32 i = 0; i < view.P.size (); i ++) {
			int g = groups.Of[v][i];
			if (!touched[g]) {
				continue;
			}
			Vec3 ref = own[i].Normalized ();
			if (ref.Length () < 0.5) {
				continue;
			}
			Vec3 sum (0, 0, 0);
			const std::vector<FaceRef> &list = faces_of[g];
			for (size_t k = 0; k < list.size (); k ++) {
				const Vec3 &fn = normals[list[k].View][list[k].Face];
				if (Dot (fn, ref) >= cos_limit) {
					sum = sum + fn * areas[list[k].View][list[k].Face];
				}
			}
			Vec3 n = sum.Normalized ();
			if (n.Length () > 0.5) {
				view.Set_Normal (i, n);
			}
		}
	}
}

struct PosEdge
{
	Vec3 A, B;
	bool operator < (const PosEdge &o) const
	{
		KeyLess less;
		if (less (A, o.A)) return true;
		if (less (o.A, A)) return false;
		return less (B, o.B);
	}
};

static PosEdge
Make_Pos_Edge (const Vec3 &a, const Vec3 &b)
{
	Vec3 qa = Quantize (a, 1e-4);
	Vec3 qb = Quantize (b, 1e-4);
	PosEdge e;
	if (KeyLess () (qb, qa)) {
		e.A = qb; e.B = qa;
	} else {
		e.A = qa; e.B = qb;
	}
	return e;
}

static void
Split_Marked (MeshView &view, const std::set<PosEdge> &marked)
{
	std::map<std::pair<u32, u32>, u32> mids;
	std::vector<Face> out;
	out.reserve (view.Faces.size () * 2);
	for (size_t index = 0; index < view.Faces.size (); index ++) {
		const Face &f = view.Faces[index];
		bool m[3];
		int count = 0;
		for (int k = 0; k < 3; k ++) {
			m[k] = marked.count (Make_Pos_Edge (view.P[f.V[k]], view.P[f.V[(k + 1) % 3]])) > 0;
			count += m[k] ? 1 : 0;
		}
		if (count == 0) {
			out.push_back (f);
			continue;
		}
		u32 mid[3];
		for (int k = 0; k < 3; k ++) {
			if (!m[k]) {
				continue;
			}
			u32 a = f.V[k], b = f.V[(k + 1) % 3];
			const Vec3 &pa = view.P[a];
			const Vec3 &pb = view.P[b];
			u32 lo = a, hi = b;
			if (KeyLess () (pb, pa)) {
				lo = b; hi = a;
			}
			std::pair<u32, u32> key (std::min (a, b), std::max (a, b));
			std::map<std::pair<u32, u32>, u32>::iterator it = mids.find (key);
			if (it != mids.end ()) {
				mid[k] = it->second;
			} else {
				mid[k] = view.Lerp (lo, hi, 0.5);
				mids[key] = mid[k];
			}
		}
		u32 p = f.Parent;
		bool fl = f.Flag;
		if (count == 3) {
			out.push_back (Face (f.V[0], mid[0], mid[2], p, fl));
			out.push_back (Face (mid[0], f.V[1], mid[1], p, fl));
			out.push_back (Face (mid[2], mid[1], f.V[2], p, fl));
			out.push_back (Face (mid[0], mid[1], mid[2], p, fl));
		} else if (count == 1) {
			int k = m[0] ? 0 : (m[1] ? 1 : 2);
			u32 a = f.V[k], b = f.V[(k + 1) % 3], c = f.V[(k + 2) % 3];
			out.push_back (Face (a, mid[k], c, p, fl));
			out.push_back (Face (mid[k], b, c, p, fl));
		} else {
			int k = !m[0] ? 0 : (!m[1] ? 1 : 2);
			u32 a = f.V[k], b = f.V[(k + 1) % 3], c = f.V[(k + 2) % 3];
			u32 mbc = mid[(k + 1) % 3];
			u32 mca = mid[(k + 2) % 3];
			out.push_back (Face (mca, mbc, c, p, fl));
			double d1 = (view.P[a] - view.P[mbc]).Length ();
			double d2 = (view.P[b] - view.P[mca]).Length ();
			if (d1 <= d2) {
				out.push_back (Face (a, b, mbc, p, fl));
				out.push_back (Face (a, mbc, mca, p, fl));
			} else {
				out.push_back (Face (a, b, mca, p, fl));
				out.push_back (Face (b, mbc, mca, p, fl));
			}
		}
	}
	view.Faces.swap (out);
}

static int
Subdivide_Views (std::vector<MeshView> &views, const Region &region, double edge, int rounds, size_t max_faces)
{
	int total = 0;
	for (int round = 0; round < rounds; round ++) {
		std::set<PosEdge> marked;
		for (size_t v = 0; v < views.size (); v ++) {
			MeshView &view = views[v];
			for (size_t f = 0; f < view.Faces.size (); f ++) {
				const Face &face = view.Faces[f];
				bool in = region.All;
				for (int k = 0; k < 3 && !in; k ++) {
					in = region.Inside (view.P[face.V[k]]);
				}
				if (!in) {
					Vec3 c = (view.P[face.V[0]] + view.P[face.V[1]] + view.P[face.V[2]]) * (1.0 / 3.0);
					in = region.Inside (c);
				}
				if (!in) {
					continue;
				}
				for (int k = 0; k < 3; k ++) {
					const Vec3 &a = view.P[face.V[k]];
					const Vec3 &b = view.P[face.V[(k + 1) % 3]];
					if ((a - b).Length () > edge) {
						marked.insert (Make_Pos_Edge (a, b));
					}
				}
			}
		}
		if (marked.empty ()) {
			break;
		}
		size_t faces = 0;
		for (size_t v = 0; v < views.size (); v ++) {
			size_t before = views[v].Faces.size ();
			Split_Marked (views[v], marked);
			total += (int)(views[v].Faces.size () - before);
			faces += views[v].Faces.size ();
		}
		if (faces > max_faces) {
			break;
		}
	}
	return total;
}

static double
Hash_2D (int x, int y, int seed)
{
	u32 h = (u32)x * 374761393u + (u32)y * 668265263u + (u32)seed * 2246822519u;
	h = (h ^ (h >> 13)) * 1274126177u;
	h ^= h >> 16;
	return (h & 0xFFFFFF) / (double)0xFFFFFF * 2.0 - 1.0;
}

static double
Value_Noise (double x, double y, int seed)
{
	int ix = (int)::floor (x);
	int iy = (int)::floor (y);
	double fx = x - ix;
	double fy = y - iy;
	double sx = fx * fx * (3 - 2 * fx);
	double sy = fy * fy * (3 - 2 * fy);
	double a = Hash_2D (ix, iy, seed);
	double b = Hash_2D (ix + 1, iy, seed);
	double c = Hash_2D (ix, iy + 1, seed);
	double d = Hash_2D (ix + 1, iy + 1, seed);
	return (a + (b - a) * sx) + ((c + (d - c) * sx) - (a + (b - a) * sx)) * sy;
}

static double
Fractal_Noise (double x, double y, int seed, int octaves)
{
	double sum = 0, amp = 1, norm = 0;
	for (int o = 0; o < octaves; o ++) {
		sum += Value_Noise (x, y, seed + o * 1013) * amp;
		norm += amp;
		amp *= 0.5;
		x *= 2;
		y *= 2;
	}
	return sum / norm;
}

static bool
Path_Height (const std::vector<Vec3> &path, const Vec3 &p, double &z)
{
	double best = 1e30;
	for (size_t index = 0; index + 1 < path.size (); index ++) {
		const Vec3 &a = path[index];
		const Vec3 &b = path[index + 1];
		double dx = b.X - a.X, dy = b.Y - a.Y;
		double len2 = dx * dx + dy * dy;
		double t = len2 > 1e-12 ? ((p.X - a.X) * dx + (p.Y - a.Y) * dy) / len2 : 0;
		t = std::max (0.0, std::min (1.0, t));
		double cx = a.X + dx * t, cy = a.Y + dy * t;
		double d = (p.X - cx) * (p.X - cx) + (p.Y - cy) * (p.Y - cy);
		if (d < best) {
			best = d;
			z = a.Z + (b.Z - a.Z) * t;
		}
	}
	return best < 1e29;
}

struct BuildVertex
{
	Vec3	P;
	Vec3	N;
	double U, V;
};

struct BuildFace
{
	u32	V[3];
	u32	Slot;
};

class Builder
{
public:
	Builder (double uv_scale) : Scale (uv_scale > 1e-6 ? uv_scale : 4.0) {}

	void Poly (std::vector<Vec3> pts, const Vec3 &hint, u32 slot)
	{
		if (pts.size () < 3) {
			return;
		}
		Vec3 n (0, 0, 0);
		for (size_t k = 0; k < pts.size (); k ++) {
			const Vec3 &a = pts[k];
			const Vec3 &b = pts[(k + 1) % pts.size ()];
			n = n + Vec3 ((a.Y - b.Y) * (a.Z + b.Z), (a.Z - b.Z) * (a.X + b.X), (a.X - b.X) * (a.Y + b.Y));
		}
		if (n.Length () < 1e-9) {
			return;
		}
		n = n.Normalized ();
		if (Dot (n, hint) < 0) {
			std::reverse (pts.begin (), pts.end ());
			n = -n;
		}
		Vec3 ua, va;
		Plane_Axes (n, ua, va);
		u32 base = (u32)Verts.size ();
		for (size_t k = 0; k < pts.size (); k ++) {
			BuildVertex bv;
			bv.P = pts[k];
			bv.N = n;
			bv.U = Dot (pts[k], ua) / Scale;
			bv.V = Dot (pts[k], va) / Scale;
			Verts.push_back (bv);
		}
		std::vector<Vec3> flat;
		for (size_t k = 0; k < pts.size (); k ++) {
			flat.push_back (Vec3 (Dot (pts[k], ua), Dot (pts[k], va), 0));
		}
		std::vector<int> tris;
		Ear_Clip (flat, tris);
		for (size_t k = 0; k + 2 < tris.size (); k += 3) {
			BuildFace f = { { base + tris[k], base + tris[k + 1], base + tris[k + 2] }, slot };
			Faces.push_back (f);
		}
	}

	void Grid (double x0, double y0, double x1, double y1, double z, double cell,
				  const std::vector<Vec3> &outline, u32 slot)
	{
		int nx = std::max (1, (int)::ceil ((x1 - x0) / cell - 1e-6));
		int ny = std::max (1, (int)::ceil ((y1 - y0) / cell - 1e-6));
		double dx = (x1 - x0) / nx, dy = (y1 - y0) / ny;
		std::vector<int> index ((nx + 1) * (ny + 1), -1);
		for (int j = 0; j < ny; j ++) {
			for (int i = 0; i < nx; i ++) {
				if (!outline.empty () && !Inside_2D (outline, x0 + (i + 0.5) * dx, y0 + (j + 0.5) * dy)) {
					continue;
				}
				int corner[4] = { j * (nx + 1) + i, j * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i };
				int ci[4] = { i, i + 1, i + 1, i };
				int cj[4] = { j, j, j + 1, j + 1 };
				for (int k = 0; k < 4; k ++) {
					if (index[corner[k]] < 0) {
						BuildVertex bv;
						bv.P = Vec3 (x0 + ci[k] * dx, y0 + cj[k] * dy, z);
						bv.N = Vec3 (0, 0, 1);
						bv.U = bv.P.X / Scale;
						bv.V = bv.P.Y / Scale;
						index[corner[k]] = (int)Verts.size ();
						Verts.push_back (bv);
					}
				}
				if (((i + j) & 1) == 0) {
					BuildFace a = { { (u32)index[corner[0]], (u32)index[corner[1]], (u32)index[corner[2]] }, slot };
					BuildFace b = { { (u32)index[corner[0]], (u32)index[corner[2]], (u32)index[corner[3]] }, slot };
					Faces.push_back (a);
					Faces.push_back (b);
				} else {
					BuildFace a = { { (u32)index[corner[0]], (u32)index[corner[1]], (u32)index[corner[3]] }, slot };
					BuildFace b = { { (u32)index[corner[1]], (u32)index[corner[2]], (u32)index[corner[3]] }, slot };
					Faces.push_back (a);
					Faces.push_back (b);
				}
			}
		}
	}

	static bool Inside_2D (const std::vector<Vec3> &poly, double x, double y)
	{
		bool inside = false;
		for (size_t a = 0, b = poly.size () - 1; a < poly.size (); b = a ++) {
			if ((poly[a].Y > y) != (poly[b].Y > y) &&
				 x < (poly[b].X - poly[a].X) * (y - poly[a].Y) / (poly[b].Y - poly[a].Y) + poly[a].X)
			{
				inside = !inside;
			}
		}
		return inside;
	}

	static void Plane_Axes (const Vec3 &n, Vec3 &ua, Vec3 &va)
	{
		double ax = ::fabs (n.X), ay = ::fabs (n.Y), az = ::fabs (n.Z);
		if (az >= ax && az >= ay) {
			ua = Vec3 (1, 0, 0);
			va = Vec3 (0, n.Z >= 0 ? 1 : -1, 0);
		} else if (ax >= ay) {
			ua = Vec3 (0, n.X >= 0 ? 1 : -1, 0);
			va = Vec3 (0, 0, 1);
		} else {
			ua = Vec3 (n.Y >= 0 ? -1 : 1, 0, 0);
			va = Vec3 (0, 0, 1);
		}
		ua = (ua - n * Dot (ua, n)).Normalized ();
		va = Cross (n, ua).Normalized ();
	}

	static void Ear_Clip (const std::vector<Vec3> &poly, std::vector<int> &tris)
	{
		double area = 0;
		for (size_t k = 0; k < poly.size (); k ++) {
			const Vec3 &a = poly[k];
			const Vec3 &b = poly[(k + 1) % poly.size ()];
			area += a.X * b.Y - b.X * a.Y;
		}
		std::vector<int> left;
		for (size_t k = 0; k < poly.size (); k ++) {
			left.push_back ((int)k);
		}
		double sign = area >= 0 ? 1.0 : -1.0;
		int guard = 0;
		while (left.size () > 3 && guard ++ < 100000) {
			bool clipped = false;
			for (size_t k = 0; k < left.size () && !clipped; k ++) {
				int ia = left[(k + left.size () - 1) % left.size ()];
				int ib = left[k];
				int ic = left[(k + 1) % left.size ()];
				const Vec3 &a = poly[ia], &b = poly[ib], &c = poly[ic];
				double cross = ((b.X - a.X) * (c.Y - a.Y) - (b.Y - a.Y) * (c.X - a.X)) * sign;
				if (cross <= 1e-12) {
					continue;
				}
				bool contains = false;
				for (size_t m = 0; m < left.size () && !contains; m ++) {
					int ip = left[m];
					if (ip == ia || ip == ib || ip == ic) {
						continue;
					}
					const Vec3 &p = poly[ip];
					double d1 = ((b.X - a.X) * (p.Y - a.Y) - (b.Y - a.Y) * (p.X - a.X)) * sign;
					double d2 = ((c.X - b.X) * (p.Y - b.Y) - (c.Y - b.Y) * (p.X - b.X)) * sign;
					double d3 = ((a.X - c.X) * (p.Y - c.Y) - (a.Y - c.Y) * (p.X - c.X)) * sign;
					contains = d1 >= 0 && d2 >= 0 && d3 >= 0;
				}
				if (contains) {
					continue;
				}
				tris.push_back (ia);
				tris.push_back (ib);
				tris.push_back (ic);
				left.erase (left.begin () + k);
				clipped = true;
			}
			if (!clipped) {
				break;
			}
		}
		if (left.size () == 3) {
			tris.push_back (left[0]);
			tris.push_back (left[1]);
			tris.push_back (left[2]);
		}
	}

	void Hexahedron (const Vec3 b[4], const Vec3 t[4], bool inside, u32 top_slot, u32 bottom_slot, u32 side_slot,
						  bool want_top, bool want_bottom, bool want_sides)
	{
		Vec3 center (0, 0, 0);
		for (int k = 0; k < 4; k ++) {
			center = center + b[k] + t[k];
		}
		center = center * (1.0 / 8.0);
		std::vector<std::vector<Vec3> > polys;
		std::vector<u32> slots;
		if (want_top) {
			std::vector<Vec3> p (t, t + 4);
			polys.push_back (p);
			slots.push_back (top_slot);
		}
		if (want_bottom) {
			std::vector<Vec3> p (b, b + 4);
			polys.push_back (p);
			slots.push_back (bottom_slot);
		}
		if (want_sides) {
			for (int k = 0; k < 4; k ++) {
				std::vector<Vec3> p;
				p.push_back (b[k]);
				p.push_back (b[(k + 1) % 4]);
				p.push_back (t[(k + 1) % 4]);
				p.push_back (t[k]);
				polys.push_back (p);
				slots.push_back (side_slot);
			}
		}
		for (size_t k = 0; k < polys.size (); k ++) {
			Vec3 c (0, 0, 0);
			for (size_t m = 0; m < polys[k].size (); m ++) {
				c = c + polys[k][m];
			}
			c = c * (1.0 / polys[k].size ());
			Vec3 out = (c - center).Normalized ();
			Remove_Degenerate (polys[k]);
			Poly (polys[k], inside ? -out : out, slots[k]);
		}
	}

	static void Remove_Degenerate (std::vector<Vec3> &p)
	{
		std::vector<Vec3> out;
		for (size_t k = 0; k < p.size (); k ++) {
			if (out.empty () || (p[k] - out.back ()).Length () > 1e-5) {
				out.push_back (p[k]);
			}
		}
		while (out.size () > 1 && (out.front () - out.back ()).Length () <= 1e-5) {
			out.pop_back ();
		}
		p.swap (out);
	}

	void Tube (const Vec3 &from, const Vec3 &to, double radius, int sides, double arc_degrees, double start_degrees,
				  bool inside, u32 slot)
	{
		Vec3 dir = (to - from).Normalized ();
		Vec3 right = Cross (dir, Vec3 (0, 0, 1));
		if (right.Length () < 1e-6) {
			right = Vec3 (1, 0, 0);
		}
		right = right.Normalized ();
		Vec3 up = Cross (right, dir).Normalized ();
		double length = (to - from).Length ();
		bool full = arc_degrees >= 359.999;
		int count = full ? sides + 1 : sides + 1;
		u32 base = (u32)Verts.size ();
		for (int k = 0; k < count; k ++) {
			double a = (start_degrees + arc_degrees * k / sides) * PI / 180.0;
			Vec3 radial = right * ::cos (a) + up * ::sin (a);
			for (int end = 0; end < 2; end ++) {
				BuildVertex bv;
				bv.P = (end ? to : from) + radial * radius;
				bv.N = inside ? -radial : radial;
				bv.U = (radius * arc_degrees * PI / 180.0) * k / sides / Scale;
				bv.V = (end ? length : 0.0) / Scale;
				Verts.push_back (bv);
			}
		}
		for (int k = 0; k < sides; k ++) {
			u32 a0 = base + k * 2, a1 = a0 + 1, b0 = base + (k + 1) * 2, b1 = b0 + 1;
			Vec3 n = Cross (Verts[b0].P - Verts[a0].P, Verts[b1].P - Verts[a0].P);
			bool flip = Dot (n, Verts[a0].N + Verts[b0].N) < 0;
			BuildFace f1 = { { a0, flip ? b1 : b0, flip ? b0 : b1 }, slot };
			BuildFace f2 = { { a0, flip ? a1 : b1, flip ? b1 : a1 }, slot };
			Faces.push_back (f1);
			Faces.push_back (f2);
		}
	}

	double						Scale;
	std::vector<BuildVertex>	Verts;
	std::vector<BuildFace>		Faces;
};

static const Chunk *
Find_Template (const ModelClass &model, const std::string &like, std::string &error)
{
	if (!like.empty ()) {
		int top = model.Find_Mesh (like);
		if (top < 0) {
			error = "like=" + like + ": there is no such mesh";
			return NULL;
		}
		return &model.Top[top];
	}
	const Chunk *best = NULL;
	u32 best_tris = 0;
	std::vector<int> meshes = model.Mesh_Indices ();
	for (size_t index = 0; index < meshes.size (); index ++) {
		const Chunk &mesh = model.Top[meshes[index]];
		const Chunk *header = mesh.Find (0x1F);
		u32 attrs = Get_U32 (header->Data, 4);
		if ((attrs & (FLAG_HIDDEN | FLAG_GEOMETRY)) != 0) {
			continue;
		}
		bool textured = mesh.Find (0x30) != NULL;
		for (size_t k = 0; k < mesh.Children.size () && !textured; k ++) {
			textured = Is_Prelit_Container (mesh.Children[k].Id) && mesh.Children[k].Find (0x30) != NULL;
		}
		u32 tris = Get_U32 (header->Data, 40);
		if (textured && tris > best_tris) {
			best = &mesh;
			best_tris = tris;
		}
	}
	return best;
}

static Chunk
Default_Vertex_Material (void)
{
	Chunk vm = Chunk::Make_Container (0x2B);
	std::string name = "MeshEdit";
	Chunk nm (0x2C, std::vector<u8> (name.begin (), name.end ()));
	nm.Data.push_back (0);
	std::vector<u8> info (32, 0);
	info[4] = info[5] = info[6] = 255;
	info[8] = info[9] = info[10] = 255;
	Set_F32 (info, 20, 1.0);
	Set_F32 (info, 24, 1.0);
	vm.Children.push_back (nm);
	vm.Children.push_back (Chunk (0x2D, info));
	return vm;
}

static std::vector<u8>
Default_Shader (void)
{
	std::vector<u8> s (16, 0);
	s[0] = 3;
	s[1] = 1;
	s[3] = 0;
	s[5] = 1;
	s[7] = 1;
	s[8] = 1;
	return s;
}

static void
Add_Materials (Chunk &mesh, const Chunk *tpl, const std::vector<std::string> &textures, const Builder &b,
					const u8 color[4], bool alpha)
{
	std::vector<u32> holders;
	if (tpl != NULL) {
		for (size_t k = 0; k < tpl->Children.size (); k ++) {
			if (Is_Prelit_Container (tpl->Children[k].Id)) {
				holders.push_back (tpl->Children[k].Id);
			}
		}
	}
	if (holders.empty ()) {
		holders.push_back (0);
	}
	u32 nv = (u32)b.Verts.size ();
	u32 nt = (u32)b.Faces.size ();
	for (size_t h = 0; h < holders.size (); h ++) {
		const Chunk *source = tpl;
		if (tpl != NULL && holders[h] != 0) {
			source = tpl->Find (holders[h]);
		}
		Chunk vmats = Chunk::Make_Container (0x2A, false);
		const Chunk *src_vm = source != NULL ? source->Find (0x2A) : NULL;
		if (src_vm != NULL && src_vm->Find (0x2B) != NULL) {
			vmats.Flag = src_vm->Flag;
			vmats.Children.push_back (*src_vm->Find (0x2B));
		} else {
			vmats.Children.push_back (Default_Vertex_Material ());
		}
		std::vector<u8> shader = Default_Shader ();
		const Chunk *src_sh = source != NULL ? source->Find (0x29) : NULL;
		if (src_sh != NULL && src_sh->Data.size () >= 16) {
			shader.assign (src_sh->Data.begin (), src_sh->Data.begin () + 16);
		}
		shader[5] = 1;
		shader[8] = 1;
		shader[9] = 0;
		shader[10] = 0;
		shader[13] = 0;
		shader[14] = 0;
		if (!alpha) {
			shader[3] = 0;
			shader[7] = 1;
			shader[12] = 0;
		}
		Chunk tex_list = Chunk::Make_Container (0x30);
		for (size_t t = 0; t < textures.size (); t ++) {
			Chunk tex = Chunk::Make_Container (0x31);
			Chunk name (0x32, std::vector<u8> (textures[t].begin (), textures[t].end ()));
			name.Data.push_back (0);
			tex.Children.push_back (name);
			tex_list.Children.push_back (tex);
		}
		std::vector<u8> info;
		Append_U32 (info, 1);
		Append_U32 (info, 1);
		Append_U32 (info, 1);
		Append_U32 (info, (u32)textures.size ());

		Chunk stage = Chunk::Make_Container (0x48, false);
		std::vector<u8> ids;
		if (textures.size () <= 1) {
			Append_U32 (ids, 0);
		} else {
			for (u32 f = 0; f < nt; f ++) {
				Append_U32 (ids, b.Faces[f].Slot);
			}
		}
		stage.Children.push_back (Chunk (0x49, ids));
		std::vector<u8> uvs;
		for (u32 v = 0; v < nv; v ++) {
			Append_F32 (uvs, b.Verts[v].U);
			Append_F32 (uvs, b.Verts[v].V);
		}
		stage.Children.push_back (Chunk (0x4A, uvs));

		Chunk pass = Chunk::Make_Container (0x38, false);
		std::vector<u8> zero;
		Append_U32 (zero, 0);
		pass.Children.push_back (Chunk (0x39, zero));
		pass.Children.push_back (Chunk (0x3A, zero));
		std::vector<u8> colors;
		for (u32 v = 0; v < nv; v ++) {
			colors.insert (colors.end (), color, color + 4);
		}
		pass.Children.push_back (Chunk (0x3B, colors));
		if (!textures.empty ()) {
			pass.Children.push_back (stage);
		}

		std::vector<Chunk> blocks;
		blocks.push_back (Chunk (0x28, info));
		blocks.push_back (vmats);
		blocks.push_back (Chunk (0x29, shader));
		if (!textures.empty ()) {
			blocks.push_back (tex_list);
		}
		blocks.push_back (pass);
		if (holders[h] == 0) {
			mesh.Children.insert (mesh.Children.end (), blocks.begin (), blocks.end ());
		} else {
			Chunk holder = Chunk::Make_Container (holders[h]);
			holder.Children = blocks;
			mesh.Children.push_back (holder);
		}
	}
}

static Chunk
Make_Mesh (const ModelClass &model, const Chunk *tpl, const std::string &name, const Builder &b,
			  const Mat &inv, u32 attrs, u32 surface, const std::vector<std::string> &textures, const u8 color[4], bool alpha)
{
	Chunk mesh = Chunk::Make_Container (0);
	u32 nv = (u32)b.Verts.size ();
	u32 nt = (u32)b.Faces.size ();

	std::vector<u8> header (116, 0);
	if (tpl != NULL && tpl->Find (0x1F) != NULL && tpl->Find (0x1F)->Data.size () >= 116) {
		header.assign (tpl->Find (0x1F)->Data.begin (), tpl->Find (0x1F)->Data.begin () + 116);
	} else {
		Set_U32 (header, 0, 0x00040002);
		Set_U32 (header, 68, 3);
		Set_U32 (header, 72, 1);
	}
	Set_U32 (header, 4, attrs);
	Set_Fixed_String (header, 8, 16, name);
	Set_Fixed_String (header, 24, 16, model.Container_Name ());
	Set_U32 (header, 48, 1);
	Set_U32 (header, 52, 0);
	Set_U32 (header, 56, 0);
	mesh.Children.push_back (Chunk (0x1F, header));

	std::vector<u8> pos, nrm, tri, shade;
	std::vector<Vec3> local (nv);
	Mat normal_m = inv;
	for (u32 v = 0; v < nv; v ++) {
		local[v] = inv.Point (b.Verts[v].P);
		Vec3 n = inv.Direction (b.Verts[v].N).Normalized ();
		Append_F32 (pos, local[v].X); Append_F32 (pos, local[v].Y); Append_F32 (pos, local[v].Z);
		Append_F32 (nrm, n.X); Append_F32 (nrm, n.Y); Append_F32 (nrm, n.Z);
		Append_U32 (shade, v);
	}
	(void)normal_m;
	for (u32 f = 0; f < nt; f ++) {
		const BuildFace &face = b.Faces[f];
		Append_U32 (tri, face.V[0]);
		Append_U32 (tri, face.V[1]);
		Append_U32 (tri, face.V[2]);
		Append_U32 (tri, surface);
		Vec3 n = Cross (local[face.V[1]] - local[face.V[0]], local[face.V[2]] - local[face.V[0]]).Normalized ();
		Append_F32 (tri, n.X); Append_F32 (tri, n.Y); Append_F32 (tri, n.Z);
		Append_F32 (tri, Dot (n, local[face.V[0]]));
	}
	std::vector<u8> &hd = mesh.Children[0].Data;
	Set_U32 (hd, 40, nt);
	Set_U32 (hd, 44, nv);
	Vec3 mn = nv ? local[0] : Vec3 (), mx = mn;
	for (u32 v = 1; v < nv; v ++) {
		mn = Vec3 (std::min (mn.X, local[v].X), std::min (mn.Y, local[v].Y), std::min (mn.Z, local[v].Z));
		mx = Vec3 (std::max (mx.X, local[v].X), std::max (mx.Y, local[v].Y), std::max (mx.Z, local[v].Z));
	}
	Vec3 center = (mn + mx) * 0.5;
	double radius = 0;
	for (u32 v = 0; v < nv; v ++) {
		radius = std::max (radius, (local[v] - center).Length ());
	}
	Set_F32 (hd, 76, mn.X); Set_F32 (hd, 80, mn.Y); Set_F32 (hd, 84, mn.Z);
	Set_F32 (hd, 88, mx.X); Set_F32 (hd, 92, mx.Y); Set_F32 (hd, 96, mx.Z);
	Set_F32 (hd, 100, center.X); Set_F32 (hd, 104, center.Y); Set_F32 (hd, 108, center.Z);
	Set_F32 (hd, 112, radius);
	mesh.Children.push_back (Chunk (0x02, pos));
	mesh.Children.push_back (Chunk (0x03, nrm));
	mesh.Children.push_back (Chunk (0x20, tri));
	mesh.Children.push_back (Chunk (0x22, shade));
	Add_Materials (mesh, tpl, textures, b, color, alpha);
	return mesh;
}

static bool
Box_From_Params (const MeshParams &params, HostClass &host, Vec3 &center, Vec3 &half, Mat &rot, std::string &error)
{
	double heading = params.Number ("heading", 0) * PI / 180.0;
	double pitch = params.Number ("pitch", 0) * PI / 180.0;
	double roll = params.Number ("roll", 0) * PI / 180.0;
	rot = Mat::Rotation_Z (heading) * Mat::Rotation_Y (pitch) * Mat::Rotation_X (roll);
	Vec3 mn, mx, size;
	if (params.Has ("zone")) {
		Mat tm;
		if (!host.Zone_Box (params.Get ("zone"), tm, half, error)) {
			return false;
		}
		center = tm.Get_Translation ();
		rot = tm;
		for (int col = 0; col < 3; col ++) {
			Vec3 axis (rot.M[0][col], rot.M[1][col], rot.M[2][col]);
			axis = axis.Normalized ();
			rot.M[0][col] = axis.X; rot.M[1][col] = axis.Y; rot.M[2][col] = axis.Z;
		}
		rot.M[0][3] = rot.M[1][3] = rot.M[2][3] = 0;
		return true;
	}
	if (Lower (params.Get ("shape")) == "selection") {
		if (!host.Selection_Box (mn, mx, error)) {
			return false;
		}
		center = (mn + mx) * 0.5;
		half = (mx - mn) * 0.5;
		return true;
	}
	if (params.Vector ("min", mn, error) && params.Vector ("max", mx, error)) {
		center = (mn + mx) * 0.5;
		half = Vec3 (::fabs (mx.X - mn.X), ::fabs (mx.Y - mn.Y), ::fabs (mx.Z - mn.Z)) * 0.5;
		return true;
	}
	if (params.Vector ("center", center, error) && params.Vector ("size", size, error)) {
		half = Vec3 (::fabs (size.X), ::fabs (size.Y), ::fabs (size.Z)) * 0.5;
		return true;
	}
	if (error.empty ()) {
		error = "a box needs min= and max=, center= and size=, zone=<id> or shape=selection";
	}
	return false;
}

static void
Box_Corners (const Vec3 &c, const Vec3 &h, const Mat &rot, Vec3 b[4], Vec3 t[4])
{
	static const double sx[4] = { -1, 1, 1, -1 };
	static const double sy[4] = { -1, -1, 1, 1 };
	for (int k = 0; k < 4; k ++) {
		b[k] = c + rot.Direction (Vec3 (sx[k] * h.X, sy[k] * h.Y, -h.Z));
		t[k] = c + rot.Direction (Vec3 (sx[k] * h.X, sy[k] * h.Y, h.Z));
	}
}

static std::string
Skipped_Json (const std::vector<std::string> &skipped)
{
	return Json_String_List (skipped);
}

static bool
Clip_Solid (const std::string &command, int mode, ModelClass &model, const MeshParams &params, const Region &region, std::string &result, std::string &error)
{
	if (mode == 2) {
		error = "split with shape=inside is not supported: mesh-duplicate the mesh, then cut one copy and crop the other";
		return false;
	}
	double edge = params.Number ("edge", 0.5);
	if (edge < 0.05) {
		error = "edge= must be at least 0.05";
		return false;
	}
	int rounds = std::max (1, std::min (16, params.Integer ("rounds", 10)));
	std::vector<MeshView> views;
	std::vector<std::string> skipped;
	if (!Open_Views (model, params, &region, 0.01, views, skipped, error)) {
		return false;
	}
	int total = 0;
	int added = 0;
	std::vector<std::string> touched, emptied;
	for (size_t v = 0; v < views.size (); v ++) {
		MeshView &view = views[v];
		std::vector<Face> original = view.Faces;
		for (int round = 0; round < rounds; round ++) {
			std::set<PosEdge> marked;
			for (size_t f = 0; f < view.Faces.size (); f ++) {
				const Face &face = view.Faces[f];
				const Vec3 &a = view.P[face.V[0]], &b = view.P[face.V[1]], &c = view.P[face.V[2]];
				Vec3 mn (std::min (a.X, std::min (b.X, c.X)), std::min (a.Y, std::min (b.Y, c.Y)), std::min (a.Z, std::min (b.Z, c.Z)));
				Vec3 mx (std::max (a.X, std::max (b.X, c.X)), std::max (a.Y, std::max (b.Y, c.Y)), std::max (a.Z, std::max (b.Z, c.Z)));
				if (region.Box_Outside (mn, mx)) {
					continue;
				}
				int in = (region.Inside (a) ? 1 : 0) + (region.Inside (b) ? 1 : 0) + (region.Inside (c) ? 1 : 0) +
							(region.Inside ((a + b + c) * (1.0 / 3.0)) ? 1 : 0);
				if (in == 0 || in == 4) {
					continue;
				}
				for (int k = 0; k < 3; k ++) {
					const Vec3 &p = view.P[face.V[k]];
					const Vec3 &q = view.P[face.V[(k + 1) % 3]];
					if ((p - q).Length () > edge) {
						marked.insert (Make_Pos_Edge (p, q));
					}
				}
			}
			if (marked.empty ()) {
				break;
			}
			size_t before = view.Faces.size ();
			Split_Marked (view, marked);
			added += (int)(view.Faces.size () - before);
		}
		std::vector<Face> keep;
		int changed = 0;
		for (size_t f = 0; f < view.Faces.size (); f ++) {
			const Face &face = view.Faces[f];
			bool in = region.Inside ((view.P[face.V[0]] + view.P[face.V[1]] + view.P[face.V[2]]) * (1.0 / 3.0));
			if (in == (mode == 1)) {
				keep.push_back (face);
			} else {
				changed ++;
			}
		}
		if (changed == 0) {
			view.Faces = original;
			if (view.Grew ()) {
				view.Drop_New_Vertices ();
			}
			continue;
		}
		total += changed;
		view.Faces.swap (keep);
		touched.push_back (view.Name);
		if (view.Commit () == 0) {
			emptied.push_back (view.Name);
		}
	}
	if (total == 0) {
		error = "no triangle of the chosen meshes is inside the solid (nothing changed)";
		return false;
	}
	Remove_Empty_Meshes (model, emptied);
	ResultWriter w;
	w.String ("edit", command);
	w.String ("region", region.Description);
	w.Number ("triangles_removed", total);
	w.Number ("triangles_added_at_the_edge", added);
	w.Raw ("meshes", Json_String_List (touched));
	if (!emptied.empty ()) {
		w.Raw ("meshes_removed_empty", Json_String_List (emptied));
	}
	if (!skipped.empty ()) {
		w.Raw ("skipped", Skipped_Json (skipped));
	}
	result = w.Done ();
	return true;
}

static bool
Edit_Clip (const std::string &command, ModelClass &model, const MeshParams &params, HostClass &host, std::string &result, std::string &error)
{
	Region region;
	if (!Build_Region (params, host, region, error)) {
		return false;
	}
	int mode = command == "cut" ? 0 : (command == "crop" ? 1 : 2);
	if (mode == 0 && params.Bool ("invert", false)) {
		mode = 1;
	}
	if (mode == 1 && !region.Is_Convex ()) {
		error = "crop (cut with invert=true) needs a convex region; this shape is made of several pieces";
		return false;
	}
	std::string into = params.Get ("into");
	if (mode == 2 && !into.empty () && !Valid_Mesh_Name (into, error)) {
		return false;
	}
	if (region.Solid) {
		return Clip_Solid (command, mode, model, params, region, result, error);
	}
	struct SteepReset { ~SteepReset (void) { SplitSteepCos = -1; } } steep_reset;
	if (params.Has ("steep")) {
		if (mode != 2) {
			error = "steep= works with split only";
			return false;
		}
		SplitSteepCos = ::cos (params.Number ("steep", 45) * PI / 180.0);
	}
	std::vector<MeshView> views;
	std::vector<std::string> skipped;
	if (!Open_Views (model, params, mode == 1 ? NULL : &region, 0.01, views, skipped, error)) {
		return false;
	}
	std::vector<Chunk> originals;
	std::vector<Mat> original_world;
	std::vector<int> original_bone;
	if (mode == 2 && !into.empty ()) {
		for (size_t v = 0; v < views.size (); v ++) {
			originals.push_back (*views[v].M);
			original_world.push_back (views[v].World);
			original_bone.push_back (model.Mesh_Bone (views[v].TopIndex));
		}
	}

	int plane_ids = 0;
	int total = 0;
	std::vector<std::string> touched, emptied;
	std::vector<int> moved_views;
	for (size_t v = 0; v < views.size (); v ++) {
		int changed = Clip_View (views[v], region, mode, plane_ids);
		if (changed == 0) {
			continue;
		}
		total += changed;
		touched.push_back (views[v].Name);
		if (mode == 2 && !into.empty ()) {
			std::vector<Face> keep;
			for (size_t f = 0; f < views[v].Faces.size (); f ++) {
				if (!views[v].Faces[f].Flag) {
					keep.push_back (views[v].Faces[f]);
				}
			}
			views[v].Faces = keep;
			moved_views.push_back ((int)v);
		}
	}
	if (total == 0) {
		error = "no triangle of the chosen meshes is inside the region (nothing changed)";
		return false;
	}

	std::vector<Chunk> new_meshes;
	std::vector<std::string> new_names;
	std::vector<int> new_bones;
	for (size_t m = 0; m < moved_views.size (); m ++) {
		int v = moved_views[m];
		ModelClass part;
		part.Top.push_back (originals[v]);
		MeshView view;
		std::string why;
		if (!view.Open (part, 0, why)) {
			continue;
		}
		view.World = original_world[v];
		view.Inv = original_world[v].Inverse ();
		std::vector<u8> pos = view.M->Find (0x02)->Data;
		for (u32 i = 0; i < view.P.size (); i ++) {
			view.P[i] = view.World.Point (Vec3 (Get_F32 (pos, i * 12), Get_F32 (pos, i * 12 + 4), Get_F32 (pos, i * 12 + 8)));
		}
		int ids = 0;
		Clip_View (view, region, 2, ids);
		std::vector<Face> inside;
		for (size_t f = 0; f < view.Faces.size (); f ++) {
			if (view.Faces[f].Flag) {
				inside.push_back (view.Faces[f]);
			}
		}
		view.Faces = inside;
		if (view.Commit () == 0) {
			continue;
		}
		std::string name = into;
		int suffix = 1;
		while (model.Find_Mesh (name) >= 0 || std::find (new_names.begin (), new_names.end (), name) != new_names.end ()) {
			char buffer[32];
			::sprintf (buffer, "%s%02d", into.substr (0, 12).c_str (), suffix ++);
			name = buffer;
		}
		Set_Fixed_String (part.Top[0].Find (0x1F)->Data, 8, 16, name);
		new_names.push_back (name);
		new_meshes.push_back (part.Top[0]);
		new_bones.push_back (original_bone[v]);
	}

	for (size_t v = 0; v < views.size (); v ++) {
		bool is_touched = std::find (touched.begin (), touched.end (), views[v].Name) != touched.end ();
		if (!is_touched && views[v].Grew ()) {
			views[v].Drop_New_Vertices ();
			continue;
		}
		if (is_touched && views[v].Commit () == 0) {
			emptied.push_back (views[v].Name);
		}
	}
	for (size_t m = 0; m < new_meshes.size (); m ++) {
		model.Top.insert (model.Top.begin () + (model.Mesh_Indices ().back () + 1), new_meshes[m]);
		model.Attach_Mesh (new_names[m], new_bones[m]);
	}
	Remove_Empty_Meshes (model, emptied);

	ResultWriter w;
	w.String ("edit", command);
	w.String ("region", region.Description);
	w.Number ("triangles_changed", total);
	w.Raw ("meshes", Json_String_List (touched));
	if (!emptied.empty ()) {
		w.Raw ("meshes_removed_empty", Json_String_List (emptied));
	}
	if (!new_names.empty ()) {
		w.Raw ("new_meshes", Json_String_List (new_names));
	}
	if (!skipped.empty ()) {
		w.Raw ("skipped", Skipped_Json (skipped));
	}
	result = w.Done ();
	return true;
}

static bool
Edit_Delete_Faces (ModelClass &model, const MeshParams &params, HostClass &host, std::string &result, std::string &error)
{
	Region region;
	if (!Build_Region (params, host, region, error)) {
		return false;
	}
	std::string mode = Lower (params.Get ("select", "center"));
	if (mode != "center" && mode != "any" && mode != "all") {
		error = "select= is center, any or all";
		return false;
	}
	std::vector<MeshView> views;
	std::vector<std::string> skipped;
	if (!Open_Views (model, params, &region, 0.01, views, skipped, error)) {
		return false;
	}
	int total = 0;
	std::vector<std::string> touched, emptied;
	for (size_t v = 0; v < views.size (); v ++) {
		MeshView &view = views[v];
		std::vector<Face> keep;
		for (size_t f = 0; f < view.Faces.size (); f ++) {
			const Face &face = view.Faces[f];
			int in = 0;
			for (int k = 0; k < 3; k ++) {
				in += region.Inside (view.P[face.V[k]]) ? 1 : 0;
			}
			bool del;
			if (mode == "any") {
				del = in > 0;
			} else if (mode == "all") {
				del = in == 3;
			} else {
				del = region.Inside ((view.P[face.V[0]] + view.P[face.V[1]] + view.P[face.V[2]]) * (1.0 / 3.0));
			}
			if (del) {
				total ++;
			} else {
				keep.push_back (face);
			}
		}
		if (keep.size () != view.Faces.size ()) {
			view.Faces.swap (keep);
			touched.push_back (view.Name);
			if (view.Commit () == 0) {
				emptied.push_back (view.Name);
			}
		}
	}
	if (total == 0) {
		error = "no triangle matched (nothing changed)";
		return false;
	}
	Remove_Empty_Meshes (model, emptied);
	ResultWriter w;
	w.Number ("triangles_deleted", total);
	w.Raw ("meshes", Json_String_List (touched));
	if (!emptied.empty ()) {
		w.Raw ("meshes_removed_empty", Json_String_List (emptied));
	}
	if (!skipped.empty ()) {
		w.Raw ("skipped", Skipped_Json (skipped));
	}
	result = w.Done ();
	return true;
}

static bool
Edit_Subdivide (ModelClass &model, const MeshParams &params, HostClass &host, std::string &result, std::string &error)
{
	Region region;
	if (!Build_Region (params, host, region, error)) {
		return false;
	}
	double edge = params.Number ("edge", 2.0);
	if (edge < 0.05) {
		error = "edge= (the longest edge to keep, metres) must be at least 0.05";
		return false;
	}
	int rounds = std::max (1, std::min (20, params.Integer ("rounds", 8)));
	size_t max_faces = (size_t)std::max (1000.0, params.Number ("max_triangles", 2000000));
	std::vector<MeshView> views;
	std::vector<std::string> skipped;
	if (!Open_Views (model, params, &region, edge, views, skipped, error)) {
		return false;
	}
	size_t before = 0;
	for (size_t v = 0; v < views.size (); v ++) {
		before += views[v].Faces.size ();
	}
	int added = Subdivide_Views (views, region, edge, rounds, max_faces);
	if (added == 0) {
		error = "no edge in the region is longer than edge=" + Num (edge) + " (nothing changed)";
		return false;
	}
	size_t after = 0;
	std::vector<std::string> touched;
	for (size_t v = 0; v < views.size (); v ++) {
		after += views[v].Faces.size ();
		touched.push_back (views[v].Name);
		views[v].Commit ();
	}
	ResultWriter w;
	w.Number ("triangles_before", (double)before);
	w.Number ("triangles_after", (double)after);
	w.Raw ("meshes", Json_String_List (touched));
	if (after > max_faces) {
		w.String ("note", "stopped at max_triangles");
	}
	if (!skipped.empty ()) {
		w.Raw ("skipped", Skipped_Json (skipped));
	}
	result = w.Done ();
	return true;
}

struct Target_Set
{
	struct Tri { Vec3 A, B, C; };
	std::vector<Tri>	Tris;
	std::vector<Vec3>	Points;
	double				Cell;
	Vec3					Min, Max;
	int					NX, NY;
	std::vector<std::vector<int> >	TriCells, PointCells;

	Target_Set (void) : Cell (8.0), NX (0), NY (0) {}

	void Add (ModelClass &model, int top, bool collision_only)
	{
		MeshView view;
		std::string why;
		if (!view.Open (model, top, why)) {
			return;
		}
		if (collision_only && (view.Attributes () & (FLAG_PHYS | FLAG_VEH)) == 0) {
			return;
		}
		for (size_t f = 0; f < view.Faces.size (); f ++) {
			Tri t = { view.P[view.Faces[f].V[0]], view.P[view.Faces[f].V[1]], view.P[view.Faces[f].V[2]] };
			Tris.push_back (t);
		}
		Points.insert (Points.end (), view.P.begin (), view.P.end ());
	}

	void Cells (double x0, double y0, double x1, double y1, int &i0, int &j0, int &i1, int &j1) const
	{
		i0 = std::max (0, std::min (NX - 1, (int)((x0 - Min.X) / Cell)));
		j0 = std::max (0, std::min (NY - 1, (int)((y0 - Min.Y) / Cell)));
		i1 = std::max (0, std::min (NX - 1, (int)((x1 - Min.X) / Cell)));
		j1 = std::max (0, std::min (NY - 1, (int)((y1 - Min.Y) / Cell)));
	}

	void Finish (void)
	{
		Min = Max = Tris[0].A;
		for (size_t k = 0; k < Points.size (); k ++) {
			Min = Vec3 (std::min (Min.X, Points[k].X), std::min (Min.Y, Points[k].Y), 0);
			Max = Vec3 (std::max (Max.X, Points[k].X), std::max (Max.Y, Points[k].Y), 0);
		}
		double span = std::max (Max.X - Min.X, Max.Y - Min.Y);
		Cell = std::max (2.0, span / 512.0);
		NX = (int)((Max.X - Min.X) / Cell) + 1;
		NY = (int)((Max.Y - Min.Y) / Cell) + 1;
		TriCells.assign (NX * NY, std::vector<int> ());
		PointCells.assign (NX * NY, std::vector<int> ());
		for (size_t t = 0; t < Tris.size (); t ++) {
			const Tri &tri = Tris[t];
			int i0, j0, i1, j1;
			Cells (std::min (tri.A.X, std::min (tri.B.X, tri.C.X)), std::min (tri.A.Y, std::min (tri.B.Y, tri.C.Y)),
					 std::max (tri.A.X, std::max (tri.B.X, tri.C.X)), std::max (tri.A.Y, std::max (tri.B.Y, tri.C.Y)), i0, j0, i1, j1);
			for (int j = j0; j <= j1; j ++) {
				for (int i = i0; i <= i1; i ++) {
					TriCells[j * NX + i].push_back ((int)t);
				}
			}
		}
		for (size_t k = 0; k < Points.size (); k ++) {
			int i0, j0, i1, j1;
			Cells (Points[k].X, Points[k].Y, Points[k].X, Points[k].Y, i0, j0, i1, j1);
			PointCells[j0 * NX + i0].push_back ((int)k);
		}
	}

	bool Height (const Vec3 &q, double max_dz, Vec3 &out) const
	{
		if (q.X < Min.X || q.Y < Min.Y || q.X > Max.X || q.Y > Max.Y) {
			return false;
		}
		int i0, j0, i1, j1;
		Cells (q.X, q.Y, q.X, q.Y, i0, j0, i1, j1);
		const std::vector<int> &list = TriCells[j0 * NX + i0];
		double best = max_dz;
		bool found = false;
		for (size_t k = 0; k < list.size (); k ++) {
			const Tri &t = Tris[list[k]];
			double d = (t.B.X - t.A.X) * (t.C.Y - t.A.Y) - (t.C.X - t.A.X) * (t.B.Y - t.A.Y);
			if (::fabs (d) < 1e-12) {
				continue;
			}
			double u = ((q.X - t.A.X) * (t.C.Y - t.A.Y) - (t.C.X - t.A.X) * (q.Y - t.A.Y)) / d;
			double v = ((t.B.X - t.A.X) * (q.Y - t.A.Y) - (q.X - t.A.X) * (t.B.Y - t.A.Y)) / d;
			if (u < -1e-6 || v < -1e-6 || u + v > 1 + 1e-6) {
				continue;
			}
			double z = t.A.Z + (t.B.Z - t.A.Z) * u + (t.C.Z - t.A.Z) * v;
			if (::fabs (z - q.Z) <= best) {
				best = ::fabs (z - q.Z);
				out = Vec3 (q.X, q.Y, z);
				found = true;
			}
		}
		return found;
	}

	bool Nearest (const Vec3 &q, double max_d, bool xy_only, Vec3 &out) const
	{
		int i0, j0, i1, j1;
		Cells (q.X - max_d, q.Y - max_d, q.X + max_d, q.Y + max_d, i0, j0, i1, j1);
		double best = max_d;
		bool found = false;
		for (int j = j0; j <= j1; j ++) {
			for (int i = i0; i <= i1; i ++) {
				const std::vector<int> &list = PointCells[j * NX + i];
				for (size_t k = 0; k < list.size (); k ++) {
					Vec3 d = Points[list[k]] - q;
					if (xy_only) {
						d.Z = 0;
					}
					double len = d.Length ();
					if (len <= best) {
						best = len;
						out = Points[list[k]];
						found = true;
					}
				}
			}
		}
		return found;
	}
};

static bool
Edit_Deform (ModelClass &model, const MeshParams &params, HostClass &host, std::string &result, std::string &error)
{
	std::string op = Lower (params.Get ("op", params.Get ("_1").c_str ()));
	static const char *ops = "move, raise, flatten, ramp, follow, smooth, noise, scale, rotate, terrace, drape, snap";
	if (op.empty ()) {
		error = std::string ("op= is required: ") + ops;
		return false;
	}

	MeshParams p = params;
	Vec3 from, to;
	bool has_from = params.Vector ("from", from, error);
	bool has_to = params.Vector ("to", to, error);
	if (!error.empty ()) {
		return false;
	}
	if (op == "ramp" && (!has_from || !has_to)) {
		error = "ramp needs from=x,y,z and to=x,y,z (the heights at both ends)";
		return false;
	}
	if (op == "ramp" && !params.Has ("shape") && !params.Has ("zone") && !params.Has ("min") && !params.Has ("size")) {
		if (!params.Has ("width")) {
			error = "ramp needs width= (or a region)";
			return false;
		}
		char text[256];
		::sprintf (text, "%.6f,%.6f,%.6f;%.6f,%.6f,%.6f", from.X, from.Y, from.Z, to.X, to.Y, to.Z);
		p.Set ("shape", "path");
		p.Set ("points", text);
	}
	Region region;
	if (!Build_Region (p, host, region, error)) {
		return false;
	}
	params.Read.insert (p.Read.begin (), p.Read.end ());

	double falloff = params.Number ("falloff", 0);
	std::string curve = Lower (params.Get ("curve", "smooth"));
	double strength = params.Number ("strength", 1.0);
	bool ignore_z = params.Bool ("ignore_z", false);
	if (ignore_z) {
		for (size_t piece = 0; piece < region.Pieces.size (); piece ++) {
			std::vector<Plane> keep;
			for (size_t k = 0; k < region.Pieces[piece].size (); k ++) {
				if (::fabs (region.Pieces[piece][k].N.Z) < 0.99) {
					Plane plane = region.Pieces[piece][k];
					Vec3 n = Vec3 (plane.N.X, plane.N.Y, 0);
					double len = n.Length ();
					if (len > 1e-6) {
						plane.N = n * (1.0 / len);
						plane.D = plane.D / len;
					}
					keep.push_back (plane);
				}
			}
			region.Pieces[piece].swap (keep);
		}
		if (::fabs (region.OutlineDir.Z) > 0.99) {
			region.OutlineLength = 0;
		} else {
			region.Outline.clear ();
		}
		region.Min.Z = -1e30;
		region.Max.Z = 1e30;
	}

	std::vector<MeshView> views;
	std::vector<std::string> skipped;
	if (!Open_Views (model, params, &region, falloff + 0.01, views, skipped, error)) {
		return false;
	}
	Groups groups;
	groups.Build (views, 1e-4);
	size_t gcount = groups.Pos.size ();
	std::vector<double> weight (gcount, 0.0);
	std::vector<bool> moved (gcount, false);
	int affected = 0;
	for (size_t g = 0; g < gcount; g ++) {
		weight[g] = Weight (region, groups.Pos[g], falloff, curve) * strength;
		if (weight[g] > 0) {
			affected ++;
		}
	}
	if (affected == 0) {
		error = "no vertex of the chosen meshes is inside the region (nothing changed)";
		return false;
	}

	Vec3 center (0, 0, 0);
	if (!params.Vector ("center", center, error)) {
		if (!error.empty ()) {
			return false;
		}
		double total = 0;
		for (size_t g = 0; g < gcount; g ++) {
			if (weight[g] >= 1.0 * strength - 1e-9 && weight[g] > 0) {
				center = center + groups.Pos[g];
				total += 1;
			}
		}
		if (total > 0) {
			center = center * (1.0 / total);
		}
	}

	std::vector<Vec3> np = groups.Pos;
	if (op == "move" || op == "raise") {
		Vec3 offset;
		if (op == "raise") {
			double amount = 0;
			if (!params.Number_Required ("amount", amount, error)) {
				return false;
			}
			offset = Vec3 (0, 0, amount);
		} else if (!params.Vector ("offset", offset, error)) {
			if (error.empty ()) {
				error = "move needs offset=x,y,z";
			}
			return false;
		}
		for (size_t g = 0; g < gcount; g ++) {
			np[g] = groups.Pos[g] + offset * weight[g];
		}
	} else if (op == "flatten") {
		double height = 0;
		if (!params.Number_Required ("height", height, error)) {
			return false;
		}
		bool only_down = params.Bool ("only_lower", false);
		bool only_up = params.Bool ("only_raise", false);
		for (size_t g = 0; g < gcount; g ++) {
			double z = groups.Pos[g].Z;
			if ((only_down && z < height) || (only_up && z > height)) {
				continue;
			}
			np[g].Z = z + (height - z) * weight[g];
		}
	} else if (op == "ramp") {
		Vec3 d = to - from;
		double len2 = d.X * d.X + d.Y * d.Y;
		if (len2 < 1e-9) {
			error = "from and to must be apart horizontally";
			return false;
		}
		for (size_t g = 0; g < gcount; g ++) {
			const Vec3 &q = groups.Pos[g];
			double t = ((q.X - from.X) * d.X + (q.Y - from.Y) * d.Y) / len2;
			t = std::max (0.0, std::min (1.0, t));
			double z = from.Z + d.Z * t + params.Number ("offset", 0);
			np[g].Z = q.Z + (z - q.Z) * weight[g];
		}
	} else if (op == "follow") {
		if (region.Path.size () < 2) {
			error = "follow needs shape=path (points= or waypath=)";
			return false;
		}
		double offset = params.Number ("offset", 0);
		for (size_t g = 0; g < gcount; g ++) {
			double z = 0;
			if (weight[g] > 0 && Path_Height (region.Path, groups.Pos[g], z)) {
				np[g].Z = groups.Pos[g].Z + (z + offset - groups.Pos[g].Z) * weight[g];
			}
		}
	} else if (op == "smooth") {
		int iterations = std::max (1, std::min (200, params.Integer ("iterations", 4)));
		bool all_axes = params.Bool ("xy", false);
		std::vector<std::vector<int> > nb;
		groups.Neighbours (views, nb);
		for (int it = 0; it < iterations; it ++) {
			std::vector<Vec3> next = np;
			for (size_t g = 0; g < gcount; g ++) {
				if (weight[g] <= 0 || nb[g].empty ()) {
					continue;
				}
				Vec3 avg (0, 0, 0);
				for (size_t k = 0; k < nb[g].size (); k ++) {
					avg = avg + np[nb[g][k]];
				}
				avg = avg * (1.0 / nb[g].size ());
				double w = std::min (1.0, weight[g]) * 0.5;
				if (all_axes) {
					next[g] = np[g] + (avg - np[g]) * w;
				} else {
					next[g].Z = np[g].Z + (avg.Z - np[g].Z) * w;
				}
			}
			np.swap (next);
		}
	} else if (op == "noise") {
		double amplitude = 0;
		if (!params.Number_Required ("amplitude", amplitude, error)) {
			return false;
		}
		double scale = std::max (0.01, params.Number ("scale", 8.0));
		int seed = params.Integer ("seed", 1);
		int octaves = std::max (1, std::min (8, params.Integer ("octaves", 3)));
		if (Lower (params.Get ("along", "z")) == "normal") {
			std::vector<Vec3> gn (gcount, Vec3 (0, 0, 0));
			for (size_t v = 0; v < views.size (); v ++) {
				const MeshView &view = views[v];
				for (size_t f = 0; f < view.Faces.size (); f ++) {
					double area = 0;
					Vec3 n = view.Face_Normal (view.Faces[f], &area);
					for (int k = 0; k < 3; k ++) {
						int g = groups.Of[v][view.Faces[f].V[k]];
						gn[g] = gn[g] + n * area;
					}
				}
			}
			for (size_t g = 0; g < gcount; g ++) {
				if (weight[g] > 0) {
					Vec3 h (gn[g].X, gn[g].Y, 0);
					if (h.Length () < 1e-9) {
						continue;
					}
					h = h.Normalized ();
					const Vec3 &q = groups.Pos[g];
					double value = 0.5 * Fractal_Noise (q.X / scale, q.Z / scale, seed, octaves) +
										0.5 * Fractal_Noise (q.Y / scale, q.Z / scale, seed + 17, octaves);
					np[g] = np[g] + h * (amplitude * weight[g] * value);
				}
			}
		} else {
			for (size_t g = 0; g < gcount; g ++) {
				if (weight[g] > 0) {
					np[g].Z += amplitude * weight[g] * Fractal_Noise (groups.Pos[g].X / scale, groups.Pos[g].Y / scale, seed, octaves);
				}
			}
		}
	} else if (op == "scale") {
		Vec3 factor;
		if (!params.Vector ("factor", factor, error)) {
			double f = params.Number ("factor", 0);
			if (f == 0) {
				error = "scale needs factor= (a number or x,y,z)";
				return false;
			}
			error.erase ();
			factor = Vec3 (f, f, f);
		}
		for (size_t g = 0; g < gcount; g ++) {
			Vec3 d = groups.Pos[g] - center;
			Vec3 s (d.X * factor.X, d.Y * factor.Y, d.Z * factor.Z);
			np[g] = groups.Pos[g] + ((center + s) - groups.Pos[g]) * weight[g];
		}
	} else if (op == "rotate") {
		double degrees = 0;
		if (!params.Number_Required ("degrees", degrees, error)) {
			return false;
		}
		for (size_t g = 0; g < gcount; g ++) {
			double a = degrees * PI / 180.0 * weight[g];
			Vec3 d = groups.Pos[g] - center;
			np[g] = center + Vec3 (d.X * ::cos (a) - d.Y * ::sin (a), d.X * ::sin (a) + d.Y * ::cos (a), d.Z);
		}
	} else if (op == "drape" || op == "snap") {
		std::vector<int> targets;
		if (!model.Select_Meshes (params.Get ("onto", "*"), targets, error)) {
			return false;
		}
		std::set<int> editing;
		for (size_t v = 0; v < views.size (); v ++) {
			editing.insert (views[v].TopIndex);
		}
		Target_Set target;
		for (size_t t = 0; t < targets.size (); t ++) {
			if (editing.count (targets[t]) == 0) {
				target.Add (model, targets[t], params.Bool ("collision_only", false));
			}
		}
		if (target.Tris.empty ()) {
			error = "onto= names no other mesh to join to (the edited meshes are left out)";
			return false;
		}
		target.Finish ();
		double offset = params.Number ("offset", 0);
		double distance = params.Number ("distance", op == "snap" ? 3.0 : 1e30);
		bool z_only = params.Bool ("z_only", op == "drape");
		int hits = 0;
		for (size_t g = 0; g < gcount; g ++) {
			if (weight[g] <= 0) {
				continue;
			}
			const Vec3 &q = groups.Pos[g];
			Vec3 goal;
			bool found = op == "drape" ? target.Height (q, distance, goal) : target.Nearest (q, distance, z_only, goal);
			if (!found) {
				continue;
			}
			goal.Z += offset;
			if (z_only) {
				np[g].Z = q.Z + (goal.Z - q.Z) * std::min (1.0, weight[g]);
			} else {
				np[g] = q + (goal - q) * std::min (1.0, weight[g]);
			}
			hits ++;
		}
		if (hits == 0) {
			error = op == "drape" ? "no ground of the onto= meshes is above or below the chosen vertices"
										 : "no vertex of the onto= meshes is within distance= of the chosen vertices";
			return false;
		}
	} else if (op == "terrace") {
		double step = 0;
		if (!params.Number_Required ("step", step, error) || step <= 0) {
			if (error.empty ()) {
				error = "step= must be above 0";
			}
			return false;
		}
		for (size_t g = 0; g < gcount; g ++) {
			double z = groups.Pos[g].Z;
			double target = ::floor (z / step + 0.5) * step;
			np[g].Z = z + (target - z) * weight[g];
		}
	} else {
		error = "unknown op '" + op + "': " + ops;
		return false;
	}

	int count = 0;
	for (size_t g = 0; g < gcount; g ++) {
		if ((np[g] - groups.Pos[g]).Length () > 1e-7) {
			moved[g] = true;
			count ++;
			for (size_t k = 0; k < groups.Members[g].size (); k ++) {
				views[groups.Members[g][k].View].P[groups.Members[g][k].Vertex] = np[g];
			}
		}
	}
	if (count == 0) {
		error = "the deform moved no vertex (already in place?)";
		return false;
	}
	if (Lower (params.Get ("normals", "recompute")) != "keep") {
		Recompute_Normals (views, groups, moved, params.Number ("smoothing_angle", 60));
	}
	std::vector<std::string> touched;
	for (size_t v = 0; v < views.size (); v ++) {
		bool any = false;
		for (size_t i = 0; i < views[v].P.size () && !any; i ++) {
			any = moved[groups.Of[v][i]];
		}
		if (any) {
			touched.push_back (views[v].Name);
			views[v].Commit ();
		}
	}
	ResultWriter w;
	w.String ("op", op);
	w.Number ("vertices_moved", count);
	w.Raw ("meshes", Json_String_List (touched));
	if (!skipped.empty ()) {
		w.Raw ("skipped", Skipped_Json (skipped));
	}
	result = w.Done ();
	return true;
}

static bool
Parse_Color (const MeshParams &params, const char *key, u8 rgba[4], std::string &error)
{
	std::vector<std::string> parts = params.List (key);
	if (parts.size () < 3 || parts.size () > 4) {
		error = std::string (key) + "= must be r,g,b or r,g,b,a (0-255)";
		return false;
	}
	rgba[3] = 255;
	for (size_t k = 0; k < parts.size (); k ++) {
		int value = ::atoi (parts[k].c_str ());
		rgba[k] = (u8)std::max (0, std::min (255, value));
	}
	return true;
}

static bool
Edit_Paint (ModelClass &model, const MeshParams &params, HostClass &host, std::string &result, std::string &error)
{
	Region region;
	if (!Build_Region (params, host, region, error)) {
		return false;
	}
	u8 color[4];
	if (!Parse_Color (params, "color", color, error)) {
		return false;
	}
	std::string mode = Lower (params.Get ("mode", "set"));
	if (mode != "set" && mode != "multiply" && mode != "add" && mode != "darken" && mode != "lighten") {
		error = "mode= is set, multiply, add, darken or lighten";
		return false;
	}
	double falloff = params.Number ("falloff", 0);
	std::string curve = Lower (params.Get ("curve", "smooth"));
	double strength = params.Number ("strength", 1.0);
	std::vector<MeshView> views;
	std::vector<std::string> skipped;
	if (!Open_Views (model, params, &region, falloff + 0.01, views, skipped, error)) {
		return false;
	}
	int count = 0;
	std::vector<std::string> touched, no_colors;
	for (size_t v = 0; v < views.size (); v ++) {
		MeshView &view = views[v];
		bool has = false;
		bool changed = false;
		for (size_t c = 0; c < view.VCh.size (); c ++) {
			Channel &ch = view.VCh[c];
			if (ch.Id != 0x3B) {
				continue;
			}
			has = true;
			for (u32 i = 0; i < view.P.size (); i ++) {
				double w = Weight (region, view.P[i], falloff, curve) * strength;
				if (w <= 0) {
					continue;
				}
				w = std::min (1.0, w);
				u8 *px = &ch.C->Data[i * 4];
				for (int k = 0; k < 4; k ++) {
					if (k == 3 && params.List ("color").size () < 4) {
						continue;
					}
					double old = px[k];
					double target;
					if (mode == "multiply") {
						target = old * color[k] / 255.0;
					} else if (mode == "add") {
						target = old + color[k];
					} else if (mode == "darken") {
						target = std::min (old, (double)color[k]);
					} else if (mode == "lighten") {
						target = std::max (old, (double)color[k]);
					} else {
						target = color[k];
					}
					double value = old + (target - old) * w;
					px[k] = (u8)std::max (0.0, std::min (255.0, ::floor (value + 0.5)));
				}
				changed = true;
				count ++;
			}
		}
		if (!has) {
			no_colors.push_back (view.Name);
		}
		if (changed) {
			touched.push_back (view.Name);
			view.Commit ();
		}
	}
	if (touched.empty ()) {
		error = no_colors.empty () ? "no vertex is inside the region" : "the meshes in the region have no vertex colours to paint";
		return false;
	}
	ResultWriter w;
	w.Number ("vertex_colours_changed", count);
	w.Raw ("meshes", Json_String_List (touched));
	if (!no_colors.empty ()) {
		w.Raw ("meshes_without_vertex_colours", Json_String_List (no_colors));
	}
	result = w.Done ();
	return true;
}

static bool
Edit_UV (ModelClass &model, const MeshParams &params, HostClass &host, std::string &result, std::string &error)
{
	Region region;
	if (!Build_Region (params, host, region, error)) {
		return false;
	}
	double scale = params.Number ("scale", 4.0);
	if (scale <= 0.001) {
		error = "scale= (metres per texture repeat) must be above 0";
		return false;
	}
	int stage = params.Integer ("stage", 0);
	std::string mode = Lower (params.Get ("mode", "box"));
	std::vector<std::string> offset = params.List ("offset");
	double ou = offset.size () > 0 ? ::atof (offset[0].c_str ()) : 0;
	double ov = offset.size () > 1 ? ::atof (offset[1].c_str ()) : 0;
	double rot = params.Number ("rotate", 0) * PI / 180.0;
	std::vector<std::string> center = params.List ("center");
	double cx = center.size () > 0 ? ::atof (center[0].c_str ()) : 0;
	double cy = center.size () > 1 ? ::atof (center[1].c_str ()) : 0;
	double radius = params.Number ("radius", 40.0);
	if (mode == "cylinder" && center.size () < 2) {
		error = "mode=cylinder needs center=x,y (the vertical axis the walls wrap round)";
		return false;
	}
	std::vector<MeshView> views;
	std::vector<std::string> skipped;
	if (!Open_Views (model, params, &region, 0.01, views, skipped, error)) {
		return false;
	}
	int count = 0;
	std::vector<std::string> touched;
	for (size_t v = 0; v < views.size (); v ++) {
		MeshView &view = views[v];
		std::vector<Chunk *> stage_chunks;
		std::vector<Chunk *> stack;
		stack.push_back (view.M);
		while (!stack.empty ()) {
			Chunk *c = stack.back ();
			stack.pop_back ();
			if (c->Id == 0x38) {
				int index = 0;
				for (size_t k = 0; k < c->Children.size (); k ++) {
					if (c->Children[k].Id == 0x48) {
						if (index == stage && c->Children[k].Find (0x4A) != NULL) {
							stage_chunks.push_back (c->Children[k].Find (0x4A));
						}
						index ++;
					}
				}
				continue;
			}
			for (size_t k = 0; k < c->Children.size (); k ++) {
				stack.push_back (&c->Children[k]);
			}
		}
		std::vector<Channel *> uv;
		for (size_t c = 0; c < view.VCh.size (); c ++) {
			if (view.VCh[c].Id == 0x4A && std::find (stage_chunks.begin (), stage_chunks.end (), view.VCh[c].C) != stage_chunks.end ()) {
				uv.push_back (&view.VCh[c]);
			}
		}
		if (uv.empty ()) {
			continue;
		}
		std::vector<Vec3> vn (view.P.size (), Vec3 (0, 0, 0));
		for (size_t f = 0; f < view.Faces.size (); f ++) {
			double area = 0;
			Vec3 n = view.Face_Normal (view.Faces[f], &area);
			for (int k = 0; k < 3; k ++) {
				vn[view.Faces[f].V[k]] = vn[view.Faces[f].V[k]] + n * area;
			}
		}
		bool changed = false;
		for (u32 i = 0; i < view.P.size (); i ++) {
			if (!region.Inside (view.P[i])) {
				continue;
			}
			Vec3 n = mode == "top" ? Vec3 (0, 0, 1) : vn[i].Normalized ();
			double u = 0;
			double w2 = 0;
			if (mode == "wall" && n.Length () > 0.5 && ::fabs (n.Z) < 0.8) {
				Vec3 h = Vec3 (n.X, n.Y, 0).Normalized ();
				u = (view.P[i].Y * h.X - view.P[i].X * h.Y) / scale;
				w2 = view.P[i].Z / scale;
			} else if (mode == "cylinder" && (n.Length () < 0.5 || ::fabs (n.Z) < 0.8)) {
				double dx = view.P[i].X - cx;
				double dy = view.P[i].Y - cy;
				u = ::atan2 (dy, dx) * radius / scale;
				w2 = view.P[i].Z / scale;
			} else {
				if (mode == "cylinder" || mode == "wall") {
					n = Vec3 (0, 0, 1);
				}
				Vec3 ua, va;
				Builder::Plane_Axes (n.Length () > 0.5 ? n : Vec3 (0, 0, 1), ua, va);
				u = Dot (view.P[i], ua) / scale;
				w2 = Dot (view.P[i], va) / scale;
			}
			double ru = u * ::cos (rot) - w2 * ::sin (rot) + ou;
			double rv = u * ::sin (rot) + w2 * ::cos (rot) + ov;
			for (size_t c = 0; c < uv.size (); c ++) {
				Set_F32 (uv[c]->C->Data, i * 8, ru);
				Set_F32 (uv[c]->C->Data, i * 8 + 4, rv);
			}
			count ++;
			changed = true;
		}
		if (changed) {
			touched.push_back (view.Name);
			view.Commit ();
		}
	}
	if (touched.empty ()) {
		error = "no textured vertex is inside the region";
		return false;
	}
	ResultWriter w;
	w.Number ("vertices_mapped", count);
	w.Raw ("meshes", Json_String_List (touched));
	result = w.Done ();
	return true;
}

static bool
Edit_Add (ModelClass &model, const MeshParams &params, HostClass &host, std::string &result, std::string &error)
{
	std::string type = Lower (params.Get ("type", params.Get ("_1").c_str ()));
	static const char *types = "box, wall, ramp, plane, prism, cylinder, tube, road, grid";
	if (type.empty ()) {
		error = std::string ("type= is required: ") + types;
		return false;
	}
	std::string texture = params.Get ("texture");
	if (texture.empty ()) {
		error = "texture= is required (a .tga or .dds name the map can load, for example one mesh_info lists)";
		return false;
	}
	std::vector<std::string> textures;
	textures.push_back (texture);
	u32 top_slot = 0, bottom_slot = 0, side_slot = 0;
	const char *slot_keys[3] = { "top_texture", "bottom_texture", "side_texture" };
	u32 *slot_out[3] = { &top_slot, &bottom_slot, &side_slot };
	for (int k = 0; k < 3; k ++) {
		std::string name = params.Get (slot_keys[k]);
		if (name.empty ()) {
			continue;
		}
		size_t found = std::find (textures.begin (), textures.end (), name) - textures.begin ();
		if (found == textures.size ()) {
			textures.push_back (name);
		}
		*slot_out[k] = (u32)found;
	}

	Builder b (params.Number ("uv", 4.0));
	bool inside = params.Bool ("inside", false);
	std::string faces = Lower (params.Get ("faces", "all"));
	bool want_top = faces == "all" || faces.find ("top") != std::string::npos;
	bool want_bottom = faces == "all" || faces.find ("bottom") != std::string::npos;
	bool want_sides = faces == "all" || faces.find ("side") != std::string::npos;

	if (type == "box") {
		Vec3 c, h;
		Mat rot;
		if (!Box_From_Params (params, host, c, h, rot, error)) {
			return false;
		}
		Vec3 bc[4], tc[4];
		Box_Corners (c, h, rot, bc, tc);
		b.Hexahedron (bc, tc, inside, top_slot, bottom_slot, side_slot, want_top, want_bottom, want_sides);
	} else if (type == "wall" || type == "ramp") {
		Vec3 from, to;
		if (!params.Vector ("from", from, error) || !params.Vector ("to", to, error)) {
			if (error.empty ()) {
				error = type + " needs from=x,y,z and to=x,y,z";
			}
			return false;
		}
		Vec3 flat (to.X - from.X, to.Y - from.Y, 0);
		if (flat.Length () < 1e-4) {
			error = "from and to must be apart horizontally";
			return false;
		}
		Vec3 right = Vec3 (flat.Y, -flat.X, 0).Normalized ();
		Vec3 bc[4], tc[4];
		if (type == "wall") {
			double height = params.Number ("height", 3.0);
			double half = params.Number ("thickness", params.Number ("width", 0.5)) * 0.5;
			bc[0] = from - right * half; bc[1] = from + right * half; bc[2] = to + right * half; bc[3] = to - right * half;
			for (int k = 0; k < 4; k ++) {
				tc[k] = bc[k] + Vec3 (0, 0, height);
			}
		} else {
			double width = 0;
			if (!params.Number_Required ("width", width, error)) {
				return false;
			}
			double half = width * 0.5;
			double thickness = params.Number ("thickness", 0.5);
			bool solid = params.Bool ("solid", true);
			double zb = std::min (from.Z, to.Z) - thickness;
			tc[0] = from - right * half; tc[1] = from + right * half; tc[2] = to + right * half; tc[3] = to - right * half;
			for (int k = 0; k < 4; k ++) {
				bc[k] = Vec3 (tc[k].X, tc[k].Y, solid ? zb : tc[k].Z - thickness);
			}
		}
		b.Hexahedron (bc, tc, inside, top_slot, bottom_slot, side_slot, want_top, want_bottom, want_sides);
	} else if (type == "plane") {
		std::vector<Vec3> pts;
		if (!params.Points ("points", pts, 3, error) || pts.size () < 3) {
			if (error.empty ()) {
				error = "plane needs points=x,y,z;x,y,z;x,y,z;... (3 or more, in order around)";
			}
			return false;
		}
		Vec3 hint (0, 0, 1);
		Vec3 given;
		if (params.Vector ("facing", given, error)) {
			hint = given;
		} else if (!error.empty ()) {
			return false;
		}
		b.Poly (pts, hint, top_slot);
		if (params.Bool ("double_sided", false)) {
			b.Poly (pts, -hint, bottom_slot);
		}
	} else if (type == "prism") {
		std::vector<Vec3> pts;
		if (!params.Points ("points", pts, 2, error) || pts.size () < 3) {
			if (error.empty ()) {
				error = "prism needs points=x,y;x,y;x,y;... and zmin=, zmax=";
			}
			return false;
		}
		double zmin = 0, zmax = 0;
		if (!params.Number_Required ("zmin", zmin, error) || !params.Number_Required ("zmax", zmax, error)) {
			return false;
		}
		std::vector<Vec3> bottom, top;
		Vec3 center (0, 0, (zmin + zmax) * 0.5);
		for (size_t k = 0; k < pts.size (); k ++) {
			bottom.push_back (Vec3 (pts[k].X, pts[k].Y, zmin));
			top.push_back (Vec3 (pts[k].X, pts[k].Y, zmax));
			center.X += pts[k].X / pts.size ();
			center.Y += pts[k].Y / pts.size ();
		}
		if (want_top) {
			b.Poly (top, inside ? Vec3 (0, 0, -1) : Vec3 (0, 0, 1), top_slot);
		}
		if (want_bottom) {
			b.Poly (bottom, inside ? Vec3 (0, 0, 1) : Vec3 (0, 0, -1), bottom_slot);
		}
		if (want_sides) {
			double area = 0;
			for (size_t k = 0; k < pts.size (); k ++) {
				const Vec3 &a = pts[k], &c = pts[(k + 1) % pts.size ()];
				area += a.X * c.Y - c.X * a.Y;
			}
			for (size_t k = 0; k < pts.size (); k ++) {
				const Vec3 &a = pts[k], &c = pts[(k + 1) % pts.size ()];
				Vec3 out = Vec3 (c.Y - a.Y, -(c.X - a.X), 0).Normalized ();
				if (area < 0) {
					out = -out;
				}
				std::vector<Vec3> quad;
				quad.push_back (bottom[k]);
				quad.push_back (bottom[(k + 1) % pts.size ()]);
				quad.push_back (top[(k + 1) % pts.size ()]);
				quad.push_back (top[k]);
				b.Poly (quad, inside ? -out : out, side_slot);
			}
		}
	} else if (type == "cylinder" || type == "tube") {
		Vec3 from, to;
		double radius = 0;
		if (!params.Number_Required ("radius", radius, error)) {
			return false;
		}
		if (type == "cylinder") {
			double height = 0;
			if (!params.Vector ("center", from, error) || !params.Number_Required ("height", height, error)) {
				if (error.empty ()) {
					error = "cylinder needs center= (middle of the base), radius= and height=";
				}
				return false;
			}
			to = from + Vec3 (0, 0, height);
		} else if (!params.Vector ("from", from, error) || !params.Vector ("to", to, error)) {
			if (error.empty ()) {
				error = "tube needs from=, to= and radius=";
			}
			return false;
		}
		if ((to - from).Length () < 1e-4) {
			error = "from and to are the same point";
			return false;
		}
		int sides = std::max (3, std::min (128, params.Integer ("sides", 16)));
		double arc = std::max (1.0, std::min (360.0, params.Number ("arc", 360)));
		double start = params.Number ("start", arc >= 360 ? -90 : 90 - arc / 2);
		bool tube_inside = params.Bool ("inside", type == "tube");
		b.Tube (from, to, radius, sides, arc, start, tube_inside, side_slot);
		bool caps = params.Bool ("caps", type == "cylinder");
		if (caps && arc >= 360) {
			Vec3 dir = (to - from).Normalized ();
			for (int end = 0; end < 2; end ++) {
				std::vector<Vec3> ring;
				Vec3 center = end ? to : from;
				Vec3 right = Cross (dir, Vec3 (0, 0, 1));
				if (right.Length () < 1e-6) {
					right = Vec3 (1, 0, 0);
				}
				right = right.Normalized ();
				Vec3 up = Cross (right, dir).Normalized ();
				for (int k = 0; k < sides; k ++) {
					double a = (start + 360.0 * k / sides) * PI / 180.0;
					ring.push_back (center + (right * ::cos (a) + up * ::sin (a)) * radius);
				}
				Vec3 out = end ? dir : -dir;
				b.Poly (ring, tube_inside ? -out : out, end ? top_slot : bottom_slot);
			}
		}
	} else if (type == "grid") {
		std::vector<Vec3> outline;
		Vec3 mn, mx;
		std::vector<Vec3> corner;
		bool has_min = params.Points ("min", corner, 2, error) && corner.size () == 1;
		if (has_min) {
			mn = corner[0];
		}
		bool has_max = error.empty () && params.Points ("max", corner, 2, error) && corner.size () == 1;
		if (has_max) {
			mx = corner[0];
		}
		if (!error.empty ()) {
			return false;
		}
		if (params.Has ("points")) {
			if (!params.Points ("points", outline, 2, error) || outline.size () < 3) {
				if (error.empty ()) {
					error = "grid points= needs 3 or more x,y points (the outline)";
				}
				return false;
			}
			if (!has_min || !has_max) {
				mn = mx = outline[0];
				for (size_t k = 1; k < outline.size (); k ++) {
					mn = Vec3 (std::min (mn.X, outline[k].X), std::min (mn.Y, outline[k].Y), 0);
					mx = Vec3 (std::max (mx.X, outline[k].X), std::max (mx.Y, outline[k].Y), 0);
				}
			}
		} else if (!has_min || !has_max) {
			error = "grid needs min=x,y and max=x,y (or points= for an outline), z= and cell=";
			return false;
		}
		double cell = params.Number ("cell", 4.0);
		if (cell < 0.25) {
			error = "cell= must be at least 0.25 metres";
			return false;
		}
		if (mx.X - mn.X < cell * 0.5 || mx.Y - mn.Y < cell * 0.5) {
			error = "the grid is smaller than one cell";
			return false;
		}
		if (((mx.X - mn.X) / cell) * ((mx.Y - mn.Y) / cell) > 250000) {
			error = "more than 250000 cells: use a larger cell=";
			return false;
		}
		b.Grid (mn.X, mn.Y, mx.X, mx.Y, params.Number ("z", 0), cell, outline, top_slot);
	} else if (type == "road") {
		std::vector<Vec3> pts;
		if (params.Has ("waypath")) {
			if (!host.Waypath_Points (params.Get ("waypath"), pts, error)) {
				return false;
			}
		} else if (!params.Points ("points", pts, 3, error)) {
			if (error.empty ()) {
				error = "road needs points=x,y,z;x,y,z;... (or waypath=<id>) and width=";
			}
			return false;
		}
		double width = 0;
		if (pts.size () < 2 || !params.Number_Required ("width", width, error)) {
			if (error.empty ()) {
				error = "road needs at least 2 points";
			}
			return false;
		}
		double lift = params.Number ("lift", 0.05);
		double walls = params.Number ("walls", 0);
		double half = width * 0.5;
		std::vector<Vec3> left, rightp;
		for (size_t k = 0; k < pts.size (); k ++) {
			Vec3 d (0, 0, 0);
			if (k > 0) {
				d = d + Vec3 (pts[k].X - pts[k - 1].X, pts[k].Y - pts[k - 1].Y, 0).Normalized ();
			}
			if (k + 1 < pts.size ()) {
				d = d + Vec3 (pts[k + 1].X - pts[k].X, pts[k + 1].Y - pts[k].Y, 0).Normalized ();
			}
			d = d.Normalized ();
			Vec3 r (d.Y, -d.X, 0);
			double miter = 1.0;
			if (k > 0 && k + 1 < pts.size ()) {
				Vec3 d1 = Vec3 (pts[k].X - pts[k - 1].X, pts[k].Y - pts[k - 1].Y, 0).Normalized ();
				Vec3 r1 (d1.Y, -d1.X, 0);
				double c = Dot (r, r1);
				miter = c > 0.25 ? 1.0 / c : 4.0;
			}
			Vec3 base = pts[k] + Vec3 (0, 0, lift);
			left.push_back (base - r * (half * miter));
			rightp.push_back (base + r * (half * miter));
		}
		double along = 0;
		for (size_t k = 0; k + 1 < pts.size (); k ++) {
			std::vector<Vec3> quad;
			quad.push_back (left[k]);
			quad.push_back (rightp[k]);
			quad.push_back (rightp[k + 1]);
			quad.push_back (left[k + 1]);
			b.Poly (quad, Vec3 (0, 0, 1), top_slot);
			if (walls > 0) {
				for (int side = 0; side < 2; side ++) {
					const std::vector<Vec3> &edge = side ? rightp : left;
					std::vector<Vec3> wall;
					wall.push_back (edge[k]);
					wall.push_back (edge[k + 1]);
					wall.push_back (edge[k + 1] + Vec3 (0, 0, walls));
					wall.push_back (edge[k] + Vec3 (0, 0, walls));
					Vec3 mid = (pts[k] + pts[k + 1]) * 0.5;
					Vec3 toward = ((mid - edge[k]) + Vec3 (0, 0, 0));
					toward.Z = 0;
					b.Poly (wall, toward.Normalized (), side_slot);
				}
			}
			along += (pts[k + 1] - pts[k]).Length ();
		}
	} else {
		error = "unknown type '" + type + "': " + types;
		return false;
	}

	if (b.Faces.empty ()) {
		error = "the shape has no faces (check sizes and faces=)";
		return false;
	}

	std::string like = params.Get ("like");
	const Chunk *tpl = Find_Template (model, like, error);
	if (!error.empty ()) {
		return false;
	}
	std::string name = params.Get ("name");
	if (name.empty ()) {
		name = Unique_Mesh_Name (model, "ADD" + Lower (type).substr (0, 4));
		for (size_t k = 0; k < name.size (); k ++) {
			name[k] = (char)::toupper ((unsigned char)name[k]);
		}
	} else if (!Valid_Mesh_Name (name, error)) {
		return false;
	} else if (model.Find_Mesh (name) >= 0) {
		error = "there is already a mesh called " + name;
		return false;
	}
	u32 collision = FLAG_PHYS | FLAG_PROJ | FLAG_VIS | FLAG_CAM | FLAG_VEH;
	if (params.Has ("collision") && !Parse_Collision (params.Get ("collision"), collision, error)) {
		return false;
	}
	u32 attrs = collision;
	if (tpl != NULL) {
		attrs |= Get_U32 (tpl->Find (0x1F)->Data, 4) & FLAG_PRELIT;
	}
	if (params.Bool ("hidden", false)) {
		attrs |= FLAG_HIDDEN;
	}
	if (params.Bool ("two_sided", false)) {
		attrs |= FLAG_TWO_SIDED;
	}
	u32 surface = 13;
	if (tpl != NULL) {
		const Chunk *tris = tpl->Find (0x20);
		if (tris != NULL && tris->Data.size () >= 32) {
			surface = Get_U32 (tris->Data, 12);
		}
	}
	if (params.Has ("surface") && !Parse_Surface (params.Get ("surface"), surface, error)) {
		return false;
	}
	u8 color[4] = { 255, 255, 255, 255 };
	if (params.Has ("color") && !Parse_Color (params, "color", color, error)) {
		return false;
	}

	Mat world;
	if (model.Has_Placement ()) {
		world = model.Get_Placement ();
	}
	std::string template_name = tpl != NULL ? Fixed_String (tpl->Find (0x1F)->Data, 8, 16) : std::string ();
	Chunk mesh = Make_Mesh (model, tpl, name, b, world.Inverse (), attrs, surface, textures, color, params.Bool ("alpha", false));
	tpl = NULL;
	int insert_at = model.Mesh_Indices ().back () + 1;
	model.Top.insert (model.Top.begin () + insert_at, mesh);
	model.Attach_Mesh (name, 0);

	double segment = params.Number ("segment", 0);
	if (segment > 0.05) {
		MeshView view;
		std::string why;
		if (view.Open (model, model.Find_Mesh (name), why)) {
			std::vector<MeshView> views (1, view);
			Region all;
			all.All = true;
			Subdivide_Views (views, all, segment, 12, 2000000);
			views[0].Commit ();
		}
	}

	int top = model.Find_Mesh (name);
	ResultWriter w;
	w.String ("mesh", name);
	w.String ("type", type);
	w.Number ("triangles", Get_U32 (model.Top[top].Find (0x1F)->Data, 40));
	w.Number ("vertices", Get_U32 (model.Top[top].Find (0x1F)->Data, 44));
	w.Raw ("textures", Json_String_List (textures));
	w.String ("collision", Collision_Names (attrs));
	w.String ("surface", Surface_Name (surface));
	if (!template_name.empty ()) {
		w.String ("materials_from", template_name);
	}
	result = w.Done ();
	return true;
}

static bool
Edit_Mesh (const std::string &command, ModelClass &model, const MeshParams &params, HostClass &host, std::string &result, std::string &error)
{
	ResultWriter w;
	if (command == "rename") {
		std::string from = params.Get ("mesh", params.Get ("_1").c_str ());
		std::string to = params.Get ("to", params.Get ("_2").c_str ());
		int top = model.Find_Mesh (from);
		if (top < 0) {
			error = "there is no mesh called '" + from + "'";
			return false;
		}
		if (!Valid_Mesh_Name (to, error)) {
			return false;
		}
		if (model.Find_Mesh (to) >= 0 && Lower (to) != Lower (from)) {
			error = "there is already a mesh called " + to;
			return false;
		}
		std::string old_name = model.Mesh_Name (top);
		Set_Fixed_String (model.Top[top].Find (0x1F)->Data, 8, 16, to);
		model.Rename_Mesh_Entries (old_name, to);
		w.String ("renamed", old_name);
		w.String ("to", to);
		result = w.Done ();
		return true;
	}

	if (command == "model-rename") {
		std::string to = params.Get ("to", params.Get ("_1").c_str ());
		std::string old_name = model.Container_Name ();
		if (!model.Rename_Container (to, error)) {
			return false;
		}
		w.String ("model", old_name);
		w.String ("renamed_to", to);
		w.String ("note", "the terrain preset must point at a file whose model has this name; mesh-save writes it");
		result = w.Done ();
		return true;
	}

	std::vector<int> meshes;
	if (!model.Select_Meshes (params.Get ("meshes", params.Get ("mesh", params.Get ("_1").c_str ()).c_str ()), meshes, error)) {
		return false;
	}
	std::vector<std::string> names;
	for (size_t index = 0; index < meshes.size (); index ++) {
		names.push_back (model.Mesh_Name (meshes[index]));
	}

	if (command == "delete") {
		if (names.size () == model.Mesh_Indices ().size ()) {
			error = "that would delete every mesh in the model";
			return false;
		}
		Remove_Empty_Meshes (model, names);
		w.Raw ("deleted", Json_String_List (names));
		result = w.Done ();
		return true;
	}

	if (command == "duplicate") {
		std::vector<std::string> made;
		std::string base = params.Get ("name");
		for (size_t index = 0; index < names.size (); index ++) {
			int top = model.Find_Mesh (names[index]);
			Chunk copy = model.Top[top];
			std::string name = Unique_Mesh_Name (model, base.empty () ? names[index] : base);
			Set_Fixed_String (copy.Find (0x1F)->Data, 8, 16, name);
			int bone = model.Mesh_Bone (top);
			model.Top.insert (model.Top.begin () + (model.Mesh_Indices ().back () + 1), copy);
			model.Attach_Mesh (name, bone);
			made.push_back (name);
		}
		if (params.Has ("offset") || params.Has ("heading") || params.Has ("scale")) {
			std::string list;
			for (size_t index = 0; index < made.size (); index ++) {
				list += (index ? "," : "") + made[index];
			}
			MeshParams p = params;
			p.Set ("meshes", list);
			std::string ignore;
			if (!Edit_Mesh ("transform", model, p, host, ignore, error)) {
				return false;
			}
			if (ignore.find ("\"skipped\":") != std::string::npos) {
				error = "some of these meshes cannot be moved (skinned and camera-aligned ones), so no copies were made: duplicate them one at a time to see which";
				return false;
			}
			params.Read.insert (p.Read.begin (), p.Read.end ());
		}
		w.Raw ("created", Json_String_List (made));
		result = w.Done ();
		return true;
	}

	if (command == "transform") {
		Vec3 offset (0, 0, 0);
		params.Vector ("offset", offset, error);
		if (!error.empty ()) {
			return false;
		}
		double heading = params.Number ("heading", 0) * PI / 180.0;
		Vec3 scale (1, 1, 1);
		if (params.Has ("scale")) {
			if (!params.Vector ("scale", scale, error)) {
				double s = params.Number ("scale", 0);
				if (s <= 0) {
					error = "scale= must be a number above 0 or x,y,z";
					return false;
				}
				error.erase ();
				scale = Vec3 (s, s, s);
			}
		}
		std::vector<MeshView> views;
		std::vector<std::string> skipped;
		std::vector<std::string> moved;
		for (size_t index = 0; index < meshes.size (); index ++) {
			MeshView view;
			std::string why;
			if (view.Open (model, meshes[index], why)) {
				views.push_back (view);
				moved.push_back (model.Mesh_Name (meshes[index]));
			} else {
				skipped.push_back (why);
			}
		}
		if (views.empty ()) {
			error = skipped.empty () ? std::string ("no meshes to move") : "nothing was changed: " + skipped[0];
			return false;
		}
		Vec3 center;
		if (!params.Vector ("center", center, error)) {
			if (!error.empty ()) {
				return false;
			}
			Vec3 mn (1e30, 1e30, 1e30), mx (-1e30, -1e30, -1e30);
			for (size_t v = 0; v < views.size (); v ++) {
				Vec3 a, b;
				views[v].World_Bounds (a, b);
				mn = Vec3 (std::min (mn.X, a.X), std::min (mn.Y, a.Y), std::min (mn.Z, a.Z));
				mx = Vec3 (std::max (mx.X, b.X), std::max (mx.Y, b.Y), std::max (mx.Z, b.Z));
			}
			center = (mn + mx) * 0.5;
		}
		Mat tm = Mat::Translation (center + offset) * Mat::Rotation_Z (heading) * Mat::Scale (scale) * Mat::Translation (-center);
		bool mirror = scale.X * scale.Y * scale.Z < 0;
		for (size_t v = 0; v < views.size (); v ++) {
			MeshView &view = views[v];
			for (size_t i = 0; i < view.P.size (); i ++) {
				Vec3 n = view.Get_Normal ((u32)i);
				view.P[i] = tm.Point (view.P[i]);
				view.Set_Normal ((u32)i, tm.Normal (n));
			}
			if (mirror) {
				for (size_t f = 0; f < view.Faces.size (); f ++) {
					std::swap (view.Faces[f].V[1], view.Faces[f].V[2]);
				}
			}
			view.Commit ();
		}
		w.Raw ("meshes", Json_String_List (moved));
		w.Raw ("center", Json_Vec (center));
		if (!skipped.empty ()) {
			w.Raw ("skipped", Skipped_Json (skipped));
		}
		result = w.Done ();
		return true;
	}

	if (command == "flags") {
		std::vector<std::string> changed;
		for (size_t index = 0; index < meshes.size (); index ++) {
			std::vector<u8> &h = model.Top[meshes[index]].Find (0x1F)->Data;
			u32 attrs = Get_U32 (h, 4);
			u32 before = attrs;
			if (params.Has ("collision")) {
				u32 bits = 0;
				if (!Parse_Collision (params.Get ("collision"), bits, error)) {
					return false;
				}
				attrs = (attrs & ~FLAG_COLLISION) | bits;
			}
			if (params.Has ("hidden")) {
				attrs = params.Bool ("hidden", false) ? (attrs | FLAG_HIDDEN) : (attrs & ~FLAG_HIDDEN);
			}
			if (params.Has ("two_sided")) {
				attrs = params.Bool ("two_sided", false) ? (attrs | FLAG_TWO_SIDED) : (attrs & ~FLAG_TWO_SIDED);
			}
			if (params.Has ("cast_shadow")) {
				attrs = params.Bool ("cast_shadow", false) ? (attrs | FLAG_CAST_SHADOW) : (attrs & ~FLAG_CAST_SHADOW);
			}
			if (params.Has ("surface")) {
				u32 surface = 0;
				if (!Parse_Surface (params.Get ("surface"), surface, error)) {
					return false;
				}
				std::vector<u8> &tris = model.Top[meshes[index]].Find (0x20)->Data;
				for (size_t t = 0; t + 32 <= tris.size (); t += 32) {
					Set_U32 (tris, t + 12, surface);
				}
				changed.push_back (names[index]);
			}
			if (attrs != before) {
				Set_U32 (h, 4, attrs);
				if ((attrs & FLAG_COLLISION) != (before & FLAG_COLLISION)) {
					model.Top[meshes[index]].Remove (0x90);
				}
				changed.push_back (names[index]);
			}
		}
		if (changed.empty ()) {
			error = "nothing to change (collision=, hidden=, two_sided=, cast_shadow= or surface=)";
			return false;
		}
		std::sort (changed.begin (), changed.end ());
		changed.erase (std::unique (changed.begin (), changed.end ()), changed.end ());
		w.Raw ("meshes", Json_String_List (changed));
		result = w.Done ();
		return true;
	}

	if (command == "texture") {
		std::string from = params.Get ("from");
		std::string to = params.Get ("to");
		if (from.empty () || to.empty ()) {
			error = "texture needs from=<old texture name> and to=<new texture name>";
			return false;
		}
		int count = 0;
		std::vector<std::string> changed;
		for (size_t index = 0; index < meshes.size (); index ++) {
			std::vector<Chunk *> stack;
			stack.push_back (&model.Top[meshes[index]]);
			bool any = false;
			while (!stack.empty ()) {
				Chunk *c = stack.back ();
				stack.pop_back ();
				if (c->Id == 0x32 && !c->Container && Lower (Fixed_String (c->Data, 0, c->Data.size ())) == Lower (from)) {
					c->Data.assign (to.begin (), to.end ());
					c->Data.push_back (0);
					count ++;
					any = true;
				}
				for (size_t k = 0; k < c->Children.size (); k ++) {
					stack.push_back (&c->Children[k]);
				}
			}
			if (any) {
				changed.push_back (names[index]);
			}
		}
		if (count == 0) {
			error = "no mesh uses a texture called " + from;
			return false;
		}
		w.Number ("replaced", count);
		w.Raw ("meshes", Json_String_List (changed));
		result = w.Done ();
		return true;
	}

	if (command == "merge") {
		std::string into = params.Get ("into");
		if (names.size () < 2) {
			error = "merge needs two or more meshes (meshes=a,b,...)";
			return false;
		}
		std::vector<MeshView> views;
		for (size_t index = 0; index < meshes.size (); index ++) {
			MeshView view;
			std::string why;
			if (!view.Open (model, meshes[index], why)) {
				error = why;
				return false;
			}
			views.push_back (view);
		}
		std::vector<std::vector<u8> > keys;
		for (size_t index = 0; index < meshes.size (); index ++) {
			Chunk stripped = model.Top[meshes[index]];
			std::vector<Chunk *> stack;
			stack.push_back (&stripped);
			while (!stack.empty ()) {
				Chunk *c = stack.back ();
				stack.pop_back ();
				if (!c->Container) {
					switch (c->Id)
					{
						case 0x02: case 0x03: case 0x0E: case 0x1F: case 0x20: case 0x22:
						case 0x3B: case 0x3C: case 0x3E: case 0x4A:
							c->Data.clear ();
							break;
						case 0x39: case 0x3A: case 0x49:
							if (c->Data.size () != 4) {
								c->Data.clear ();
							}
							break;
					}
				}
				if (c->Id == 0x0C || c->Id == 0x90) {
					c->Data.clear ();
					c->Children.clear ();
				}
				for (size_t k = 0; k < c->Children.size (); k ++) {
					stack.push_back (&c->Children[k]);
				}
			}
			std::vector<u8> key;
			stripped.Encode (key);
			keys.push_back (key);
			u32 a0 = Get_U32 (model.Top[meshes[0]].Find (0x1F)->Data, 4);
			u32 a1 = Get_U32 (model.Top[meshes[index]].Find (0x1F)->Data, 4);
			if (key != keys[0] || a0 != a1) {
				error = names[index] + " has different materials or flags from " + names[0] + ", so they cannot be merged";
				return false;
			}
		}
		MeshView &dst = views[0];
		for (size_t v = 1; v < views.size (); v ++) {
			MeshView &src = views[v];
			u32 base = dst.Count ();
			for (u32 i = 0; i < src.Count (); i ++) {
				dst.P.push_back (src.P[i]);
				for (size_t c = 0; c < dst.VCh.size (); c ++) {
					Channel &dc = dst.VCh[c];
					Channel &sc = src.VCh[c];
					if (dc.Kind == CK_NORMAL) {
						Vec3 n = src.World.Direction (Vec3 (Get_F32 (sc.C->Data, i * 12), Get_F32 (sc.C->Data, i * 12 + 4), Get_F32 (sc.C->Data, i * 12 + 8))).Normalized ();
						dc.C->Data.resize (dc.C->Data.size () + 12);
						dst.Set_Normal (base + i, n);
					} else {
						dc.C->Data.insert (dc.C->Data.end (), sc.C->Data.begin () + (size_t)i * sc.Size, sc.C->Data.begin () + (size_t)(i + 1) * sc.Size);
					}
				}
			}
			u32 parent_base = (u32)(dst.OldTris.size () / 32);
			dst.OldTris.insert (dst.OldTris.end (), src.OldTris.begin (), src.OldTris.end ());
			for (size_t c = 0; c < dst.FCh.size (); c ++) {
				dst.OldF[c].insert (dst.OldF[c].end (), src.OldF[c].begin (), src.OldF[c].end ());
			}
			for (size_t f = 0; f < src.Faces.size (); f ++) {
				Face face = src.Faces[f];
				face.V[0] += base;
				face.V[1] += base;
				face.V[2] += base;
				face.Parent += parent_base;
				dst.Faces.push_back (face);
			}
		}
		dst.Commit ();
		std::vector<std::string> gone (names.begin () + 1, names.end ());
		Remove_Empty_Meshes (model, gone);
		if (!into.empty () && Lower (into) != Lower (names[0])) {
			if (!Valid_Mesh_Name (into, error)) {
				return false;
			}
			int top = model.Find_Mesh (names[0]);
			Set_Fixed_String (model.Top[top].Find (0x1F)->Data, 8, 16, into);
			model.Rename_Mesh_Entries (names[0], into);
		}
		w.String ("mesh", into.empty () ? names[0] : into);
		w.Raw ("merged", Json_String_List (names));
		result = w.Done ();
		return true;
	}

	if (command == "normals") {
		std::vector<MeshView> views;
		for (size_t index = 0; index < meshes.size (); index ++) {
			MeshView view;
			std::string why;
			if (view.Open (model, meshes[index], why)) {
				views.push_back (view);
			}
		}
		Groups groups;
		groups.Build (views, 1e-4);
		Region region;
		bool has_region = params.Has ("shape") || params.Has ("zone") || params.Has ("min") || params.Has ("size") || params.Has ("waypath");
		if (has_region && !Build_Region (params, host, region, error)) {
			return false;
		}
		std::vector<bool> moved (groups.Pos.size (), !has_region);
		if (has_region) {
			for (size_t g = 0; g < groups.Pos.size (); g ++) {
				moved[g] = region.Inside (groups.Pos[g]);
			}
		}
		Recompute_Normals (views, groups, moved, params.Number ("smoothing_angle", 60));
		for (size_t v = 0; v < views.size (); v ++) {
			views[v].Commit ();
		}
		w.Raw ("meshes", Json_String_List (names));
		result = w.Done ();
		return true;
	}

	error = "unknown mesh command";
	return false;
}

static bool
Edit_Import (ModelClass &model, const MeshParams &params, HostClass &host, std::string &result, std::string &error)
{
	std::string file = params.Get ("file", params.Get ("_1").c_str ());
	if (file.empty ()) {
		error = "import needs file=<other .w3d> and mesh=<name> (or meshes=pattern)";
		return false;
	}
	std::vector<u8> data;
	if (!host.Read_File (file, data, error)) {
		return false;
	}
	ModelClass other;
	if (!other.Load (data, error)) {
		error = file + ": " + error;
		return false;
	}
	std::vector<int> meshes;
	if (!other.Select_Meshes (params.Get ("meshes", params.Get ("mesh", "*").c_str ()), meshes, error)) {
		return false;
	}
	if (meshes.empty ()) {
		error = "no mesh in " + file + " matches";
		return false;
	}

	Vec3 mn (1e30, 1e30, 1e30), mx (-1e30, -1e30, -1e30);
	for (size_t index = 0; index < meshes.size (); index ++) {
		MeshView view;
		std::string why;
		if (view.Open (other, meshes[index], why)) {
			for (size_t i = 0; i < view.P.size (); i ++) {
				mn = Vec3 (std::min (mn.X, view.P[i].X), std::min (mn.Y, view.P[i].Y), std::min (mn.Z, view.P[i].Z));
				mx = Vec3 (std::max (mx.X, view.P[i].X), std::max (mx.Y, view.P[i].Y), std::max (mx.Z, view.P[i].Z));
			}
		}
	}
	Vec3 pivot ((mn.X + mx.X) * 0.5, (mn.Y + mx.Y) * 0.5, mn.Z);
	Vec3 offset (0, 0, 0), to;
	if (!params.Vector ("pivot", pivot, error) && !error.empty ()) {
		return false;
	}
	bool has_to = params.Vector ("to", to, error);
	if (!error.empty ()) {
		return false;
	}

	std::string replace = params.Get ("replace");
	std::string align = params.Get ("align", replace.c_str ());
	std::vector<std::string> replaced;
	if (!align.empty ()) {
		std::vector<int> old;
		if (!model.Select_Meshes (align, old, error)) {
			return false;
		}
		Vec3 omn (1e30, 1e30, 1e30), omx (-1e30, -1e30, -1e30);
		for (size_t index = 0; index < old.size (); index ++) {
			MeshView view;
			std::string why;
			if (view.Open (model, old[index], why)) {
				Vec3 a, b;
				view.World_Bounds (a, b);
				omn = Vec3 (std::min (omn.X, a.X), std::min (omn.Y, a.Y), std::min (omn.Z, a.Z));
				omx = Vec3 (std::max (omx.X, b.X), std::max (omx.Y, b.Y), std::max (omx.Z, b.Z));
			}
			if (!replace.empty ()) {
				replaced.push_back (model.Mesh_Name (old[index]));
			}
		}
		if (!has_to) {
			to = Vec3 ((omn.X + omx.X) * 0.5, (omn.Y + omx.Y) * 0.5, omn.Z);
			has_to = true;
		}
		Remove_Empty_Meshes (model, replaced);
	}
	if (!params.Vector ("offset", offset, error) && !error.empty ()) {
		return false;
	}
	if (!has_to) {
		to = pivot + offset;
	} else {
		to = to + offset;
	}
	double heading = params.Number ("heading", 0) * PI / 180.0;
	std::string prefix = params.Get ("prefix");
	Mat place;
	if (model.Has_Placement ()) {
		place = model.Get_Placement ();
	}
	Mat to_local = place.Inverse ();
	Mat move = Mat::Translation (to) * Mat::Rotation_Z (heading) * Mat::Translation (-pivot);
	std::vector<std::string> made;
	for (size_t index = 0; index < meshes.size (); index ++) {
		MeshView view;
		std::string why;
		if (!view.Open (other, meshes[index], why)) {
			error = why;
			return false;
		}
		std::vector<Vec3> normals (view.P.size ());
		for (size_t i = 0; i < view.P.size (); i ++) {
			normals[i] = move.Direction (view.Get_Normal ((u32)i)).Normalized ();
			view.P[i] = move.Point (view.P[i]);
		}
		view.World = place;
		view.Inv = to_local;
		for (size_t i = 0; i < view.P.size (); i ++) {
			view.Set_Normal ((u32)i, normals[i]);
		}
		view.Commit ();
		Chunk mesh = other.Top[meshes[index]];
		std::string name = Unique_Mesh_Name (model, prefix + other.Mesh_Name (meshes[index]));
		Set_Fixed_String (mesh.Find (0x1F)->Data, 8, 16, name);
		Set_Fixed_String (mesh.Find (0x1F)->Data, 24, 16, model.Container_Name ());
		model.Top.insert (model.Top.begin () + (model.Mesh_Indices ().back () + 1), mesh);
		model.Attach_Mesh (name, 0);
		made.push_back (name);
	}
	ResultWriter w;
	std::string proxy_filter = params.Get ("proxies");
	std::vector<std::string> proxies_added;
	if (!proxy_filter.empty ()) {
		std::vector<ModelClass::ProxyStruct> list = other.Proxies ();
		for (size_t index = 0; index < list.size (); index ++) {
			if (!Wild_Match (proxy_filter.c_str (), list[index].Name.c_str ())) {
				continue;
			}
			Mat model_space = to_local * move * list[index].World;
			if (!model.Add_Proxy (list[index].Name, model_space, error)) {
				return false;
			}
			proxies_added.push_back (list[index].Name);
		}
	}

	w.Raw ("imported", Json_String_List (made));
	if (!replaced.empty ()) {
		w.Raw ("replaced", Json_String_List (replaced));
	}
	if (!proxies_added.empty ()) {
		w.Raw ("proxies_added", Json_String_List (proxies_added));
		w.String ("proxies_note", "proxies become objects (interiors, doors) when the terrain reloads; each needs a preset of that name");
	}
	w.String ("from", file);
	w.Raw ("pivot", Json_Vec (pivot));
	w.Raw ("placed_at", Json_Vec (to));
	w.Number ("heading", heading * 180.0 / PI);
	w.String ("note", "textures are found by name: the map must be able to load the source model's textures");
	result = w.Done ();
	return true;
}

bool
Run_Edit (const std::string &command, ModelClass &model, const MeshParams &params, HostClass &host, std::string &result, std::string &error, bool &handled)
{
	handled = true;
	bool ok = false;
	Current_Model = &model;
	if (command == "delete-proxies") {
		std::string filter = params.Get ("name", params.Get ("_1").c_str ());
		if (filter.empty ()) {
			error = "delete-proxies needs name=<pattern> (mesh-proxies lists them)";
			return false;
		}
		std::vector<std::string> removed;
		if (model.Remove_Proxies (filter, removed) == 0) {
			error = "no proxy matches '" + filter + "'";
			return false;
		}
		ResultWriter w;
		w.Raw ("proxies_removed", Json_String_List (removed));
		w.String ("note", "the objects made from them go when the terrain reloads (on apply)");
		result = w.Done ();
		return true;
	}
	if (command == "cut" || command == "crop" || command == "split") {
		ok = Edit_Clip (command, model, params, host, result, error);
	} else if (command == "delete-faces") {
		ok = Edit_Delete_Faces (model, params, host, result, error);
	} else if (command == "subdivide") {
		ok = Edit_Subdivide (model, params, host, result, error);
	} else if (command == "deform") {
		ok = Edit_Deform (model, params, host, result, error);
	} else if (command == "paint") {
		ok = Edit_Paint (model, params, host, result, error);
	} else if (command == "uv") {
		ok = Edit_UV (model, params, host, result, error);
	} else if (command == "add") {
		ok = Edit_Add (model, params, host, result, error);
	} else if (command == "import") {
		ok = Edit_Import (model, params, host, result, error);
	} else if (command == "rename" || command == "model-rename" || command == "delete" || command == "duplicate" ||
				  command == "transform" || command == "flags" || command == "texture" || command == "merge" || command == "normals")
	{
		ok = Edit_Mesh (command, model, params, host, result, error);
	} else {
		handled = false;
		return false;
	}
	return ok;
}

static void
Collect_Textures (const Chunk &c, std::vector<std::string> &out)
{
	if (c.Id == 0x32 && !c.Container) {
		std::string name = Fixed_String (c.Data, 0, c.Data.size ());
		if (std::find (out.begin (), out.end (), name) == out.end ()) {
			out.push_back (name);
		}
	}
	for (size_t k = 0; k < c.Children.size (); k ++) {
		Collect_Textures (c.Children[k], out);
	}
}

static bool
Ray_Triangle (const Vec3 &o, const Vec3 &d, const Vec3 &a, const Vec3 &b, const Vec3 &c, double &t)
{
	Vec3 e1 = b - a;
	Vec3 e2 = c - a;
	Vec3 p = Cross (d, e2);
	double det = Dot (e1, p);
	if (::fabs (det) < 1e-12) {
		return false;
	}
	double inv = 1.0 / det;
	Vec3 s = o - a;
	double u = Dot (s, p) * inv;
	if (u < -1e-9 || u > 1 + 1e-9) {
		return false;
	}
	Vec3 q = Cross (s, e1);
	double v = Dot (d, q) * inv;
	if (v < -1e-9 || u + v > 1 + 1e-9) {
		return false;
	}
	t = Dot (e2, q) * inv;
	return t >= 0;
}

bool
Run_Query (const std::string &command, const ModelClass &cmodel, const MeshParams &params, HostClass &host, std::string &result, std::string &error, bool &handled)
{
	handled = true;
	ModelClass &model = const_cast<ModelClass &> (cmodel);
	Current_Model = &model;

	if (command == "proxies") {
		std::string filter = params.Get ("name", "*");
		std::vector<ModelClass::ProxyStruct> list = model.Proxies ();
		std::string items;
		int count = 0;
		for (size_t index = 0; index < list.size (); index ++) {
			if (!Wild_Match (filter.c_str (), list[index].Name.c_str ())) {
				continue;
			}
			const Mat &tm = list[index].World;
			double heading = ::atan2 (tm.M[1][0], tm.M[0][0]) * 180.0 / PI;
			char buffer[64];
			::sprintf (buffer, "%.1f", heading);
			items += std::string (count ? "," : "") + "{\"name\":" + Json_Quote (list[index].Name) + ",\"position\":" + Json_Vec (tm.Get_Translation ()) +
						",\"heading\":" + buffer + "}";
			count ++;
		}
		ResultWriter w;
		w.Number ("count", count);
		w.Raw ("proxies", "[" + items + "]");
		result = w.Done ();
		return true;
	}

	if (command == "inside" && params.Has ("step")) {
		Region region;
		if (!Build_Solid_Region (params, host, region, error)) {
			return false;
		}
		double step = std::max (0.1, params.Number ("step", 1));
		double z = params.Number ("z", (region.Min.Z + region.Max.Z) * 0.5);
		double x0 = region.Min.X, y0 = region.Min.Y, x1 = region.Max.X, y1 = region.Max.Y;
		int cols = std::min (160, (int)((x1 - x0) / step) + 1);
		int rows = std::min (160, (int)((y1 - y0) / step) + 1);
		std::string lines;
		int inside = 0;
		for (int r = 0; r < rows; r ++) {
			std::string line;
			for (int c = 0; c < cols; c ++) {
				bool in = region.Inside (Vec3 (x0 + c * step, y1 - r * step, z));
				inside += in ? 1 : 0;
				line += in ? '#' : '.';
			}
			lines += std::string (r ? "," : "") + Json_Quote (line);
		}
		ResultWriter w;
		w.Number ("z", z);
		w.Number ("step", step);
		w.Raw ("top_left", Json_Vec (Vec3 (x0, y1, z)));
		w.Number ("inside_cells", inside);
		w.Raw ("map", "[" + lines + "]");
		result = w.Done ();
		return true;
	}

	if (command == "inside") {
		Vec3 p;
		if (!params.Vector ("at", p, error)) {
			if (!error.empty ()) {
				return false;
			}
			double x, y, z;
			if (!params.Number_Required ("x", x, error) || !params.Number_Required ("y", y, error) || !params.Number_Required ("z", z, error)) {
				return false;
			}
			p = Vec3 (x, y, z);
		}
		Region region;
		if (!Build_Solid_Region (params, host, region, error)) {
			return false;
		}
		ResultWriter w;
		w.Raw ("point", Json_Vec (p));
		w.Raw ("inside", region.Inside (p) ? "true" : "false");
		const Room_Solid *solid = static_cast<const Room_Solid *> (region.Solid.get ());
		std::string rays;
		for (size_t d = 0; d < solid->Dirs.size (); d ++) {
			int r = solid->Cast (p, solid->Dirs[d]);
			rays += std::string (d ? "," : "") + (r != 0 ? "\"wall\"" : "\"open\"");
		}
		w.Raw ("rays_up_then_around", "[" + rays + "]");
		w.Raw ("solid_min", Json_Vec (region.Min));
		w.Raw ("solid_max", Json_Vec (region.Max));
		result = w.Done ();
		return true;
	}

	if (command == "info") {
		std::vector<int> meshes;
		if (!model.Select_Meshes (params.Get ("meshes", "*"), meshes, error)) {
			return false;
		}
		bool detail = params.Bool ("detail", meshes.size () <= 12);
		std::string list = "[";
		u32 tris = 0, verts = 0;
		std::vector<std::string> all_textures;
		Vec3 mn (1e30, 1e30, 1e30), mx (-1e30, -1e30, -1e30);
		for (size_t index = 0; index < meshes.size (); index ++) {
			const Chunk &mesh = model.Top[meshes[index]];
			const std::vector<u8> &h = mesh.Find (0x1F)->Data;
			u32 attrs = Get_U32 (h, 4);
			u32 nt = Get_U32 (h, 40);
			u32 nv = Get_U32 (h, 44);
			tris += nt;
			verts += nv;
			std::vector<std::string> textures;
			Collect_Textures (mesh, textures);
			for (size_t t = 0; t < textures.size (); t ++) {
				if (std::find (all_textures.begin (), all_textures.end (), textures[t]) == all_textures.end ()) {
					all_textures.push_back (textures[t]);
				}
			}
			Mat world = model.Mesh_World (meshes[index]);
			Vec3 lmn (Get_F32 (h, 76), Get_F32 (h, 80), Get_F32 (h, 84));
			Vec3 lmx (Get_F32 (h, 88), Get_F32 (h, 92), Get_F32 (h, 96));
			Vec3 wmn (1e30, 1e30, 1e30), wmx (-1e30, -1e30, -1e30);
			for (int corner = 0; corner < 8; corner ++) {
				Vec3 p = world.Point (Vec3 ((corner & 1) ? lmx.X : lmn.X, (corner & 2) ? lmx.Y : lmn.Y, (corner & 4) ? lmx.Z : lmn.Z));
				wmn = Vec3 (std::min (wmn.X, p.X), std::min (wmn.Y, p.Y), std::min (wmn.Z, p.Z));
				wmx = Vec3 (std::max (wmx.X, p.X), std::max (wmx.Y, p.Y), std::max (wmx.Z, p.Z));
			}
			mn = Vec3 (std::min (mn.X, wmn.X), std::min (mn.Y, wmn.Y), std::min (mn.Z, wmn.Z));
			mx = Vec3 (std::max (mx.X, wmx.X), std::max (mx.Y, wmx.Y), std::max (mx.Z, wmx.Z));
			if (!detail) {
				continue;
			}
			ResultWriter m;
			m.String ("name", model.Mesh_Name (meshes[index]));
			m.Number ("triangles", nt);
			m.Number ("vertices", nv);
			m.Raw ("min", Json_Vec (wmn));
			m.Raw ("max", Json_Vec (wmx));
			m.String ("collision", Collision_Names (attrs));
			if (attrs & FLAG_HIDDEN) {
				m.Bool ("hidden", true);
			}
			if (attrs & FLAG_TWO_SIDED) {
				m.Bool ("two_sided", true);
			}
			if (attrs & FLAG_GEOMETRY) {
				m.Bool ("editable", false);
			}
			m.Raw ("textures", Json_String_List (textures));
			const Chunk *tri = mesh.Find (0x20);
			std::map<u32, int> surfaces;
			for (size_t t = 0; tri != NULL && t + 32 <= tri->Data.size (); t += 32) {
				surfaces[Get_U32 (tri->Data, t + 12)] ++;
			}
			std::string s = "{";
			for (std::map<u32, int>::iterator it = surfaces.begin (); it != surfaces.end (); ++ it) {
				s += (s.size () > 1 ? "," : "") + Json_Quote (Surface_Name (it->first)) + ":" + Num (it->second);
			}
			m.Raw ("surfaces", s + "}");
			int bone = model.Mesh_Bone (meshes[index]);
			if (bone != 0) {
				m.Number ("bone", bone);
			}
			list += (list.size () > 1 ? "," : "") + m.Done ();
		}
		ResultWriter w;
		w.String ("model", model.Container_Name ());
		if (!model.HLod_Name ().empty ()) {
			w.String ("hlod", model.HLod_Name ());
		}
		w.Number ("meshes", (double)meshes.size ());
		w.Number ("triangles", tris);
		w.Number ("vertices", verts);
		w.Raw ("min", Json_Vec (mn));
		w.Raw ("max", Json_Vec (mx));
		w.Bool ("world_coordinates", model.Has_Placement ());
		w.Raw ("textures", Json_String_List (all_textures));
		if (detail) {
			w.Raw ("mesh_list", list + "]");
		} else {
			std::vector<std::string> names;
			for (size_t index = 0; index < meshes.size (); index ++) {
				names.push_back (model.Mesh_Name (meshes[index]));
			}
			w.Raw ("mesh_names", Json_String_List (names));
		}
		result = w.Done ();
		return true;
	}

	if (command == "height" || command == "raycast") {
		Vec3 origin, dir;
		double max_t = 1e30;
		if (command == "height") {
			double x = 0, y = 0;
			if (!params.Number_Required ("x", x, error) || !params.Number_Required ("y", y, error)) {
				return false;
			}
			origin = Vec3 (x, y, params.Number ("from_z", 100000));
			dir = Vec3 (0, 0, -1);
		} else {
			Vec3 to;
			if (!params.Vector ("from", origin, error) || !params.Vector ("to", to, error)) {
				if (error.empty ()) {
					error = "raycast needs from=x,y,z and to=x,y,z";
				}
				return false;
			}
			max_t = (to - origin).Length ();
			dir = (to - origin).Normalized ();
		}
		std::vector<int> meshes;
		if (!model.Select_Meshes (params.Get ("meshes", "*"), meshes, error)) {
			return false;
		}
		bool collision_only = params.Bool ("collision_only", false);
		double best = max_t;
		std::string best_mesh;
		Vec3 best_n;
		u32 best_surface = 0;
		std::vector<std::string> hits;
		for (size_t index = 0; index < meshes.size (); index ++) {
			MeshView view;
			std::string why;
			if (!view.Open (model, meshes[index], why)) {
				continue;
			}
			if (collision_only && (view.Attributes () & (FLAG_PHYS | FLAG_VEH)) == 0) {
				continue;
			}
			for (size_t f = 0; f < view.Faces.size (); f ++) {
				const Face &face = view.Faces[f];
				double t = 0;
				if (Ray_Triangle (origin, dir, view.P[face.V[0]], view.P[face.V[1]], view.P[face.V[2]], t) && t < best) {
					best = t;
					best_mesh = view.Name;
					best_n = view.Face_Normal (face);
					best_surface = view.Surface (face);
				}
			}
		}
		if (best_mesh.empty ()) {
			ResultWriter w;
			w.Bool ("hit", false);
			result = w.Done ();
			return true;
		}
		Vec3 p = origin + dir * best;
		ResultWriter w;
		w.Bool ("hit", true);
		w.Raw ("point", Json_Vec (p));
		if (command == "height") {
			w.Number ("z", p.Z);
		}
		w.String ("mesh", best_mesh);
		w.Raw ("normal", Json_Vec (best_n));
		w.String ("surface", Surface_Name (best_surface));
		result = w.Done ();
		return true;
	}

	if (command == "vertices") {
		Region region;
		if (!Build_Region (params, host, region, error)) {
			return false;
		}
		int limit = std::max (1, params.Integer ("limit", 100));
		std::vector<MeshView> views;
		std::vector<std::string> skipped;
		if (!Open_Views (model, params, &region, 0.01, views, skipped, error)) {
			return false;
		}
		std::string list = "[";
		int count = 0, shown = 0;
		for (size_t v = 0; v < views.size (); v ++) {
			for (u32 i = 0; i < views[v].P.size (); i ++) {
				if (!region.Inside (views[v].P[i])) {
					continue;
				}
				count ++;
				if (shown < limit) {
					char buffer[64];
					::sprintf (buffer, "{\"mesh\":%s,\"index\":%u,\"p\":", Json_Quote (views[v].Name).c_str (), i);
					list += (shown ? "," : "") + std::string (buffer) + Json_Vec (views[v].P[i]) + "}";
					shown ++;
				}
			}
		}
		ResultWriter w;
		w.Number ("count", count);
		w.Raw ("vertices", list + "]");
		result = w.Done ();
		return true;
	}

	if (command == "check") {
		std::vector<int> meshes;
		if (!model.Select_Meshes (params.Get ("meshes", "*"), meshes, error)) {
			return false;
		}
		std::string list = "[";
		int problems = 0;
		for (size_t index = 0; index < meshes.size (); index ++) {
			MeshView view;
			std::string why;
			if (!view.Open (model, meshes[index], why)) {
				list += (list.size () > 1 ? "," : "") + Json_Quote (why);
				problems ++;
				continue;
			}
			int degenerate = 0;
			std::map<std::pair<u32, u32>, int> edges;
			for (size_t f = 0; f < view.Faces.size (); f ++) {
				double area = 0;
				view.Face_Normal (view.Faces[f], &area);
				if (area < 1e-8) {
					degenerate ++;
				}
			}
			Groups groups;
			std::vector<MeshView> one (1, view);
			groups.Build (one, 1e-4);
			std::map<std::pair<int, int>, int> pos_edges;
			for (size_t f = 0; f < view.Faces.size (); f ++) {
				for (int k = 0; k < 3; k ++) {
					int a = groups.Of[0][view.Faces[f].V[k]];
					int b = groups.Of[0][view.Faces[f].V[(k + 1) % 3]];
					pos_edges[std::make_pair (std::min (a, b), std::max (a, b))] ++;
				}
			}
			int open = 0, shared3 = 0;
			for (std::map<std::pair<int, int>, int>::iterator it = pos_edges.begin (); it != pos_edges.end (); ++ it) {
				if (it->second == 1) {
					open ++;
				} else if (it->second > 2) {
					shared3 ++;
				}
			}
			if (degenerate > 0 || shared3 > 0) {
				problems ++;
			}
			ResultWriter m;
			m.String ("mesh", view.Name);
			m.Number ("degenerate_triangles", degenerate);
			m.Number ("open_edges", open);
			m.Number ("edges_on_3_or_more_triangles", shared3);
			list += (list.size () > 1 ? "," : "") + m.Done ();
		}
		ResultWriter w;
		w.Number ("meshes_with_problems", problems);
		w.Raw ("meshes", list + "]");
		w.String ("note", "open edges are normal on terrain borders and cut edges; they show holes only where the ground should be closed");
		result = w.Done ();
		return true;
	}

	handled = false;
	return false;
}

const char *
Help_Text (void)
{
	return
		"Mesh commands (coordinates in metres, world space when the model belongs to a level object):\n"
		"  mesh-open <file.w3d | model name> [node=<terrain object id>]   open a model for editing\n"
		"  mesh-info [meshes=pattern] [detail=true]     meshes, triangles, bounds, textures, collision\n"
		"  mesh-save [path] [rename=NEWNAME]             write the .w3d (rename also renames the model inside)\n"
		"  mesh-apply                                     show the edits in the editor now\n"
		"  mesh-undo [steps] | mesh-redo [steps] | mesh-close [discard=true] | mesh-status\n"
		"Regions (for cut, split, crop, delete-faces, subdivide, deform, paint, uv, vertices):\n"
		"  shape=box min=x,y,z max=x,y,z | center=x,y,z size=x,y,z [heading= pitch= roll=]\n"
		"  shape=zone zone=<id>   shape=selection   shape=all\n"
		"  shape=cylinder center=x,y,z radius= height= [axis=z] [sides=24]\n"
		"  shape=tube from=x,y,z to=x,y,z radius= [sides=16]\n"
		"  shape=profile from= to= profile=across,up;across,up;...   (any cross-section along a line)\n"
		"  shape=sphere center= radius=   shape=prism points=x,y;... [zmin= zmax=]\n"
		"  shape=path points=x,y,z;... | waypath=<id>  width= [above= below=]\n"
		"  shape=inside solid=<building meshes> [solid_proxies=MGPWR_INT*] [enclosed=0.75] [edge=0.5]\n"
		"      the building's rooms: cut removes ground only where it runs through them (meshes not given: all but the building)\n"
		"  meshes=a,b,TERR* ,!SKIP*  limits any edit to some meshes\n"
		"Edits:\n"
		"  mesh-cut <region> [invert=true]      remove what is inside (crop: keep only inside)\n"
		"  mesh-split <region> [into=NAME]      slice along the region; into= moves the inside to new meshes\n"
		"  mesh-delete-faces <region> [select=center|any|all]\n"
		"  mesh-subdivide <region> edge=2       split long edges so the area can be shaped\n"
		"  mesh-deform <region> op=move|raise|flatten|ramp|follow|smooth|noise|scale|rotate|terrace|drape|snap\n"
		"      drape: heights from the ground of onto=<meshes> below/above   snap: to their nearest vertex within distance=\n"
		"      offset= amount= height= from= to= width= iterations= amplitude= scale= seed= factor= degrees= step=\n"
		"      falloff=<m> curve=smooth|linear|sharp|round strength= ignore_z=true normals=keep\n"
		"  mesh-add type=grid min=x,y max=x,y | points=x,y;... z= cell=4   (new terrain patch to shape with deform)\n"
		"  mesh-add type=box|wall|ramp|plane|prism|cylinder|tube|road texture=<name> [top_texture= side_texture=\n"
		"      bottom_texture=] [name=] [like=<mesh>] [collision=phys,proj,vis,cam,veh|none] [surface=dirt]\n"
		"      [color=r,g,b] [uv=4] [inside=true] [faces=top,sides,bottom] [segment=2] + the shape's own values\n"
		"  mesh-paint <region> color=r,g,b[,a] [mode=set|multiply|add|darken|lighten] [falloff=]\n"
		"  mesh-uv <region> [scale=4] [mode=box|top] [offset=u,v] [rotate=deg]\n"
		"  mesh-import file=<other.w3d> meshes=REF^* [to=x,y,z | offset=x,y,z] [heading=deg] [pivot=x,y,z] [prefix=]\n"
		"      [replace=OLD^*] puts them where OLD^* stood (middle, floor height) and deletes OLD^* (align= only places)\n"
		"      [proxies=PAT*] also copies the source's proxies (interiors, doors) with the same move\n"
		"  mesh-delete-proxies name=MGPWR_*   remove proxies (interiors, doors, VIS) from the model\n"
		"      keeps names (unless taken), materials, textures, flags; pivot defaults to the middle of the meshes at floor height\n"
		"  mesh-rename mesh=OLD to=NEW   mesh-delete meshes=   mesh-duplicate meshes= [name=] [offset=]\n"
		"  mesh-transform meshes= [offset=] [heading=] [scale=] [center=]\n"
		"  mesh-flags meshes= [collision=] [hidden=] [two_sided=] [cast_shadow=] [surface=]\n"
		"  mesh-texture meshes= from=<old.tga> to=<new.tga>   mesh-merge meshes=a,b [into=]\n"
		"  mesh-normals meshes= [region] [smoothing_angle=60]   mesh-model-rename to=NEWNAME\n"
		"Queries: mesh-height x= y=   mesh-raycast from= to=   mesh-vertices <region> [limit=]   mesh-check\n"
		"  mesh-proxies [name=pattern]   proxies with position and heading   mesh-inside x= y= z= solid=...  test a point (step= [z=]: a map)\n";
}

}
