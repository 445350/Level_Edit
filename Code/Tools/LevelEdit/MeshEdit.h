// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#if defined(_MSC_VER)
#pragma once
#endif
#ifndef __MESH_EDIT_H
#define __MESH_EDIT_H


#include <string>
#include <vector>
#include <map>
#include <set>
#include <memory>

namespace MeshEdit
{

typedef unsigned char	u8;
typedef unsigned int		u32;

struct Vec3
{
	double X, Y, Z;
	Vec3 (void) : X (0), Y (0), Z (0) {}
	Vec3 (double x, double y, double z) : X (x), Y (y), Z (z) {}
	Vec3		operator + (const Vec3 &v) const		{ return Vec3 (X + v.X, Y + v.Y, Z + v.Z); }
	Vec3		operator - (const Vec3 &v) const		{ return Vec3 (X - v.X, Y - v.Y, Z - v.Z); }
	Vec3		operator * (double s) const			{ return Vec3 (X * s, Y * s, Z * s); }
	Vec3		operator - (void) const					{ return Vec3 (-X, -Y, -Z); }
	double	operator [] (int axis) const			{ return axis == 0 ? X : (axis == 1 ? Y : Z); }
	double &	At (int axis)								{ return axis == 0 ? X : (axis == 1 ? Y : Z); }
	double	Length (void) const;
	Vec3		Normalized (void) const;
};

double	Dot (const Vec3 &a, const Vec3 &b);
Vec3		Cross (const Vec3 &a, const Vec3 &b);
Vec3		Lerp (const Vec3 &a, const Vec3 &b, double t);

struct Mat
{
	double M[3][4];
	Mat (void);
	static Mat	Translation (const Vec3 &v);
	static Mat	Rotation_Z (double radians);
	static Mat	Rotation_X (double radians);
	static Mat	Rotation_Y (double radians);
	static Mat	Scale (const Vec3 &s);
	static Mat	From_Quaternion (double x, double y, double z, double w, const Vec3 &pos);
	static Mat	From_Floats (const float rows[12]);
	Mat		operator * (const Mat &b) const;
	Vec3		Point (const Vec3 &p) const;
	Vec3		Direction (const Vec3 &d) const;
	Vec3		Normal (const Vec3 &n) const;
	Mat		Inverse (void) const;
	bool		Is_Identity (void) const;
	Vec3		Get_Translation (void) const			{ return Vec3 (M[0][3], M[1][3], M[2][3]); }
};

struct Plane
{
	Vec3		N;
	double	D;
	Plane (void) : D (0) {}
	Plane (const Vec3 &n, double d) : N (n), D (d) {}
	double	Distance (const Vec3 &p) const		{ return Dot (N, p) - D; }
};

struct Chunk
{
	u32						Id;
	bool						Container;
	bool						Flag;
	std::vector<u8>		Data;
	std::vector<Chunk>	Children;

	Chunk (void) : Id (0), Container (false), Flag (false) {}
	Chunk (u32 id, const std::vector<u8> &data) : Id (id), Container (false), Flag (false), Data (data) {}
	static Chunk			Make_Container (u32 id, bool flag = true);

	Chunk *					Find (u32 id);
	const Chunk *			Find (u32 id) const;
	int						Count (u32 id) const;
	void						Remove (u32 id);
	void						Encode (std::vector<u8> &out) const;
	size_t					Encoded_Size (void) const;
};

bool	Parse_Chunks (const u8 *data, size_t size, std::vector<Chunk> &out, std::string &error);
void	Encode_Chunks (const std::vector<Chunk> &chunks, std::vector<u8> &out);

class MeshParams
{
public:
	bool				Parse (const std::vector<std::string> &tokens, size_t first, std::string &error);
	void				Set (const std::string &key, const std::string &value)	{ Values[key] = value; }

	bool				Has (const char *key) const;
	std::string		Get (const char *key, const char *def = "") const;
	double			Number (const char *key, double def) const;
	bool				Number_Required (const char *key, double &value, std::string &error) const;
	bool				Bool (const char *key, bool def) const;
	int				Integer (const char *key, int def) const;
	bool				Vector (const char *key, Vec3 &value, std::string &error) const;
	bool				Points (const char *key, std::vector<Vec3> &points, int dims, std::string &error) const;
	std::vector<std::string>	List (const char *key) const;

