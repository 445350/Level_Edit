// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editormiximport.h"
#include "editorpresetcommands.h"
#include "editorcommands.h"
#include "editorassetmgr.h"
#include "editorsaveload.h"
#include "editorlevelfile.h"
#include "editorchunkids.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "leveleditview.h"
#include "sceneeditor.h"
#include "cameramgr.h"
#include "nodemgr.h"
#include "node.h"
#include "objectnode.h"
#include "buildingnode.h"
#include "zonenode.h"
#include "damagezonenode.h"
#include "spawnernode.h"
#include "spawnpointnode.h"
#include "coverspotnode.h"
#include "coverattackpointnode.h"
#include "waypathnode.h"
#include "waypointnode.h"
#include "waypoint.h"
#include "lightnode.h"
#include "soundnode.h"
#include "terrainnode.h"
#include "terraindefinition.h"
#include "tiledefinition.h"
#include "dummyobjectdefinition.h"
#include "editscript.h"
#include "scriptmgr.h"
#include "editormixparts.h"
#include "realcrc.h"
#include "w3d_file.h"
#include "scripts.h"
#include "preset.h"
#include "presetmgr.h"
#include "definition.h"
#include "definitionmgr.h"
#include "definitionclassids.h"
#include "parameter.h"
#include "simpleparameter.h"
#include "saveload.h"
#include "saveloadsubsystem.h"
#include "persistfactory.h"
#include "chunkio.h"
#include "ramfile.h"
#include "filemgr.h"
#include "filelocations.h"
#include "pathfind.h"
#include "combat.h"
#include "conversationmgr.h"
#include "conversationpage.h"
#include "staticphys.h"
#include "light.h"
#include "audiblesound.h"
#include "sound3d.h"
#include "rendobj.h"
#include "utils.h"
#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <stdio.h>
#include <string.h>
#include <math.h>

namespace
{

typedef std::vector<uint8>	Bytes;

enum
{
	FACTORY_POINTER			= 0x00100100,
	FACTORY_DATA				= 0x00100101,

	LSD_STATIC_DATA			= 0x00020000,
	LSD_STATIC_OBJECTS		= 0x00020001,
	LSD_STATIC_SOUNDS			= 0x00030005,
	LDD_LEVEL_DATA				= 1011991649,
	LDD_COMBAT					= 0x00040000,
	LDD_DYNAMIC_OBJECTS		= 0x00020050,
	LDD_CONVERSATIONS			= 0x00040700,

	STATIC_OBJECT				= 0x00770100,
	STATIC_LIGHT				= 0x00770200,
	DYNAMIC_OBJECT				= 0x00890101,
	PHYS_VARIABLES				= 0x00660055,
	MODEL_VARIABLES			= 0x00555040,
	MODEL_LIGHTING				= 0x00555041,
	STATIC_VARIABLES			= 14430101,
	LIGHT_VARIABLES			= 0x00770011,
	PATHFIND						= 0x01060635,
	WAYPATH						= 0x00020110,
	WAYPOINT						= 0x00020111,
	WAYPATH_VARIABLES			= 0x04290219,
	WAYPOINT_VARIABLES		= 0x04290112,

	COMBAT_OBJECTS				= 916991654,
	COMBAT_OBJECT_LIST		= 916991653,
	COMBAT_MANAGER				= 916991655,
	COMBAT_SPAWNERS			= 916991657,
	COMBAT_SCRIPTS				= 916991659,
	COMBAT_COVER				= 916991661,
	COMBAT_VARIABLES			= 916991715,
	SCRIPT_HEADER				= 131001135,
	OBJECT_VARIABLES			= 910991407,
	PHYSICAL_VARIABLES		= 910991146,
	ZONE_VARIABLES				= 922991807,
	DAMAGE_ZONE_VARIABLES	= 626000948,
	TRANSITION_VARIABLES		= 1111991207,
	BUILDING_VARIABLES		= 207011121,
	FACTORY_VARIABLES			= 0x00219044,
	COVER_VARIABLES			= 524001323,

	PATCH_VARIABLES			= 0x02261040,
	PATCH_POSITIONS			= 0x02261041,
	PATCH_LAYER					= 0x02261044,
	PATCH_QUAD_FLAGS			= 0x02261045,
	LAYER_VARIABLES			= 0x03040552,
	LAYER_ALPHAS				= 0x03040553,
	LAYER_MATERIAL				= 0x03040555,
	LAYER_QUADS					= 0x03040556,

	SKY_CHUNK					= 0x00040126,
	WEATHER_CHUNK				= 0x00040800,
	MAP_SCREEN_CHUNK			= 0x00040147,
	CONVERSATION_CATEGORY	= 0x08090318,

