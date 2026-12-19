// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#ifndef PROCMAP_H
#define PROCMAP_H

#include <cstdint>
#include <string>
#include <vector>

namespace ProcMap
{

enum class Direction
{
	North,
	East,
	South,
	West
};

enum class SlotKind
{
	Spawn,
	Building,
	PathfindStart
};

enum class Faction
{
	Neutral,
	GDI,
	Nod
};

struct SocketDefinition
{
	Direction DirectionValue;
	std::string Type;
};

struct SlotDefinition
{
	std::string Name;
	SlotKind Kind;
	int LocalXMillimetres;
	int LocalYMillimetres;
	int ClearanceRadiusMillimetres;
};

struct ModuleDefinition
{
	std::string Id;
	std::string Kind;
	int FootprintWidth;
	int FootprintHeight;
	std::vector<int> AllowedRotations;
	std::vector<SocketDefinition> Sockets;
	std::vector<SlotDefinition> Slots;
	std::vector<std::string> Dependencies;
	bool HasFloorSupport;
	int HeadroomMillimetres;
};

struct ModulePack
{
	int FormatVersion;
	int GeneratorVersion;
	int GridMetres;
	int HalfWidth;
	int HalfHeight;
	int SearchBudget;
	std::string SourcePath;
	std::string Sha256;
	std::vector<ModuleDefinition> Modules;
};

struct ModuleInstance
{
	std::string ModuleId;
	int GridX;
	int GridY;
	int RotationDegrees;
	bool Mirrored;
	int StableIndex;
};

struct GameplaySlot
{
	std::string Name;
	SlotKind Kind;
	Faction Team;
	int WorldXMillimetres;
	int WorldYMillimetres;
	int ClearanceRadiusMillimetres;
	std::uint32_t ObjectId;
	int ModuleStableIndex;
};

struct LayoutResult
{
	std::uint64_t Seed;
	int GeneratorVersion;
	int SearchAttempts;
	int Backtracks;
	std::string ModulePackSha256;
	std::string CanonicalText;
	std::string LayoutSha256;
	std::string MapIdentity;
	std::vector<ModuleInstance> Instances;
	std::vector<GameplaySlot> Slots;
};

struct ValidationResult
{
	bool IsValid;
	std::vector<std::string> Errors;
};

bool Load_Module_Pack(const std::string &filename, ModulePack &pack, std::string &error);
bool Generate_Layout(const ModulePack &pack, std::uint64_t seed, LayoutResult &layout, std::string &error);
ValidationResult Validate_Layout(const ModulePack &pack, const LayoutResult &layout);
std::string Build_Canonical_Text(const ModulePack &pack, const LayoutResult &layout);
std::string Build_Ascii_Map(const ModulePack &pack, const LayoutResult &layout);
std::string Sha256_Text(const std::string &text);
std::string Slot_Kind_Name(SlotKind kind);
std::string Faction_Name(Faction faction);

}

#endif
