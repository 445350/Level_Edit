// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_PRESET_PACKAGE_H
#define __EDITOR_PRESET_PACKAGE_H

#include <map>
#include <set>
#include <string>
#include <vector>
#include "bittype.h"
#include "utils.h"
#include "AssistantJson.h"

class PresetClass;
class DefinitionClass;

struct PackagePreset
{
	uint32				Id;
	uint32				ClassId;
	std::string			Name;
	std::string			Parent;
	std::string			Comments;
	bool					AskedFor;
	STRING_LIST			Dependencies;
	DefinitionClass *	Definition;
	PresetClass *		Existing;

	PackagePreset (void) : Id (0), ClassId (0), AskedFor (false), Definition (NULL), Existing (NULL) {}
};

struct LoadedDefinitions
{
	std::vector<DefinitionClass *>	List;

	LoadedDefinitions (void) {}
	~LoadedDefinitions (void);

	DefinitionClass *	Find (uint32 id) const;
	void					Keep (DefinitionClass *definition);

private:
	LoadedDefinitions (const LoadedDefinitions &);
	LoadedDefinitions &operator= (const LoadedDefinitions &);
};

struct PresetPackageClass
{
	std::string						Folder;
	AJson								Manifest;
	std::vector<PackagePreset>	Presets;
	std::vector<std::string>	Files;
	LoadedDefinitions				Definitions;
};

bool					PresetPackage_Read (const std::string &given, PresetPackageClass &package, std::string &error);
bool					PresetPackage_Load_Definitions (const std::string &path, LoadedDefinitions &definitions, std::string &error);
bool					PresetPackage_Save_Definitions (const std::string &path, const std::vector<DefinitionClass *> &definitions, std::string &error);

DefinitionClass *	PresetPackage_Physics (const PresetPackageClass &package, const PackagePreset &preset);
DefinitionClass *	Preset_Physics (DefinitionClass *definition);

void					PresetPackage_Remap (DefinitionClass *definition, const std::map<int, int> &ids, const std::map<int, int> &strings,
							std::set<int> &unknown);

bool					PresetPackage_Safe_Path (const std::string &given, std::string &path, std::string &error);
bool					PresetPackage_Check_Model (const std::string &path, std::string &error);

struct ModelNeedsStruct
{
	std::set<std::string>	Files;
	std::set<std::string>	BumpTextures;
};

bool					PresetPackage_Read_Model (const std::vector<unsigned char> &data, ModelNeedsStruct &needs);

class PackageFinderClass
{
public:
	PackageFinderClass (void);
	~PackageFinderClass (void);

	std::vector<std::string>	In_Mod (const std::string &name);
	bool								In_Game (const std::string &name, const std::string &same_as, bool &same);

private:
	struct DataStruct;
	DataStruct *					Data;

	PackageFinderClass (const PackageFinderClass &);
	PackageFinderClass &operator= (const PackageFinderClass &);
};

#endif