	SUBCHUNK_FLAG				= 0x80000000
};

const uint32	IMPORT_CHUNK		= 0x5058494D;
enum { PART_DEFINITIONS = 1, PART_EMBEDDED, PART_LIGHTS, PART_SOUNDS };



std::string
Lower (std::string text)
{
	std::transform (text.begin (), text.end (), text.begin (), ::tolower);
	return text;
}

std::string
File_Part (const std::string &path)
{
	size_t slash = path.find_last_of ("\\/");
	return (slash == std::string::npos) ? path : path.substr (slash + 1);
}

std::string
Without_Extension (const std::string &name)
{
	size_t dot = name.find_last_of ('.');
	return (dot == std::string::npos) ? name : name.substr (0, dot);
}

std::string
Extension (const std::string &name)
{
	size_t dot = name.find_last_of ('.');
	return (dot == std::string::npos) ? std::string () : Lower (name.substr (dot));
}

std::string
Mod_Path (const std::string &relative)
{
	return std::string ((LPCTSTR)::Get_File_Mgr ()->Make_Full_Path (relative.c_str ()));
}

bool
File_Exists (const std::string &path)
{
	DWORD attributes = ::GetFileAttributes (path.c_str ());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::string
Number (double value)
{
	char text[64];
	::sprintf (text, "%.10g", value);
	return text;
}

bool
Read_Disk (const std::string &path, Bytes &data)
{
	data.clear ();
	FILE *file = ::fopen (path.c_str (), "rb");
	if (file == NULL) {
		return false;
	}
	::fseek (file, 0, SEEK_END);
	long size = ::ftell (file);
	::fseek (file, 0, SEEK_SET);
	data.resize ((size > 0) ? size : 0);
	bool ok = data.empty () || ::fread (&data[0], 1, data.size (), file) == data.size ();
	::fclose (file);
	return ok;
}

bool
Write_Disk (const std::string &path, const Bytes &data)
{
	FILE *file = ::fopen (path.c_str (), "wb");
	if (file == NULL) {
		return false;
	}
	bool ok = data.empty () || ::fwrite (&data[0], 1, data.size (), file) == data.size ();
	ok = (::fclose (file) == 0) && ok;
	return ok;
}

uint32
U32 (const Bytes &data, size_t offset)
{
	uint32 value = 0;
	if (offset + 4 <= data.size ()) {
		::memcpy (&value, &data[offset], 4);
	}
	return value;
}

void
Put_U32 (Bytes &data, uint32 value)
{
	const uint8 *bytes = (const uint8 *)&value;
	data.insert (data.end (), bytes, bytes + 4);
	return ;
}

enum { TRIM_MARK = 0x4D495254 };

void
Put_Trim_Mark (Bytes &to, const Bytes &original)
{
	Put_U32 (to, TRIM_MARK);
	Put_U32 (to, 8);
	Put_U32 (to, (uint32)original.size ());
	Put_U32 (to, original.empty () ? 0 : (uint32)CRC_Memory (&original[0], (unsigned long)original.size ()));
	return ;
}

bool
Same_File (const Bytes &original, const Bytes &there)
{
	if (original == there) {
		return true;
	}
	Bytes mark;
	Put_Trim_Mark (mark, original);
	return there.size () > mark.size () && std::equal (mark.begin (), mark.end (), there.end () - mark.size ());
}

void
Put_Float (Bytes &data, float value)
{
	const uint8 *bytes = (const uint8 *)&value;
	data.insert (data.end (), bytes, bytes + 4);
	return ;
}

void
Put_Chunk (Bytes &data, uint32 id, const Bytes &content, bool has_chunks)
{
	Put_U32 (data, id);
	Put_U32 (data, (uint32)content.size () | (has_chunks ? (uint32)SUBCHUNK_FLAG : 0));
	data.insert (data.end (), content.begin (), content.end ());
	return ;
}

void
Put_Micro (Bytes &data, uint8 id, const void *value, uint8 size)
{
	data.push_back (id);
	data.push_back (size);
	data.insert (data.end (), (const uint8 *)value, (const uint8 *)value + size);
	return ;
}



struct Chunk
{
	uint32	Id;
	bool		HasChunks;
	size_t	Begin;
	size_t	End;
};

typedef std::vector<Chunk>	ChunkList;

ChunkList
Chunks_Of (const Bytes &data, size_t begin, size_t end)
{
	ChunkList list;
	size_t offset = begin;
	while (offset + 8 <= end) {
		Chunk chunk;
		chunk.Id = U32 (data, offset);
		uint32 size = U32 (data, offset + 4);
		chunk.HasChunks = (size & SUBCHUNK_FLAG) != 0;
		chunk.Begin = offset + 8;
		size &= ~(uint32)SUBCHUNK_FLAG;
		if (size > end - chunk.Begin) {
			return ChunkList ();
		}
		chunk.End = chunk.Begin + size;
		list.push_back (chunk);
		offset = chunk.End;
	}
	return list;
}

ChunkList
Chunks_Of (const Bytes &data, const Chunk &chunk)
{
	return Chunks_Of (data, chunk.Begin, chunk.End);
}

void
Find_Chunks (const Bytes &data, const Chunk &parent, uint32 id, ChunkList &found)
{
	for (const Chunk &chunk : Chunks_Of (data, parent)) {
		if (chunk.Id == id) {
			found.push_back (chunk);
		} else if (chunk.HasChunks) {
			Find_Chunks (data, chunk, id, found);
		}
	}
	return ;
}

struct Micro
{
	uint8		Id;
	size_t	Begin;
	size_t	Size;
};

typedef std::vector<Micro>	MicroList;

MicroList
Micros_Of (const Bytes &data, const Chunk &chunk)
{
	MicroList list;
	size_t offset = chunk.Begin;
	while (offset + 2 <= chunk.End) {
		Micro micro;
		micro.Id = data[offset];
		micro.Size = data[offset + 1];
		micro.Begin = offset + 2;
		if (micro.Size > chunk.End - micro.Begin) {
			return MicroList ();
		}
		list.push_back (micro);
		offset = micro.Begin + micro.Size;
	}
	return list;
}

class VariablesClass
{
public:
	VariablesClass (const Bytes &data, const Chunk &parent, uint32 id) : Data (data), Found (false)
	{
		ChunkList list;
		Find_Chunks (data, parent, id, list);
		if (!list.empty ()) {
			Found = true;
			List = Micros_Of (data, list[0]);
		}
	}

	VariablesClass (const Bytes &data, const Chunk &chunk) : Data (data), Found (true), List (Micros_Of (data, chunk)) {}

	bool	Exists (void) const	{ return Found; }

	bool
	Get (uint8 id, void *value, size_t size) const
	{
		for (const Micro &micro : List) {
			if (micro.Id == id && micro.Size == size) {
				::memcpy (value, &Data[micro.Begin], size);
				return true;
			}
		}
		return false;
	}

	uint32	Get_U32 (uint8 id, uint32 none = 0) const		{ uint32 value = none; Get (id, &value, 4); return value; }
	bool		Get_Matrix (uint8 id, Matrix3D &tm) const			{ return Get (id, &tm, 48); }

	std::string
	Get_Text (uint8 id) const
	{
		for (const Micro &micro : List) {
			if (micro.Id == id) {
				std::string text ((const char *)&Data[0] + micro.Begin, micro.Size);
				return text.substr (0, text.find ('\0'));
			}
		}
		return "";
	}

	const Bytes &	Data;
	bool				Found;
	MicroList		List;
};

bool
Factory_Object (const Bytes &data, const Chunk &chunk, uint32 &pointer, Chunk &object)
{
	bool found = false;
	pointer = 0;
	for (const Chunk &part : Chunks_Of (data, chunk)) {
		if (part.Id == FACTORY_POINTER) {
			pointer = U32 (data, part.Begin);
		} else if (part.Id == FACTORY_DATA) {
			object = part;
			found = true;
		}
	}
	return found;
}



struct ScriptText
{
	std::string		Name;
	std::string		Parameters;
};

struct ObjectRecord
{
	ObjectRecord (void)
		:	Class (0), Definition (0), Id (0), Pointer (0), Physics (0), VisObject (0xFFFFFFFF), VisSector (0xFFFFFFFF),
			HasVis (false), Link (0xFFFFFFFF), Transform (1), HasTransform (false), Extent (0, 0, 0), IsPatch (false),
			Flags (0), Group (0), Used (false), Made (false) {}

	uint32							Class;
	uint32							Definition;
	uint32							Id;
	uint32							Pointer;
	uint32							Physics;
	std::string						Model;
	std::string						Name;
	uint32							VisObject;
	uint32							VisSector;
	bool								HasVis;
	uint32							Link;
	Matrix3D							Transform;
	bool								HasTransform;
	Vector3							Extent;
	bool								IsPatch;
	int								Flags;
	int								Group;
	Chunk								Data;
	std::vector<ScriptText>		Scripts;
	std::vector<Matrix3D>		Points;
	std::vector<uint32>			PointIds;
	std::vector<int>				PointFlags;
	bool								Used;
	bool								Made;
};

typedef std::vector<ObjectRecord>	RecordList;

struct MixEntry
{
	std::string		Name;
	uint32			Offset;
	uint32			Size;
};

struct CompanionMix
{
	std::string					Path;
	std::vector<MixEntry>	Files;
};

struct MapContent
{
	std::vector<CompanionMix>	Companions;
	MapContent (void) : Transitions (0), Waypoints (0), Leftovers (0) {}

	std::string						Name;
	std::vector<MixEntry>		Files;
	Bytes								Ddb;
	Bytes								Lsd;
	Bytes								Ldd;
	Bytes								Objects;

	RecordList						Statics;
	RecordList						Lights;
	RecordList						Objs;
	RecordList						Spawners;
	RecordList						Covers;
	RecordList						Waypaths;
	RecordList						Loose;
	Bytes								LightChunks;
	Bytes								SoundChunks;
	std::string						StartScript;
	std::string						RespawnScript;
	int								Transitions;
	int								Waypoints;
	int								Leftovers;
};

struct ReportStruct
{
	struct Row
	{
		Row (void) : InMap (0), Made (0) {}
		int	InMap;
		int	Made;
	};

	std::vector<std::pair<std::string, Row> >	Rows;
	std::vector<std::string>	Approximate;
	std::vector<std::string>	Missing;
	std::vector<std::string>	Notes;
	std::vector<std::string>	PartsFound;
	int								FilesCopied;
	int								PresetsAdded;
	int								PresetsMadeUp;
	std::vector<std::string>	PresetsChanged;
	std::map<uint32, std::string>	UnknownPresets;
	std::string						Folder;
	std::string						Level;

	bool							ModelsMissing;

	ReportStruct (void) : FilesCopied (0), PresetsAdded (0), PresetsMadeUp (0), ModelsMissing (false) {}

	void
	Add_Row (const char *name, int in_map, int made)
	{
		Row row;
		row.InMap = in_map;
		row.Made = made;
		Rows.push_back (std::make_pair (std::string (name), row));
		return ;
	}
};



bool
Read_Mix_Index (FILE *file, std::vector<MixEntry> &files, std::string &error)
{
	uint32 header[3] = { 0, 0, 0 };
	::fseek (file, 0, SEEK_END);
	uint32 length = (uint32)::ftell (file);
	::fseek (file, 0, SEEK_SET);
	if (::fread (header, 1, 12, file) != 12 || ::memcmp (header, "MIX1", 4) != 0) {
		error = "this is not a Renegade .mix file";
		return false;
	}
	error = "the .mix file is damaged";
	uint32 count = 0;
	uint32 names = 0;
	if (	header[1] > length || header[2] > length ||
			::fseek (file, header[1], SEEK_SET) != 0 || ::fread (&count, 1, 4, file) != 4 || count > length / 12)
	{
		return false;
	}
	std::vector<uint32> table (count * 3 + 1);
	if (::fread (&table[0], 12, count, file) != count) {
		return false;
	}
	if (::fseek (file, header[2], SEEK_SET) != 0 || ::fread (&names, 1, 4, file) != 4) {
		return false;
	}
	if (names != count) {
		error = "the .mix file does not name all its files, so the map cannot be read from it";
		return false;
	}
	std::vector<std::string> list (count);
	for (uint32 entry = 0; entry < count; entry ++) {
		uint8 size = 0;
		char name[256] = { 0 };
		if (::fread (&size, 1, 1, file) != 1 || ::fread (name, 1, size, file) != size) {
			return false;
		}
		list[entry] = name;
	}

	std::vector<uint32> place (count, count);
	std::multimap<uint32, uint32> left;
	for (uint32 entry = 0; entry < count; entry ++) {
		if (CRC_Stringi (list[entry].c_str ()) == table[entry * 3]) {
			place[entry] = entry;
		} else {
			left.insert (std::make_pair (table[entry * 3], entry));
		}
	}
	for (uint32 entry = 0; entry < count; entry ++) {
		if (place[entry] == count) {
			std::multimap<uint32, uint32>::iterator found = left.lower_bound (CRC_Stringi (list[entry].c_str ()));
			if (found == left.end () || found->first != CRC_Stringi (list[entry].c_str ())) {
				error = "the .mix file names a file that is not in its index (" + list[entry] + "), so its files cannot be told apart";
				return false;
			}
			place[entry] = found->second;
			left.erase (found);
		}

		MixEntry item;
		item.Name = list[entry];
		item.Offset = table[place[entry] * 3 + 1];
		item.Size = table[place[entry] * 3 + 2];
		if (item.Offset > length || item.Size > length - item.Offset) {
			return false;
		}
		files.push_back (item);
	}
	error.erase ();
	return true;
}

bool
Read_Entry (FILE *file, const MixEntry &entry, Bytes &data)
{
	data.assign (entry.Size, 0);
	return ::fseek (file, entry.Offset, SEEK_SET) == 0 && (entry.Size == 0 || ::fread (&data[0], 1, entry.Size, file) == entry.Size);
}

std::string
Safe_Name (const std::string &name)
{
	std::string path = name;
	std::replace (path.begin (), path.end (), '/', '\\');
	if (path.empty () || path[0] == '\\' || path.find_first_of (":*?\"<>|") != std::string::npos) {
		return "";
	}
	size_t begin = 0;
	while (begin <= path.size ()) {
		size_t end = path.find ('\\', begin);
		std::string part = path.substr (begin, (end == std::string::npos) ? std::string::npos : end - begin);
		if (part.empty () || part[0] == '.' || part[part.size () - 1] == '.' || part[part.size () - 1] == ' ') {
			return "";
		}
		for (char letter : part) {
			if ((uint8)letter < 32) {
				return "";
			}
		}
		if (end == std::string::npos) {
			break;
		}
		begin = end + 1;
	}
	return path;
}



void
Read_Physics (const Bytes &data, const Chunk &object, ObjectRecord &record)
{
	VariablesClass physics (data, object, PHYS_VARIABLES);
	record.Physics = physics.Get_U32 (0);
	record.Name = physics.Get_Text (4);
	record.Definition = physics.Get_U32 (6);
	record.Id = physics.Get_U32 (7);
	VariablesClass model (data, object, MODEL_VARIABLES);
	record.Model = model.Get_Text (1);
	record.HasTransform = model.Get_Matrix (2, record.Transform);
	record.Data = object;
	return ;
}

void
Read_Static_Objects (MapContent &map, const Chunk &parent)
{
	for (int kind = 0; kind < 2; kind ++) {
		uint32 holder = (kind == 0) ? (uint32)STATIC_OBJECT : (uint32)STATIC_LIGHT;
		ChunkList list;
		Find_Chunks (map.Lsd, parent, holder, list);
		for (const Chunk &entry : list) {
			RecordList &records = (kind == 0) ? map.Statics : map.Lights;
			bool found = false;
			for (const Chunk &part : Chunks_Of (map.Lsd, entry)) {
				ChunkList inner = Chunks_Of (map.Lsd, part);
				if (inner.empty ()) {
					continue;
				}
				if (part.Id == holder + 1) {
					ObjectRecord record;
					Chunk object;
					record.Class = inner[0].Id;
					found = Factory_Object (map.Lsd, inner[0], record.Pointer, object);
					if (found) {
						Read_Physics (map.Lsd, object, record);
						VariablesClass vis (map.Lsd, object, (kind == 0) ? (uint32)STATIC_VARIABLES : (uint32)LIGHT_VARIABLES);
						if (kind == 0) {
							record.HasVis = vis.Exists ();
							record.VisObject = vis.Get_U32 (0, 0xFFFFFFFF);
							record.VisSector = vis.Get_U32 (1, 0xFFFFFFFF);
							ChunkList patches;
							Find_Chunks (map.Lsd, object, PATCH_POSITIONS, patches);
							record.IsPatch = !patches.empty ();
						} else {
							record.VisSector = vis.Get_U32 (0, 0xFFFFFFFF);
							record.Group = (int)vis.Get_U32 (1);
							map.LightChunks.insert (map.LightChunks.end (), map.Lsd.begin () + part.Begin, map.Lsd.begin () + part.End);
						}
						records.push_back (record);
					}
				} else if (part.Id == holder + 2 && found) {
					records.back ().Link = U32 (map.Lsd, inner[0].Begin);
				}
			}
		}
	}
	return ;
}

void
Read_Waypaths (MapContent &map, const Chunk &parent)
{
	ChunkList holders;
	Find_Chunks (map.Lsd, parent, PATHFIND, holders);
	for (const Chunk &holder : holders) {
		struct PointStruct
		{
			Vector3	Position;
			uint32	Id;
			uint32	Action;
			int		Flags;
		};
		std::map<uint32, PointStruct> points;
		ChunkList paths;
		for (const Chunk &part : Chunks_Of (map.Lsd, holder)) {
			uint32 pointer = 0;
			Chunk object;
			if (part.Id == WAYPOINT && Factory_Object (map.Lsd, part, pointer, object)) {
				VariablesClass values (map.Lsd, object, WAYPOINT_VARIABLES);
				PointStruct point;
				point.Position.Set (0, 0, 0);
				values.Get (3, &point.Position, 12);
				point.Flags = (int)values.Get_U32 (2);
				point.Id = values.Get_U32 (4);
				point.Action = values.Get_U32 (5);
				points[values.Get_U32 (1)] = point;
			} else if (part.Id == WAYPATH && Factory_Object (map.Lsd, part, pointer, object)) {
				paths.push_back (object);
			}
		}
		for (const Chunk &path : paths) {
			VariablesClass values (map.Lsd, path, WAYPATH_VARIABLES);
			ObjectRecord record;
			record.Id = values.Get_U32 (3);
			record.Flags = (int)values.Get_U32 (2);
			for (const Micro &micro : values.List) {
				if (micro.Id != 4 || micro.Size != 4) {
					continue;
				}
				std::map<uint32, PointStruct>::const_iterator point = points.find (U32 (map.Lsd, micro.Begin));
				if (point == points.end () || (point->second.Action != 0 && point->second.Action != 0xFFFFFFFF)) {
					continue;
				}
				record.Points.push_back (Matrix3D (point->second.Position - Vector3 (0, 0, 0.2F)));
				record.PointIds.push_back (point->second.Id);
				record.PointFlags.push_back (point->second.Flags);
			}
			map.Waypoints += (int)record.Points.size ();
			if (!record.Points.empty ()) {
				map.Waypaths.push_back (record);
			}
		}
	}
	return ;
}

bool
Box_To_Transform (const float *box, ObjectRecord &record)
{
	Matrix3 basis;
	::memcpy (&basis, box, 36);
	record.Transform = Matrix3D (basis, Vector3 (box[9], box[10], box[11]));
	record.Extent.Set (box[12], box[13], box[14]);
	record.HasTransform = true;
	return true;
}

void
Read_Game_Objects (MapContent &map, const Chunk &level)
{
	const Bytes &data = map.Ldd;
	std::map<uint32, size_t> physics;
	RecordList moving;
	ChunkList combat;
	for (const Chunk &part : Chunks_Of (data, level)) {
		if (part.Id == LDD_COMBAT) {
			combat.push_back (part);
		} else if (part.Id == LDD_DYNAMIC_OBJECTS) {
			ChunkList list;
			Find_Chunks (data, part, DYNAMIC_OBJECT, list);
			for (const Chunk &entry : list) {
				for (const Chunk &factory : Chunks_Of (data, entry)) {
					ObjectRecord record;
					Chunk object;
					record.Class = factory.Id;
					if (Factory_Object (data, factory, record.Pointer, object)) {
						Read_Physics (data, object, record);
						physics[record.Physics] = moving.size ();
						moving.push_back (record);
					}
				}
			}
		}
	}
	for (const Chunk &holder : combat) {
		std::map<uint32, size_t> owners;
		for (const Chunk &part : Chunks_Of (data, holder)) {
			if (part.Id != COMBAT_OBJECTS) {
				continue;
			}
			ChunkList lists;
			Find_Chunks (data, part, COMBAT_OBJECT_LIST, lists);
			for (const Chunk &list : lists) {
				for (const Chunk &factory : Chunks_Of (data, list)) {
					ObjectRecord record;
					Chunk object;
					if (!Factory_Object (data, factory, record.Pointer, object)) {
						continue;
					}
					record.Class = factory.Id;
					record.Data = object;
					VariablesClass base (data, object, OBJECT_VARIABLES);
					record.Definition = base.Get_U32 (2);
					record.Id = base.Get_U32 (3);
					VariablesClass physical (data, object, PHYSICAL_VARIABLES);
					std::map<uint32, size_t>::iterator body = physics.find (physical.Get_U32 (10));
					if (physical.Exists () && body != physics.end ()) {
						moving[body->second].Used = true;
						record.Model = moving[body->second].Model;
						record.Transform = moving[body->second].Transform;
						record.HasTransform = moving[body->second].HasTransform;
					}
					float box[15];
					VariablesClass zone (data, object, ZONE_VARIABLES);
					VariablesClass damage (data, object, DAMAGE_ZONE_VARIABLES);
					if (zone.Get (1, box, 60) || damage.Get (1, box, 60)) {
						Box_To_Transform (box, record);
					}
					Vector3 position;
					VariablesClass building (data, object, BUILDING_VARIABLES);
					if (building.Get (1, &position, 12)) {
						record.Transform = Matrix3D (position);
						record.HasTransform = true;
						ChunkList exits;
						Find_Chunks (data, object, FACTORY_VARIABLES, exits);
						for (const Chunk &variables : exits) {
							for (const Micro &micro : Micros_Of (data, variables)) {
								Matrix3D point (1);
								if (micro.Size == 48 && record.Points.empty ()) {
									::memcpy (&point, &data[micro.Begin], 48);
									if (point.Get_Translation ().Length2 () > 0.0001F) {
										record.Points.push_back (point);
									}
								}
							}
						}
					}
					if (VariablesClass (data, object, TRANSITION_VARIABLES).Exists ()) {
						VariablesClass ladder (data, object, TRANSITION_VARIABLES);
						record.HasTransform = ladder.Get_Matrix (1, record.Transform);
						map.Transitions ++;
					}
					if (!VariablesClass (data, object, TRANSITION_VARIABLES).Exists () && record.Id == 0 && record.HasTransform && record.Transform.Get_Translation ().Length2 () < 0.0001F) {
						map.Leftovers ++;
						continue;
					}
					owners[record.Pointer] = map.Objs.size ();
					map.Objs.push_back (record);
				}
			}
		}
		for (const Chunk &part : Chunks_Of (data, holder)) {
			if (part.Id == COMBAT_SCRIPTS) {
				ChunkList headers;
				Find_Chunks (data, part, SCRIPT_HEADER, headers);
				for (const Chunk &header : headers) {
					VariablesClass values (data, header);
					ScriptText script;
					script.Name = values.Get_Text (1);
					script.Parameters = values.Get_Text (2);
					std::map<uint32, size_t>::iterator owner = owners.find (values.Get_U32 (4));
					if (owner != owners.end ()) {
						map.Objs[owner->second].Scripts.push_back (script);
					}
				}
			} else if (part.Id == COMBAT_SPAWNERS) {
				ChunkList entries = Chunks_Of (data, part);
				for (const Chunk &entry : entries) {
					ChunkList stack (1, entry);
					bool done = false;
					while (!stack.empty () && !done) {
						Chunk current = stack.back ();
						stack.pop_back ();
						if (current.HasChunks) {
							ChunkList inner = Chunks_Of (data, current);
							stack.insert (stack.end (), inner.rbegin (), inner.rend ());
							continue;
						}
						VariablesClass values (data, current);
						ObjectRecord record;
						if (!values.Get_Matrix (2, record.Transform) || values.Get_U32 (3) == 0) {
							continue;
						}
						record.HasTransform = true;
						record.Id = values.Get_U32 (1);
						record.Definition = values.Get_U32 (3);
						ScriptText script;
						for (const Micro &micro : values.List) {
							std::string text ((const char *)&data[0] + micro.Begin, micro.Size);
							text = text.substr (0, text.find ('\0'));
							if (micro.Id == 7 && micro.Size == 48) {
								Matrix3D point (1);
								::memcpy (&point, &data[micro.Begin], 48);
								record.Points.push_back (point);
							} else if (micro.Id == 10) {
								script.Name = text;
								script.Parameters.erase ();
								record.Scripts.push_back (script);
							} else if (micro.Id == 11 && !record.Scripts.empty ()) {
								record.Scripts.back ().Parameters = text;
							}
						}
						map.Spawners.push_back (record);
						done = true;
					}
				}
			} else if (part.Id == COMBAT_COVER) {
				ChunkList entries;
				Find_Chunks (data, part, COVER_VARIABLES, entries);
				for (const Chunk &entry : entries) {
					VariablesClass values (data, entry);
					ObjectRecord record;
					record.HasTransform = values.Get_Matrix (1, record.Transform);
					uint8 crouch = 0;
					values.Get (2, &crouch, 1);
					record.Flags = crouch;
					for (const Micro &micro : values.List) {
						if (micro.Id == 4 && micro.Size == 12) {
							Vector3 position;
							::memcpy (&position, &data[micro.Begin], 12);
							record.Points.push_back (Matrix3D (position));
						}
					}
					map.Covers.push_back (record);
				}
			} else if (part.Id == COMBAT_MANAGER) {
				VariablesClass values (data, part, COMBAT_VARIABLES);
				map.StartScript = values.Get_Text (4);
				map.RespawnScript = values.Get_Text (5);
			}
		}
	}
	for (const ObjectRecord &record : moving) {
		if (!record.Used) {
			map.Loose.push_back (record);
		}
	}
	return ;
}

bool
Read_Map (const std::string &path, MapContent &map, std::string &error)
{
	FILE *file = ::fopen (path.c_str (), "rb");
	if (file == NULL) {
		error = "could not open " + path;
		return false;
	}
	bool ok = Read_Mix_Index (file, map.Files, error);
	for (const MixEntry &entry : map.Files) {
		std::string extension = Extension (entry.Name);
		Bytes *target = NULL;
		if (Lower (File_Part (entry.Name)) == "objects.ddb") {
			target = &map.Objects;
		} else if (extension == ".ddb" && map.Ddb.empty ()) {
			target = &map.Ddb;
		} else if (extension == ".lsd" && map.Lsd.empty ()) {
			target = &map.Lsd;
		} else if (extension == ".ldd" && map.Ldd.empty ()) {
			target = &map.Ldd;
			map.Name = Without_Extension (File_Part (entry.Name));
		}
		if (ok && target != NULL && !Read_Entry (file, entry, *target)) {
			error = "the .mix file is damaged";
			ok = false;
		}
	}
	::fclose (file);
	if (!ok) {
		return false;
	}
	if (map.Lsd.empty () || map.Ldd.empty ()) {
		error = "there is no level in this .mix (a map has an .ldd and an .lsd file)";
		return false;
	}
	for (const Chunk &part : Chunks_Of (map.Lsd, 0, map.Lsd.size ())) {
		if (part.Id == LSD_STATIC_OBJECTS) {
			Read_Static_Objects (map, part);
		} else if (part.Id == LSD_STATIC_DATA) {
			Read_Waypaths (map, part);
		} else if (part.Id == LSD_STATIC_SOUNDS) {
			ChunkList list;
			Find_Chunks (map.Lsd, part, 0x101, list);
			ChunkList direct;
			std::vector<Chunk> stack (1, part);
			while (!stack.empty ()) {
				Chunk current = stack.back ();
				stack.pop_back ();
				for (const Chunk &inner : Chunks_Of (map.Lsd, current)) {
					ChunkList parts = Chunks_Of (map.Lsd, inner);
					if (!parts.empty () && parts[0].Id == FACTORY_POINTER) {
						Put_Chunk (map.SoundChunks, inner.Id, Bytes (map.Lsd.begin () + inner.Begin, map.Lsd.begin () + inner.End), inner.HasChunks);
					} else if (inner.HasChunks) {
						stack.push_back (inner);
					}
				}
			}
		}
	}
	for (const Chunk &part : Chunks_Of (map.Ldd, 0, map.Ldd.size ())) {
		if (part.Id == LDD_LEVEL_DATA) {
			Read_Game_Objects (map, part);
		}
	}
	if (map.Statics.empty () && map.Objs.empty ()) {
		error = "the level in this .mix could not be read";
		return false;
	}
	return true;
}



class ImportLoaderClass : public SaveLoadSubSystemClass
{
public:
	virtual uint32			Chunk_ID (void) const	{ return IMPORT_CHUNK; }

	std::vector<DefinitionClass *>		Definitions;
	std::vector<PhysClass *>				Lights;
	std::vector<AudibleSoundClass *>		Sounds;

protected:
	virtual const char *	Name (void) const			{ return "ImportLoaderClass"; }
	virtual bool			Contains_Data (void) const	{ return false; }
	virtual bool			Save (ChunkSaveClass &)		{ return true; }

	virtual bool
	Load (ChunkLoadClass &cload)
	{
		while (cload.Open_Chunk ()) {
			uint32 part = cload.Cur_Chunk_ID ();
			PresetClass *preset = NULL;
			while (cload.Open_Chunk ()) {
				if (part == PART_EMBEDDED) {
					if (cload.Cur_Chunk_Length () == 4 && preset == NULL) {
						uint32 id = 0;
						cload.Read (&id, 4);
						preset = PresetMgrClass::Find_Preset (id);
					} else {
						if (preset != NULL && preset->Get_Node_List ().Count () == 0) {
							NodeMgrClass::Load_Node_List (cload, preset->Get_Node_List ());
						}
						preset = NULL;
					}
				} else {
					PersistFactoryClass *factory = SaveLoadSystemClass::Find_Persist_Factory (cload.Cur_Chunk_ID ());
					PersistClass *object = (factory != NULL) ? factory->Load (cload) : NULL;
					if (part == PART_DEFINITIONS && dynamic_cast<DefinitionClass *> (object) != NULL) {
						Definitions.push_back (dynamic_cast<DefinitionClass *> (object));
					} else if (part == PART_LIGHTS) {
						Lights.push_back (dynamic_cast<PhysClass *> (object));
					} else if (part == PART_SOUNDS && dynamic_cast<AudibleSoundClass *> (object) != NULL) {
						Sounds.push_back (dynamic_cast<AudibleSoundClass *> (object));
					}
				}
				cload.Close_Chunk ();
			}
			cload.Close_Chunk ();
		}
		return true;
	}
};

ImportLoaderClass		ImportLoader;

void
Load_Bytes (Bytes &data)
{
	if (data.empty ()) {
		return ;
	}
	RAMFileClass file (&data[0], (int)data.size ());
	file.Open (FileClass::READ);
	ChunkLoadClass cload (&file);
	SaveLoadSystemClass::Load (cload);
	return ;
}

void
Load_Part (uint32 part, const Bytes &content)
{
	Bytes inner;
	Bytes outer;
	Put_Chunk (inner, part, content, true);
	Put_Chunk (outer, IMPORT_CHUNK, inner, true);
	Load_Bytes (outer);
	return ;
}



struct PresetInfo
{
	PresetInfo (void) : Parent (0) {}

	uint32							Parent;
	std::string						Comments;
	std::vector<std::string>	Files;
};

struct PresetFile
{
	Bytes								Definitions;
	Bytes								Embedded;
	std::map<uint32, PresetInfo>	Presets;
	std::map<uint32, std::pair<size_t, size_t> >	Ranges;
};

void
Read_Preset_File (const Bytes &data, PresetFile &file)
{
	for (const Chunk &system : Chunks_Of (data, 0, data.size ())) {
		bool presets = (system.Id == CHUNKID_PRESETMGR);
		for (const Chunk &part : Chunks_Of (data, system)) {
			if (part.Id == 0x101 && !presets) {
				file.Definitions.insert (file.Definitions.end (), data.begin () + part.Begin, data.begin () + part.End);
			} else if (part.Id == 0x102 && presets) {
				file.Embedded.insert (file.Embedded.end (), data.begin () + part.Begin, data.begin () + part.End);
			} else if (part.Id == 0x101) {
				for (const Chunk &entry : Chunks_Of (data, part)) {
					uint32 pointer = 0;
					Chunk object;
					if (entry.Id != CHUNKID_PRESET || !Factory_Object (data, entry, pointer, object)) {
						continue;
					}
					PresetInfo info;
					uint32 id = 0;
					for (const Chunk &field : Chunks_Of (data, object)) {
						if (field.Id == 0x100) {
							VariablesClass values (data, field);
							id = values.Get_U32 (1);
							info.Parent = values.Get_U32 (7);
							for (const Micro &micro : values.List) {
								if (micro.Id == 8) {
									std::string text ((const char *)&data[0] + micro.Begin, micro.Size);
									info.Files.push_back (text.substr (0, text.find ('\0')));
								}
							}
						} else if (field.Id == 0x101) {
							std::string text ((const char *)&data[0] + field.Begin, field.End - field.Begin);
							info.Comments = text.substr (0, text.find ('\0'));
						}
					}
					if (id != 0) {
						file.Presets[id] = info;
					}
				}
			}
		}
	}
	return ;
}

Bytes
Saved_Form (DefinitionClass *definition)
{
	static Bytes buffer;
	buffer.resize (4 * 1024 * 1024);
	RAMFileClass file (&buffer[0], (int)buffer.size ());
	file.Open (FileClass::WRITE);
	{
		ChunkSaveClass csave (&file);
		csave.Begin_Chunk (1);
		definition->Save (csave);
		csave.End_Chunk ();
	}
	size_t size = ((U32 (buffer, 4) & ~(uint32)SUBCHUNK_FLAG)) + 8;
	file.Close ();
	size = std::min (size, buffer.size ());
	return Bytes (buffer.begin (), buffer.begin () + size);
}

void
Use_Imported_Files (DefinitionClass *definition, const std::map<std::string, std::string> &files)
{
	int count = definition->Get_Parameter_Count ();
	for (int number = 0; number < count; number ++) {
		ParameterClass *parameter = definition->Lock_Parameter (number);
		if (	parameter != NULL &&
				(parameter->Get_Type () == ParameterClass::TYPE_FILENAME || parameter->Get_Type () == ParameterClass::TYPE_SOUND_FILENAME))
		{
			StringParameterClass *text = (StringParameterClass *)parameter;
			const char *value = text->Get_String ();
			std::map<std::string, std::string>::const_iterator found = files.find (Lower (File_Part ((value != NULL) ? value : "")));
			if (found != files.end ()) {
				text->Set_String (found->second.c_str ());
			}
		}
		definition->Unlock_Parameter (number);
	}
	return ;
}

uint32
New_Map_Id (DefinitionClass *definition, const std::set<uint32> &map_ids)
{
	uint32 id = Preset_New_Id (definition->Get_Class_ID (), true);
	while (map_ids.count (id) != 0) {
		id = Preset_New_Id (definition->Get_Class_ID (), true);
	}
	return id;
}

std::map<uint32, uint32>
Find_Clashes (const std::vector<DefinitionClass *> &loaded, bool from_map, const std::map<std::string, std::string> &files, const std::set<uint32> &map_ids)
{
	std::map<uint32, uint32> clashes;
	if (!from_map) {
		return clashes;
	}
	std::map<DefinitionClass *, Bytes> same;
	std::map<int, int> remap;
	for (DefinitionClass *definition : loaded) {
		uint32 id = definition->Get_ID ();
		DefinitionClass *existing = (id >= TEMP_DEF_ID_START) ? DefinitionMgrClass::Find_Definition (id, false) : NULL;
		if (existing == NULL) {
			continue;
		}
		Use_Imported_Files (definition, files);
		Bytes form = Saved_Form (definition);
		if (existing->Get_Class_ID () == definition->Get_Class_ID () && form == Saved_Form (existing)) {
			same[definition] = form;
		} else {
			clashes[id] = New_Map_Id (definition, map_ids);
			remap[(int)id] = (int)clashes[id];
		}
	}
	bool more = !remap.empty ();
	while (more) {
		more = false;
		for (std::map<DefinitionClass *, Bytes>::iterator pair = same.begin (); pair != same.end (); ) {
			DefinitionClass *definition = pair->first;
			uint32 id = definition->Get_ID ();
			Preset_Remap_Definition_Ids (definition, remap);
			if (Saved_Form (definition) != pair->second) {
				clashes[id] = New_Map_Id (definition, map_ids);
				remap[(int)id] = (int)clashes[id];
				pair = same.erase (pair);
				more = true;
			} else {
				++ pair;
			}
		}
	}
	return clashes;
}

void
Import_Presets (const Bytes &ddb, bool from_map, bool replace, const std::map<std::string, std::string> &files,
	std::map<uint32, uint32> &new_ids, ReportStruct &report)
{
	PresetFile source;
	Read_Preset_File (ddb, source);
	ImportLoader.Definitions.clear ();
	Load_Part (PART_DEFINITIONS, source.Definitions);
	std::vector<DefinitionClass *> loaded;
	loaded.swap (ImportLoader.Definitions);

	for (const Chunk &entry : Chunks_Of (source.Definitions, 0, source.Definitions.size ())) {
		if (SaveLoadSystemClass::Find_Persist_Factory (entry.Id) != NULL) {
			continue;
		}
		ChunkList names;
		Find_Chunks (source.Definitions, entry, 0x100, names);
		for (const Chunk &part : names) {
			VariablesClass values (source.Definitions, part);
			uint32 id = values.Get_U32 (1);
			if (id != 0 && !values.Get_Text (3).empty ()) {
				report.UnknownPresets[id] = values.Get_Text (3);
				report.Missing.push_back ("preset " + values.Get_Text (3) + " (number " + Number (id) + "): the editor does not have this kind of preset");
				break;
			}
		}
	}

	std::vector<DefinitionClass *> added;
	std::map<int, int> remap;
	std::set<uint32> replaced;
	std::set<uint32> map_ids;
	for (DefinitionClass *definition : loaded) {
		map_ids.insert (definition->Get_ID ());
	}
	std::map<uint32, uint32> clashes = Find_Clashes (loaded, from_map, files, map_ids);
	for (DefinitionClass *definition : loaded) {
		uint32 id = definition->Get_ID ();
		DefinitionClass *existing = (id != 0) ? DefinitionMgrClass::Find_Definition (id, false) : NULL;
		if (id == 0) {
			delete definition;
			continue;
		}
		if (existing != NULL && clashes.count (id) == 0) {
			bool same_preset = existing->Get_Class_ID () == definition->Get_Class_ID () &&
				::lstrcmpi (existing->Get_Name (), definition->Get_Name ()) == 0;
			same_preset = same_preset || (!from_map && existing->Get_Class_ID () == definition->Get_Class_ID ());
			if (same_preset) {
				Use_Imported_Files (definition, from_map ? files : std::map<std::string, std::string> ());
				bool equal = Saved_Form (existing) == Saved_Form (definition);
				if (!equal) {
					report.PresetsChanged.push_back ((definition->Get_Name ()[0] != 0) ? std::string (definition->Get_Name ()) :
						"number " + Number (id));
				}
				if (equal || !replace) {
					delete definition;
					continue;
				}
				PresetClass *preset = PresetMgrClass::Find_Preset (id);
				DefinitionMgrClass::Unregister_Definition (existing);
				definition->Set_User_Data (0);
				DefinitionMgrClass::Register_Definition (definition);
				if (preset != NULL) {
					preset->Set_Definition (definition);
					if (!preset->Get_IsTemporary ()) {
						PresetMgrClass::Add_Dirty_Preset (id);
						PresetMgrClass::Set_Presets_Dirty ();
					}
				}
				Use_Imported_Files (definition, files);
				replaced.insert (id);
				continue;
			}
		}
		if (existing != NULL) {
			uint32 fresh = (clashes.count (id) != 0) ? clashes[id] : New_Map_Id (definition, map_ids);
			new_ids[id] = fresh;
			remap[(int)id] = (int)fresh;
			definition->Set_ID (fresh);
		}
		definition->Set_User_Data (0);
		DefinitionMgrClass::Register_Definition (definition);
		Use_Imported_Files (definition, files);
		added.push_back (definition);
	}
	if (!remap.empty ()) {
		for (DefinitionClass *definition : added) {
			Preset_Remap_Definition_Ids (definition, remap);
		}
	}

	std::vector<uint32> made;
	std::map<uint32, uint32> old_ids;
	for (const std::pair<const uint32, uint32> &pair : new_ids) {
		old_ids[pair.second] = pair.first;
	}
	for (DefinitionClass *definition : added) {
		if (Preset_Is_Physics (definition)) {
			continue;
		}
		uint32 id = definition->Get_ID ();
		const PresetInfo &info = source.Presets[(old_ids.count (id) != 0) ? old_ids[id] : id];
		PresetClass *preset = new PresetClass;
		preset->Set_Definition (definition);
		preset->Set_IsTemporary (true);
		preset->Set_Comments (info.Comments.c_str ());
		STRING_LIST depends;
		for (const std::string &file : info.Files) {
			std::map<std::string, std::string>::const_iterator found = files.find (Lower (File_Part (file)));
			depends.Add ((found != files.end ()) ? found->second.c_str () : file.c_str ());
		}
		preset->Set_Manual_Dependencies (depends);
		PresetMgrClass::Add_Preset (preset);
		made.push_back (id);
	}
	for (uint32 id : made) {
		uint32 parent_id = source.Presets[(old_ids.count (id) != 0) ? old_ids[id] : id].Parent;
		std::map<uint32, uint32>::const_iterator moved = new_ids.find (parent_id);
		parent_id = (moved != new_ids.end ()) ? moved->second : parent_id;
		PresetClass *preset = PresetMgrClass::Find_Preset (id);
		PresetClass *parent = (parent_id != 0 && parent_id != id) ? PresetMgrClass::Find_Preset (parent_id) : NULL;
		if (preset != NULL && parent != NULL && !parent->Is_A_Parent (preset)) {
			preset->Set_Parent (parent);
			parent->Add_Child_Preset (id);
		}
	}

	Bytes embedded;
	ChunkList pairs = Chunks_Of (source.Embedded, 0, source.Embedded.size ());
	int skipped = 0;
	for (size_t entry = 0; entry + 1 < pairs.size (); entry += 2) {
		uint32 id = U32 (source.Embedded, pairs[entry].Begin);
		if (std::find (made.begin (), made.end (), id) != made.end () && new_ids.count (id) == 0) {
			embedded.insert (embedded.end (), source.Embedded.begin () + pairs[entry].Begin - 8, source.Embedded.begin () + pairs[entry + 1].End);
		} else if (new_ids.count (id) != 0) {
			skipped ++;
		}
	}
	if (!embedded.empty ()) {
		Load_Part (PART_EMBEDDED, embedded);
	}
	if (skipped > 0) {
		report.Notes.push_back (Number (skipped) + " presets had objects attached to them (such as doors in a building) that were not "
			"attached again, because the preset got a new number; those objects are in the level on their own");
	}
	report.PresetsAdded += (int)made.size ();
	Preset_Made (made);
	return ;
}

PresetClass *
Make_Preset (uint32 class_id, const std::string &name, ReportStruct &report, void (*setup) (DefinitionClass *, const void *), const void *context)
{
	std::string unique = name;
	for (int number = 2; PresetMgrClass::Find_Preset (unique.c_str ()) != NULL; number ++) {
		unique = name + " " + Number (number);
	}
	PresetClass *preset = PresetMgrClass::Create_Preset (class_id, unique.c_str (), true);
	if (preset == NULL) {
		return NULL;
	}
	DefinitionClass *definition = preset->Get_Definition ();
	definition->Set_ID (Preset_New_Id (class_id, true));
	DefinitionMgrClass::Register_Definition (definition);
	setup (definition, context);
	preset->Set_Comments ("Made by the .mix import: the map did not say which preset this was.");
	PresetMgrClass::Add_Preset (preset);
	Preset_Made (std::vector<uint32> (1, preset->Get_ID ()));
	report.PresetsMadeUp ++;
	return preset;
}

void
Set_Model_File (DefinitionClass *definition, const void *context)
{
	int count = definition->Get_Parameter_Count ();
	bool done = false;
	for (int number = 0; number < count && !done; number ++) {
		ParameterClass *parameter = definition->Lock_Parameter (number);
		if (parameter != NULL && parameter->Get_Type () == ParameterClass::TYPE_FILENAME) {
			((StringParameterClass *)parameter)->Set_String ((const char *)context);
			done = true;
		}
		definition->Unlock_Parameter (number);
	}
	return ;
}

void
Set_Physics_Id (DefinitionClass *definition, const void *context)
{
	int count = definition->Get_Parameter_Count ();
	for (int number = 0; number < count; number ++) {
		ParameterClass *parameter = definition->Lock_Parameter (number);
		if (parameter != NULL && parameter->Get_Type () == ParameterClass::TYPE_MODELDEFINITIONID) {
			((ModelDefParameterClass *)parameter)->Set_Value (*(const int *)context);
		}
		definition->Unlock_Parameter (number);
	}
	return ;
}

void
Set_From_Sound (DefinitionClass *definition, const void *context)
{
	((AudibleSoundDefinitionClass *)definition)->Initialize_From_Sound ((AudibleSoundClass *)context);
	return ;
}



struct LayerStruct
{
	std::vector<float>	Alphas;
	std::vector<int>		BaseQuads;
	std::vector<int>		AlphaQuads;
	int						Slot;
};

struct PatchStruct
{
	int							X;
	int							Y;
	std::vector<Vector3>		Points;
	Bytes							Flags;
	std::vector<LayerStruct>	Layers;
};

const int	PATCH_POINTS	= 64;
const int	PATCH_QUADS		= 63;
const int	TEXTURE_SLOTS	= 10;

bool
Build_Heightfield (MapContent &map, const std::map<std::string, std::string> &files, Bytes &chunk, ReportStruct &report)
{
	const Bytes &data = map.Lsd;
	float density = 0;
	int patches_x = 0;
	int patches_y = 0;
	std::vector<PatchStruct> patches;
	std::vector<std::string> keys;
	std::map<std::string, Bytes> materials;
	std::vector<std::vector<std::string> > orders;
	int patch_records = 0;
	for (ObjectRecord &record : map.Statics) {
		if (!record.IsPatch) {
			continue;
		}
		patch_records ++;
		ChunkList found;
		VariablesClass values (data, record.Data, PATCH_VARIABLES);
		Vector3 low (0, 0, 0);
		float patch_density = 0;
		values.Get (4, &low, 12);
		values.Get (7, &patch_density, 4);
		density = (density == 0) ? patch_density : density;
		if (	values.Get_U32 (1) != PATCH_POINTS || values.Get_U32 (2) != PATCH_POINTS || patch_density <= 0 ||
				::fabs (patch_density - density) > 0.0001F)
		{
			report.Missing.push_back ("a piece of the heightfield has an unknown size and was left out");
			continue;
		}
		PatchStruct patch;
		patch.X = (int)::floor (low.X / (PATCH_QUADS * density) + 0.5F);
		patch.Y = (int)::floor (low.Y / (PATCH_QUADS * density) + 0.5F);
		Find_Chunks (data, record.Data, PATCH_POSITIONS, found);
		if (patch.X < 0 || patch.Y < 0 || patch.X > 200 || patch.Y > 200 || found[0].End - found[0].Begin != PATCH_POINTS * PATCH_POINTS * 12) {
			report.Missing.push_back ("a piece of the heightfield could not be read");
			continue;
		}
		patch.Points.resize (PATCH_POINTS * PATCH_POINTS);
		::memcpy (&patch.Points[0], &data[found[0].Begin], PATCH_POINTS * PATCH_POINTS * 12);
		found.clear ();
		Find_Chunks (data, record.Data, PATCH_QUAD_FLAGS, found);
		patch.Flags.assign (PATCH_QUADS * PATCH_QUADS, 0);
		if (!found.empty () && found[0].End - found[0].Begin == PATCH_QUADS * PATCH_QUADS) {
			patch.Flags.assign (data.begin () + found[0].Begin, data.begin () + found[0].End);
		}
		found.clear ();
		Find_Chunks (data, record.Data, PATCH_LAYER, found);
		std::vector<std::string> order;
		for (const Chunk &entry : found) {
			LayerStruct layer;
			layer.Slot = -1;
			int pass = 0;
			std::string key;
			for (const Chunk &part : Chunks_Of (data, entry)) {
				if (part.Id == LAYER_ALPHAS && part.End - part.Begin == PATCH_POINTS * PATCH_POINTS * 4) {
					layer.Alphas.resize (PATCH_POINTS * PATCH_POINTS);
					::memcpy (&layer.Alphas[0], &data[part.Begin], part.End - part.Begin);
				} else if (part.Id == LAYER_MATERIAL) {
					Bytes material (data.begin () + part.Begin, data.begin () + part.End);
					key.assign (material.begin (), material.end ());
					materials[key] = material;
				} else if (part.Id == LAYER_QUADS && part.End - part.Begin >= 4) {
					size_t count = std::min ((size_t)U32 (data, part.Begin), (part.End - part.Begin - 4) / 4);
					std::vector<int> &quads = (pass == 0) ? layer.BaseQuads : layer.AlphaQuads;
					quads.resize (count);
					if (count > 0) {
						::memcpy (&quads[0], &data[part.Begin + 4], count * 4);
					}
					pass ++;
				}
			}
			if (key.empty () || layer.Alphas.empty ()) {
				continue;
			}
			while (std::find (order.begin (), order.end (), key) != order.end ()) {
				Bytes same = materials[key];
				key += "#";
				materials[key] = same;
			}
			order.push_back (key);
			layer.Slot = (int)order.size () - 1;
			patch.Layers.push_back (layer);
		}
		orders.push_back (order);
		patches_x = std::max (patches_x, patch.X + 1);
		patches_y = std::max (patches_y, patch.Y + 1);
		patches.push_back (patch);
		record.Used = true;
	}
	if (patches.empty ()) {
		return false;
	}
	for (ObjectRecord &record : map.Statics) {
		record.Made = record.Made || (record.IsPatch && record.Used);
	}

	std::set<std::string> waiting;
	for (const std::vector<std::string> &order : orders) {
		waiting.insert (order.begin (), order.end ());
	}
	while (!waiting.empty ()) {
		std::string next = *waiting.begin ();
		for (const std::string &key : waiting) {
			bool first = true;
			for (const std::vector<std::string> &order : orders) {
				std::vector<std::string>::const_iterator place = std::find (order.begin (), order.end (), key);
				for (std::vector<std::string>::const_iterator before = order.begin (); before != place && place != order.end (); ++ before) {
					first = first && (waiting.count (*before) == 0);
				}
			}
			if (first) {
				next = key;
				break;
			}
		}
		keys.push_back (next);
		waiting.erase (next);
	}
	if (keys.size () > TEXTURE_SLOTS) {
		report.Missing.push_back ("the heightfield has more than 10 textures; the last ones were left out");
		keys.resize (TEXTURE_SLOTS);
	}

	int points_x = patches_x * PATCH_POINTS - (patches_x - 1);
	int points_y = patches_y * PATCH_POINTS - (patches_y - 1);
	std::vector<float> heights (points_x * points_y, 0.0F);
	std::vector<float> weights (points_x * points_y * TEXTURE_SLOTS, 0.0F);
	std::vector<bool> weighed (points_x * points_y, false);
	Bytes flags ((points_x - 1) * (points_y - 1), 1);
	for (size_t number = 0; number < patches.size (); number ++) {
		PatchStruct &patch = patches[number];
		for (LayerStruct &layer : patch.Layers) {
			std::vector<std::string>::iterator slot = std::find (keys.begin (), keys.end (), orders[number][layer.Slot]);
			layer.Slot = (slot != keys.end ()) ? (int)(slot - keys.begin ()) : -1;
		}
		int origin_x = patch.X * PATCH_QUADS;
		int origin_y = patch.Y * PATCH_QUADS;
		for (int point = 0; point < PATCH_POINTS * PATCH_POINTS; point ++) {
			heights[(origin_y + point / PATCH_POINTS) * points_x + origin_x + point % PATCH_POINTS] = patch.Points[point].Z;
		}
		std::vector<int> base (PATCH_QUADS * PATCH_QUADS, -1);
		std::vector<std::vector<int> > over (PATCH_QUADS * PATCH_QUADS);
		for (size_t each = 0; each < patch.Layers.size (); each ++) {
			for (int quad : patch.Layers[each].BaseQuads) {
				if (quad >= 0 && quad < PATCH_QUADS * PATCH_QUADS) {
					base[quad] = (int)each;
				}
			}
			for (int quad : patch.Layers[each].AlphaQuads) {
				if (quad >= 0 && quad < PATCH_QUADS * PATCH_QUADS) {
					over[quad].push_back ((int)each);
				}
			}
		}
		for (int quad = 0; quad < PATCH_QUADS * PATCH_QUADS; quad ++) {
			int quad_x = quad % PATCH_QUADS;
			int quad_y = quad / PATCH_QUADS;
			flags[(origin_y + quad_y) * (points_x - 1) + origin_x + quad_x] = patch.Flags[quad];
			if (base[quad] < 0) {
				continue;
			}
			for (int corner = 0; corner < 4; corner ++) {
				int x = quad_x + (corner & 1);
				int y = quad_y + (corner >> 1);
				int target = (origin_y + y) * points_x + origin_x + x;
				if (weighed[target]) {
					continue;
				}
				weighed[target] = true;
				float rest = 1.0F;
				for (std::vector<int>::reverse_iterator each = over[quad].rbegin (); each != over[quad].rend (); ++ each) {
					const LayerStruct &layer = patch.Layers[*each];
					float alpha = layer.Alphas[y * PATCH_POINTS + x];
					alpha = (alpha >= 0.0F && alpha <= 1.0F) ? alpha : 0.0F;
					if (layer.Slot >= 0) {
						weights[target * TEXTURE_SLOTS + layer.Slot] = rest * alpha;
					}
					rest *= 1.0F - alpha;
				}
				if (patch.Layers[base[quad]].Slot >= 0) {
					weights[target * TEXTURE_SLOTS + patch.Layers[base[quad]].Slot] = rest;
				}
			}
		}
	}
	for (int point = 0; point < points_x * points_y; point ++) {
		if (!weighed[point]) {
			weights[point * TEXTURE_SLOTS] = 1.0F;
		}
	}

	Bytes variables;
	int point_count = points_x * points_y;
	float width = points_x * density;
	float height = points_y * density;
	int passes = TEXTURE_SLOTS;
	Put_Micro (variables, 1, &points_x, 4);
	Put_Micro (variables, 2, &points_y, 4);
	Put_Micro (variables, 3, &point_count, 4);
	Put_Micro (variables, 4, &width, 4);
	Put_Micro (variables, 5, &height, 4);
	Put_Micro (variables, 6, &density, 4);
	Put_Micro (variables, 7, &passes, 4);
	Bytes field;
	Bytes content;
	Put_Chunk (field, 0x02261040, variables, false);
	content.resize (heights.size () * 4);
	::memcpy (&content[0], &heights[0], content.size ());
	Put_Chunk (field, 0x02261041, content, false);
	content.resize (weights.size () * 4);
	::memcpy (&content[0], &weights[0], content.size ());
	Put_Chunk (field, 0x02261042, content, false);
	Put_Chunk (field, 0x02261046, flags, false);
	Bytes list;
	for (int slot = 0; slot < TEXTURE_SLOTS; slot ++) {
		if (slot >= (int)keys.size ()) {
			Put_Chunk (list, 0x02261045, Bytes (), false);
			continue;
		}
		const Bytes &saved = materials[keys[slot]];
		Bytes settings;
		for (const Chunk &part : Chunks_Of (saved, 0, saved.size ())) {
			for (const Micro &micro : Micros_Of (saved, part)) {
				if (micro.Id == 3) {
					std::string texture ((const char *)&saved[0] + micro.Begin, micro.Size);
					texture = File_Part (texture.substr (0, texture.find ('\0')));
					std::string base_name = Lower (Without_Extension (texture));
					std::map<std::string, std::string>::const_iterator copy = files.find (base_name + ".tga");
					copy = (copy != files.end ()) ? copy : files.find (base_name + ".dds");
					if (copy != files.end ()) {
						texture = Without_Extension (copy->second) + ".tga";
					}
					Put_Micro (settings, 3, texture.c_str (), (uint8)(texture.size () + 1));
				} else {
					Put_Micro (settings, micro.Id, &saved[micro.Begin], (uint8)micro.Size);
				}
			}
		}
		Bytes material;
		Put_Chunk (material, 0x02261040, settings, false);
		Put_Chunk (list, 0x02261044, material, true);
	}
	Put_Chunk (field, 0x02261043, list, true);
	Bytes manager;
	Put_Chunk (manager, 0x02261012, Bytes (), false);
	Put_Chunk (manager, 0x02261013, field, true);
	Put_Chunk (chunk, CHUNKID_HEIGHTFIELD_MGR, manager, true);
	if ((int)patches.size () != patches_x * patches_y) {
		report.Approximate.push_back ("the heightfield had " + Number ((double)patches.size ()) + " of " + Number (patches_x * patches_y) +
			" pieces; the others are hidden squares");
	}
	report.Add_Row ("heightfield pieces", patch_records, (int)patches.size ());
	return true;
}



bool
Same_Place (const Matrix3D &a, const Matrix3D &b)
{
	for (int row = 0; row < 3; row ++) {
		for (int column = 0; column < 4; column ++) {
			if (::fabs (a[row][column] - b[row][column]) > ((column == 3) ? 0.1F : 0.03F)) {
				return false;
			}
		}
	}
	return true;
}

bool
Is_Inside (const Matrix3D &a, const Matrix3D &b)
{
	return (a.Get_Translation () - b.Get_Translation ()).Length2 () < 0.01F;
}

struct ModelTrimClass
{
	std::string					Model;
	std::set<std::string>	Pieces;
	std::set<std::string>	Proxies;
	std::set<std::string>	AllPieces;
	std::set<std::string>	AllProxies;
	Bytes							Result;

	static std::string
	Text (const Bytes &data, size_t begin, size_t size)
	{
		std::string text ((const char *)&data[begin], size);
		return Lower (text.substr (0, text.find ('\0')));
	}

	static void
	Put_Chunk (Bytes &to, uint32 id, bool nested, const Bytes &data, size_t begin, size_t size)
	{
		Put_U32 (to, id);
		Put_U32 (to, (uint32)size | (nested ? 0x80000000 : 0));
		to.insert (to.end (), data.begin () + begin, data.begin () + begin + size);
		return ;
	}

	bool
	Take_Array (const Bytes &data, size_t at, size_t end, bool proxies, Bytes &to)
	{
		size_t count_at = 0;
		uint32 count = 0;
		while (at < end) {
			if (end - at < 8 || (U32 (data, at + 4) & 0x7FFFFFFF) > end - at - 8) {
				return false;
			}
			uint32 id = U32 (data, at);
			size_t size = U32 (data, at + 4) & 0x7FFFFFFF;
			if (id == W3D_CHUNK_HLOD_SUB_OBJECT_ARRAY_HEADER && size >= sizeof (W3dHLodArrayHeaderStruct)) {
				count_at = to.size () + 8;
			} else if (id == W3D_CHUNK_HLOD_SUB_OBJECT && size >= sizeof (W3dHLodSubObjectStruct)) {
				std::string name = Text (data, at + 12, W3D_NAME_LEN * 2);
				(proxies ? AllProxies : AllPieces).insert (name);
				if ((proxies ? Proxies : Pieces).count (name) != 0) {
					at += 8 + size;
					continue;
				}
				count ++;
			} else {
				return false;
			}
			Put_Chunk (to, id, false, data, at + 8, size);
			at += 8 + size;
		}
		if (count_at == 0) {
			return false;
		}
		::memcpy (&to[count_at], &count, 4);
		return true;
	}

	bool
	Take (const Bytes &data)
	{
		Result.clear ();
		AllPieces.clear ();
		AllProxies.clear ();
		bool found = false;
		for (size_t at = 0; at < data.size (); ) {
			if (data.size () - at < 8 || (U32 (data, at + 4) & 0x7FFFFFFF) > data.size () - at - 8) {
				return false;
			}
			uint32 id = U32 (data, at);
			bool nested = (U32 (data, at + 4) & 0x80000000) != 0;
			size_t begin = at + 8;
			size_t size = U32 (data, at + 4) & 0x7FFFFFFF;
			at = begin + size;
			if (id == W3D_CHUNK_MESH && size >= 48 && U32 (data, begin) == W3D_CHUNK_MESH_HEADER3) {
				std::string piece = Text (data, begin + 32, W3D_NAME_LEN) + "." + Text (data, begin + 16, W3D_NAME_LEN);
				if (Pieces.count (piece) != 0) {
					continue;
				}
			}
			if (id != W3D_CHUNK_HLOD) {
				Put_Chunk (Result, id, nested, data, begin, size);
				continue;
			}

			if (	found || size < 8 + sizeof (W3dHLodHeaderStruct) || U32 (data, begin) != W3D_CHUNK_HLOD_HEADER ||
					U32 (data, begin + 12) != 1 || Text (data, begin + 16, W3D_NAME_LEN) != Model)
			{
				return false;
			}
			found = true;
			Bytes parts;
			for (size_t part = begin; part < begin + size; ) {
				if (begin + size - part < 8 || (U32 (data, part + 4) & 0x7FFFFFFF) > begin + size - part - 8) {
					return false;
				}
				uint32 kind = U32 (data, part);
				size_t part_size = U32 (data, part + 4) & 0x7FFFFFFF;
				if (kind == W3D_CHUNK_HLOD_LOD_ARRAY || kind == W3D_CHUNK_HLOD_PROXY_ARRAY) {
					Bytes list;
					if (!Take_Array (data, part + 8, part + 8 + part_size, kind == W3D_CHUNK_HLOD_PROXY_ARRAY, list)) {
						return false;
					}
					Put_Chunk (parts, kind, true, list, 0, list.size ());
				} else {
					Put_Chunk (parts, kind, (U32 (data, part + 4) & 0x80000000) != 0, data, part + 8, part_size);
				}
				part += 8 + part_size;
			}
			Put_Chunk (Result, id, true, parts, 0, parts.size ());
		}
		return found;
	}
};

struct LeafStruct
{
	NodeClass *			Node;
	Matrix3D				Transform;
	Matrix3D				Moved;
	std::string			Model;
	uint32				Definition;
	ObjectRecord *		Match;
};

class ImporterClass
{
public:
	ImporterClass (MapContent &map, const std::map<std::string, std::string> &files, ReportStruct &report)
		:	Map (map), Files (files), Report (report), TerrainLights (0)
	{
		for (ObjectRecord &record : map.Statics) {
			if (!record.IsPatch) {
				(record.Definition != 0 ? ByDefinition[record.Definition] : ByModel[Lower (record.Model)]).push_back (&record);
			}
		}
		for (ObjectRecord &record : map.Objs) {
			ObjectsByDefinition[record.Definition].push_back (&record);
		}
		for (ObjectRecord &record : map.Loose) {
			LooseByModel[Lower (record.Model)].push_back (&record);
		}
		for (ObjectRecord &record : map.Spawners) {
			ObjectsByDefinition[record.Definition].push_back (&record);
		}
		for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
			DefinitionClass *definition = preset->Get_Definition ();
			if (definition == NULL) {
				continue;
			}
			uint32 class_id = definition->Get_Class_ID ();
			if (class_id == CLASSID_TERRAIN) {
				std::string model = File_Part (((TerrainDefinitionClass *)definition)->Get_Model_Name ());
				Terrains[Lower (Without_Extension (model))].push_back (preset);
			} else if (class_id == CLASSID_TILE) {
				uint32 physics = (uint32)((TileDefinitionClass *)definition)->Get_Phys_Def_ID ();
				Tiles.insert (std::make_pair (physics, preset));
			}
		}
	}

	void	Load_Lights (void);
	void	Import_Terrains (void);
	void	Import_Tiles (void);
	void	Import_Objects (void);
	void	Import_Spawners (void);
	void	Import_Lights (void);
	void	Import_Sounds (void);
	void	Import_Waypaths (void);
	void	Import_Covers (void);
	void	Import_Loose (void);
	void	Finish_Ids (void);

private:
	NodeClass *			Make_Node (PresetClass *preset, const Matrix3D &transform);
	void					Use_Embedded (PresetClass *preset, const Matrix3D &transform);
	void					Trim_Models (const std::set<std::string> &models);
	void					Flatten (NodeClass *node, std::vector<LeafStruct> &leaves, std::set<std::string> &nested);
	int					Match_Leaves (std::vector<LeafStruct> &leaves, const Matrix3D &transform, bool keep);
	void					Give_Identity (NodeClass *node, ObjectRecord &record);
	void					Give_Scripts (SCRIPT_LIST &list, PresetClass *preset, const std::vector<ScriptText> &scripts);
	PresetClass *		First_Preset (uint32 class_id);
	bool					Can_Place (PresetClass *preset, std::string &reason);
	void					Set_Id (NodeClass *node, uint32 id);

	MapContent &													Map;
	const std::map<std::string, std::string> &			Files;
	ReportStruct &													Report;
	std::map<std::string, std::vector<ObjectRecord *> >	ByModel;
	std::map<uint32, std::vector<ObjectRecord *> >			ByDefinition;
	std::map<std::string, std::vector<ObjectRecord *> >	LooseByModel;
	std::map<uint32, std::vector<ObjectRecord *> >			ObjectsByDefinition;
	std::map<std::string, std::vector<PresetClass *> >	Terrains;
	std::map<uint32, PresetClass *>								Tiles;
	std::set<std::string>										Trimmed;
	std::set<NodeClass *>											Identified;
	std::map<uint32, std::string>									Refused;
	std::vector<PhysClass *>										LightObjects;
	int																TerrainLights;
};

NodeClass *
ImporterClass::Make_Node (PresetClass *preset, const Matrix3D &transform)
{
	Matrix3D tm = transform;
	return ::Get_Scene_Editor ()->Create_Node (preset, &tm, 0, false);
}

void
ImporterClass::Set_Id (NodeClass *node, uint32 id)
{
	if (id != 0) {
		node->Set_ID (id);
		Identified.insert (node);
		PresetClass *preset = node->Get_Preset ();
		if (preset != NULL) {
			node->Set_Name ((std::string (preset->Get_Name ()) + "." + Number (id)).c_str ());
		}
	}
	return ;
}

bool
ImporterClass::Can_Place (PresetClass *preset, std::string &reason)
{
	if (preset == NULL || preset->Get_Definition () == NULL) {
		reason = "the mod has no such preset";
		return false;
	}
	std::map<uint32, std::string>::iterator known = Refused.find (preset->Get_ID ());
	if (known == Refused.end ()) {
		std::string text;
		StringClass message;
		CString model;
		if (!preset->Get_Definition ()->Is_Valid_Config (message)) {
			text = std::string ("the preset is not complete: ") + (const char *)message;
		} else if (::Find_Missing_Model (preset->Get_Definition (), model)) {
			Report.ModelsMissing = true;
			text = std::string ("its model ") + (LPCTSTR)model + " is not in the map, the mod or the game";
		}
		known = Refused.insert (std::make_pair (preset->Get_ID (), text)).first;
	}
	reason = known->second;
	return reason.empty ();
}

PresetClass *
ImporterClass::First_Preset (uint32 class_id)
{
	for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
		if (preset->Get_Definition () != NULL && preset->Get_Class_ID () == class_id) {
			return preset;
		}
	}
	return NULL;
}

