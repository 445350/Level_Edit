// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "MeshEdit.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <algorithm>

#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

namespace MeshEdit
{

static const double PI = 3.14159265358979323846;

double
Vec3::Length (void) const
{
	return ::sqrt (X * X + Y * Y + Z * Z);
}

Vec3
Vec3::Normalized (void) const
{
	double len = Length ();
	if (len < 1e-12) {
		return Vec3 (0, 0, 0);
	}
	return Vec3 (X / len, Y / len, Z / len);
}

double
Dot (const Vec3 &a, const Vec3 &b)
{
	return a.X * b.X + a.Y * b.Y + a.Z * b.Z;
}

Vec3
Cross (const Vec3 &a, const Vec3 &b)
{
	return Vec3 (a.Y * b.Z - a.Z * b.Y, a.Z * b.X - a.X * b.Z, a.X * b.Y - a.Y * b.X);
}

Vec3
Lerp (const Vec3 &a, const Vec3 &b, double t)
{
	return Vec3 (a.X + (b.X - a.X) * t, a.Y + (b.Y - a.Y) * t, a.Z + (b.Z - a.Z) * t);
}

Mat::Mat (void)
{
	for (int row = 0; row < 3; row ++) {
		for (int col = 0; col < 4; col ++) {
			M[row][col] = (row == col) ? 1.0 : 0.0;
		}
	}
}

Mat
Mat::Translation (const Vec3 &v)
{
	Mat m;
	m.M[0][3] = v.X;
	m.M[1][3] = v.Y;
	m.M[2][3] = v.Z;
	return m;
}

Mat
Mat::Rotation_Z (double a)
{
	Mat m;
	m.M[0][0] = ::cos (a);	m.M[0][1] = -::sin (a);
	m.M[1][0] = ::sin (a);	m.M[1][1] = ::cos (a);
	return m;
}

Mat
Mat::Rotation_X (double a)
{
	Mat m;
	m.M[1][1] = ::cos (a);	m.M[1][2] = -::sin (a);
	m.M[2][1] = ::sin (a);	m.M[2][2] = ::cos (a);
	return m;
}

Mat
Mat::Rotation_Y (double a)
{
	Mat m;
	m.M[0][0] = ::cos (a);	m.M[0][2] = ::sin (a);
	m.M[2][0] = -::sin (a);	m.M[2][2] = ::cos (a);
	return m;
}

Mat
Mat::Scale (const Vec3 &s)
{
	Mat m;
	m.M[0][0] = s.X;
	m.M[1][1] = s.Y;
	m.M[2][2] = s.Z;
	return m;
}

Mat
Mat::From_Quaternion (double x, double y, double z, double w, const Vec3 &pos)
{
	Mat m;
	m.M[0][0] = 1.0 - 2.0 * (y * y + z * z);
	m.M[0][1] = 2.0 * (x * y - z * w);
	m.M[0][2] = 2.0 * (z * x + y * w);
	m.M[1][0] = 2.0 * (x * y + z * w);
	m.M[1][1] = 1.0 - 2.0 * (z * z + x * x);
	m.M[1][2] = 2.0 * (y * z - x * w);
	m.M[2][0] = 2.0 * (z * x - y * w);
	m.M[2][1] = 2.0 * (y * z + x * w);
	m.M[2][2] = 1.0 - 2.0 * (y * y + x * x);
	m.M[0][3] = pos.X;
	m.M[1][3] = pos.Y;
	m.M[2][3] = pos.Z;
	return m;
}

Mat
Mat::From_Floats (const float rows[12])
{
	Mat m;
	for (int index = 0; index < 12; index ++) {
		m.M[index / 4][index % 4] = rows[index];
	}
	return m;
}

Mat
Mat::operator * (const Mat &b) const
{
	Mat r;
	for (int row = 0; row < 3; row ++) {
		for (int col = 0; col < 4; col ++) {
			double value = 0;
			for (int k = 0; k < 3; k ++) {
				value += M[row][k] * b.M[k][col];
			}
			if (col == 3) {
				value += M[row][3];
			}
			r.M[row][col] = value;
		}
	}
	return r;
}

Vec3
Mat::Point (const Vec3 &p) const
{
	return Vec3 (	M[0][0] * p.X + M[0][1] * p.Y + M[0][2] * p.Z + M[0][3],
						M[1][0] * p.X + M[1][1] * p.Y + M[1][2] * p.Z + M[1][3],
						M[2][0] * p.X + M[2][1] * p.Y + M[2][2] * p.Z + M[2][3]);
}

Vec3
Mat::Direction (const Vec3 &d) const
{
	return Vec3 (	M[0][0] * d.X + M[0][1] * d.Y + M[0][2] * d.Z,
						M[1][0] * d.X + M[1][1] * d.Y + M[1][2] * d.Z,
						M[2][0] * d.X + M[2][1] * d.Y + M[2][2] * d.Z);
}

Mat
Mat::Inverse (void) const
{
	double a = M[0][0], b = M[0][1], c = M[0][2];
	double d = M[1][0], e = M[1][1], f = M[1][2];
	double g = M[2][0], h = M[2][1], i = M[2][2];
	double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
	Mat r;
	if (::fabs (det) < 1e-20) {
		return r;
	}
	double inv = 1.0 / det;
	r.M[0][0] = (e * i - f * h) * inv;
	r.M[0][1] = (c * h - b * i) * inv;
	r.M[0][2] = (b * f - c * e) * inv;
	r.M[1][0] = (f * g - d * i) * inv;
	r.M[1][1] = (a * i - c * g) * inv;
	r.M[1][2] = (c * d - a * f) * inv;
	r.M[2][0] = (d * h - e * g) * inv;
	r.M[2][1] = (b * g - a * h) * inv;
	r.M[2][2] = (a * e - b * d) * inv;
	Vec3 t = r.Direction (Vec3 (M[0][3], M[1][3], M[2][3]));
	r.M[0][3] = -t.X;
	r.M[1][3] = -t.Y;
	r.M[2][3] = -t.Z;
	return r;
}

Vec3
Mat::Normal (const Vec3 &n) const
{
	Mat inv = Inverse ();
	Vec3 r (	inv.M[0][0] * n.X + inv.M[1][0] * n.Y + inv.M[2][0] * n.Z,
				inv.M[0][1] * n.X + inv.M[1][1] * n.Y + inv.M[2][1] * n.Z,
				inv.M[0][2] * n.X + inv.M[1][2] * n.Y + inv.M[2][2] * n.Z);
	return r.Normalized ();
}

bool
Mat::Is_Identity (void) const
{
	for (int row = 0; row < 3; row ++) {
		for (int col = 0; col < 4; col ++) {
			if (::fabs (M[row][col] - ((row == col) ? 1.0 : 0.0)) > 1e-9) {
				return false;
			}
		}
	}
	return true;
}


static bool
Is_Container_Id (u32 id)
{
	switch (id)
	{
		case 0x00: case 0x23: case 0x24: case 0x25: case 0x26:
		case 0x2A: case 0x2B: case 0x30: case 0x31: case 0x38: case 0x48:
		case 0x90: case 0x100: case 0x420: case 0x700: case 0x702: case 0x705: case 0x706:
			return true;
	}
	return false;
}

static bool
Parses_As_Chunks (const u8 *data, size_t start, size_t end)
{
	size_t pos = start;
	while (pos < end) {
		if (pos + 8 > end) {
			return false;
		}
		u32 size = 0;
		::memcpy (&size, data + pos + 4, 4);
		size &= 0x7FFFFFFF;
		pos += 8 + (size_t)size;
	}
	return pos == end;
}

static bool
Parse_Range (const u8 *data, size_t start, size_t end, std::vector<Chunk> &out, int depth, std::string &error)
{
	if (depth > 32) {
		error = "chunks are nested too deeply";
		return false;
	}
	size_t pos = start;
	while (pos + 8 <= end) {
		Chunk chunk;
		u32 size = 0;
		::memcpy (&chunk.Id, data + pos, 4);
		::memcpy (&size, data + pos + 4, 4);
		chunk.Flag = (size & 0x80000000) != 0;
		size &= 0x7FFFFFFF;
		size_t body = pos + 8;
		if (body + size > end) {
			char text[96];
			::sprintf (text, "chunk 0x%X at byte %u runs past the end of the file", chunk.Id, (unsigned)pos);
			error = text;
			return false;
		}
		if (chunk.Flag || (Is_Container_Id (chunk.Id) && Parses_As_Chunks (data, body, body + size))) {
			chunk.Container = true;
			if (!Parse_Range (data, body, body + size, chunk.Children, depth + 1, error)) {
				return false;
			}
		} else {
			chunk.Data.assign (data + body, data + body + size);
		}
		out.push_back (chunk);
		pos = body + size;
	}
	return true;
}

bool
Parse_Chunks (const u8 *data, size_t size, std::vector<Chunk> &out, std::string &error)
{
	out.clear ();
	return Parse_Range (data, 0, size, out, 0, error);
}

Chunk
Chunk::Make_Container (u32 id, bool flag)
{
	Chunk chunk;
	chunk.Id = id;
	chunk.Container = true;
	chunk.Flag = flag;
	return chunk;
}

Chunk *
Chunk::Find (u32 id)
{
	for (size_t index = 0; index < Children.size (); index ++) {
		if (Children[index].Id == id) {
			return &Children[index];
		}
	}
	return NULL;
}

const Chunk *
Chunk::Find (u32 id) const
{
	for (size_t index = 0; index < Children.size (); index ++) {
		if (Children[index].Id == id) {
			return &Children[index];
		}
	}
	return NULL;
}

int
Chunk::Count (u32 id) const
{
	int count = 0;
	for (size_t index = 0; index < Children.size (); index ++) {
		if (Children[index].Id == id) {
			count ++;
		}
	}
	return count;
}

void
Chunk::Remove (u32 id)
{
	size_t out = 0;
	for (size_t index = 0; index < Children.size (); index ++) {
		if (Children[index].Id != id) {
			if (out != index) {
				std::swap (Children[out], Children[index]);
			}
			out ++;
		}
	}
	Children.resize (out);
}

size_t
Chunk::Encoded_Size (void) const
{
	size_t size = 8;
	if (Container) {
		for (size_t index = 0; index < Children.size (); index ++) {
			size += Children[index].Encoded_Size ();
		}
	} else {
		size += Data.size ();
	}
	return size;
}

void
Chunk::Encode (std::vector<u8> &out) const
{
	u32 size = (u32)(Encoded_Size () - 8);
	if (Container && Flag) {
		size |= 0x80000000;
	}
	const u8 *id = (const u8 *)&Id;
	out.insert (out.end (), id, id + 4);
	const u8 *sz = (const u8 *)&size;
	out.insert (out.end (), sz, sz + 4);
	if (Container) {
		for (size_t index = 0; index < Children.size (); index ++) {
			Children[index].Encode (out);
		}
	} else {
		out.insert (out.end (), Data.begin (), Data.end ());
	}
}

void
Encode_Chunks (const std::vector<Chunk> &chunks, std::vector<u8> &out)
{
	size_t total = 0;
	for (size_t index = 0; index < chunks.size (); index ++) {
		total += chunks[index].Encoded_Size ();
	}
	out.clear ();
	out.reserve (total);
	for (size_t index = 0; index < chunks.size (); index ++) {
		chunks[index].Encode (out);
	}
}

static std::string
Lower (const std::string &text)
{
	std::string out = text;
	for (size_t index = 0; index < out.size (); index ++) {
		out[index] = (char)::tolower ((unsigned char)out[index]);
	}
	return out;
}

bool
MeshParams::Parse (const std::vector<std::string> &tokens, size_t first, std::string &error)
{
	int positional = 0;
	for (size_t index = first; index < tokens.size (); index ++) {
		const std::string &token = tokens[index];
		size_t eq = token.find ('=');
		if (eq == std::string::npos || eq == 0) {
			char key[16];
			::sprintf (key, "_%d", ++ positional);
			Values[key] = token;
		} else {
			std::string key = Lower (token.substr (0, eq));
			Values[key] = token.substr (eq + 1);
		}
	}
	return true;
}

bool
MeshParams::Has (const char *key) const
{
	bool has = Values.find (key) != Values.end ();
	if (has) {
		Read.insert (key);
	}
	return has;
}

std::string
MeshParams::Get (const char *key, const char *def) const
{
	std::map<std::string, std::string>::const_iterator it = Values.find (key);
	if (it == Values.end ()) {
		return def;
	}
	Read.insert (key);
	return it->second;
}

static bool
Parse_Double (const std::string &text, double &value)
{
	if (text.empty ()) {
		return false;
	}
	char *end = NULL;
	value = ::strtod (text.c_str (), &end);
	while (end != NULL && (*end == ' ' || *end == '\t')) {
		end ++;
	}
	return end != NULL && *end == 0 && value == value;
}

double
MeshParams::Number (const char *key, double def) const
{
	double value = def;
	if (Has (key) && !Parse_Double (Get (key), value)) {
		value = def;
	}
	return value;
}

bool
MeshParams::Number_Required (const char *key, double &value, std::string &error) const
{
	if (!Has (key)) {
		error = std::string (key) + "= is required";
		return false;
	}
	if (!Parse_Double (Get (key), value)) {
		error = std::string (key) + "= must be a number";
		return false;
	}
	return true;
}

bool
MeshParams::Bool (const char *key, bool def) const
{
	if (!Has (key)) {
		return def;
	}
	std::string value = Lower (Get (key));
	if (value == "true" || value == "1" || value == "yes" || value == "on") {
		return true;
	}
	if (value == "false" || value == "0" || value == "no" || value == "off") {
		return false;
	}
	return def;
}

int
MeshParams::Integer (const char *key, int def) const
{
	return (int)::floor (Number (key, def) + 0.5);
}

static void
Split (const std::string &text, char sep, std::vector<std::string> &out)
{
	out.clear ();
	std::string current;
	for (size_t index = 0; index < text.size (); index ++) {
		if (text[index] == sep) {
			out.push_back (current);
			current.erase ();
		} else {
			current += text[index];
		}
	}
	out.push_back (current);
}

static bool
Parse_Numbers (const std::string &text, std::vector<double> &values)
{
	std::string clean = text;
	for (size_t index = 0; index < clean.size (); index ++) {
		if (clean[index] == '[' || clean[index] == ']' || clean[index] == '(' || clean[index] == ')') {
			clean[index] = ' ';
		}
	}
	std::vector<std::string> parts;
	Split (clean, ',', parts);
	values.clear ();
	for (size_t index = 0; index < parts.size (); index ++) {
		double value = 0;
		std::string part = parts[index];
		while (!part.empty () && part[0] == ' ') {
			part.erase (0, 1);
		}
		while (!part.empty () && part[part.size () - 1] == ' ') {
			part.erase (part.size () - 1);
		}
		if (!Parse_Double (part, value)) {
			return false;
		}
		values.push_back (value);
	}
	return true;
}

bool
MeshParams::Vector (const char *key, Vec3 &value, std::string &error) const
{
	if (!Has (key)) {
		return false;
	}
	std::vector<double> values;
	if (!Parse_Numbers (Get (key), values) || values.size () != 3) {
		error = std::string (key) + "= must be x,y,z";
		return false;
	}
	value = Vec3 (values[0], values[1], values[2]);
	return true;
}

bool
MeshParams::Points (const char *key, std::vector<Vec3> &points, int dims, std::string &error) const
{
	points.clear ();
	if (!Has (key)) {
		return false;
	}
	std::vector<std::string> items;
	Split (Get (key), ';', items);
	for (size_t index = 0; index < items.size (); index ++) {
		if (items[index].find_first_not_of (" ") == std::string::npos) {
			continue;
		}
		std::vector<double> values;
		if (!Parse_Numbers (items[index], values) || ((int)values.size () != dims && !(dims == 2 && values.size () == 3))) {
			error = std::string (key) + (dims == 2 ? "= must be x,y;x,y;... (a z is ignored)" : "= must be x,y,z;x,y,z;...");
			return false;
		}
		points.push_back (Vec3 (values[0], values[1], dims > 2 ? values[2] : 0.0));
	}
	return true;
}

std::vector<std::string>
MeshParams::List (const char *key) const
{
	std::vector<std::string> out;
	if (Has (key)) {
		std::vector<std::string> parts;
		Split (Get (key), ',', parts);
		for (size_t index = 0; index < parts.size (); index ++) {
			if (!parts[index].empty ()) {
				out.push_back (parts[index]);
			}
		}
	}
	return out;
}

std::string
MeshParams::Unused (void) const
{
	std::string out;
	for (std::map<std::string, std::string>::const_iterator it = Values.begin (); it != Values.end (); ++ it) {
		if (Read.find (it->first) == Read.end ()) {
			if (!out.empty ()) {
				out += ", ";
			}
			out += it->first[0] == '_' ? ("'" + it->second + "'") : it->first;
		}
	}
	return out;
}

static double
Outline_Distance (const std::vector<Vec3> &poly, double x, double y)
{
	double best = 1e30;
	bool inside = false;
	for (size_t index = 0; index < poly.size (); index ++) {
		const Vec3 &a = poly[index];
		const Vec3 &b = poly[(index + 1) % poly.size ()];
		double dx = b.X - a.X;
		double dy = b.Y - a.Y;
		double len2 = dx * dx + dy * dy;
		double t = (len2 > 0) ? ((x - a.X) * dx + (y - a.Y) * dy) / len2 : 0;
		t = std::max (0.0, std::min (1.0, t));
		double ex = a.X + dx * t - x;
		double ey = a.Y + dy * t - y;
		best = std::min (best, ex * ex + ey * ey);
		if ((a.Y > y) != (b.Y > y) && x < a.X + dx * (y - a.Y) / dy) {
			inside = !inside;
		}
	}
	best = ::sqrt (best);
	return inside ? -best : best;
}

static void
Set_Outline (Region &region, const std::vector<Vec3> &poly, const Vec3 &origin, const Vec3 &dir, double length, const Vec3 &right, const Vec3 &up)
{
	if (region.Pieces.size () > 1) {
		region.Outline = poly;
		region.OutlineOrigin = origin;
		region.OutlineDir = dir;
		region.OutlineRight = right;
		region.OutlineUp = up;
		region.OutlineLength = length;
	}
}

double
Region::Distance (const Vec3 &p) const
{
	if (All) {
		return -1e30;
	}
	if (Solid) {
		Vec3 out (std::max (0.0, std::max (Min.X - p.X, p.X - Max.X)), std::max (0.0, std::max (Min.Y - p.Y, p.Y - Max.Y)),
					 std::max (0.0, std::max (Min.Z - p.Z, p.Z - Max.Z)));
		double outside = out.Length ();
		if (outside > 0) {
			return outside;
		}
		if (!Pieces.empty ()) {
			Region limit;
			limit.Pieces = Pieces;
			if (limit.Distance (p) > 1e-6) {
				return 1e6;
			}
		}
		return Solid->Contains (p) ? -1.0 : 1e6;
	}
	if (!Outline.empty ()) {
		Vec3 q = p - OutlineOrigin;
		double d = Outline_Distance (Outline, Dot (q, OutlineRight), Dot (q, OutlineUp));
		if (OutlineLength > 0) {
			double along = Dot (q, OutlineDir);
			d = std::max (d, std::max (-along, along - OutlineLength));
		}
		return d;
	}
	double best = 1e30;
	for (size_t piece = 0; piece < Pieces.size (); piece ++) {
		double worst = -1e30;
		const std::vector<Plane> &planes = Pieces[piece];
		for (size_t index = 0; index < planes.size (); index ++) {
			double d = planes[index].Distance (p);
			if (d > worst) {
				worst = d;
			}
		}
		if (worst < best) {
			best = worst;
		}
	}
	return best;
}

bool
Region::Box_Outside (const Vec3 &mn, const Vec3 &mx) const
{
	if (All) {
		return false;
	}
	if (Solid) {
		return mx.X < Min.X || mx.Y < Min.Y || mx.Z < Min.Z || mn.X > Max.X || mn.Y > Max.Y || mn.Z > Max.Z;
	}
	for (size_t piece = 0; piece < Pieces.size (); piece ++) {
		bool outside = false;
		const std::vector<Plane> &planes = Pieces[piece];
		for (size_t index = 0; index < planes.size () && !outside; index ++) {
			bool all_out = true;
			for (int corner = 0; corner < 8 && all_out; corner ++) {
				Vec3 p ((corner & 1) ? mx.X : mn.X, (corner & 2) ? mx.Y : mn.Y, (corner & 4) ? mx.Z : mn.Z);
				if (planes[index].Distance (p) <= 1e-6) {
					all_out = false;
				}
			}
			outside = all_out;
		}
		if (!outside) {
			return false;
		}
	}
	return true;
}

bool
HostClass::Read_File (const std::string &name, std::vector<u8> &data, std::string &error)
{
	FILE *file = ::fopen (name.c_str (), "rb");
	if (file == NULL) {
		error = "cannot open " + name;
		return false;
	}
	::fseek (file, 0, SEEK_END);
	long size = ::ftell (file);
	::fseek (file, 0, SEEK_SET);
	data.resize (size > 0 ? (size_t)size : 0);
	bool ok = size <= 0 || ::fread (&data[0], 1, (size_t)size, file) == (size_t)size;
	::fclose (file);
	if (!ok) {
		error = "cannot read " + name;
	}
	return ok;
}

static std::vector<Plane>
Box_Planes (const Vec3 &center, const Vec3 &half, const Mat &rot)
{
	std::vector<Plane> planes;
	for (int axis = 0; axis < 3; axis ++) {
		Vec3 a (rot.M[0][axis], rot.M[1][axis], rot.M[2][axis]);
		a = a.Normalized ();
		double h = half[axis];
		planes.push_back (Plane (a, Dot (a, center) + h));
		planes.push_back (Plane (-a, -Dot (a, center) + h));
	}
	return planes;
}

static void
Segment_Frame (const Vec3 &from, const Vec3 &to, Vec3 &dir, Vec3 &right, Vec3 &up)
{
	dir = (to - from).Normalized ();
	right = Cross (dir, Vec3 (0, 0, 1));
	if (right.Length () < 1e-6) {
		right = Vec3 (1, 0, 0);
	}
	right = right.Normalized ();
	up = Cross (right, dir).Normalized ();
}

static double
Signed_Area_2D (const std::vector<Vec3> &poly)
{
	double area = 0;
	for (size_t index = 0; index < poly.size (); index ++) {
		const Vec3 &a = poly[index];
		const Vec3 &b = poly[(index + 1) % poly.size ()];
		area += a.X * b.Y - b.X * a.Y;
	}
	return area * 0.5;
}

static bool
Is_Convex_2D (const std::vector<Vec3> &poly)
{
	size_t n = poly.size ();
	for (size_t index = 0; index < n; index ++) {
		const Vec3 &a = poly[index];
		const Vec3 &b = poly[(index + 1) % n];
		const Vec3 &c = poly[(index + 2) % n];
		double cross = (b.X - a.X) * (c.Y - b.Y) - (b.Y - a.Y) * (c.X - b.X);
		if (cross < -1e-9) {
			return false;
		}
	}
	return true;
}

static void
Triangulate_2D (const std::vector<Vec3> &poly, std::vector<int> &tris)
{
	std::vector<int> left;
	for (size_t index = 0; index < poly.size (); index ++) {
		left.push_back ((int)index);
	}
	int guard = 0;
	while (left.size () > 3 && guard < 10000) {
		guard ++;
		bool clipped = false;
		for (size_t k = 0; k < left.size (); k ++) {
			int ia = left[(k + left.size () - 1) % left.size ()];
			int ib = left[k];
			int ic = left[(k + 1) % left.size ()];
			const Vec3 &a = poly[ia];
			const Vec3 &b = poly[ib];
			const Vec3 &c = poly[ic];
			double cross = (b.X - a.X) * (c.Y - a.Y) - (b.Y - a.Y) * (c.X - a.X);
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
				double d1 = (b.X - a.X) * (p.Y - a.Y) - (b.Y - a.Y) * (p.X - a.X);
				double d2 = (c.X - b.X) * (p.Y - b.Y) - (c.Y - b.Y) * (p.X - b.X);
				double d3 = (a.X - c.X) * (p.Y - c.Y) - (a.Y - c.Y) * (p.X - c.X);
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
			break;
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

static void
Extrusion_Pieces (std::vector<Vec3> poly, const Vec3 &origin, const Vec3 &dir, double length,
						const Vec3 &right, const Vec3 &up, std::vector<std::vector<Plane> > &pieces)
{
	if (Signed_Area_2D (poly) < 0) {
		std::reverse (poly.begin (), poly.end ());
	}
	std::vector<std::vector<Vec3> > convex;
	if (Is_Convex_2D (poly)) {
		convex.push_back (poly);
	} else {
		std::vector<int> tris;
		Triangulate_2D (poly, tris);
		for (size_t index = 0; index + 2 < tris.size (); index += 3) {
			std::vector<Vec3> tri;
			tri.push_back (poly[tris[index]]);
			tri.push_back (poly[tris[index + 1]]);
			tri.push_back (poly[tris[index + 2]]);
			convex.push_back (tri);
		}
	}
	for (size_t c = 0; c < convex.size (); c ++) {
		std::vector<Plane> planes;
		planes.push_back (Plane (-dir, -Dot (dir, origin)));
		planes.push_back (Plane (dir, Dot (dir, origin) + length));
		const std::vector<Vec3> &p = convex[c];
		for (size_t index = 0; index < p.size (); index ++) {
			const Vec3 &a = p[index];
			const Vec3 &b = p[(index + 1) % p.size ()];
			Vec3 n2 = Vec3 (b.Y - a.Y, -(b.X - a.X), 0).Normalized ();
			Vec3 n = (right * n2.X + up * n2.Y).Normalized ();
			Vec3 point = origin + right * a.X + up * a.Y;
			planes.push_back (Plane (n, Dot (n, point)));
		}
		pieces.push_back (planes);
	}
}

static std::vector<Vec3>
Circle_2D (double radius, int sides, double arc_degrees)
{
	std::vector<Vec3> poly;
	if (sides < 3) {
		sides = 3;
	}
	double apothem_scale = 1.0 / ::cos (PI / sides);
	for (int index = 0; index < sides; index ++) {
		double a = -PI / 2 + PI / sides + 2 * PI * index / sides;
		poly.push_back (Vec3 (::cos (a) * radius * apothem_scale, ::sin (a) * radius * apothem_scale, 0));
	}
	return poly;
}

static Mat
Orientation (const MeshParams &params)
{
	double heading = params.Number ("heading", 0) * PI / 180.0;
	double pitch = params.Number ("pitch", 0) * PI / 180.0;
	double roll = params.Number ("roll", 0) * PI / 180.0;
	return Mat::Rotation_Z (heading) * Mat::Rotation_Y (pitch) * Mat::Rotation_X (roll);
}

static void
Update_Bounds (Region &region)
{
	(void)region;
}

bool
Build_Region (const MeshParams &params, HostClass &host, Region &region, std::string &error)
{
	region = Region ();
	std::string shape = Lower (params.Get ("shape"));
	if (shape.empty ()) {
		if (params.Has ("zone")) {
			shape = "zone";
		} else if (params.Has ("waypath")) {
			shape = "path";
		} else if (params.Has ("min") || params.Has ("size")) {
			shape = "box";
		} else {
			error = "give a region: shape=box|zone|selection|cylinder|tube|profile|sphere|prism|path|inside|all";
			return false;
		}
	}
	region.Description = shape;
	region.Min = Vec3 (-1e30, -1e30, -1e30);
	region.Max = Vec3 (1e30, 1e30, 1e30);

	if (shape == "all") {
		region.All = true;
		return true;
	}

	if (shape == "inside" || shape == "solid") {
		return Build_Solid_Region (params, host, region, error);
	}

	if (shape == "box" || shape == "selection" || shape == "zone") {
		Vec3 center;
		Vec3 half;
		Mat rot = Orientation (params);
		if (shape == "zone") {
			Mat tm;
			if (!host.Zone_Box (params.Get ("zone"), tm, half, error)) {
				return false;
			}
			center = tm.Get_Translation ();
			rot = tm;
		} else if (shape == "selection") {
			Vec3 mn, mx;
			if (!host.Selection_Box (mn, mx, error)) {
				return false;
			}
			center = (mn + mx) * 0.5;
			half = (mx - mn) * 0.5;
		} else {
			Vec3 mn, mx, size;
			if (params.Vector ("min", mn, error) && params.Vector ("max", mx, error)) {
				center = (mn + mx) * 0.5;
				half = (mx - mn) * 0.5;
			} else if (params.Vector ("center", center, error) && params.Vector ("size", size, error)) {
				half = size * 0.5;
			} else {
				if (error.empty ()) {
					error = "a box needs min= and max=, or center= and size=";
				}
				return false;
			}
		}
		double grow = params.Number ("grow", 0);
		half = Vec3 (::fabs (half.X) + grow, ::fabs (half.Y) + grow, ::fabs (half.Z) + grow);
		region.Pieces.push_back (Box_Planes (center, half, rot));
		double r = half.Length ();
		region.Min = center - Vec3 (r, r, r);
		region.Max = center + Vec3 (r, r, r);
		return true;
	}

	if (shape == "cylinder" || shape == "tube" || shape == "profile") {
		Vec3 from, to;
		if (shape == "cylinder") {
			double height = 0;
			if (!params.Vector ("center", from, error)) {
				if (error.empty ()) {
					error = "a cylinder needs center= (the middle of its base), radius= and height=";
				}
				return false;
			}
			if (!params.Number_Required ("height", height, error)) {
				return false;
			}
			std::string axis = Lower (params.Get ("axis", "z"));
			Vec3 a = axis == "x" ? Vec3 (1, 0, 0) : (axis == "y" ? Vec3 (0, 1, 0) : Vec3 (0, 0, 1));
			to = from + a * height;
		} else {
			if (!params.Vector ("from", from, error) || !params.Vector ("to", to, error)) {
				if (error.empty ()) {
					error = shape + " needs from=x,y,z and to=x,y,z";
				}
				return false;
			}
		}
		double length = (to - from).Length ();
		if (length < 1e-6) {
			error = "from and to are the same point";
			return false;
		}
		Vec3 dir, right, up;
		Segment_Frame (from, to, dir, right, up);
		std::vector<Vec3> poly;
		if (shape == "profile") {
			if (!params.Points ("profile", poly, 2, error) || poly.size () < 3) {
				if (error.empty ()) {
					error = "profile= needs at least 3 points across,up;... (metres right of and above the from-to line)";
				}
				return false;
			}
		} else {
			double radius = 0;
			if (!params.Number_Required ("radius", radius, error)) {
				return false;
			}
			poly = Circle_2D (radius, params.Integer ("sides", shape == "cylinder" ? 24 : 16), 360);
		}
		double grow = params.Number ("grow", 0);
		Extrusion_Pieces (poly, from - dir * grow, dir, length + grow * 2, right, up, region.Pieces);
		Set_Outline (region, poly, from - dir * grow, dir, length + grow * 2, right, up);
		double r = 0;
		for (size_t index = 0; index < poly.size (); index ++) {
			r = std::max (r, poly[index].Length ());
		}
		r += grow;
		region.Min = Vec3 (std::min (from.X, to.X) - r, std::min (from.Y, to.Y) - r, std::min (from.Z, to.Z) - r);
		region.Max = Vec3 (std::max (from.X, to.X) + r, std::max (from.Y, to.Y) + r, std::max (from.Z, to.Z) + r);
		return true;
	}

	if (shape == "sphere") {
		Vec3 center;
		double radius = 0;
		if (!params.Vector ("center", center, error) || !params.Number_Required ("radius", radius, error)) {
			if (error.empty ()) {
				error = "a sphere needs center= and radius=";
			}
			return false;
		}
		int sides = std::max (6, params.Integer ("sides", 16));
		int rings = sides / 2;
		std::vector<Plane> planes;
		for (int ring = 0; ring <= rings; ring ++) {
			double lat = -PI / 2 + PI * ring / rings;
			int count = (ring == 0 || ring == rings) ? 1 : sides;
			for (int k = 0; k < count; k ++) {
				double lon = 2 * PI * k / sides;
				Vec3 n (::cos (lat) * ::cos (lon), ::cos (lat) * ::sin (lon), ::sin (lat));
				planes.push_back (Plane (n, Dot (n, center) + radius));
			}
		}
		region.Pieces.push_back (planes);
		region.Min = center - Vec3 (radius * 1.2, radius * 1.2, radius * 1.2);
		region.Max = center + Vec3 (radius * 1.2, radius * 1.2, radius * 1.2);
		return true;
	}

	if (shape == "prism") {
		std::vector<Vec3> poly;
		if (!params.Points ("points", poly, 2, error) || poly.size () < 3) {
			if (error.empty ()) {
				error = "a prism needs points=x,y;x,y;x,y;... (at least 3)";
			}
			return false;
		}
		double zmin = params.Number ("zmin", -100000);
		double zmax = params.Number ("zmax", 100000);
		Extrusion_Pieces (poly, Vec3 (0, 0, zmin), Vec3 (0, 0, 1), zmax - zmin, Vec3 (1, 0, 0), Vec3 (0, 1, 0), region.Pieces);
		Set_Outline (region, poly, Vec3 (0, 0, zmin), Vec3 (0, 0, 1), zmax - zmin, Vec3 (1, 0, 0), Vec3 (0, 1, 0));
		region.Min = Vec3 (1e30, 1e30, zmin);
		region.Max = Vec3 (-1e30, -1e30, zmax);
		for (size_t index = 0; index < poly.size (); index ++) {
			region.Min.X = std::min (region.Min.X, poly[index].X);
			region.Min.Y = std::min (region.Min.Y, poly[index].Y);
			region.Max.X = std::max (region.Max.X, poly[index].X);
			region.Max.Y = std::max (region.Max.Y, poly[index].Y);
		}
		return true;
	}

	if (shape == "path") {
		std::vector<Vec3> points;
		if (params.Has ("waypath")) {
			if (!host.Waypath_Points (params.Get ("waypath"), points, error)) {
				return false;
			}
		} else if (!params.Points ("points", points, 3, error)) {
			if (error.empty ()) {
				error = "a path needs points=x,y,z;x,y,z;... or waypath=<id>";
			}
			return false;
		}
		if (points.size () < 2) {
			error = "a path needs at least 2 points";
			return false;
		}
		double width = 0;
		if (!params.Number_Required ("width", width, error)) {
			return false;
		}
		double above = params.Number ("above", 100000);
		double below = params.Number ("below", 100000);
		double half = width * 0.5;
		region.Path = points;
		region.Min = Vec3 (1e30, 1e30, 1e30);
		region.Max = Vec3 (-1e30, -1e30, -1e30);
		for (size_t index = 0; index + 1 < points.size (); index ++) {
			const Vec3 &a = points[index];
			const Vec3 &b = points[index + 1];
			Vec3 flat = Vec3 (b.X - a.X, b.Y - a.Y, 0);
			if (flat.Length () < 1e-6) {
				continue;
			}
			Vec3 d2 = flat.Normalized ();
			Vec3 right (d2.Y, -d2.X, 0);
			Vec3 seg = (b - a).Normalized ();
			Vec3 top = Cross (right, seg).Normalized ();
			std::vector<Plane> planes;
			planes.push_back (Plane (right, Dot (right, a) + half));
			planes.push_back (Plane (-right, -Dot (right, a) + half));
			planes.push_back (Plane (-d2, -Dot (d2, a)));
			planes.push_back (Plane (d2, Dot (d2, b)));
			planes.push_back (Plane (top, Dot (top, a + Vec3 (0, 0, above))));
			planes.push_back (Plane (-top, -Dot (top, a - Vec3 (0, 0, below))));
			region.Pieces.push_back (planes);
		}
		for (size_t index = 0; index < points.size (); index ++) {
			const Vec3 &p = points[index];
			if (index > 0 && index + 1 < points.size ()) {
				std::vector<Vec3> circle = Circle_2D (half, 12, 360);
				Extrusion_Pieces (circle, p - Vec3 (0, 0, below), Vec3 (0, 0, 1), above + below,
										Vec3 (1, 0, 0), Vec3 (0, 1, 0), region.Pieces);
			}
			region.Min = Vec3 (std::min (region.Min.X, p.X - half), std::min (region.Min.Y, p.Y - half), std::min (region.Min.Z, p.Z - below));
			region.Max = Vec3 (std::max (region.Max.X, p.X + half), std::max (region.Max.Y, p.Y + half), std::max (region.Max.Z, p.Z + above));
		}
		if (region.Pieces.empty ()) {
			error = "the path has no horizontal length";
			return false;
		}
		return true;
	}

	error = "unknown shape '" + shape + "' (box, zone, selection, cylinder, tube, profile, sphere, prism, path, all)";
	Update_Bounds (region);
	return false;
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

bool
ModelClass::Load (const std::vector<u8> &data, std::string &error)
{
	Top.clear ();
	if (data.empty ()) {
		error = "the file is empty";
		return false;
	}
	if (!Parse_Chunks (&data[0], data.size (), Top, error)) {
		return false;
	}
	if (Mesh_Indices ().empty ()) {
		error = "the file has no meshes";
		return false;
	}
	return true;
}

void
ModelClass::Save (std::vector<u8> &data) const
{
	Encode_Chunks (Top, data);
}

std::vector<int>
ModelClass::Mesh_Indices (void) const
{
	std::vector<int> out;
	for (size_t index = 0; index < Top.size (); index ++) {
		if (Top[index].Id == 0 && Top[index].Container && Top[index].Find (0x1F) != NULL) {
			out.push_back ((int)index);
		}
	}
	return out;
}

std::string
ModelClass::Mesh_Name (int top_index) const
{
	const Chunk *header = Top[top_index].Find (0x1F);
	return header != NULL ? Fixed_String (header->Data, 8, 16) : std::string ();
}

std::string
ModelClass::Container_Name (void) const
{
	std::vector<int> meshes = Mesh_Indices ();
	for (size_t index = 0; index < meshes.size (); index ++) {
		const Chunk *header = Top[meshes[index]].Find (0x1F);
		std::string name = Fixed_String (header->Data, 24, 16);
		if (!name.empty ()) {
			return name;
		}
	}
	return HLod_Name ();
}

std::string
ModelClass::HLod_Name (void) const
{
	for (size_t index = 0; index < Top.size (); index ++) {
		if (Top[index].Id == 0x700) {
			const Chunk *header = Top[index].Find (0x701);
			if (header != NULL) {
				return Fixed_String (header->Data, 8, 16);
			}
		}
	}
	return std::string ();
}

static bool
Same_Name (const std::string &a, const std::string &b)
{
	return Lower (a) == Lower (b);
}

int
ModelClass::Find_Mesh (const std::string &name) const
{
	std::vector<int> meshes = Mesh_Indices ();
	for (size_t index = 0; index < meshes.size (); index ++) {
		if (Same_Name (Mesh_Name (meshes[index]), name)) {
			return meshes[index];
		}
	}
	return -1;
}

std::vector<std::string>
ModelClass::Prototype_Names (void) const
{
	std::vector<std::string> out;
	std::string container = Container_Name ();
	std::vector<int> meshes = Mesh_Indices ();
	for (size_t index = 0; index < meshes.size (); index ++) {
		const Chunk *header = Top[meshes[index]].Find (0x1F);
		std::string cont = Fixed_String (header->Data, 24, 16);
		std::string name = Fixed_String (header->Data, 8, 16);
		out.push_back (cont.empty () ? name : (cont + "." + name));
	}
	for (size_t index = 0; index < Top.size (); index ++) {
		const Chunk &chunk = Top[index];
		if (chunk.Id == 0x700 && chunk.Find (0x701) != NULL) {
			out.push_back (Fixed_String (chunk.Find (0x701)->Data, 8, 16));
		} else if (chunk.Id == 0x420 && chunk.Find (0x421) != NULL) {
			out.push_back (Fixed_String (chunk.Find (0x421)->Data, 4, 16));
		} else if (chunk.Id == 0x740) {
			out.push_back (Fixed_String (chunk.Data, 8, 32));
		}
	}
	return out;
}

bool
Wild_Match (const char *pattern, const char *text)
{
	if (*pattern == 0) {
		return *text == 0;
	}
	if (*pattern == '*') {
		for (const char *t = text; ; t ++) {
			if (Wild_Match (pattern + 1, t)) {
				return true;
			}
			if (*t == 0) {
				return false;
			}
		}
	}
	if (*text == 0) {
		return false;
	}
	if (*pattern == '?' || ::tolower ((unsigned char)*pattern) == ::tolower ((unsigned char)*text)) {
		return Wild_Match (pattern + 1, text + 1);
	}
	return false;
}

bool
ModelClass::Select_Meshes (const std::string &filter, std::vector<int> &out, std::string &error) const
{
	out.clear ();
	std::vector<std::string> include, exclude;
	std::vector<std::string> parts;
	Split (filter, ',', parts);
	for (size_t index = 0; index < parts.size (); index ++) {
		if (parts[index].empty ()) {
			continue;
		}
		if (parts[index][0] == '!') {
			exclude.push_back (parts[index].substr (1));
		} else {
			include.push_back (parts[index]);
		}
	}
	std::vector<int> meshes = Mesh_Indices ();
	for (size_t index = 0; index < meshes.size (); index ++) {
		std::string name = Mesh_Name (meshes[index]);
		bool in = include.empty ();
		for (size_t k = 0; k < include.size () && !in; k ++) {
			in = Wild_Match (include[k].c_str (), name.c_str ());
		}
		for (size_t k = 0; k < exclude.size () && in; k ++) {
			in = !Wild_Match (exclude[k].c_str (), name.c_str ());
		}
		if (in) {
			out.push_back (meshes[index]);
		}
	}
	if (out.empty ()) {
		error = "no mesh matches '" + filter + "' (mesh_info lists them)";
		return false;
	}
	return true;
}

std::vector<Mat>
ModelClass::Bone_Poses (void) const
{
	std::vector<Mat> poses;
	for (size_t index = 0; index < Top.size (); index ++) {
		if (Top[index].Id != 0x100) {
			continue;
		}
		const Chunk *pivots = Top[index].Find (0x102);
		if (pivots == NULL) {
			break;
		}
		size_t count = pivots->Data.size () / 60;
		for (size_t p = 0; p < count; p ++) {
			const u8 *rec = &pivots->Data[p * 60];
			u32 parent = 0;
			float values[10];
			::memcpy (&parent, rec + 16, 4);
			::memcpy (values, rec + 20, 40);
			Mat local = Mat::From_Quaternion (values[6], values[7], values[8], values[9], Vec3 (values[0], values[1], values[2]));
			if (parent != 0xFFFFFFFF && parent < poses.size ()) {
				poses.push_back (poses[parent] * local);
			} else {
				poses.push_back (local);
			}
		}
		break;
	}
	return poses;
}

int
ModelClass::Mesh_Bone (int top_index) const
{
	std::string full = Container_Name () + "." + Mesh_Name (top_index);
	for (size_t index = 0; index < Top.size (); index ++) {
		if (Top[index].Id != 0x700) {
			continue;
		}
		const Chunk &hlod = Top[index];
		for (int lod = (int)hlod.Children.size () - 1; lod >= 0; lod --) {
			const Chunk &array = hlod.Children[lod];
			if (array.Id != 0x702) {
				continue;
			}
			for (size_t k = 0; k < array.Children.size (); k ++) {
				const Chunk &sub = array.Children[k];
				if (sub.Id == 0x704 && sub.Data.size () >= 36 && Same_Name (Fixed_String (sub.Data, 4, 32), full)) {
					u32 bone = 0;
					::memcpy (&bone, &sub.Data[0], 4);
					return (int)bone;
				}
			}
		}
	}
	return 0;
}

Mat
ModelClass::Mesh_World (int top_index) const
{
	std::vector<Mat> poses = Bone_Poses ();
	int bone = Mesh_Bone (top_index);
	Mat pose;
	if (bone >= 0 && bone < (int)poses.size ()) {
		pose = poses[bone];
	}
	return HasPlacement ? Placement * pose : pose;
}

static Chunk *
Last_Lod_Array (std::vector<Chunk> &top)
{
	for (size_t index = 0; index < top.size (); index ++) {
		if (top[index].Id != 0x700) {
			continue;
		}
		Chunk *last = NULL;
		for (size_t k = 0; k < top[index].Children.size (); k ++) {
			if (top[index].Children[k].Id == 0x702) {
				last = &top[index].Children[k];
			}
		}
		return last;
	}
	return NULL;
}

static void
Update_Array_Count (Chunk &array)
{
	Chunk *head = array.Find (0x703);
	if (head != NULL && head->Data.size () >= 4) {
		u32 count = (u32)array.Count (0x704);
		::memcpy (&head->Data[0], &count, 4);
	}
}

std::vector<ModelClass::ProxyStruct>
ModelClass::Proxies (void) const
{
	std::vector<ProxyStruct> list;
	std::vector<Mat> poses = Bone_Poses ();
	for (size_t index = 0; index < Top.size (); index ++) {
		if (Top[index].Id != 0x700) {
			continue;
		}
		const Chunk *array = Top[index].Find (0x706);
		if (array == NULL) {
			continue;
		}
		for (size_t k = 0; k < array->Children.size (); k ++) {
			const Chunk &sub = array->Children[k];
			if (sub.Id != 0x704 || sub.Data.size () < 36) {
				continue;
			}
			ProxyStruct proxy;
			proxy.Name = Fixed_String (sub.Data, 4, 32);
			u32 bone = 0;
			::memcpy (&bone, &sub.Data[0], 4);
			proxy.Bone = (int)bone;
			Mat pose;
			if (bone < poses.size ()) {
				pose = poses[bone];
			}
			proxy.World = HasPlacement ? Placement * pose : pose;
			if (!proxy.Name.empty ()) {
				list.push_back (proxy);
			}
		}
	}
	return list;
}

bool
ModelClass::Add_Proxy (const std::string &name, const Mat &model_space, std::string &error)
{
	Chunk *tree = NULL;
	for (size_t index = 0; index < Top.size () && tree == NULL; index ++) {
		if (Top[index].Id == 0x100) {
			tree = &Top[index];
		}
	}
	Chunk *hlod = NULL;
	for (size_t index = 0; index < Top.size () && hlod == NULL; index ++) {
		if (Top[index].Id == 0x700) {
			hlod = &Top[index];
		}
	}
	if (tree == NULL || hlod == NULL || tree->Find (0x101) == NULL || tree->Find (0x102) == NULL) {
		error = "this model has no hierarchy and HLOD to hold proxies";
		return false;
	}
	Chunk *head = tree->Find (0x101);
	Chunk *pivots = tree->Find (0x102);
	u32 count = (u32)(pivots->Data.size () / 60);
	std::vector<Mat> poses = Bone_Poses ();
	Mat local = (poses.empty () ? Mat () : poses[0].Inverse ()) * model_space;

	double m00 = local.M[0][0], m11 = local.M[1][1], m22 = local.M[2][2];
	double qx, qy, qz, qw;
	double trace = m00 + m11 + m22;
	if (trace > 0) {
		double s = ::sqrt (trace + 1.0) * 2;
		qw = 0.25 * s;
		qx = (local.M[2][1] - local.M[1][2]) / s;
		qy = (local.M[0][2] - local.M[2][0]) / s;
		qz = (local.M[1][0] - local.M[0][1]) / s;
	} else if (m00 > m11 && m00 > m22) {
		double s = ::sqrt (1.0 + m00 - m11 - m22) * 2;
		qw = (local.M[2][1] - local.M[1][2]) / s;
		qx = 0.25 * s;
		qy = (local.M[0][1] + local.M[1][0]) / s;
		qz = (local.M[0][2] + local.M[2][0]) / s;
	} else if (m11 > m22) {
		double s = ::sqrt (1.0 + m11 - m00 - m22) * 2;
		qw = (local.M[0][2] - local.M[2][0]) / s;
		qx = (local.M[0][1] + local.M[1][0]) / s;
		qy = 0.25 * s;
		qz = (local.M[1][2] + local.M[2][1]) / s;
	} else {
		double s = ::sqrt (1.0 + m22 - m00 - m11) * 2;
		qw = (local.M[1][0] - local.M[0][1]) / s;
		qx = (local.M[0][2] + local.M[2][0]) / s;
		qy = (local.M[1][2] + local.M[2][1]) / s;
		qz = 0.25 * s;
	}
	std::vector<u8> rec (60, 0);
	Set_Fixed_String (rec, 0, 16, name);
	u32 parent = 0;
	::memcpy (&rec[16], &parent, 4);
	float values[10] = { (float)local.M[0][3], (float)local.M[1][3], (float)local.M[2][3], 0, 0, 0, (float)qx, (float)qy, (float)qz, (float)qw };
	::memcpy (&rec[20], values, 40);
	pivots->Data.insert (pivots->Data.end (), rec.begin (), rec.end ());
	if (head->Data.size () >= 24) {
		u32 pivot_count = count + 1;
		::memcpy (&head->Data[20], &pivot_count, 4);
	}
	Chunk *fixups = tree->Find (0x103);
	if (fixups != NULL) {
		float identity[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
		const u8 *bytes = (const u8 *)identity;
		fixups->Data.insert (fixups->Data.end (), bytes, bytes + 48);
	}

	Chunk *array = hlod->Find (0x706);
	if (array == NULL) {
		Chunk made;
		made.Id = 0x706;
		made.Container = true;
		made.Flag = true;
		Chunk array_head;
		array_head.Id = 0x703;
		array_head.Data.resize (8, 0);
		made.Children.push_back (array_head);
		hlod->Children.push_back (made);
		array = &hlod->Children.back ();
	}
	Chunk sub;
	sub.Id = 0x704;
	sub.Data.resize (36, 0);
	::memcpy (&sub.Data[0], &count, 4);
	Set_Fixed_String (sub.Data, 4, 32, name);
	array->Children.push_back (sub);
	Update_Array_Count (*array);
	return true;
}

int
ModelClass::Remove_Proxies (const std::string &filter, std::vector<std::string> &removed)
{
	for (size_t index = 0; index < Top.size (); index ++) {
		if (Top[index].Id != 0x700) {
			continue;
		}
		Chunk *array = Top[index].Find (0x706);
		if (array == NULL) {
			continue;
		}
		std::vector<Chunk> keep;
		for (size_t k = 0; k < array->Children.size (); k ++) {
			const Chunk &sub = array->Children[k];
			if (sub.Id == 0x704 && sub.Data.size () >= 36) {
				std::string name = Fixed_String (sub.Data, 4, 32);
				bool match = false;
				std::string parts = filter;
				size_t start = 0;
				while (start <= parts.size () && !match) {
					size_t comma = parts.find (',', start);
					std::string one = parts.substr (start, comma == std::string::npos ? std::string::npos : comma - start);
					match = !one.empty () && Wild_Match (one.c_str (), name.c_str ());
					if (comma == std::string::npos) {
						break;
					}
					start = comma + 1;
				}
				if (match) {
					removed.push_back (name);
					continue;
				}
			}
			keep.push_back (sub);
		}
		array->Children.swap (keep);
		Update_Array_Count (*array);
	}
	return (int)removed.size ();
}

void
ModelClass::Attach_Mesh (const std::string &name, int bone)
{
	std::string full = Container_Name () + "." + name;
	Chunk *array = Last_Lod_Array (Top);
	if (array != NULL) {
		Chunk sub;
		sub.Id = 0x704;
		sub.Data.resize (36, 0);
		u32 b = (u32)bone;
		::memcpy (&sub.Data[0], &b, 4);
		Set_Fixed_String (sub.Data, 4, 32, full);
		array->Children.push_back (sub);
		Update_Array_Count (*array);
		return;
	}
	for (size_t index = 0; index < Top.size (); index ++) {
		if (Top[index].Id == 0x420) {
			Chunk sub;
			sub.Id = 0x422;
			sub.Data.assign (full.begin (), full.end ());
			sub.Data.push_back (0);
			Top[index].Children.push_back (sub);
			Chunk *head = Top[index].Find (0x421);
			if (head != NULL && head->Data.size () >= 24) {
				u32 count = (u32)Top[index].Count (0x422);
				::memcpy (&head->Data[20], &count, 4);
			}
			return;
		}
	}
}

void
ModelClass::Detach_Mesh (const std::string &name)
{
	std::string full = Container_Name () + "." + name;
	for (size_t index = 0; index < Top.size (); index ++) {
		Chunk &chunk = Top[index];
		if (chunk.Id == 0x700) {
			for (size_t k = 0; k < chunk.Children.size (); k ++) {
				Chunk &array = chunk.Children[k];
				if (array.Id != 0x702) {
					continue;
				}
				std::vector<Chunk> keep;
				for (size_t m = 0; m < array.Children.size (); m ++) {
					const Chunk &sub = array.Children[m];
					if (sub.Id == 0x704 && Same_Name (Fixed_String (sub.Data, 4, 32), full)) {
						continue;
					}
					keep.push_back (sub);
				}
				array.Children.swap (keep);
				Update_Array_Count (array);
			}
		} else if (chunk.Id == 0x420) {
			std::vector<Chunk> keep;
			for (size_t m = 0; m < chunk.Children.size (); m ++) {
				const Chunk &sub = chunk.Children[m];
				if (sub.Id == 0x422 && Same_Name (Fixed_String (sub.Data, 0, sub.Data.size ()), full)) {
					continue;
				}
				keep.push_back (sub);
			}
			chunk.Children.swap (keep);
			Chunk *head = chunk.Find (0x421);
			if (head != NULL && head->Data.size () >= 24) {
				u32 count = (u32)chunk.Count (0x422);
				::memcpy (&head->Data[20], &count, 4);
			}
		}
	}
}

void
ModelClass::Rename_Mesh_Entries (const std::string &old_name, const std::string &new_name)
{
	std::string container = Container_Name ();
	std::string old_full = container + "." + old_name;
	std::string new_full = container + "." + new_name;
	for (size_t index = 0; index < Top.size (); index ++) {
		Chunk &chunk = Top[index];
		if (chunk.Id == 0x700) {
			for (size_t k = 0; k < chunk.Children.size (); k ++) {
				Chunk &array = chunk.Children[k];
				for (size_t m = 0; m < array.Children.size (); m ++) {
					Chunk &sub = array.Children[m];
					if (sub.Id == 0x704 && Same_Name (Fixed_String (sub.Data, 4, 32), old_full)) {
						Set_Fixed_String (sub.Data, 4, 32, new_full);
					}
				}
			}
		} else if (chunk.Id == 0x420) {
			for (size_t m = 0; m < chunk.Children.size (); m ++) {
				Chunk &sub = chunk.Children[m];
				if (sub.Id == 0x422 && Same_Name (Fixed_String (sub.Data, 0, sub.Data.size ()), old_full)) {
					sub.Data.assign (new_full.begin (), new_full.end ());
					sub.Data.push_back (0);
				}
			}
		}
	}
}

static std::string
Replace_Prefix (const std::string &text, const std::string &old_prefix, const std::string &new_prefix)
{
	if (text.size () >= old_prefix.size () && Same_Name (text.substr (0, old_prefix.size ()), old_prefix)) {
		return new_prefix + text.substr (old_prefix.size ());
	}
	return text;
}

bool
ModelClass::Rename_Container (const std::string &new_name, std::string &error)
{
	std::string old_name = Container_Name ();
	if (new_name.empty () || new_name.size () > 15) {
		error = "the model name must be 1 to 15 characters";
		return false;
	}
	if (new_name.find_first_of (". \t\"") != std::string::npos) {
		error = "the model name cannot contain dots, spaces or quotes";
		return false;
	}
	std::string old_hlod = HLod_Name ();
	for (size_t index = 0; index < Top.size (); index ++) {
		Chunk &chunk = Top[index];
		if (chunk.Id == 0 && chunk.Find (0x1F) != NULL) {
			Chunk *header = chunk.Find (0x1F);
			Set_Fixed_String (header->Data, 24, 16, Replace_Prefix (Fixed_String (header->Data, 24, 16), old_name, new_name));
		} else if (chunk.Id == 0x100 && chunk.Find (0x101) != NULL) {
			Chunk *header = chunk.Find (0x101);
			Set_Fixed_String (header->Data, 4, 16, Replace_Prefix (Fixed_String (header->Data, 4, 16), old_name, new_name));
		} else if (chunk.Id == 0x700 && chunk.Find (0x701) != NULL) {
			Chunk *header = chunk.Find (0x701);
			Set_Fixed_String (header->Data, 8, 16, Replace_Prefix (Fixed_String (header->Data, 8, 16), old_name, new_name));
			Set_Fixed_String (header->Data, 24, 16, Replace_Prefix (Fixed_String (header->Data, 24, 16), old_name, new_name));
			for (size_t k = 0; k < chunk.Children.size (); k ++) {
				Chunk &array = chunk.Children[k];
				for (size_t m = 0; m < array.Children.size (); m ++) {
					Chunk &sub = array.Children[m];
					if (sub.Id == 0x704 && sub.Data.size () >= 36) {
						Set_Fixed_String (sub.Data, 4, 32, Replace_Prefix (Fixed_String (sub.Data, 4, 32), old_name + ".", new_name + "."));
					}
				}
			}
		} else if (chunk.Id == 0x420 && chunk.Find (0x421) != NULL) {
			Chunk *header = chunk.Find (0x421);
			Set_Fixed_String (header->Data, 4, 16, Replace_Prefix (Fixed_String (header->Data, 4, 16), old_name, new_name));
			for (size_t m = 0; m < chunk.Children.size (); m ++) {
				Chunk &sub = chunk.Children[m];
				if (sub.Id == 0x422) {
					std::string name = Replace_Prefix (Fixed_String (sub.Data, 0, sub.Data.size ()), old_name + ".", new_name + ".");
					sub.Data.assign (name.begin (), name.end ());
					sub.Data.push_back (0);
				}
			}
		} else if (chunk.Id == 0x740 && chunk.Data.size () >= 40) {
			Set_Fixed_String (chunk.Data, 8, 32, Replace_Prefix (Fixed_String (chunk.Data, 8, 32), old_name + ".", new_name + "."));
		}
	}
	(void)old_hlod;
	return true;
}

std::string
Json_Quote (const std::string &text)
{
	std::string out = "\"";
	for (size_t index = 0; index < text.size (); index ++) {
		unsigned char ch = (unsigned char)text[index];
		if (ch == '"' || ch == '\\') {
			out += '\\';
			out += (char)ch;
		} else if (ch < 0x20) {
			char buffer[8];
			::sprintf (buffer, "\\u%04x", ch);
			out += buffer;
		} else {
			out += (char)ch;
		}
	}
	out += "\"";
	return out;
}

std::string
Json_Vec (const Vec3 &v)
{
	char buffer[96];
	::sprintf (buffer, "[%.3f,%.3f,%.3f]", v.X, v.Y, v.Z);
	return buffer;
}

}
