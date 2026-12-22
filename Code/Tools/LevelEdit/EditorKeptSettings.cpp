// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorkeptsettings.h"
#include "weaponmanager.h"
#include "explosion.h"
#include "vehicle.h"
#include "soldier.h"
#include "simplegameobj.h"
#include "powerup.h"
#include "c4.h"
#include "beacongameobj.h"
#include "purchasesettings.h"
#include "teampurchasesettings.h"
#include "definitionfactory.h"
#include "definitionfactorymgr.h"
#include "persistfactory.h"
#include "saveload.h"
#include "combatchunkid.h"
#include "chunkio.h"
#include "ramfile.h"
#include <vector>
#include <set>

namespace
{

const uint32	SUBCHUNK_FLAG				= 0x80000000;
const uint32	WEAPON_EXTENSION			= 1205091656;
const uint32	WEAPON_GLOBAL_FIRE_SOUND	= 48;
const int		FIRST_TEMP_PRESET			= 1000000000;

typedef std::vector<unsigned char>	Bytes;

typedef std::vector<uint32>			Path;

struct KeptSetting
{
	Path		Place;
	uint32	Id;
	Bytes		Value;
};

class KeptSettingsClass
{
public:
	virtual ~KeptSettingsClass (void) {}

	std::vector<KeptSetting>	List;
};

struct SettingRange
{
	uint32	Id;
	size_t	Begin;
	size_t	End;
};

struct Leaf
{
	int								Times;
	bool								IsSettings;
	std::vector<SettingRange>	Settings;
};
typedef std::map<Path, Leaf>		LeafMap;

uint32
Value_At (const Bytes &data, size_t offset)
{
	return data[offset] | (data[offset + 1] << 8) | (data[offset + 2] << 16) | ((uint32)data[offset + 3] << 24);
}

void
Put_Value (Bytes &data, uint32 value)
{
	data.insert (data.end (), (unsigned char *)&value, (unsigned char *)&value + 4);
	return ;
}

void
Read_Chunks (ChunkLoadClass &cload, Bytes &data)
{
	while (cload.Open_Chunk ()) {
		Bytes inner;
		bool has_chunks = (cload.Contains_Chunks () != 0);
		if (has_chunks) {
			Read_Chunks (cload, inner);
		} else if (cload.Cur_Chunk_Length () > 0) {
			inner.resize (cload.Cur_Chunk_Length ());
			cload.Read (&inner[0], (uint32)inner.size ());
		}
		Put_Value (data, cload.Cur_Chunk_ID ());
		Put_Value (data, (uint32)inner.size () | (has_chunks ? SUBCHUNK_FLAG : 0));
		data.insert (data.end (), inner.begin (), inner.end ());
		cload.Close_Chunk ();
	}
	return ;
}

void
Write_Chunks (const Bytes &data, size_t offset, size_t end, ChunkSaveClass &csave)
{
	while (offset + 8 <= end) {
		uint32 size = Value_At (data, offset + 4);
		size_t inner_end = offset + 8 + (size & ~SUBCHUNK_FLAG);
		csave.Begin_Chunk (Value_At (data, offset));
		if ((size & SUBCHUNK_FLAG) != 0) {
			Write_Chunks (data, offset + 8, inner_end, csave);
		} else if (inner_end > offset + 8) {
			csave.Write (&data[offset + 8], (uint32)(inner_end - offset - 8));
		}
		csave.End_Chunk ();
		offset = inner_end;
	}
	return ;
}

void
Find_Leaves (const Bytes &data, size_t offset, size_t end, Path &path, LeafMap &leaves)
{
	while (offset + 8 <= end) {
		uint32 size = Value_At (data, offset + 4);
		size_t begin = offset + 8;
		size_t inner_end = begin + (size & ~SUBCHUNK_FLAG);
		if (inner_end > end) {
			break;
		}
		path.push_back (Value_At (data, offset));
		if ((size & SUBCHUNK_FLAG) != 0) {
			Find_Leaves (data, begin, inner_end, path, leaves);
		} else {
			std::pair<LeafMap::iterator, bool> added = leaves.insert (std::make_pair (path, Leaf ()));
			Leaf &leaf = added.first->second;
			leaf.Times = added.second ? 1 : leaf.Times + 1;
			leaf.Settings.clear ();
			size_t place = begin;
			while (place + 2 <= inner_end && place + 2 + data[place + 1] <= inner_end) {
				SettingRange range = { data[place], place + 2, place + 2 + (size_t)data[place + 1] };
				leaf.Settings.push_back (range);
				place = range.End;
			}
			leaf.IsSettings = (place == inner_end);
		}
		path.pop_back ();
		offset = inner_end;
	}
	return ;
}

LeafMap
Leaves_Of (const Bytes &data)
{
	LeafMap leaves;
	Path path;
	Find_Leaves (data, 0, data.size (), path, leaves);
	return leaves;
}

uint32
Highest_Id (const LeafMap &leaves, const Path &path)
{
	uint32 highest = 0;
	LeafMap::const_iterator found = leaves.find (path);
	for (size_t index = 0; found != leaves.end () && index < found->second.Settings.size (); index ++) {
		highest = max (highest, found->second.Settings[index].Id);
	}
	return highest;
}

bool
Is_Candidate (const Path &path, const Leaf &leaf, const LeafMap &saved)
{
	LeafMap::const_iterator known = saved.find (path);
	if (!leaf.IsSettings || leaf.Times != 1 || leaf.Settings.empty ()) {
		return false;
	} else if (known == saved.end ()) {
		return path.size () == 1 && path[0] == WEAPON_EXTENSION;
	}
	return known->second.IsSettings && known->second.Times == 1 && !known->second.Settings.empty ();
}

void
Add_Kept (Bytes &data, const std::vector<KeptSetting> &list)
{
	LeafMap leaves = Leaves_Of (data);
	std::map<Path, Bytes> extra;
	for (size_t index = 0; index < list.size (); index ++) {
		const KeptSetting &setting = list[index];
		LeafMap::const_iterator found = leaves.find (setting.Place);
		bool there = false;
		for (size_t each = 0; found != leaves.end () && each < found->second.Settings.size (); each ++) {
			there = there || (found->second.Settings[each].Id == setting.Id);
		}
		if (!there) {
			Bytes &bytes = extra[setting.Place];
			bytes.push_back ((unsigned char)setting.Id);
			bytes.push_back ((unsigned char)setting.Value.size ());
			bytes.insert (bytes.end (), setting.Value.begin (), setting.Value.end ());
		}
	}

	for (std::map<Path, Bytes>::const_iterator each = extra.begin (); each != extra.end (); ++ each) {
		const Path &path = each->first;
		const Bytes &bytes = each->second;
		std::vector<size_t> headers;
		size_t offset = 0;
		size_t end = data.size ();
		for (size_t depth = 0; depth < path.size (); depth ++) {
			while (offset + 8 <= end && Value_At (data, offset) != path[depth]) {
				offset += 8 + (Value_At (data, offset + 4) & ~SUBCHUNK_FLAG);
			}
			if (offset + 8 > end) {
				break;
			}
			headers.push_back (offset);
			end = offset + 8 + (Value_At (data, offset + 4) & ~SUBCHUNK_FLAG);
			offset += 8;
		}
		if (headers.size () == path.size ()) {
			data.insert (data.begin () + end, bytes.begin (), bytes.end ());
			for (size_t depth = 0; depth < headers.size (); depth ++) {
				uint32 size = Value_At (data, headers[depth] + 4) + (uint32)bytes.size ();
				::memcpy (&data[headers[depth] + 4], &size, 4);
			}
		} else if (path.size () == 1) {
			Put_Value (data, path[0]);
			Put_Value (data, (uint32)bytes.size ());
			data.insert (data.end (), bytes.begin (), bytes.end ());
		}
	}
	return ;
}

template <class BASE>
class KeepingDefinitionClass : public BASE, public KeptSettingsClass
{
public:
	virtual bool
	Load (ChunkLoadClass &cload)
	{
		Bytes data;
		Read_Chunks (cload, data);
		List.clear ();
		if (data.empty ()) {
			return true;
		}
		RAMFileClass file (&data[0], (int)data.size ());
		file.Open (FileClass::READ);
		bool result = false;
		{
			ChunkLoadClass load (&file);
			result = BASE::Load (load);
		}
		file.Close ();

		static LeafMap _Usual;
		if (_Usual.empty ()) {
			BASE *usual = new BASE;
			Bytes saved;
			Saved_By_Base (*usual, saved);
			_Usual = Leaves_Of (saved);
		}
		LeafMap leaves = Leaves_Of (data);
		bool look = false;
		for (LeafMap::const_iterator each = leaves.begin (); each != leaves.end () && !look; ++ each) {
			look = Is_Candidate (each->first, each->second, _Usual) && Highest_Id (leaves, each->first) > Highest_Id (_Usual, each->first);
		}
		if (look) {
			Bytes saved;
			Saved_By_Base (*this, saved);
			LeafMap known = Leaves_Of (saved);
			for (LeafMap::const_iterator each = leaves.begin (); each != leaves.end (); ++ each) {
				if (!Is_Candidate (each->first, each->second, known)) {
					continue;
				}
				uint32 highest = max (Highest_Id (known, each->first), Highest_Id (_Usual, each->first));
				for (size_t index = 0; index < each->second.Settings.size (); index ++) {
					const SettingRange &range = each->second.Settings[index];
					if (range.Id > highest) {
						KeptSetting setting;
						setting.Place = each->first;
						setting.Id = range.Id;
						setting.Value.assign (data.begin () + range.Begin, data.begin () + range.End);
						List.push_back (setting);
					}
				}
			}
		}
		return result;
	}