void
ImporterClass::Use_Embedded (PresetClass *preset, const Matrix3D &transform)
{
	NODE_LIST &list = preset->Get_Node_List ();
	for (int number = 0; number < list.Count (); number ++) {
		Matrix3D place = transform * list[number]->Get_Transform ();
		if (list[number]->Get_Type () == NODE_TYPE_DUMMY_OBJECT) {
			PresetClass *dummy = list[number]->Get_Preset ();
			std::string model = (dummy != NULL) ? File_Part (((DummyObjectDefinitionClass *)dummy->Get_Definition ())->Get_Model_Name ()) : "";
			for (ObjectRecord *record : LooseByModel[Lower (Without_Extension (model))]) {
				if (!record->Used && record->HasTransform && Is_Inside (record->Transform, place)) {
					record->Used = true;
					record->Made = true;
					break;
				}
			}
			continue;
		}
		std::map<uint32, std::vector<ObjectRecord *> >::iterator found = ObjectsByDefinition.find (list[number]->Get_Preset_ID ());
		if (found == ObjectsByDefinition.end ()) {
			continue;
		}
		for (ObjectRecord *record : found->second) {
			if (!record->Used && record->HasTransform && Is_Inside (record->Transform, place)) {
				record->Used = true;
				record->Made = true;
				break;
			}
		}
	}
	return ;
}

