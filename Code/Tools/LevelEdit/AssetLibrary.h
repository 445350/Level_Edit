// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __ASSET_LIBRARY_H
#define __ASSET_LIBRARY_H

#include <string>
#include <vector>
#include "AssistantJson.h"


namespace AssetLibrary
{
	extern const char * const	DEFAULT_ADDRESS;
	extern const char * const	OFF_TEXT;

	struct SettingsStruct
	{
		bool			Enabled;
		std::string	Address;
	};

	void			Load_Settings (SettingsStruct &settings);

	bool			Change_Settings (bool enabled, const std::string &address, std::string &error);

	bool			Normalise_Address (const std::string &typed, std::string &address, std::string &error);

	bool			Is_Connected (const std::string &address);
	bool			Forget_Key (const std::string &address);

	bool			Disconnect (std::string &note, std::string &error, const volatile long *stop = NULL);

	bool			Status (AJson &result, std::string &error, const volatile long *stop = NULL);
	bool			Find_Presets (const std::string &query, const AJson *class_id, int page, bool stock, AJson &result, std::string &error,
						const volatile long *stop = NULL);

	bool			Find_Packages (const std::string &query, const std::string &type, int page, AJson &result, std::string &error,
						const volatile long *stop = NULL);

	bool			Find_Files (const std::string &name, const std::string &sha256, const std::string &kind, bool textures_only, int page,
						AJson &result, std::string &error, const volatile long *stop = NULL);

	bool			Check_Files (const std::vector<std::string> &paths, AJson &result, std::string &error, const volatile long *stop = NULL);

	bool			Note_Install (const struct PlanStruct &plan, const std::string &mod_folder);
	int			Installed_Version (const std::string &mod_folder, const std::string &id);
	struct InstalledStruct
	{
		std::string	Id;
		std::string	Name;
		int			Version;
	};
	bool			Installed_Packages (const std::string &mod_folder, std::vector<InstalledStruct> &list, std::string &error);
	bool			Updates (const std::string &mod_folder, AJson &result, std::string &error, const volatile long *stop = NULL);

	bool			My_Uploads (AJson &result, std::string &error, const volatile long *stop = NULL);
	bool			Resolve (const std::vector<std::string> &files, const std::vector<std::string> &presets, AJson &result,
						std::string &error, const volatile long *stop = NULL);
	bool			Package (const std::string &id, AJson &result, std::string &error, const volatile long *stop = NULL);

	struct ConnectStruct
	{
		ConnectStruct (void) : Interval (5) {}

		std::string	State;
		std::string	UserCode;
		std::string	Url;
		int			Interval;
	};
	bool			Connect_Step (bool start_again, ConnectStruct &connect, std::string &error, const volatile long *stop = NULL);

	struct PlanStruct
	{
		PlanStruct (void) : Version (0), Bytes (0), IsPresetPackage (false) {}

		std::string	Address;
		std::string	Id;
		int			Version;
		std::string	Name;
		std::string	Author;
		std::string	Rights;
		std::string	Licence;
		double		Bytes;
		std::string	Sha256;
		bool			IsPresetPackage;
		std::vector<std::string>	Missing;

		std::string	Question (void) const;
	};
	bool			Plan (const std::string &id, int version, PlanStruct &plan, std::string &error, const volatile long *stop = NULL);
	bool			Plan_Older (const PlanStruct &now, int version, PlanStruct &plan, std::string &error, const volatile long *stop = NULL);

	struct FetchStruct
	{
		FetchStruct (void) : LeftOut (0) {}

		std::string	Folder;
		std::vector<std::string>	Files;
		int			LeftOut;
	};
	bool			Fetch (const PlanStruct &plan, FetchStruct &fetch, std::string &error, const volatile long *stop = NULL);

	void			Throw_Away (FetchStruct &fetch);

	std::string	Hash_Of_File (const std::string &path);
	std::string	Hash_Of (const void *data, size_t size);

	bool			Unpack (const std::string &zip_path, FetchStruct &fetch, std::string &error, const volatile long *stop = NULL);

	bool			Pick_Files (const FetchStruct &fetch, const std::vector<std::string> &names, std::vector<std::string> &paths,
						std::string &error);

	std::string	Ascii_Json (const AJson &value);

	std::string	Clean (const std::string &text, size_t longest = 200);

	long			Request_Count (void);
}


#endif