	virtual bool
	Save (ChunkSaveClass &csave)
	{
		if (List.empty ()) {
			return BASE::Save (csave);
		}
		Bytes data;
		bool result = Saved_By_Base (*this, data);
		Add_Kept (data, List);
		Write_Chunks (data, 0, data.size (), csave);
		return result;
	}

private:
	static bool
	Saved_By_Base (BASE &definition, Bytes &data)
	{
		static Bytes _Buffer (1024 * 1024);
		RAMFileClass file (&_Buffer[0], (int)_Buffer.size ());
		file.Open (FileClass::WRITE);
		bool result = false;
		{
			ChunkSaveClass csave (&file);
			csave.Begin_Chunk (1);
			result = definition.BASE::Save (csave);
			csave.End_Chunk ();
		}
		file.Close ();
		size_t size = Value_At (_Buffer, 4) & ~SUBCHUNK_FLAG;
		data.assign (_Buffer.begin () + 8, _Buffer.begin () + 8 + min (size, _Buffer.size () - 8));
		return result;
	}
};

template <class T>
class KeepingFactoryClass : public DefinitionFactoryClass
{
public:
	KeepingFactoryClass (DefinitionFactoryClass *original) : Original (original)
	{
		DefinitionFactoryMgrClass::Unregister_Factory (Original);
	}