void
ImporterClass::Flatten (NodeClass *node, std::vector<LeafStruct> &leaves, std::set<std::string> &nested)
{
	for (int number = 0; number < node->Get_Sub_Node_Count (); number ++) {
		NodeClass *sub = node->Get_Sub_Node (number);
		if (sub == NULL) {
			continue;
		}
		if (sub->Get_Type () == NODE_TYPE_TERRAIN) {
			PresetClass *preset = sub->Get_Preset ();
			if (preset != NULL) {
				std::string model = File_Part (((TerrainDefinitionClass *)preset->Get_Definition ())->Get_Model_Name ());
				nested.insert (Lower (Without_Extension (model)));
			}
			Flatten (sub, leaves, nested);
			continue;
		}
		LeafStruct leaf;
		leaf.Node = sub;
		leaf.Match = NULL;
		leaf.Definition = sub->Get_Preset_ID ();
		PhysClass *physics = sub->Peek_Physics_Obj ();
		leaf.Transform = sub->Get_Transform ();
		leaf.Moved = leaf.Transform;
		if (sub->Get_Type () == NODE_TYPE_TERRAIN_SECTION || sub->Get_Type () == NODE_TYPE_TILE) {
			if (physics == NULL || physics->Peek_Model () == NULL) {
				continue;
			}
			leaf.Transform = physics->Get_Transform ();
			leaf.Moved = leaf.Transform;
			if (sub->Get_Type () == NODE_TYPE_TERRAIN_SECTION && physics->Peek_Model ()->Class_ID () != RenderObjClass::CLASSID_DAZZLE) {
				leaf.Moved = ((TerrainNodeClass *)node)->Get_Transform ();
			}
			leaf.Model = Lower (physics->Peek_Model ()->Get_Name ());
			if (sub->Get_Type () == NODE_TYPE_TILE) {
				leaf.Definition = (uint32)((TileDefinitionClass *)sub->Get_Preset ()->Get_Definition ())->Get_Phys_Def_ID ();
			} else {
				leaf.Definition = 0;
			}
		}
		leaves.push_back (leaf);
	}
	return ;
}