	std::string		Unused (void) const;

	std::map<std::string, std::string>	Values;
	mutable std::set<std::string>			Read;
};

class SolidClass
{
public:
	virtual ~SolidClass (void) {}
	virtual bool	Contains (const Vec3 &p) const = 0;
	std::vector<std::string>	Names;
};

struct Region
{
	std::vector<std::vector<Plane> >	Pieces;
	bool										All;
	Vec3										Min, Max;
	std::vector<Vec3>						Path;
	std::string								Description;
	std::shared_ptr<SolidClass>		Solid;

	std::vector<Vec3>						Outline;
	Vec3										OutlineOrigin, OutlineDir, OutlineRight, OutlineUp;
	double									OutlineLength;

	Region (void) : All (false), OutlineLength (0) {}
	double		Distance (const Vec3 &p) const;
	bool			Inside (const Vec3 &p, double eps = 1e-6) const	{ return Distance (p) <= eps; }
	bool			Is_Convex (void) const									{ return All || Pieces.size () == 1; }
	bool			Box_Outside (const Vec3 &mn, const Vec3 &mx) const;
};

class HostClass
{
public:
	virtual ~HostClass (void) {}
	virtual bool	Zone_Box (const std::string &id, Mat &transform, Vec3 &half_size, std::string &error)	{ error = "zones need the editor"; return false; }
	virtual bool	Waypath_Points (const std::string &id, std::vector<Vec3> &points, std::string &error)	{ error = "waypaths need the editor"; return false; }
	virtual bool	Selection_Box (Vec3 &mn, Vec3 &mx, std::string &error)										{ error = "the selection needs the editor"; return false; }
	virtual bool	Read_File (const std::string &name, std::vector<u8> &data, std::string &error);
};

bool	Build_Region (const MeshParams &params, HostClass &host, Region &region, std::string &error);
bool	Build_Solid_Region (const MeshParams &params, HostClass &host, Region &region, std::string &error);
bool	Wild_Match (const char *pattern, const char *text);

class ModelClass
{
public:
	ModelClass (void) : HasPlacement (false) {}

	bool				Load (const std::vector<u8> &data, std::string &error);
	void				Save (std::vector<u8> &data) const;

	void				Set_Placement (const Mat &tm)		{ Placement = tm; HasPlacement = true; }
	bool				Has_Placement (void) const			{ return HasPlacement; }
	const Mat &		Get_Placement (void) const			{ return Placement; }

	std::string		Container_Name (void) const;
	std::string		HLod_Name (void) const;
	std::vector<std::string>	Prototype_Names (void) const;

	std::vector<int>	Mesh_Indices (void) const;
	int				Find_Mesh (const std::string &name) const;
	std::string		Mesh_Name (int top_index) const;
	bool				Select_Meshes (const std::string &filter, std::vector<int> &out, std::string &error) const;
	Mat				Mesh_World (int top_index) const;
	int				Mesh_Bone (int top_index) const;

	struct ProxyStruct
	{
		std::string	Name;
		int			Bone;
		Mat			World;
	};
	std::vector<ProxyStruct>	Proxies (void) const;
	int				Remove_Proxies (const std::string &filter, std::vector<std::string> &removed);
	bool				Add_Proxy (const std::string &name, const Mat &model_space, std::string &error);

	void				Attach_Mesh (const std::string &name, int bone);
	void				Detach_Mesh (const std::string &name);
	void				Rename_Mesh_Entries (const std::string &old_name, const std::string &new_name);
	bool				Rename_Container (const std::string &new_name, std::string &error);

	std::vector<Chunk>	Top;

private:
	std::vector<Mat>		Bone_Poses (void) const;
	Mat						Placement;
	bool						HasPlacement;
};

bool	Run_Edit (const std::string &command, ModelClass &model, const MeshParams &params, HostClass &host, std::string &result, std::string &error, bool &handled);
bool	Run_Query (const std::string &command, const ModelClass &model, const MeshParams &params, HostClass &host, std::string &result, std::string &error, bool &handled);

const char *	Help_Text (void);

std::string		Json_Quote (const std::string &text);
std::string		Json_Vec (const Vec3 &v);

}

#endif