	virtual ~KeepingFactoryClass (void)
	{
		DefinitionFactoryMgrClass::Register_Factory (Original);
	}

	virtual DefinitionClass *	Create (void) const			{ return new T; }
	virtual const char *			Get_Name (void) const		{ return Original->Get_Name (); }
	virtual uint32					Get_Class_ID (void) const	{ return Original->Get_Class_ID (); }
	virtual bool					Is_Displayed (void) const	{ return Original->Is_Displayed (); }

private:
	DefinitionFactoryClass *	Original;
};

KeptSettingsClass *
Kept_Of (const DefinitionClass *definition)
{
	return dynamic_cast<KeptSettingsClass *> ((DefinitionClass *)definition);
}

template <class BASE, uint32 CHUNK_ID, uint32 CLASS_ID>
void
Install (void)
{
	static SimplePersistFactoryClass<KeepingDefinitionClass<BASE>, CHUNK_ID>	_Loader;
	static KeepingFactoryClass<KeepingDefinitionClass<BASE> >						_Factory (DefinitionFactoryMgrClass::Find_Factory (CLASS_ID));
	return ;
}

}


void
EditorKeptSettings_Install (void)
{
	Install<WeaponDefinitionClass, CHUNKID_WEAPON_DEF, CLASSID_DEF_WEAPON> ();
	Install<AmmoDefinitionClass, CHUNKID_AMMO_DEF, CLASSID_DEF_AMMO> ();
	Install<ExplosionDefinitionClass, CHUNKID_EXPLOSION_DEF, CLASSID_DEF_EXPLOSION> ();
	Install<VehicleGameObjDef, CHUNKID_GAME_OBJECT_DEF_VEHICLE, CLASSID_GAME_OBJECT_DEF_VEHICLE> ();
	Install<SoldierGameObjDef, CHUNKID_GAME_OBJECT_DEF_SOLDIER, CLASSID_GAME_OBJECT_DEF_SOLDIER> ();
	Install<SimpleGameObjDef, CHUNKID_GAME_OBJECT_DEF_SIMPLE, CLASSID_GAME_OBJECT_DEF_SIMPLE> ();
	Install<PowerUpGameObjDef, CHUNKID_GAME_OBJECT_DEF_POWERUP, CLASSID_GAME_OBJECT_DEF_POWERUP> ();
	Install<C4GameObjDef, CHUNKID_GAME_OBJECT_DEF_C4, CLASSID_GAME_OBJECT_DEF_C4> ();
	Install<BeaconGameObjDef, CHUNKID_GAME_OBJECT_DEF_BEACON, CLASSID_GAME_OBJECT_DEF_BEACON> ();
	Install<PurchaseSettingsDefClass, CHUNKID_GLOBAL_SETTINGS_DEF_PURCHASE, CLASSID_GLOBAL_SETTINGS_DEF_PURCHASE> ();
	Install<TeamPurchaseSettingsDefClass, CHUNKID_GLOBAL_SETTINGS_DEF_TEAM_PURCHASE, CLASSID_GLOBAL_SETTINGS_DEF_TEAM_PURCHASE> ();
	return ;
}


void
EditorKeptSettings_Copy (const DefinitionClass *source, DefinitionClass *target)
{
	KeptSettingsClass *from = Kept_Of (source);
	KeptSettingsClass *to = Kept_Of (target);
	if (from != NULL && to != NULL && from != to && source->Get_Class_ID () == target->Get_Class_ID ()) {
		to->List = from->List;
	}
	return ;
}


void
EditorKeptSettings_Remap (DefinitionClass *definition, const std::map<int, int> &ids)
{
	KeptSettingsClass *kept = Kept_Of (definition);
	for (size_t index = 0; kept != NULL && index < kept->List.size (); index ++) {
		KeptSetting &setting = kept->List[index];
		if (setting.Value.size () == 4) {
			int value = (int)Value_At (setting.Value, 0);
			bool is_preset = value >= FIRST_TEMP_PRESET ||
				(setting.Place.back () == WEAPON_EXTENSION && setting.Id == WEAPON_GLOBAL_FIRE_SOUND);
			std::map<int, int>::const_iterator found = ids.find (value);
			if (is_preset && found != ids.end ()) {
				::memcpy (&setting.Value[0], &found->second, 4);
			}
		}
	}
	return ;
}