int
ImporterClass::Match_Leaves (std::vector<LeafStruct> &leaves, const Matrix3D &transform, bool keep)
{
	int count = 0;
	bool at_origin = Same_Place (transform, Matrix3D (1));
	std::set<ObjectRecord *> taken;
	for (LeafStruct &leaf : leaves) {
		std::vector<ObjectRecord *> *list = NULL;
		bool exact = true;
		NODE_TYPE type = leaf.Node->Get_Type ();
		if (type == NODE_TYPE_TERRAIN_SECTION) {
			std::map<std::string, std::vector<ObjectRecord *> >::iterator found = ByModel.find (leaf.Model);
			list = (found != ByModel.end ()) ? &found->second : NULL;
		} else if (type == NODE_TYPE_TILE) {
			std::map<uint32, std::vector<ObjectRecord *> >::iterator found = ByDefinition.find (leaf.Definition);
			list = (found != ByDefinition.end ()) ? &found->second : NULL;
		} else if (keep && type == NODE_TYPE_DUMMY_OBJECT) {
			PresetClass *dummy = leaf.Node->Get_Preset ();
			std::string model = (dummy != NULL) ? File_Part (((DummyObjectDefinitionClass *)dummy->Get_Definition ())->Get_Model_Name ()) : "";
			model = Lower (Without_Extension (model));
			std::map<std::string, std::vector<ObjectRecord *> >::iterator found = LooseByModel.find (model);
			list = (found != LooseByModel.end ()) ? &found->second : NULL;
			exact = false;
		} else if (keep && type != NODE_TYPE_LIGHT) {
			std::map<uint32, std::vector<ObjectRecord *> >::iterator found = ObjectsByDefinition.find (leaf.Definition);
			list = (found != ObjectsByDefinition.end ()) ? &found->second : NULL;
			exact = false;
		}
		Matrix3D place = at_origin ? leaf.Transform : (transform * leaf.Moved);
		if (keep && type == NODE_TYPE_LIGHT) {
			int best_score = -1;
			int group = ((LightNodeClass *)leaf.Node)->Get_Group_ID ();
			for (ObjectRecord &record : Map.Lights) {
				if (!record.Used && record.HasTransform && Is_Inside (record.Transform, place)) {
					int score = (record.Group == group) ? 2 : 0;
					score += (::lstrcmpi (record.Name.c_str (), ((LightNodeClass *)leaf.Node)->Peek_Light_Phys ()->Get_Name ()) == 0) ? 1 : 0;
					if (score > best_score) {
						best_score = score;
						leaf.Match = &record;
					}
				}
			}
			if (leaf.Match != NULL) {
				leaf.Match->Used = true;
			}
		}
		if (list == NULL) {
			continue;
		}
		for (ObjectRecord *record : *list) {
			if (record->Used || taken.count (record) != 0 || !record->HasTransform) {
				continue;
			}
			if (exact ? Same_Place (record->Transform, place) : Is_Inside (record->Transform, place)) {
				taken.insert (record);
				count += exact ? 1 : 0;
				if (keep) {
					record->Used = true;
					leaf.Match = record;
				}
				break;
			}
		}
	}
	return count;
}

void
ImporterClass::Give_Identity (NodeClass *node, ObjectRecord &record)
{
	Set_Id (node, record.Id);
	record.Used = true;
	record.Made = true;
	if (node->Get_Type () == NODE_TYPE_LIGHT) {
		((LightNodeClass *)node)->Set_Vis_Sector_ID (record.VisSector);
		return ;
	}
	node->Set_Cull_Link (record.Link);
	PhysClass *physics = node->Peek_Physics_Obj ();
	StaticPhysClass *object = (physics != NULL && record.HasVis) ? physics->As_StaticPhysClass () : NULL;
	if (object == NULL) {
		return ;
	}
	object->Set_ID (record.Id);
	object->Set_Vis_Object_ID (record.VisObject);
	object->Set_Vis_Sector_ID (record.VisSector);
	node->Update_Cached_Vis_IDs ();

	ChunkList lighting;
	Find_Chunks (Map.Lsd, record.Data, MODEL_LIGHTING, lighting);
	if (!lighting.empty () && lighting[0].End > lighting[0].Begin && object->Peek_Model () != NULL) {
		RAMFileClass file (&Map.Lsd[lighting[0].Begin], (int)(lighting[0].End - lighting[0].Begin));
		file.Open (FileClass::READ);
		ChunkLoadClass cload (&file);
		object->Peek_Model ()->Load_User_Lighting (cload);
	}
	return ;
}

void
ImporterClass::Trim_Models (const std::set<std::string> &models)
{
	std::set<std::string> from_others;
	for (const CompanionMix &companion : Map.Companions) {
		for (const MixEntry &entry : companion.Files) {
			from_others.insert (Lower (File_Part (entry.Name)));
		}
	}

	std::set<std::string> shared;
	for (DefinitionClass *definition = DefinitionMgrClass::Get_First (); definition != NULL; definition = DefinitionMgrClass::Get_Next (definition)) {
		if (definition->Get_Class_ID () == CLASSID_TERRAIN) {
			continue;
		}
		int count = definition->Get_Parameter_Count ();
		for (int number = 0; number < count; number ++) {
			ParameterClass *parameter = definition->Lock_Parameter (number);
			if (parameter != NULL && parameter->Get_Type () == ParameterClass::TYPE_FILENAME) {
				const char *value = ((StringParameterClass *)parameter)->Get_String ();
				shared.insert (Lower (File_Part ((value != NULL) ? value : "")));
			}
			definition->Unlock_Parameter (number);
		}
	}

	std::map<std::string, bool> in_map;
	std::set<std::string> placed;
	for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
		DefinitionClass *definition = preset->Get_Definition ();
		if (definition == NULL) {
			continue;
		}
		bool used = true;
		if (definition->Get_Class_ID () == CLASSID_TERRAIN) {
			used = models.count (Lower (Without_Extension (File_Part (((TerrainDefinitionClass *)definition)->Get_Model_Name ())))) != 0;
		} else if (definition->Get_Class_ID () == CLASSID_TILE) {
			used = ByDefinition.count ((uint32)((TileDefinitionClass *)definition)->Get_Phys_Def_ID ()) != 0;
		}
		if (definition->Get_Class_ID () == CLASSID_TERRAIN || definition->Get_Class_ID () == CLASSID_TILE) {
			placed.insert (Lower (preset->Get_Name ()));
		}
		bool &known = in_map[Lower (preset->Get_Name ())];
		known = known || used;
	}

	for (const std::string &model : models) {
		std::map<std::string, std::string>::const_iterator file = Files.find (model + ".w3d");
		Bytes data;
		ModelTrimClass trim;
		trim.Model = model;
		if (	file == Files.end () || from_others.count (model + ".w3d") == 0 || shared.count (model + ".w3d") != 0 || Terrains.count (model) == 0 ||
				!Read_Disk (Mod_Path (file->second), data) || !trim.Take (data))
		{
			continue;
		}
		size_t present = 0;
		size_t wanted = 0;
		for (std::map<std::string, std::vector<ObjectRecord *> >::const_iterator pair = ByModel.lower_bound (model + ".");
				pair != ByModel.end () && pair->first.compare (0, model.size () + 1, model + ".") == 0; ++ pair)
		{
			wanted ++;
			present += trim.AllPieces.count (pair->first);
		}
		if (present == 0 || present * 2 < wanted) {
			continue;
		}
		for (const std::string &piece : trim.AllPieces) {
			if (piece.compare (0, model.size () + 1, model + ".") == 0 && ByModel.count (piece) == 0 && LooseByModel.count (piece) == 0) {
				trim.Pieces.insert (piece);
			}
		}

		bool rebuilt = trim.Pieces.size () * 4 >= present;
		for (const std::string &proxy : trim.AllProxies) {
			std::map<std::string, bool>::const_iterator known = in_map.find (proxy);
			if (known != in_map.end () && (!known->second || (rebuilt && placed.count (proxy) != 0))) {
				trim.Proxies.insert (proxy);
			}
		}
		if (data.size () > 16 && U32 (data, data.size () - 16) == TRIM_MARK) {
			Trimmed.insert (model);
			continue;
		}
		if (trim.Pieces.empty () && trim.Proxies.empty ()) {
			continue;
		}
		size_t pieces = trim.Pieces.size ();
		size_t proxies = trim.Proxies.size ();

		if (trim.Take (data)) {
			Put_Trim_Mark (trim.Result, data);
			if (Write_Disk (Mod_Path (file->second), trim.Result)) {
				Trimmed.insert (model);
				Report.Approximate.push_back ("the model " + model + ".w3d is shared and has " + Number ((double)pieces) + " pieces and " +
					Number ((double)proxies) + " placeholders that this map does not have, or has by themselves. They were left out of the copy in " + Report.Folder);
			}
		}
	}
	return ;
}


