// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __LIBRARY_UPDATE_H
#define __LIBRARY_UPDATE_H

#include <string>
#include <vector>
#include "AssistantJson.h"


namespace LibraryUpdate
{
	extern const char * const	RECORD_FILE;

	enum KIND { KIND_PRESET = 0, KIND_FILE, KIND_TEXT };

	struct RecordItemStruct
	{
		RecordItemStruct (void) : Kind (KIND_PRESET), Id (0), PackageId (0), ClassId (0), Gone (false) {}

		KIND								Kind;
		std::string						Name;
		unsigned							Id;
		unsigned							PackageId;
		unsigned							ClassId;
		std::vector<std::string>	Hashes;
		bool								Gone;

		bool			Knows (const std::string &hash) const;
		void			Installed (const std::string &hash);
	};

	struct PackageStruct
	{
		PackageStruct (void) : Version (0), IsPresetPackage (true), Whole (true), Installed (0) {}

		std::string		Library;
		std::string		Id;
		int				Version;
		std::string		Name;
		std::string		Sha256;
		bool				IsPresetPackage;
		bool				Whole;
		double			Installed;
		std::vector<RecordItemStruct>	Items;

		RecordItemStruct *	Find (KIND kind, const std::string &name);
	};

	bool					Load_Record (const std::string &mod_folder, std::vector<PackageStruct> &packages, std::string &error);
	bool					Save_Record (const std::string &mod_folder, const std::vector<PackageStruct> &packages, std::string &error);
	PackageStruct *	Find_Package (std::vector<PackageStruct> &packages, const std::string &library, const std::string &id);

	AJson					Package_Json (const PackageStruct &package);
	bool					Package_From_Json (const AJson &json, PackageStruct &package);

	enum STATE
	{
		STATE_UNCHANGED = 0,
		STATE_ADD,
		STATE_UPDATE,
		STATE_CHANGED,
		STATE_MAYBE_CHANGED,
		STATE_CLASH,
		STATE_REMOVED,
		STATE_GONE,
		STATE_BLOCKED
	};

	STATE					Decide (const RecordItemStruct *recorded, const std::string &here, const std::string &fresh);

	struct ItemStruct
	{
		ItemStruct (void) : Kind (KIND_PRESET), State (STATE_UNCHANGED), CanTake (true), Take (false), Id (0) {}

		std::string		Key;
		KIND				Kind;
		std::string		Name;
		STATE				State;
		std::string		Note;
		bool				CanTake;
		bool				Take;
		unsigned			Id;
		std::string		Here;

		bool				Is_Question (void) const;
		bool				Is_Written (void) const;
	};

	const char *		State_Name (STATE state);
	const char *		Kind_Name (KIND kind);
	std::string			What_Happens (const ItemStruct &item);

	struct UpdateStruct
	{
		UpdateStruct (void) : From (0), To (0), Bytes (0) {}

		std::string		Code;
		std::string		Library;
		std::string		Id;
		std::string		Name;
		std::string		Author;
		std::string		Rights;
		std::string		Licence;
		int				From;
		int				To;
		double			Bytes;
		std::vector<ItemStruct>		Items;
		std::vector<std::string>	Notes;

		bool				Has_State (STATE state) const;
		bool				Is_Nothing (void) const;
		std::string		Summary (void) const;
		std::string		Question (void) const;
		AJson				To_Json (void) const;
	};

	bool					Answer (UpdateStruct &update, const std::vector<std::string> &take, const std::vector<std::string> &keep,
								bool rest_keep, std::string &error);

	std::string			Changed_Since (const UpdateStruct &then, const UpdateStruct &now);
}


#endif