void
ImporterClass::Import_Terrains (void)
{
	std::map<std::string, std::vector<ObjectRecord *> > groups;
	for (ObjectRecord &record : Map.Statics) {
		if (record.Definition == 0 && !record.IsPatch && record.HasTransform) {
			std::string model = Lower (record.Model);
			groups[model.substr (0, model.find ('.'))].push_back (&record);
		}
	}
	std::set<std::string> models;
	for (const std::pair<const std::string, std::vector<ObjectRecord *> > &group : groups) {
		models.insert (group.first);
	}
	Trim_Models (models);

	struct CandidateStruct
	{
		std::string					Group;
		PresetClass *				Preset;
		NodeClass *					Node;
		std::vector<LeafStruct>	Leaves;
		std::set<std::string>	Nested;
		int							Pieces;
		bool							MadeUp;
	};
	std::vector<CandidateStruct> candidates;
	for (std::map<std::string, std::vector<ObjectRecord *> >::iterator group = groups.begin (); group != groups.end (); ++ group) {
		std::vector<PresetClass *> presets = Terrains[group->first];

		std::map<std::string, std::string>::const_iterator copy = Files.find (group->first + ".w3d");
		if (copy != Files.end ()) {
			std::vector<PresetClass *> own;
			for (PresetClass *preset : presets) {
				if (::lstrcmpi (((TerrainDefinitionClass *)preset->Get_Definition ())->Get_Model_Name (), copy->second.c_str ()) == 0) {
					own.push_back (preset);
				}
			}
			if (!own.empty () || Trimmed.count (group->first) != 0) {
				presets.swap (own);
			}
		}
		bool made_up = false;
		if (presets.empty ()) {
			std::map<std::string, std::string>::const_iterator file = Files.find (group->first + ".w3d");
			std::string model = (file != Files.end ()) ? file->second : group->first + ".w3d";
			PresetClass *preset = Make_Preset (CLASSID_TERRAIN, group->first + " (imported)", Report, Set_Model_File, model.c_str ());
			if (preset != NULL) {
				presets.push_back (preset);
				made_up = true;
			}
		}
		for (PresetClass *preset : presets) {
			std::string reason;
			if (!Can_Place (preset, reason)) {
				Report.Notes.push_back (std::string ("terrain preset ") + preset->Get_Name () + ": " + reason);
				continue;
			}
			CandidateStruct candidate;
			candidate.Group = group->first;
			candidate.Preset = preset;
			candidate.MadeUp = made_up;
			candidate.Node = Make_Node (preset, Matrix3D (1));
			candidate.Pieces = 0;
			if (candidate.Node == NULL) {
				continue;
			}
			Flatten (candidate.Node, candidate.Leaves, candidate.Nested);
			for (const LeafStruct &leaf : candidate.Leaves) {
				candidate.Pieces += (leaf.Node->Get_Type () == NODE_TYPE_TERRAIN_SECTION || leaf.Node->Get_Type () == NODE_TYPE_TILE) ? 1 : 0;
			}
			candidates.push_back (candidate);
		}
	}

	std::stable_sort (candidates.begin (), candidates.end (),
		[] (const CandidateStruct &a, const CandidateStruct &b) { return a.Pieces > b.Pieces; });

	for (size_t number = 0; number < candidates.size (); number ++) {
		CandidateStruct &candidate = candidates[number];
		for (;;) {
			std::vector<Matrix3D> tried;
			Matrix3D best (1);
			tried.push_back (best);
			int best_count = Match_Leaves (candidate.Leaves, best, false);
			for (ObjectRecord *record : groups[candidate.Group]) {
				if (record->Used) {
					continue;
				}
				for (const LeafStruct &leaf : candidate.Leaves) {
					if (leaf.Model != Lower (record->Model) || leaf.Definition != 0) {
						continue;
					}
					Matrix3D inverse (1);
					leaf.Moved.Get_Orthogonal_Inverse (inverse);
					Matrix3D place = record->Transform * inverse;
					bool known = false;
					for (const Matrix3D &old : tried) {
						known = known || Same_Place (old, place);
					}
					if (known) {
						continue;
					}
					tried.push_back (place);
					int count = Match_Leaves (candidate.Leaves, place, false);
					if (count > best_count) {
						best_count = count;
						best = place;
					}
				}
				if (tried.size () > 200) {
					break;
				}
			}

			bool better = false;
			for (size_t other = number + 1; other < candidates.size () && best_count > 0; other ++) {
				if (candidates[other].Group == candidate.Group && candidates[other].Node != NULL) {
					int count = Match_Leaves (candidates[other].Leaves, best, false);
					better = better || count > best_count ||
						(count == best_count && candidates[other].Pieces < candidate.Pieces);
				}
			}
			if (best_count == 0 || better || best_count * 2 < candidate.Pieces) {
				break;
			}

			Match_Leaves (candidate.Leaves, best, true);
			((TerrainNodeClass *)candidate.Node)->Set_Transform (best);
			int extra = 0;
			int extra_objects = 0;
			std::string extra_name;
			for (LeafStruct &leaf : candidate.Leaves) {
				if (leaf.Match != NULL) {
					Give_Identity (leaf.Node, *leaf.Match);
				} else if (leaf.Node->Get_Type () == NODE_TYPE_TERRAIN_SECTION || leaf.Node->Get_Type () == NODE_TYPE_TILE) {
					extra ++;
				} else if (leaf.Node->Get_Type () == NODE_TYPE_OBJECT || leaf.Node->Get_Type () == NODE_TYPE_SPAWNER) {
					extra_objects ++;
					extra_name = leaf.Node->Get_Name ();
				} else if (leaf.Node->Get_Type () == NODE_TYPE_LIGHT) {
					TerrainLights ++;
				}
			}
			candidate.Node->Add_To_Scene ();
			Use_Embedded (candidate.Preset, best);
			if (extra > 0) {
				Report.Approximate.push_back (std::string ("terrain ") + candidate.Preset->Get_Name () + " has " + Number (extra) +
					" pieces that were not in the map (" + Number (best_count) + " match)");
			}
			if (extra_objects > 0) {
				Report.Approximate.push_back (std::string ("terrain ") + candidate.Preset->Get_Name () + " brings " + Number (extra_objects) +
					" objects that were not in the map, such as " + extra_name + ": its model was changed after the map was made. "
					"The map's own objects are there too, so look for doubles");
			}
			if (candidate.MadeUp) {
				Report.Approximate.push_back ("terrain " + candidate.Group + ": the map does not hold its preset, so one was made from the model");
			}

			candidate.Node = NULL;
			bool more = false;
			for (ObjectRecord *record : groups[candidate.Group]) {
				more = more || !record->Used;
			}
			if (!more) {
				break;
			}
			candidate.Leaves.clear ();
			candidate.Nested.clear ();
			candidate.Node = Make_Node (candidate.Preset, Matrix3D (1));
			if (candidate.Node == NULL) {
				break;
			}
			Flatten (candidate.Node, candidate.Leaves, candidate.Nested);
		}
	}

	std::vector<uint32> not_used;
	for (CandidateStruct &candidate : candidates) {
		if (candidate.Node != NULL) {
			::Get_Scene_Editor ()->Delete_Node (candidate.Node, false);
		}
	}
	std::map<std::string, int> left;
	int total = 0;
	int placed = 0;
	for (ObjectRecord &record : Map.Statics) {
		if (record.Definition == 0 && !record.IsPatch) {
			total ++;
			placed += record.Made ? 1 : 0;
			if (!record.Made) {
				std::string model = Lower (record.Model);
				left[model.substr (0, model.find ('.'))] ++;
			}
		}
	}
	for (const std::pair<const std::string, int> &pair : left) {
		Report.ModelsMissing = true;
		Report.Missing.push_back (Number (pair.second) + " terrain pieces of " + (pair.first.empty () ? std::string ("unnamed models") : pair.first) +
			" (the model is missing or was changed after the map was made)");
	}
	Report.Add_Row ("terrain pieces", total, placed);
	return ;
}

void
ImporterClass::Import_Tiles (void)
{
	int total = 0;
	int made = 0;
	for (ObjectRecord &record : Map.Statics) {
		if (record.Definition == 0 || record.IsPatch) {
			continue;
		}
		total ++;
		if (!record.Used && record.HasTransform) {
			PresetClass *preset = NULL;
			std::map<uint32, PresetClass *>::iterator found = Tiles.find (record.Definition);
			DefinitionClass *physics = DefinitionMgrClass::Find_Definition (record.Definition, false);
			std::string reason = "the mod has no preset number " + Number (record.Definition);
			if (found != Tiles.end ()) {
				preset = found->second;
			} else if (physics != NULL) {
				int id = (int)record.Definition;
				preset = Make_Preset (CLASSID_TILE, std::string (physics->Get_Name ()) + " (imported)", Report, Set_Physics_Id, &id);
				Tiles[record.Definition] = preset;
				Report.Approximate.push_back (std::string ("tile ") + physics->Get_Name () + ": no tile preset uses it, so one was made");
			}
			NodeClass *node = (preset != NULL && Can_Place (preset, reason)) ? Make_Node (preset, record.Transform) : NULL;
			if (node != NULL) {
				Give_Identity (node, record);
				node->Add_To_Scene ();
				Use_Embedded (preset, record.Transform);
			} else {
				Report.Missing.push_back ("tile " + record.Model + " (ID " + Number (record.Id) + "): " + reason);
			}
		}
		made += record.Made ? 1 : 0;
	}
	Report.Add_Row ("tiles", total, made);
	return ;
}

void
ImporterClass::Give_Scripts (SCRIPT_LIST &list, PresetClass *preset, const std::vector<ScriptText> &scripts)
{
	std::vector<ScriptText> own = scripts;
	DefinitionClass *definition = preset->Get_Definition ();
	int count = definition->Get_Parameter_Count ();
	for (int number = 0; number < count; number ++) {
		ParameterClass *parameter = definition->Lock_Parameter (number);
		if (parameter != NULL && parameter->Get_Type () == ParameterClass::TYPE_SCRIPTLIST) {
			DynamicVectorClass<StringClass> &names = ((ScriptListParameterClass *)parameter)->Get_Name_List ();
			DynamicVectorClass<StringClass> &values = ((ScriptListParameterClass *)parameter)->Get_Param_List ();
			for (int entry = 0; entry < names.Count (); entry ++) {
				for (size_t each = 0; each < own.size (); each ++) {
					if (	::lstrcmpi (own[each].Name.c_str (), names[entry]) == 0 && entry < values.Count () &&
							own[each].Parameters == (const char *)values[entry])
					{
						own.erase (own.begin () + each);
						break;
					}
				}
			}
		}
		definition->Unlock_Parameter (number);
	}
	for (const ScriptText &text : own) {
		EditScriptClass *script = new EditScriptClass;
		script->Set_Name (text.Name.c_str ());
		if (ScriptMgrClass::Find_Script (text.Name.c_str ()) != NULL) {
			script->Lookup_Param_Description ();
		} else {
			script->Set_Param_Desc (EditScriptClass::Unknown_Param_Description (text.Parameters.c_str ()));
		}
		script->Set_Composite_Values (text.Parameters.c_str ());
		list.Add (script);
	}
	return ;
}

void
ImporterClass::Import_Objects (void)
{
	for (ObjectRecord &record : Map.Objs) {
		PresetClass *preset = PresetMgrClass::Find_Preset (record.Definition);
		if (!record.Used && preset != NULL && record.HasTransform && preset->Get_Node_List ().Count () > 0) {
			Use_Embedded (preset, record.Transform);
		}
	}

	std::map<std::string, std::pair<int, int> > kinds;
	for (ObjectRecord &record : Map.Objs) {
		PresetClass *preset = PresetMgrClass::Find_Preset (record.Definition);
		uint32 class_id = (preset != NULL) ? preset->Get_Class_ID () : 0;
		if (!record.Used) {
			std::string reason = (record.Definition == 0) ? "the editor does not have this kind of preset" :
				"the mod has no preset number " + Number (record.Definition);
			NodeClass *node = NULL;
			if (preset != NULL && !record.HasTransform) {
				reason = std::string (preset->Get_Name ()) + " has no place in the map";
			} else if (preset != NULL && Can_Place (preset, reason)) {
				node = Make_Node (preset, record.Transform);
			}
			if (node == NULL) {
				Report.Missing.push_back ("object " + ((preset != NULL) ? std::string (preset->Get_Name ()) : record.Model) + " (ID " +
					Number (record.Id) + "): " + reason);
			} else {
				Set_Id (node, record.Id);
				record.Used = true;
				record.Made = true;
				if (node->Get_Type () == NODE_TYPE_ZONE) {
					((ZoneNodeClass *)node)->Set_Size (record.Extent * 2.0F);
				} else if (node->Get_Type () == NODE_TYPE_DAMAGE_ZONE) {
					((DamageZoneNodeClass *)node)->Set_Size (record.Extent * 2.0F);
				} else if (node->Get_Type () == NODE_TYPE_BUILDING && !record.Points.empty () && node->Can_Add_Child_Nodes ()) {
					node->Add_Child_Node (record.Points[0]);
				}
				ObjectNodeClass *object = node->As_ObjectNodeClass ();
				if (object != NULL) {
					Give_Scripts (object->Get_Scripts (), preset, record.Scripts);
				} else if (!record.Scripts.empty ()) {
					Report.Missing.push_back (std::string ("scripts of ") + preset->Get_Name () + " (ID " + Number (record.Id) + ")");
				}
				node->Add_To_Scene ();
			}
		}
		const char *kind = (class_id == CLASSID_GAME_OBJECT_DEF_SCRIPT_ZONE) ? "script zones" :
			(class_id == CLASSID_GAME_OBJECT_DEF_DAMAGE_ZONE) ? "damage zones" :
			(class_id == CLASSID_GAME_OBJECT_DEF_TRANSITION) ? "ladder ends" :
			(class_id != 0 && ::SuperClassID_From_ClassID (class_id) == CLASSID_BUILDINGS) ? "buildings" : "game objects";
		kinds[kind].first ++;
		kinds[kind].second += record.Made ? 1 : 0;
	}
	for (const std::pair<const std::string, std::pair<int, int> > &pair : kinds) {
		Report.Add_Row (pair.first.c_str (), pair.second.first, pair.second.second);
	}
	return ;
}

void
ImporterClass::Import_Spawners (void)
{
	int made = 0;
	int points = 0;
	int points_made = 0;
	for (ObjectRecord &record : Map.Spawners) {
		points += (int)record.Points.size ();
		if (record.Used) {
			made ++;
			points_made += (int)record.Points.size ();
			continue;
		}
		PresetClass *preset = PresetMgrClass::Find_Preset (record.Definition);
		std::string reason = "the mod has no preset number " + Number (record.Definition);
		NodeClass *node = (preset != NULL && Can_Place (preset, reason)) ? Make_Node (preset, record.Transform) : NULL;
		if (node == NULL || node->Get_Type () != NODE_TYPE_SPAWNER) {
			Report.Missing.push_back ("spawner " + ((preset != NULL) ? std::string (preset->Get_Name ()) : std::string ("?")) + " (ID " +
				Number (record.Id) + "): " + reason);
			continue;
		}
		SpawnerNodeClass *spawner = (SpawnerNodeClass *)node;
		Set_Id (spawner, record.Id);
		record.Used = true;
		record.Made = true;
		made ++;
		for (const Matrix3D &point : record.Points) {
			spawner->Add_Spawn_Point (point);
			points_made ++;
		}
		Give_Scripts (spawner->Get_Scripts (), preset, record.Scripts);
		spawner->Add_To_Scene ();
	}
	Report.Add_Row ("spawners", (int)Map.Spawners.size (), made);
	if (points > 0) {
		Report.Add_Row ("spawn points", points, points_made);
	}
	return ;
}

void
ImporterClass::Load_Lights (void)
{
	ImportLoader.Lights.clear ();
	Load_Part (PART_LIGHTS, Map.LightChunks);
	LightObjects.swap (ImportLoader.Lights);
	for (size_t number = 0; number < Map.Lights.size () && number < LightObjects.size (); number ++) {
		if (LightObjects[number] != NULL) {
			Map.Lights[number].Transform = LightObjects[number]->Get_Transform ();
			Map.Lights[number].HasTransform = true;
		}
	}
	return ;
}

void
ImporterClass::Import_Lights (void)
{
	std::vector<PhysClass *> &loaded = LightObjects;
	PresetClass *preset = First_Preset (CLASSID_LIGHT);
	int made = 0;
	int loose = 0;
	for (size_t number = 0; number < Map.Lights.size (); number ++) {
		ObjectRecord &record = Map.Lights[number];
		PhysClass *physics = (number < loaded.size ()) ? loaded[number] : NULL;
		RenderObjClass *model = (physics != NULL) ? physics->Peek_Model () : NULL;
		if (record.Used) {
			made ++;
		} else if (preset != NULL && model != NULL && model->Class_ID () == RenderObjClass::CLASSID_LIGHT) {
			Matrix3D place = physics->Get_Transform ();
			NodeClass *node = Make_Node (preset, place);
			if (node != NULL) {
				LightNodeClass *light = (LightNodeClass *)node;
				light->Initialize_From_Light ((LightClass *)model);
				light->Set_Group_ID (record.Group);
				Give_Identity (light, record);
				light->Add_To_Scene ();
				made ++;
				loose ++;
			}
		}
		if (physics != NULL) {
			physics->Release_Ref ();
		}
	}
	if (made < (int)Map.Lights.size ()) {
		Report.Missing.push_back (Number ((double)Map.Lights.size () - made) + " lights could not be read");
	}
	if (loose > 0 && preset != NULL) {
		Report.Approximate.push_back (Number (loose) + " lights have their own settings on the preset " + preset->Get_Name () +
			"; the map does not say which light preset they were");
	}
	if (TerrainLights > 0) {
		Report.Approximate.push_back (Number (TerrainLights) + " more lights come from the light files of the terrain presets; the map does not have them");
	}
	Report.Add_Row ("lights", (int)Map.Lights.size (), made);
	return ;
}

void
ImporterClass::Import_Sounds (void)
{
	ImportLoader.Sounds.clear ();
	Load_Part (PART_SOUNDS, Map.SoundChunks);
	std::vector<AudibleSoundClass *> loaded;
	loaded.swap (ImportLoader.Sounds);
	std::map<std::string, std::vector<PresetClass *> > presets;
	for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
		if (preset->Get_Definition () != NULL && ::SuperClassID_From_ClassID (preset->Get_Class_ID ()) == CLASSID_SOUND) {
			AudibleSoundDefinitionClass *definition = (AudibleSoundDefinitionClass *)preset->Get_Definition ();
			presets[Lower (File_Part ((const char *)definition->Get_Filename ()))].push_back (preset);
		}
	}
	int made = 0;
	std::set<std::string> several;
	for (AudibleSoundClass *sound : loaded) {
		const char *file = sound->Get_Filename ();
		std::string key = Lower (File_Part ((file != NULL) ? file : ""));
		Sound3DClass *sound_3d = sound->As_Sound3DClass ();
		uint32 class_id = 0;
		PresetClass *best = NULL;
		int best_score = -1;
		for (PresetClass *preset : presets[key]) {
			AudibleSoundDefinitionClass *definition = (AudibleSoundDefinitionClass *)preset->Get_Definition ();
			class_id = preset->Get_Class_ID ();
			int score = 0;
			score += (::fabs (definition->Get_DropOff_Radius () - sound->Get_DropOff_Radius ()) < 0.01F) ? 4 : 0;
			score += (::fabs (definition->Get_Volume () - sound->Get_Volume ()) < 0.01F) ? 2 : 0;
			score += (sound_3d != NULL && ::fabs (definition->Get_Max_Vol_Radius () - sound_3d->Get_Max_Vol_Radius ()) < 0.01F) ? 1 : 0;
			if (score > best_score) {
				best = preset;
				best_score = score;
			}
		}
		if (presets[key].size () > 1) {
			several.insert (key);
		}
		if (best == NULL && !key.empty ()) {
			best = Make_Preset (CLASSID_SOUND, key + " (imported)", Report, Set_From_Sound, sound);
			if (best != NULL) {
				std::map<std::string, std::string>::const_iterator copy = Files.find (key);
				Use_Imported_Files (best->Get_Definition (), Files);
				presets[key].push_back (best);
			}
		}
		Matrix3D place = sound->Get_Transform ();
		std::string reason = "no preset";
		NodeClass *node = (best != NULL && Can_Place (best, reason)) ? Make_Node (best, place) : NULL;
		if (node != NULL && node->Get_Type () == NODE_TYPE_SOUND) {
			SoundNodeClass *object = (SoundNodeClass *)node;
			AudibleSoundDefinitionClass *preset = (AudibleSoundDefinitionClass *)best->Get_Definition ();
			AudibleSoundDefinitionClass *own = (AudibleSoundDefinitionClass *)object->Get_Instance_Settings ();
			float radius = (sound_3d != NULL) ? sound_3d->Get_Max_Vol_Radius () : preset->Get_Max_Vol_Radius ();
			if (	::fabs (preset->Get_Volume () - sound->Get_Volume ()) > 0.001F ||
					::fabs (preset->Get_DropOff_Radius () - sound->Get_DropOff_Radius ()) > 0.001F ||
					::fabs (preset->Get_Start_Offset () - sound->Get_Start_Offset ()) > 0.001F ||
					::fabs (preset->Get_Pitch_Factor () - sound->Get_Pitch_Factor ()) > 0.001F ||
					::fabs (preset->Get_Max_Vol_Radius () - radius) > 0.001F)
			{
				own->Set_Volume (sound->Get_Volume ());
				own->Set_DropOff_Radius (sound->Get_DropOff_Radius ());
				own->Set_Start_Offset (sound->Get_Start_Offset ());
				own->Set_Pitch_Factor (sound->Get_Pitch_Factor ());
				own->Set_Max_Vol_Radius (radius);
				object->Apply_Instance_Settings ();
			}
			Set_Id (object, sound->Get_ID ());
			object->Add_To_Scene ();
			made ++;
		} else {
			Report.Missing.push_back ("sound " + key + ": " + reason);
		}
		sound->Remove_From_Scene ();
		sound->Release_Ref ();
	}
	if (!several.empty ()) {
		Report.Approximate.push_back (Number ((double)several.size ()) + " sound files are used by more than one preset; the closest preset was chosen");
	}
	Report.Add_Row ("sounds", (int)loaded.size (), made);
	return ;
}

void
ImporterClass::Import_Waypaths (void)
{
	PresetClass *preset = First_Preset (CLASSID_WAYPATH);
	int made = 0;
	int points_made = 0;
	for (ObjectRecord &record : Map.Waypaths) {
		DynamicVectorClass<Vector3> points;
		for (const Matrix3D &point : record.Points) {
			points.Add (point.Get_Translation ());
		}
		CString message;
		NodeClass *node = EditorCommandsClass::Create_Waypath (preset, points, record.Flags, message);
		WaypathNodeClass *waypath = (node != NULL) ? node->As_WaypathNodeClass () : NULL;
		if (waypath == NULL) {
			Report.Missing.push_back ("waypath " + Number (record.Id) + ": " + (LPCTSTR)message);
			continue;
		}
		Set_Id (waypath, record.Id);
		for (int number = 0; number < waypath->Get_Point_Count () && number < (int)record.PointIds.size (); number ++) {
			WaypointNodeClass *point = NULL;
			waypath->Get_Point (number, &point);
			if (point != NULL) {
				Set_Id (point, record.PointIds[number]);
				point->Set_Flag (WaypointNodeClass::FLAG_REQUIRES_JUMP, (record.PointFlags[number] & WaypointClass::FLAG_REQUIRES_JUMP) != 0);
				points_made ++;
			}
		}
		made ++;
	}
	if (!Map.Waypaths.empty ()) {
		Report.Add_Row ("waypaths", (int)Map.Waypaths.size (), made);
		Report.Add_Row ("waypath points", Map.Waypoints, points_made);
	}
	return ;
}

void
ImporterClass::Import_Covers (void)
{
	PresetClass *preset = First_Preset (CLASSID_COVERSPOT);
	int made = 0;
	for (ObjectRecord &record : Map.Covers) {
		NodeClass *node = (preset != NULL) ? Make_Node (preset, record.Transform) : NULL;
		if (node == NULL) {
			continue;
		}
		CoverSpotNodeClass *cover = (CoverSpotNodeClass *)node;
		cover->Set_Requires_Crouch (record.Flags != 0);
		for (const Matrix3D &point : record.Points) {
			cover->Add_Attack_Point (point);
		}
		cover->Add_To_Scene ();
		made ++;
	}
	if (!Map.Covers.empty ()) {
		Report.Add_Row ("cover spots", (int)Map.Covers.size (), made);
	}
	return ;
}

void
ImporterClass::Import_Loose (void)
{
	std::map<std::string, PresetClass *> presets;
	for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
		if (preset->Get_Definition () != NULL && preset->Get_Class_ID () == CLASSID_DUMMY_OBJECTS) {
			std::string model = File_Part (((DummyObjectDefinitionClass *)preset->Get_Definition ())->Get_Model_Name ());
			presets.insert (std::make_pair (Lower (Without_Extension (model)), preset));
		}
	}
	int made = 0;
	for (ObjectRecord &record : Map.Loose) {
		std::string key = Lower (record.Model);
		if (record.Used) {
			made ++;
			continue;
		}
		if (key.empty () || key == "null" || !record.HasTransform) {
			Report.Missing.push_back ("a loose object without a model");
			continue;
		}
		PresetClass *preset = presets[key];
		if (preset == NULL) {
			std::map<std::string, std::string>::const_iterator file = Files.find (key + ".w3d");
			std::string model = (file != Files.end ()) ? file->second : key + ".w3d";
			preset = Make_Preset (CLASSID_DUMMY_OBJECTS, key + " (imported)", Report, Set_Model_File, model.c_str ());
			presets[key] = preset;
		}
		std::string reason = "no preset";
		NodeClass *node = (preset != NULL && Can_Place (preset, reason)) ? Make_Node (preset, record.Transform) : NULL;
		if (node != NULL) {
			node->Add_To_Scene ();
			RenderObjClass *model = ::Create_Render_Obj (::Asset_Name_From_Filename (((DummyObjectDefinitionClass *)preset->Get_Definition ())->Get_Model_Name ()));
			if (model == NULL) {
				Report.Missing.push_back ("the model of loose object " + record.Model + ": the object is there, but nothing is shown");
			} else {
				made ++;
				model->Release_Ref ();
			}
		} else {
			Report.Missing.push_back ("loose object " + record.Model + ": " + reason);
		}
	}
	if (!Map.Loose.empty ()) {
		Report.Add_Row ("effects and loose models", (int)Map.Loose.size (), made);
	}
	return ;
}

void
ImporterClass::Finish_Ids (void)
{
	NodeMgrClass::Reset_New_ID ();
	DynamicVectorClass<NodeClass *> nodes;
	NodeMgrClass::Build_Full_Node_List (nodes);
	for (int number = 0; number < nodes.Count (); number ++) {
		NodeClass *node = nodes[number];
		if (Identified.count (node) == 0) {
			node->Set_ID (0);
			NodeMgrClass::Setup_Node_Identity (*node);
			StaticPhysClass *object = (node->Is_Static () && node->Peek_Physics_Obj () != NULL) ? node->Peek_Physics_Obj ()->As_StaticPhysClass () : NULL;
			if (object != NULL) {
				object->Set_ID (node->Get_ID ());
			}
		}
	}
	return ;
}



bool
Is_Program (const std::string &name)
{
	std::string extension = Extension (name);
	return extension == ".dll" || extension == ".exe" || extension == ".asi" || extension == ".bat" || extension == ".cmd" ||
		extension == ".com" || extension == ".scr" || extension == ".vbs" || extension == ".ps1" || extension == ".js" || extension == ".lnk";
}

void
Collect_Texts (const Bytes &data, std::set<std::string> &names, bool with_spaces)
{
	size_t begin = 0;
	for (size_t index = 0; index <= data.size (); index ++) {
		if (index < data.size () && (unsigned char)data[index] > (with_spaces ? 31 : 32) && (unsigned char)data[index] < 127) {
			continue;
		}
		if (	index - begin >= 2 && index - begin < 260 &&
				(!with_spaces || std::find (data.begin () + begin, data.begin () + index, ' ') != data.begin () + index))
		{
			std::string text = File_Part (Lower (std::string (data.begin () + begin, data.begin () + index)));

			for (size_t skip = 0; skip < 3 && skip < text.size (); skip ++) {
				std::string part = text.substr (skip);
				names.insert (part);
				for (size_t dot = part.find ('.'); dot != std::string::npos; dot = part.find ('.', dot + 1)) {
					names.insert (part.substr (0, dot));
				}
			}
		}
		begin = index + 1;
	}
	return ;
}

void
Collect_Names (const Bytes &data, std::set<std::string> &names)
{
	Collect_Texts (data, names, false);
	Collect_Texts (data, names, true);
	return ;
}

void
Collect_Map_Names (const std::string &mix_path, const MapContent &map, std::set<std::string> &names, std::set<std::string> &needed)
{
	Collect_Names (map.Lsd, names);
	Collect_Names (map.Ldd, names);
	Collect_Names (map.Ddb, names);
	Collect_Names (map.Objects, names);
	const std::set<std::string> used = names;
	FILE *file = ::fopen (mix_path.c_str (), "rb");
	for (const MixEntry &entry : map.Files) {
		std::string extension = Extension (entry.Name);
		Bytes data;
		if (file != NULL && (extension == ".w3d" || extension == ".dep") && Read_Entry (file, entry, data)) {
			Collect_Names (data, names);
			if (extension == ".dep") {
				Collect_Names (data, needed);
			}
		}
	}
	if (file != NULL) {
		::fclose (file);
	}

	if (needed.empty ()) {
		needed = used;
	} else {
		std::set<std::string> both;
		for (const std::string &name : needed) {
			if (used.count (name) != 0) {
				both.insert (name);
			}
		}
		needed.swap (both);
	}
	return ;
}

bool
Read_Companion (const std::string &path, MapContent &map, std::set<std::string> &names, std::string &error)
{
	FILE *file = ::fopen (path.c_str (), "rb");
	if (file == NULL) {
		error = "could not open " + path;
		return false;
	}
	std::vector<MixEntry> all;
	if (!Read_Mix_Index (file, all, error)) {
		::fclose (file);
		error = path + ": " + error;
		return false;
	}

	std::set<std::string> have;
	for (const MixEntry &entry : map.Files) {
		have.insert (Lower (entry.Name));
	}
	for (const CompanionMix &other : map.Companions) {
		for (const MixEntry &entry : other.Files) {
			have.insert (Lower (entry.Name));
		}
	}

	CompanionMix companion;
	companion.Path = path;
	Bytes data;
	std::vector<bool> taken (all.size (), false);
	bool ok = true;
	for (bool more = true; more && ok; ) {
		more = false;
		for (size_t index = 0; index < all.size () && ok; index ++) {
			std::string name = Lower (all[index].Name);
			std::string extension = Extension (name);
			if (taken[index] || have.count (name) != 0 || Is_Program (name) || Safe_Name (name).empty () ||
				(extension != ".w3d" && extension != ".dds" && extension != ".tga" && extension != ".wav" && extension != ".mp3") ||
				names.count (Without_Extension (File_Part (name))) == 0)
			{
				continue;
			}
			taken[index] = true;
			companion.Files.push_back (all[index]);
			if (extension == ".w3d") {
				ok = Read_Entry (file, all[index], data);
				Collect_Names (data, names);
				more = true;
			}
		}
	}
	::fclose (file);
	if (!ok) {
		error = path + ": the .mix file is damaged";
		return false;
	}
	map.Companions.push_back (companion);
	return true;
}

void
Find_Parts (const std::string &map_path, MapContent &map, std::set<std::string> &names, const std::set<std::string> &needed, ReportStruct &report)
{
	std::set<std::string> have;
	for (const MixEntry &entry : map.Files) {
		have.insert (Lower (File_Part (entry.Name)));
	}
	EditorMixPartsClass parts (map_path);
	std::string path;
	std::string label;
	while (parts.Find_Next (needed, have, path, label)) {
		std::string error;
		if (!Read_Companion (path, map, names, error)) {
			report.Notes.push_back ("the map seems to need " + File_Part (path) + " too, but it can't be read: " + error);
			continue;
		}
		for (const MixEntry &entry : map.Companions.back ().Files) {
			have.insert (Lower (File_Part (entry.Name)));
		}
		report.PartsFound.push_back (path);
		report.Notes.push_back ("this map is in more than one file: " + File_Part (path) + " (" + label + ") was found and used as well");
	}
	return ;
}

bool
Copy_Files (const std::string &mix_path, MapContent &map, std::map<std::string, std::string> &files, ReportStruct &report, std::string &error)
{
	FILE *file = ::fopen (mix_path.c_str (), "rb");
	if (file == NULL) {
		error = "could not open " + mix_path;
		return false;
	}
	std::string folder;
	std::vector<const MixEntry *> wanted;
	std::vector<FILE *> sources;
	unsigned __int64 bytes = 0;
	for (const MixEntry &entry : map.Files) {
		std::string extension = Extension (entry.Name);
		if (extension == ".ldd" || extension == ".lsd" || extension == ".ddb" || extension == ".dep") {
			continue;
		}
		if (Is_Program (entry.Name)) {
			report.Notes.push_back (entry.Name + " is a program and was not copied; take it from the .mix yourself if you trust it");
			continue;
		}
		if (Safe_Name (entry.Name).empty ()) {
			report.Missing.push_back ("the file \"" + entry.Name + "\" has a name that is not allowed");
			continue;
		}
		wanted.push_back (&entry);
		sources.push_back (file);
		bytes += entry.Size;
	}
	std::vector<FILE *> opened (1, file);
	for (const CompanionMix &companion : map.Companions) {
		FILE *other = ::fopen (companion.Path.c_str (), "rb");
		if (other == NULL) {
			for (FILE *each : opened) {
				::fclose (each);
			}
			error = "could not open " + companion.Path;
			return false;
		}
		opened.push_back (other);
		for (const MixEntry &entry : companion.Files) {
			wanted.push_back (&entry);
			sources.push_back (other);
			bytes += entry.Size;
		}
		report.Notes.push_back (Number ((double)companion.Files.size ()) + " files came from " + File_Part (companion.Path));
	}
	Bytes data;
	Bytes there;
	for (int number = 1; folder.empty (); number ++) {
		std::string relative = "Imported\\" + map.Name + ((number > 1) ? "_" + Number (number) : std::string ());
		bool same = true;
		for (size_t each = 0; each < wanted.size () && same; each ++) {
			std::string target = Mod_Path (relative + "\\" + Safe_Name (wanted[each]->Name));
			if (File_Exists (target)) {
				same = Read_Entry (sources[each], *wanted[each], data) && Read_Disk (target, there) && Same_File (data, there);
			}
		}
		if (same) {
			folder = relative;
		}
	}
	ULARGE_INTEGER space;
	::CreateDirectory (Mod_Path ("Imported").c_str (), NULL);
	::CreateDirectory (Mod_Path (folder).c_str (), NULL);
	if (::GetDiskFreeSpaceEx (Mod_Path (folder).c_str (), &space, NULL, NULL) && space.QuadPart < bytes + 50 * 1024 * 1024) {
		for (FILE *each : opened) {
			::fclose (each);
		}
		error = "there is not enough space on the disk of the mod: the map needs " + Number ((double)(bytes / (1024 * 1024) + 50)) + " MB";
		return false;
	}
	std::set<std::string> folders;
	folders.insert (folder);
	bool ok = true;
	for (size_t number = 0; number < wanted.size (); number ++) {
		const MixEntry *entry = wanted[number];
		std::string relative = folder + "\\" + Safe_Name (entry->Name);
		for (size_t slash = relative.find ('\\', folder.size () + 1); slash != std::string::npos; slash = relative.find ('\\', slash + 1)) {
			folders.insert (relative.substr (0, slash));
			::CreateDirectory (Mod_Path (relative.substr (0, slash)).c_str (), NULL);
		}
		if (!File_Exists (Mod_Path (relative))) {
			ok = ok && Read_Entry (sources[number], *entry, data) && Write_Disk (Mod_Path (relative), data);
		}
		if (relative.find ('\\', folder.size () + 1) == std::string::npos) {
			files[Lower (entry->Name)] = relative;
		}
		report.FilesCopied ++;
	}
	for (FILE *each : opened) {
		::fclose (each);
	}
	if (!ok) {
		error = "could not write the map's files to " + Mod_Path (folder);
		return false;
	}
	for (const std::string &each : folders) {
		std::string full = Mod_Path (each);
		bool known = false;
		DynamicVectorClass<StringClass> &paths = EditorFileFactoryClass::Get_Search_Path ();
		for (int number = 0; number < paths.Count (); number ++) {
			known = known || (::lstrcmpi (paths[number], full.c_str ()) == 0);
		}
		if (!known) {
			EditorFileFactoryClass::Add_Search_Path (full.c_str ());
		}
	}
	report.Folder = folder;
	return true;
}

void
Load_Level_Data (MapContent &map, const Bytes &heightfield)
{
	Bytes stream;
	for (const Chunk &part : Chunks_Of (map.Lsd, 0, map.Lsd.size ())) {
		if (part.Id == LSD_STATIC_DATA || part.Id == SKY_CHUNK || part.Id == WEATHER_CHUNK || part.Id == MAP_SCREEN_CHUNK) {
			Put_Chunk (stream, part.Id, Bytes (map.Lsd.begin () + part.Begin, map.Lsd.begin () + part.End), part.HasChunks);
		}
	}
	for (const Chunk &level : Chunks_Of (map.Ldd, 0, map.Ldd.size ())) {
		if (level.Id != LDD_LEVEL_DATA) {
			continue;
		}
		for (const Chunk &part : Chunks_Of (map.Ldd, level)) {
			if (part.Id == MAP_SCREEN_CHUNK) {
				Put_Chunk (stream, part.Id, Bytes (map.Ldd.begin () + part.Begin, map.Ldd.begin () + part.End), part.HasChunks);
			} else if (part.Id == LDD_CONVERSATIONS) {
				Bytes own;
				for (const Chunk &entry : Chunks_Of (map.Ldd, part)) {
					if (entry.Id == CONVERSATION_CATEGORY && U32 (map.Ldd, entry.Begin) == ConversationMgrClass::CATEGORY_LEVEL) {
						Put_Chunk (own, entry.Id, Bytes (map.Ldd.begin () + entry.Begin, map.Ldd.begin () + entry.End), entry.HasChunks);
					}
				}
				Put_Chunk (stream, part.Id, own, true);
			}
		}
	}
	stream.insert (stream.end (), heightfield.begin (), heightfield.end ());
	Load_Bytes (stream);

	PathfindClass::Get_Instance ()->Reset_Waypaths ();
	return ;
}

void
Place_Camera (const MapContent &map)
{
	Vector3 low (0, 0, 0);
	Vector3 high (0, 0, 0);
	bool first = true;
	for (int pass = 0; pass < 2; pass ++) {
		for (const ObjectRecord &record : (pass == 0) ? map.Spawners : map.Objs) {
			if (record.HasTransform) {
				Vector3 position = record.Transform.Get_Translation ();
				low = first ? position : low;
				high = first ? position : high;
				low.Update_Min (position);
				high.Update_Max (position);
				first = false;
			}
		}
	}
	if (!first && ::Get_Camera_Mgr () != NULL && ::Get_Camera_Mgr ()->Get_Camera () != NULL) {
		Vector3 middle = (low + high) * 0.5F;
		float size = std::max (30.0F, std::min (150.0F, (high - low).Length () * 0.5F));
		Matrix3D tm (1);
		tm.Look_At (middle + Vector3 (-size, 0, size * 0.7F), middle, 0);
		::Get_Camera_Mgr ()->Get_Camera ()->Set_Transform (tm);
	}
	return ;
}

bool
Has_Script (const std::string &name)
{
	static std::map<std::string, bool> known;
	std::map<std::string, bool>::iterator found = known.find (name);
	if (found == known.end ()) {
		ScriptClass *script = ScriptManager::Create_Script (name.c_str ());
		if (script != NULL) {
			ScriptManager::Request_Destroy_Script (script);
		}
		found = known.insert (std::make_pair (name, script != NULL)).first;
	}
	return found->second;
}

void
Check_Scripts (const MapContent &map, ReportStruct &report)
{
	std::map<std::string, int> unknown;
	for (int pass = 0; pass < 2; pass ++) {
		for (const ObjectRecord &record : (pass == 0) ? map.Objs : map.Spawners) {
			for (const ScriptText &script : record.Scripts) {
				if (!Has_Script (script.Name)) {
					unknown[script.Name] ++;
				}
			}
		}
	}
	if (!unknown.empty ()) {
		std::string names;
		int count = 0;
		for (const std::pair<const std::string, int> &pair : unknown) {
			if (++ count <= 12) {
				names += (names.empty () ? "" : ", ") + pair.first;
			}
		}
		names += (count > 12) ? ", and " + Number (count - 12) + " more" : std::string ();
		report.Notes.push_back (Number (count) + " scripts of this map are not in the Scripts.dll of the editor (" + names +
			"). They are kept in the level, but an export leaves them out until the editor has a Scripts.dll with them");
	}
	return ;
}

void
Write_Report (const ReportStruct &report, const std::string &mix_path, std::string &result, std::string &summary)
{
	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("level", report.Level.c_str ());
	json.String ("files_folder", report.Folder.c_str ());
	json.Integer ("files_copied", report.FilesCopied);
	json.Integer ("presets_added", report.PresetsAdded);
	json.Integer ("presets_made_up", report.PresetsMadeUp);
	json.Begin_Array ("parts_found");
	std::string part_lines;
	for (const std::string &path : report.PartsFound) {
		json.String (NULL, path.c_str ());
		part_lines += "\r\nand from " + path;
	}
	json.End_Array ();
	json.Begin_Object ("objects");
	summary = "Imported from " + mix_path + part_lines + "\r\nLevel: " + report.Level + "\r\n" + Number (report.FilesCopied) + " files in " + report.Folder +
		", " + Number (report.PresetsAdded) + " presets added\r\n\r\nObjects (made / in the map):\r\n";
	for (const std::pair<std::string, ReportStruct::Row> &row : report.Rows) {
		json.Begin_Object (row.first.c_str ());
		json.Integer ("in_map", row.second.InMap);
		json.Integer ("made", row.second.Made);
		json.End_Object ();
		summary += "  " + row.first + ": " + Number (row.second.Made) + " / " + Number (row.second.InMap) + "\r\n";
	}
	json.End_Object ();
	struct { const char *Key; const char *Title; const std::vector<std::string> *List; } parts[] = {
		{ "missing", "Not recovered", &report.Missing },
		{ "approximate", "Close, but check it", &report.Approximate },
		{ "changed_presets", "Presets the map has with other settings than this mod", &report.PresetsChanged },
		{ "notes", "Notes", &report.Notes },
	};
	for (int number = 0; number < 4; number ++) {
		const std::vector<std::string> &list = *parts[number].List;
		json.Integer ((std::string (parts[number].Key) + "_count").c_str (), (int)list.size ());
		json.Begin_Array (parts[number].Key);
		for (size_t each = 0; each < list.size () && each < 100; each ++) {
			json.String (NULL, list[each].c_str ());
		}
		json.End_Array ();
		if (!list.empty ()) {
			summary += std::string ("\r\n") + parts[number].Title + ":\r\n";
			for (const std::string &text : list) {
				summary += "  " + text + "\r\n";
			}
		}
	}
	summary += "\r\nA .mix never holds object names, comments, groups, editor-only objects, manual VIS points or pathfind start points.\r\n";
	json.End_Object ();
	result = json.Get_Text ();
	return ;
}

class PackedMapClass
{
public:
	PackedMapClass (void) : Temporary (false) {}
	~PackedMapClass (void)		{ if (Temporary) ::DeleteFile (Path.c_str ()); }

	bool
	Open (const std::string &map_path, ReportStruct &report, std::string &error)
	{
		Path = map_path;
		if (!EditorMixParts_Is_Loose_Map (map_path)) {
			return true;
		}
		std::vector<std::string> missing;
		Temporary = EditorMixParts_Pack (map_path, Path, missing, error);
		for (const std::string &name : missing) {
			report.Missing.push_back ("the file " + name + " belongs to the map, but the game's download folder doesn't have it any more");
		}
		return Temporary;
	}

	std::string		Path;

private:
	bool				Temporary;
};

bool
List_Parts (const std::string &map_path, std::string &result, std::string &error)
{
	MapContent map;
	ReportStruct report;
	PackedMapClass packed;
	if (!packed.Open (map_path, report, error) || !Read_Map (packed.Path, map, error)) {
		return false;
	}
	std::set<std::string> names;
	std::set<std::string> needed;
	Collect_Map_Names (packed.Path, map, names, needed);
	Find_Parts (map_path, map, names, needed, report);
	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("map", map.Name.c_str ());
	json.Integer ("map_files", (int)map.Files.size ());
	json.Begin_Array ("parts_found");
	for (const CompanionMix &companion : map.Companions) {
		json.Begin_Object ();
		json.String ("path", companion.Path.c_str ());
		json.Integer ("files_used", (int)companion.Files.size ());
		json.End_Object ();
	}
	json.End_Array ();
	json.Begin_Array ("notes");
	for (const std::string &note : report.Notes) {
		json.String (NULL, note.c_str ());
	}
	for (const std::string &note : report.Missing) {
		json.String (NULL, note.c_str ());
	}
	json.End_Array ();
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}

}


bool
EditorMixImport_List (const std::string &path, std::vector<std::string> &names)
{
	std::vector<MixEntry> files;
	std::string error;
	FILE *file = ::fopen (path.c_str (), "rb");
	bool ok = false;
	if (file != NULL) {
		ok = Read_Mix_Index (file, files, error);
		::fclose (file);
	}
	for (const MixEntry &entry : files) {
		names.push_back (entry.Name);
	}
	return ok;
}


bool
EditorMixImport_Is_Map (const std::string &path)
{
	std::vector<MixEntry> files;
	std::string error;
	FILE *file = ::fopen (path.c_str (), "rb");
	bool found = false;
	if (file != NULL) {
		if (Read_Mix_Index (file, files, error)) {
			for (const MixEntry &entry : files) {
				found = found || Extension (entry.Name) == ".ldd";
			}
		}
		::fclose (file);
	}
	return found || EditorMixParts_Is_Loose_Map (path);
}


bool
EditorMixImport_Import (const std::string &map_path, const std::vector<std::string> &companions, const std::string &level_name, bool replace_presets, bool search,
	std::string &result, std::string &summary, std::string &error)
{
	CLevelEditDoc *doc = ::Get_Current_Document ();
	if (doc == NULL || ::Get_File_Mgr () == NULL) {
		error = "the editor has no mod package open";
		return false;
	}

	MapContent map;
	ReportStruct report;
	PackedMapClass packed;
	if (!packed.Open (map_path, report, error)) {
		return false;
	}
	const std::string &mix_path = packed.Path;
	if (!Read_Map (mix_path, map, error)) {
		return false;
	}
	std::string name = level_name.empty () ? map.Name : level_name;
	if (Safe_Name (name) != name || name.find ('\\') != std::string::npos) {
		error = "that is not a good level name: " + name;
		return false;
	}
	std::string level = Mod_Path (std::string (LEVELS_ASSET_DIR) + "\\" + name + ".lvl");
	if (File_Exists (level)) {
		error = "this mod already has a level " + name + ". Nothing was imported; give the new one another name with level=<name>";
		return false;
	}
	if (!companions.empty () || search) {
		std::set<std::string> names;
		std::set<std::string> needed;
		Collect_Map_Names (mix_path, map, names, needed);
		for (const std::string &path : companions) {
			if (!Read_Companion (path, map, names, error)) {
				return false;
			}
		}
		if (companions.empty ()) {
			Find_Parts (map_path, map, names, needed, report);
		}
	}
	std::map<std::string, std::string> files;
	if (!Copy_Files (mix_path, map, files, report, error)) {
		return false;
	}

	if (!doc->OnNewDocument ()) {
		error = "could not start a new level";
		return false;
	}
	doc->SetPathName (level.c_str (), FALSE);
	::Get_Main_View ()->Allow_Repaint (false);

	std::map<uint32, uint32> new_ids;
	if (!map.Objects.empty ()) {
		Import_Presets (map.Objects, false, replace_presets, files, new_ids, report);
	}
	if (!map.Ddb.empty ()) {
		Import_Presets (map.Ddb, true, replace_presets, files, new_ids, report);
	}
	for (ObjectRecord &record : map.Objs) {
		std::map<uint32, std::string>::iterator unknown = report.UnknownPresets.find (record.Definition);
		if (unknown != report.UnknownPresets.end ()) {
			record.Model = unknown->second;
			record.Definition = 0;
		}
	}
	if (!new_ids.empty ()) {
		RecordList *lists[] = { &map.Statics, &map.Objs, &map.Spawners };
		for (RecordList *list : lists) {
			for (ObjectRecord &record : *list) {
				std::map<uint32, uint32>::iterator moved = new_ids.find (record.Definition);
				record.Definition = (moved != new_ids.end ()) ? moved->second : record.Definition;
			}
		}
		report.Notes.push_back (Number ((double)new_ids.size ()) + " presets of the map had the number of another preset in this mod and got a new one");
	}
	if (!report.PresetsChanged.empty ()) {
		report.Notes.push_back (replace_presets ?
			"changed presets were replaced by the map's; File > Save Presets writes them to the mod" :
			"changed presets were left as this mod has them; to use the map's, import it into a new mod package with replace-presets");
	}

	Bytes heightfield;
	bool has_heightfield = Build_Heightfield (map, files, heightfield, report);
	Load_Level_Data (map, heightfield);
	{
		ImporterClass importer (map, files, report);
		importer.Load_Lights ();
		importer.Import_Terrains ();
		importer.Import_Tiles ();
		importer.Import_Objects ();
		importer.Import_Spawners ();
		importer.Import_Lights ();
		importer.Import_Sounds ();
		importer.Import_Waypaths ();
		importer.Import_Covers ();
		importer.Import_Loose ();
		importer.Finish_Ids ();
	}
	if (map.Leftovers > 0) {
		report.Notes.push_back (Number (map.Leftovers) + " objects without an ID at the origin were left out: they are copies the editor made to show its spawners");
	}
	if (report.ModelsMissing && companions.empty ()) {
		report.Notes.push_back ("some models are not in the files of this map. If it came with another .mix that several maps share, delete this level and "
			"import the map again with both files: choose both under File > Import Map, or add with=<other.mix>");
	}
	if (has_heightfield) {
		report.Approximate.push_back ("the heightfield has its heights, holes and textures back; texture weights are shares, so painting over them "
			"can feel different from the original");
	}
	CombatManager::Set_Start_Script (map.StartScript.c_str ());
	CombatManager::Set_Respawn_Script (map.RespawnScript.c_str ());
	Check_Scripts (map, report);
	::Get_File_Mgr ()->Get_Include_File_List ().Delete_All ();
	if (report.FilesCopied > 0) {
		::Get_File_Mgr ()->Get_Include_File_List ().Add ((report.Folder + "\\*.*").c_str ());
	}
	Place_Camera (map);

	std::string levels = Mod_Path (LEVELS_ASSET_DIR);
	::CreateDirectory (levels.c_str (), NULL);
	bool saved = (doc->OnSaveDocument (level.c_str ()) != FALSE);
	::Get_Main_View ()->Allow_Repaint (true);
	if (!saved) {
		error = "the level was made but could not be saved to " + level;
		return false;
	}
	if (!doc->OnOpenDocument (level.c_str ())) {
		error = std::string ("the level was made and saved, but it can't be opened again. ") + EditorLevelFileClass::Get_Last_Error ();
		return false;
	}
	doc->SetPathName (level.c_str (), FALSE);
	EditorLevelFileClass::Show_Title ();
	report.Level = level;
	Write_Report (report, map_path, result, summary);
	Write_Disk (level.substr (0, level.size () - 4) + ".import.txt", Bytes (summary.begin (), summary.end ()));
	return true;
}


bool
EditorMixImport_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = !tokens.empty () && Lower (tokens[0]) == "import-mix";
	if (!handled) {
		return false;
	}
	std::string path;
	std::string level;
	std::vector<std::string> companions;
	bool replace = false;
	bool search = true;
	bool only_parts = false;
	bool good = true;
	for (size_t number = 1; number < tokens.size (); number ++) {
		if (Lower (tokens[number]) == "replace-presets") {
			replace = true;
		} else if (Lower (tokens[number]) == "with=none") {
			search = false;
		} else if (Lower (tokens[number]) == "parts" && !path.empty ()) {
			only_parts = true;
		} else if (Lower (tokens[number]).compare (0, 6, "level=") == 0) {
			level = tokens[number].substr (6);
		} else if (Lower (tokens[number]).compare (0, 5, "with=") == 0) {
			companions.push_back (tokens[number].substr (5));
		} else if (path.empty ()) {
			path = tokens[number];
		} else {
			good = false;
		}
	}
	if (path.empty () || !good) {
		error = "usage: import-mix <map.mix> [with=<other.mix>|with=none] [level=<name>] [replace-presets], or import-mix <map.mix> parts";
		return false;
	}
	char full[MAX_PATH];
	char *file_part = NULL;
	if (::GetFullPathName (path.c_str (), sizeof (full), full, &file_part) > 0) {
		path = full;
	}
	if (only_parts) {
		return List_Parts (path, result, error);
	}
	std::string summary;
	return EditorMixImport_Import (path, companions, level, replace, search, result, summary, error);
}
