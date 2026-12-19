// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#include "ProcMap.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace ProcMap
{
namespace
{

class Pcg32
{
public:
	explicit Pcg32(std::uint64_t seed)
		: State(0), Increment(0xda3e39cb94b95bdbULL)
	{
		Next();
		State += seed;
		Next();
	}

	std::uint32_t Next()
	{
		const std::uint64_t oldState = State;
		State = oldState * 6364136223846793005ULL + (Increment | 1ULL);
		const std::uint32_t xorshifted = static_cast<std::uint32_t>(((oldState >> 18U) ^ oldState) >> 27U);
		const std::uint32_t rotation = static_cast<std::uint32_t>(oldState >> 59U);
		return (xorshifted >> rotation) | (xorshifted << ((0U - rotation) & 31U));
	}

	std::uint32_t Bounded(std::uint32_t bound)
	{
		if(bound == 0)
		{
			return 0;
		}

		const std::uint32_t threshold = (0U - bound) % bound;
		for(;;)
		{
			const std::uint32_t value = Next();
			if(value >= threshold)
			{
				return value % bound;
			}
		}
	}

private:
	std::uint64_t State;
	std::uint64_t Increment;
};

class Sha256
{
public:
	Sha256()
		: DataLength(0), BitLength(0)
	{
		State[0] = 0x6a09e667U;
		State[1] = 0xbb67ae85U;
		State[2] = 0x3c6ef372U;
		State[3] = 0xa54ff53aU;
		State[4] = 0x510e527fU;
		State[5] = 0x9b05688cU;
		State[6] = 0x1f83d9abU;
		State[7] = 0x5be0cd19U;
	}

	void Update(const unsigned char *data, std::size_t length)
	{
		for(std::size_t index = 0; index < length; ++index)
		{
			Data[DataLength++] = data[index];
			if(DataLength == 64)
			{
				Transform();
				BitLength += 512;
				DataLength = 0;
			}
		}
	}

	std::string Final()
	{
		std::size_t index = DataLength;
		Data[index++] = 0x80U;
		if(index > 56)
		{
			while(index < 64)
			{
				Data[index++] = 0;
			}
			Transform();
			index = 0;
		}

		while(index < 56)
		{
			Data[index++] = 0;
		}

		BitLength += static_cast<std::uint64_t>(DataLength) * 8ULL;
		for(int byte = 0; byte < 8; ++byte)
		{
			Data[63 - byte] = static_cast<unsigned char>(BitLength >> (byte * 8));
		}
		Transform();

		std::ostringstream output;
		output << std::hex << std::setfill('0');
		for(std::uint32_t value : State)
		{
			output << std::setw(8) << value;
		}
		return output.str();
	}

private:
	static std::uint32_t Rotate_Right(std::uint32_t value, std::uint32_t count)
	{
		return (value >> count) | (value << (32U - count));
	}

	void Transform()
	{
		static const std::uint32_t constants[64] =
		{
			0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
			0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
			0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
			0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
			0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
			0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
			0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
			0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
			0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
			0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
			0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
			0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
			0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
			0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
			0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
			0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
		};

		std::uint32_t words[64] = {};
		for(int index = 0; index < 16; ++index)
		{
			words[index] = (static_cast<std::uint32_t>(Data[index * 4]) << 24) |
				(static_cast<std::uint32_t>(Data[index * 4 + 1]) << 16) |
				(static_cast<std::uint32_t>(Data[index * 4 + 2]) << 8) |
				static_cast<std::uint32_t>(Data[index * 4 + 3]);
		}
		for(int index = 16; index < 64; ++index)
		{
			const std::uint32_t s0 = Rotate_Right(words[index - 15], 7) ^ Rotate_Right(words[index - 15], 18) ^ (words[index - 15] >> 3);
			const std::uint32_t s1 = Rotate_Right(words[index - 2], 17) ^ Rotate_Right(words[index - 2], 19) ^ (words[index - 2] >> 10);
			words[index] = words[index - 16] + s0 + words[index - 7] + s1;
		}

		std::uint32_t a = State[0];
		std::uint32_t b = State[1];
		std::uint32_t c = State[2];
		std::uint32_t d = State[3];
		std::uint32_t e = State[4];
		std::uint32_t f = State[5];
		std::uint32_t g = State[6];
		std::uint32_t h = State[7];

		for(int index = 0; index < 64; ++index)
		{
			const std::uint32_t sum1 = Rotate_Right(e, 6) ^ Rotate_Right(e, 11) ^ Rotate_Right(e, 25);
			const std::uint32_t choose = (e & f) ^ ((~e) & g);
			const std::uint32_t temp1 = h + sum1 + choose + constants[index] + words[index];
			const std::uint32_t sum0 = Rotate_Right(a, 2) ^ Rotate_Right(a, 13) ^ Rotate_Right(a, 22);
			const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
			const std::uint32_t temp2 = sum0 + majority;
			h = g;
			g = f;
			f = e;
			e = d + temp1;
			d = c;
			c = b;
			b = a;
			a = temp1 + temp2;
		}

		State[0] += a;
		State[1] += b;
		State[2] += c;
		State[3] += d;
		State[4] += e;
		State[5] += f;
		State[6] += g;
		State[7] += h;
	}

	std::array<unsigned char, 64> Data;
	std::size_t DataLength;
	std::uint64_t BitLength;
	std::array<std::uint32_t, 8> State;
};

struct Candidate
{
	int BaseX;
	int BranchX;
	int BypassY;
	int BypassSign;
	bool DualBypass;
};

std::string Trim(const std::string &value)
{
	std::size_t begin = 0;
	while(begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin])))
	{
		++begin;
	}
	std::size_t end = value.size();
	while(end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])))
	{
		--end;
	}
	return value.substr(begin, end - begin);
}

std::string Lower(const std::string &value)
{
	std::string result = value;
	std::transform(result.begin(), result.end(), result.begin(), [](unsigned char character)
	{
		return static_cast<char>(std::tolower(character));
	});
	return result;
}

std::vector<std::string> Split(const std::string &value, char delimiter)
{
	std::vector<std::string> result;
	std::stringstream stream(value);
	std::string item;
	while(std::getline(stream, item, delimiter))
	{
		result.push_back(Trim(item));
	}
	return result;
}

bool Parse_Integer(const std::string &value, int &result)
{
	try
	{
		std::size_t consumed = 0;
		const long parsed = std::stol(Trim(value), &consumed, 10);
		if(consumed != Trim(value).size() || parsed < std::numeric_limits<int>::min() || parsed > std::numeric_limits<int>::max())
		{
			return false;
		}
		result = static_cast<int>(parsed);
		return true;
	}
	catch(const std::exception &)
	{
		return false;
	}
}

bool Parse_Boolean(const std::string &value, bool &result)
{
	const std::string lowered = Lower(Trim(value));
	if(lowered == "true" || lowered == "1" || lowered == "yes")
	{
		result = true;
		return true;
	}
	if(lowered == "false" || lowered == "0" || lowered == "no")
	{
		result = false;
		return true;
	}
	return false;
}

bool Parse_Direction(const std::string &value, Direction &direction)
{
	const std::string lowered = Lower(Trim(value));
	if(lowered == "n" || lowered == "north")
	{
		direction = Direction::North;
		return true;
	}
	if(lowered == "e" || lowered == "east")
	{
		direction = Direction::East;
		return true;
	}
	if(lowered == "s" || lowered == "south")
	{
		direction = Direction::South;
		return true;
	}
	if(lowered == "w" || lowered == "west")
	{
		direction = Direction::West;
		return true;
	}
	return false;
}

bool Parse_Slot_Kind(const std::string &value, SlotKind &kind)
{
	const std::string lowered = Lower(Trim(value));
	if(lowered == "spawn")
	{
		kind = SlotKind::Spawn;
		return true;
	}
	if(lowered == "building")
	{
		kind = SlotKind::Building;
		return true;
	}
	if(lowered == "pathfind_start")
	{
		kind = SlotKind::PathfindStart;
		return true;
	}
	return false;
}

Direction Rotate_Direction(Direction direction, int rotation)
{
	int value = static_cast<int>(direction);
	value = (value + ((rotation % 360 + 360) % 360) / 90) % 4;
	return static_cast<Direction>(value);
}

Direction Opposite(Direction direction)
{
	return static_cast<Direction>((static_cast<int>(direction) + 2) % 4);
}

Direction Mirror_Direction(Direction direction)
{
	if(direction == Direction::East)
	{
		return Direction::West;
	}
	if(direction == Direction::West)
	{
		return Direction::East;
	}
	return direction;
}

std::pair<int, int> Direction_Offset(Direction direction)
{
	switch(direction)
	{
		case Direction::North: return std::make_pair(0, 1);
		case Direction::East: return std::make_pair(1, 0);
		case Direction::South: return std::make_pair(0, -1);
		case Direction::West: return std::make_pair(-1, 0);
	}
	return std::make_pair(0, 0);
}

std::pair<int, int> Rotate_Point(int x, int y, int rotation)
{
	switch((rotation % 360 + 360) % 360)
	{
		case 0: return std::make_pair(x, y);
		case 90: return std::make_pair(y, -x);
		case 180: return std::make_pair(-x, -y);
		case 270: return std::make_pair(-y, x);
	}
	return std::make_pair(x, y);
}

const ModuleDefinition *Find_Module(const ModulePack &pack, const std::string &id)
{
	for(const ModuleDefinition &module : pack.Modules)
	{
		if(module.Id == id)
		{
			return &module;
		}
	}
	return nullptr;
}

bool Has_Rotation(const ModuleDefinition &module, int rotation)
{
	return std::find(module.AllowedRotations.begin(), module.AllowedRotations.end(), rotation) != module.AllowedRotations.end();
}

std::multiset<std::pair<int, std::string>> Socket_Signature(const ModuleDefinition &module, int rotation, bool mirror)
{
	std::multiset<std::pair<int, std::string>> signature;
	for(const SocketDefinition &socket : module.Sockets)
	{
		Direction direction = Rotate_Direction(socket.DirectionValue, rotation);
		if(mirror)
		{
			direction = Mirror_Direction(direction);
		}
		signature.insert(std::make_pair(static_cast<int>(direction), socket.Type));
	}
	return signature;
}

int Mirrored_Rotation(const ModuleDefinition &module, int rotation)
{
	const std::multiset<std::pair<int, std::string>> mirrored = Socket_Signature(module, rotation, true);
	for(int candidate : module.AllowedRotations)
	{
		if(Socket_Signature(module, candidate, false) == mirrored)
		{
			return candidate;
		}
	}
	return -1;
}

bool Add_Instance(LayoutResult &layout, const ModulePack &pack, const std::string &moduleId, int x, int y, int rotation, bool mirrored, std::string &error)
{
	const ModuleDefinition *module = Find_Module(pack, moduleId);
	if(module == nullptr)
	{
		error = "required module is missing: " + moduleId;
		return false;
	}
	if(!Has_Rotation(*module, rotation))
	{
		error = "module " + moduleId + " does not allow rotation " + std::to_string(rotation);
		return false;
	}
	ModuleInstance instance;
	instance.ModuleId = moduleId;
	instance.GridX = x;
	instance.GridY = y;
	instance.RotationDegrees = rotation;
	instance.Mirrored = mirrored;
	instance.StableIndex = -1;
	layout.Instances.push_back(instance);
	return true;
}

bool Build_Candidate(const ModulePack &pack, std::uint64_t seed, const Candidate &candidate, LayoutResult &layout, std::string &error)
{
	layout = LayoutResult();
	layout.Seed = seed;
	layout.GeneratorVersion = pack.GeneratorVersion;
	layout.ModulePackSha256 = pack.Sha256;

	if(!Add_Instance(layout, pack, "base_cap", -candidate.BaseX, 0, 0, false, error)) return false;
	for(int x = -candidate.BaseX + 1; x <= -1; ++x)
	{
		const std::string module = (x == -candidate.BranchX) ?
			(candidate.DualBypass ? "cross_junction" : "junction") : "straight_route";
		if(!Add_Instance(layout, pack, module, x, 0, 0, false, error)) return false;
	}
	if(!Add_Instance(layout, pack, "central_yard", 0, 0, 0, false, error)) return false;

	const int junctionRotation = candidate.DualBypass ? 0 : (candidate.BypassSign > 0 ? 0 : 180);
	for(std::size_t index = 0; index < layout.Instances.size(); ++index)
	{
		if(layout.Instances[index].GridX == -candidate.BranchX && layout.Instances[index].GridY == 0)
		{
			layout.Instances[index].RotationDegrees = junctionRotation;
			break;
		}
	}
	const int bypassCount = candidate.DualBypass ? 2 : 1;
	for(int bypassIndex = 0; bypassIndex < bypassCount; ++bypassIndex)
	{
		const int bypassSign = candidate.DualBypass ? (bypassIndex == 0 ? 1 : -1) : candidate.BypassSign;
		const int bypassY = candidate.BypassY * bypassSign;
		const int cornerRotation = bypassSign > 0 ? 90 : 0;
		for(int offset = 1; offset < candidate.BypassY; ++offset)
		{
			if(!Add_Instance(layout, pack, "straight_route", -candidate.BranchX,
				offset * bypassSign, 90, false, error)) return false;
		}
		if(!Add_Instance(layout, pack, "corner", -candidate.BranchX, bypassY, cornerRotation, false, error)) return false;
		for(int x = -candidate.BranchX + 1; x <= -1; ++x)
		{
			if(!Add_Instance(layout, pack, "infantry_bypass", x, bypassY, 0, false, error)) return false;
		}
		if(!Add_Instance(layout, pack, "infantry_bypass", 0, bypassY, 0, false, error)) return false;
	}

	const std::size_t leftCount = layout.Instances.size();
	for(std::size_t index = 0; index < leftCount; ++index)
	{
		const ModuleInstance &source = layout.Instances[index];
		if(source.GridX >= 0)
		{
			continue;
		}
		const ModuleDefinition *module = Find_Module(pack, source.ModuleId);
		const int mirrorRotation = module == nullptr ? -1 : Mirrored_Rotation(*module, source.RotationDegrees);
		if(mirrorRotation < 0 || !Add_Instance(layout, pack, source.ModuleId, -source.GridX, source.GridY, mirrorRotation, true, error))
		{
			if(error.empty())
			{
				error = "module has no allowed mirrored rotation: " + source.ModuleId;
			}
			return false;
		}
	}

	return true;
}

void Assign_Stable_Indices(LayoutResult &layout)
{
	std::sort(layout.Instances.begin(), layout.Instances.end(), [](const ModuleInstance &left, const ModuleInstance &right)
	{
		if(left.GridY != right.GridY) return left.GridY < right.GridY;
		if(left.GridX != right.GridX) return left.GridX < right.GridX;
		if(left.ModuleId != right.ModuleId) return left.ModuleId < right.ModuleId;
		return left.RotationDegrees < right.RotationDegrees;
	});
	for(std::size_t index = 0; index < layout.Instances.size(); ++index)
	{
		layout.Instances[index].StableIndex = static_cast<int>(index);
	}
}

std::uint32_t Derive_Object_Id(const LayoutResult &layout, const ModuleInstance &instance, const SlotDefinition &slot)
{
	std::ostringstream source;
	source << "procmap-object-v1|" << layout.GeneratorVersion << '|' << layout.Seed << '|'
		<< layout.ModulePackSha256 << '|' << instance.StableIndex << '|' << instance.ModuleId << '|' << slot.Name;
	const std::string hash = Sha256_Text(source.str());
	std::uint32_t value = 0;
	std::istringstream input(hash.substr(0, 8));
	input >> std::hex >> value;
	value &= 0x7fffffffU;
	return value == 0 ? 1U : value;
}

void Materialize_Slots(const ModulePack &pack, LayoutResult &layout)
{
	layout.Slots.clear();
	const int gridMillimetres = pack.GridMetres * 1000;
	for(const ModuleInstance &instance : layout.Instances)
	{
		const ModuleDefinition *module = Find_Module(pack, instance.ModuleId);
		if(module == nullptr)
		{
			continue;
		}
		for(const SlotDefinition &definition : module->Slots)
		{
			const std::pair<int, int> local = Rotate_Point(definition.LocalXMillimetres, definition.LocalYMillimetres, instance.RotationDegrees);
			GameplaySlot slot;
			slot.Name = definition.Name;
			slot.Kind = definition.Kind;
			slot.Team = Faction::Neutral;
			if(instance.ModuleId == "base_cap")
			{
				slot.Team = instance.GridX < 0 ? Faction::GDI : Faction::Nod;
			}
			slot.WorldXMillimetres = instance.GridX * gridMillimetres + local.first;
			slot.WorldYMillimetres = instance.GridY * gridMillimetres + local.second;
			slot.ClearanceRadiusMillimetres = definition.ClearanceRadiusMillimetres;
			slot.ObjectId = Derive_Object_Id(layout, instance, definition);
			slot.ModuleStableIndex = instance.StableIndex;
			layout.Slots.push_back(slot);
		}
	}
	std::sort(layout.Slots.begin(), layout.Slots.end(), [](const GameplaySlot &left, const GameplaySlot &right)
	{
		if(left.ModuleStableIndex != right.ModuleStableIndex) return left.ModuleStableIndex < right.ModuleStableIndex;
		if(left.Name != right.Name) return left.Name < right.Name;
		return left.ObjectId < right.ObjectId;
	});
}

std::map<std::pair<int, int>, std::size_t> Build_Cell_Index(const LayoutResult &layout)
{
	std::map<std::pair<int, int>, std::size_t> cells;
	for(std::size_t index = 0; index < layout.Instances.size(); ++index)
	{
		cells[std::make_pair(layout.Instances[index].GridX, layout.Instances[index].GridY)] = index;
	}
	return cells;
}

bool Socket_Connects(const ModulePack &pack, const ModuleInstance &left, const ModuleInstance &right)
{
	const ModuleDefinition *leftModule = Find_Module(pack, left.ModuleId);
	const ModuleDefinition *rightModule = Find_Module(pack, right.ModuleId);
	if(leftModule == nullptr || rightModule == nullptr)
	{
		return false;
	}
	Direction direction;
	if(right.GridX == left.GridX + 1 && right.GridY == left.GridY) direction = Direction::East;
	else if(right.GridX == left.GridX - 1 && right.GridY == left.GridY) direction = Direction::West;
	else if(right.GridX == left.GridX && right.GridY == left.GridY + 1) direction = Direction::North;
	else if(right.GridX == left.GridX && right.GridY == left.GridY - 1) direction = Direction::South;
	else return false;

	for(const SocketDefinition &leftSocket : leftModule->Sockets)
	{
		if(Rotate_Direction(leftSocket.DirectionValue, left.RotationDegrees) != direction)
		{
			continue;
		}
		for(const SocketDefinition &rightSocket : rightModule->Sockets)
		{
			if(Rotate_Direction(rightSocket.DirectionValue, right.RotationDegrees) == Opposite(direction) && rightSocket.Type == leftSocket.Type)
			{
				return true;
			}
		}
	}
	return false;
}

bool Has_Path(const ModulePack &pack, const LayoutResult &layout, std::size_t start, std::size_t finish, int routeMode)
{
	const std::map<std::pair<int, int>, std::size_t> cells = Build_Cell_Index(layout);
	std::queue<std::size_t> pending;
	std::set<std::size_t> visited;
	pending.push(start);
	visited.insert(start);
	while(!pending.empty())
	{
		const std::size_t current = pending.front();
		pending.pop();
		if(current == finish)
		{
			return true;
		}
		const ModuleInstance &instance = layout.Instances[current];
		const ModuleDefinition *module = Find_Module(pack, instance.ModuleId);
		if(module == nullptr)
		{
			continue;
		}
		for(const SocketDefinition &socket : module->Sockets)
		{
			const Direction direction = Rotate_Direction(socket.DirectionValue, instance.RotationDegrees);
			const std::pair<int, int> offset = Direction_Offset(direction);
			auto found = cells.find(std::make_pair(instance.GridX + offset.first, instance.GridY + offset.second));
			if(found == cells.end() || visited.count(found->second) != 0)
			{
				continue;
			}
			const ModuleInstance &next = layout.Instances[found->second];
			if(routeMode == 1 && next.GridY != 0 && found->second != start && found->second != finish)
			{
				continue;
			}
			if(routeMode == 2 && next.GridY == 0 && found->second != start && found->second != finish)
			{
				continue;
			}
			if(Socket_Connects(pack, instance, next))
			{
				visited.insert(found->second);
				pending.push(found->second);
			}
		}
	}
	return false;
}

void Add_Error(ValidationResult &result, const std::string &error)
{
	result.Errors.push_back(error);
}

}

std::string Sha256_Text(const std::string &text)
{
	Sha256 hash;
	hash.Update(reinterpret_cast<const unsigned char *>(text.data()), text.size());
	return hash.Final();
}

std::string Slot_Kind_Name(SlotKind kind)
{
	switch(kind)
	{
		case SlotKind::Spawn: return "spawn";
		case SlotKind::Building: return "building";
		case SlotKind::PathfindStart: return "pathfind_start";
	}
	return "unknown";
}

std::string Faction_Name(Faction faction)
{
	switch(faction)
	{
		case Faction::Neutral: return "neutral";
		case Faction::GDI: return "gdi";
		case Faction::Nod: return "nod";
	}
	return "unknown";
}

bool Load_Module_Pack(const std::string &filename, ModulePack &pack, std::string &error)
{
	std::ifstream input(filename.c_str(), std::ios::binary);
	if(!input)
	{
		error = "unable to open module manifest: " + filename;
		return false;
	}
	const std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
	pack = ModulePack();
	pack.SourcePath = filename;
	pack.Sha256 = Sha256_Text(bytes);

	std::istringstream lines(bytes);
	std::string line;
	std::string section;
	ModuleDefinition *module = nullptr;
	int lineNumber = 0;
	while(std::getline(lines, line))
	{
		++lineNumber;
		if(!line.empty() && line.back() == '\r') line.pop_back();
		line = Trim(line);
		if(line.empty() || line[0] == ';' || line[0] == '#') continue;
		if(line.front() == '[' && line.back() == ']')
		{
			section = Lower(Trim(line.substr(1, line.size() - 2)));
			module = nullptr;
			const std::string prefix = "module.";
			if(section.compare(0, prefix.size(), prefix) == 0)
			{
				ModuleDefinition definition;
				definition.Id = section.substr(prefix.size());
				definition.FootprintWidth = 1;
				definition.FootprintHeight = 1;
				definition.HasFloorSupport = false;
				definition.HeadroomMillimetres = 0;
				pack.Modules.push_back(definition);
				module = &pack.Modules.back();
			}
			continue;
		}

		const std::size_t equals = line.find('=');
		if(equals == std::string::npos)
		{
			error = "manifest line " + std::to_string(lineNumber) + " has no '='";
			return false;
		}
		const std::string key = Lower(Trim(line.substr(0, equals)));
		const std::string value = Trim(line.substr(equals + 1));
		if(section == "pack")
		{
			int *destination = nullptr;
			if(key == "format_version") destination = &pack.FormatVersion;
			else if(key == "generator_version") destination = &pack.GeneratorVersion;
			else if(key == "grid_metres") destination = &pack.GridMetres;
			else if(key == "half_width") destination = &pack.HalfWidth;
			else if(key == "half_height") destination = &pack.HalfHeight;
			else if(key == "search_budget") destination = &pack.SearchBudget;
			else
			{
				error = "unknown pack key on line " + std::to_string(lineNumber) + ": " + key;
				return false;
			}
			if(!Parse_Integer(value, *destination))
			{
				error = "invalid integer on manifest line " + std::to_string(lineNumber);
				return false;
			}
		}
		else if(module != nullptr)
		{
			if(key == "kind")
			{
				module->Kind = Lower(value);
			}
			else if(key == "footprint")
			{
				const std::vector<std::string> values = Split(value, ',');
				if(values.size() != 2 || !Parse_Integer(values[0], module->FootprintWidth) || !Parse_Integer(values[1], module->FootprintHeight))
				{
					error = "invalid footprint on manifest line " + std::to_string(lineNumber);
					return false;
				}
			}
			else if(key == "rotations")
			{
				for(const std::string &entry : Split(value, ','))
				{
					int rotation = 0;
					if(!Parse_Integer(entry, rotation) || rotation < 0 || rotation >= 360 || rotation % 90 != 0)
					{
						error = "invalid rotation on manifest line " + std::to_string(lineNumber);
						return false;
					}
					module->AllowedRotations.push_back(rotation);
				}
			}
			else if(key == "sockets")
			{
				for(const std::string &entry : Split(value, ','))
				{
					const std::vector<std::string> values = Split(entry, ':');
					SocketDefinition socket;
					if(values.size() != 2 || !Parse_Direction(values[0], socket.DirectionValue) || values[1].empty())
					{
						error = "invalid socket on manifest line " + std::to_string(lineNumber);
						return false;
					}
					socket.Type = Lower(values[1]);
					module->Sockets.push_back(socket);
				}
			}
			else if(key == "slot")
			{
				const std::vector<std::string> values = Split(value, ',');
				SlotDefinition slot;
				if(values.size() != 5 || !Parse_Slot_Kind(values[1], slot.Kind) ||
					!Parse_Integer(values[2], slot.LocalXMillimetres) || !Parse_Integer(values[3], slot.LocalYMillimetres) ||
					!Parse_Integer(values[4], slot.ClearanceRadiusMillimetres))
				{
					error = "invalid slot on manifest line " + std::to_string(lineNumber);
					return false;
				}
				slot.Name = Lower(values[0]);
				module->Slots.push_back(slot);
			}
			else if(key == "dependencies")
			{
				module->Dependencies = Split(value, ',');
			}
			else if(key == "floor_support")
			{
				if(!Parse_Boolean(value, module->HasFloorSupport))
				{
					error = "invalid floor_support on manifest line " + std::to_string(lineNumber);
					return false;
				}
			}
			else if(key == "headroom_mm")
			{
				if(!Parse_Integer(value, module->HeadroomMillimetres))
				{
					error = "invalid headroom_mm on manifest line " + std::to_string(lineNumber);
					return false;
				}
			}
			else
			{
				error = "unknown module key on line " + std::to_string(lineNumber) + ": " + key;
				return false;
			}
		}
		else
		{
			error = "value outside a known section on manifest line " + std::to_string(lineNumber);
			return false;
		}
	}

	if(pack.FormatVersion != 1 || pack.GeneratorVersion <= 0 || pack.GridMetres <= 0 || pack.HalfWidth < 5 || pack.HalfHeight < 2 || pack.SearchBudget <= 0)
	{
		error = "module pack header is incomplete or unsupported";
		return false;
	}
	if(pack.Modules.empty())
	{
		error = "module pack contains no modules";
		return false;
	}
	std::set<std::string> ids;
	for(const ModuleDefinition &definition : pack.Modules)
	{
		if(definition.Id.empty() || !ids.insert(definition.Id).second || definition.Kind.empty() || definition.AllowedRotations.empty() || definition.Sockets.empty())
		{
			error = "module is incomplete or has a duplicate id: " + definition.Id;
			return false;
		}
	}
	return true;
}

ValidationResult Validate_Layout(const ModulePack &pack, const LayoutResult &layout)
{
	ValidationResult result;
	result.IsValid = false;
	std::map<std::pair<int, int>, std::size_t> cells;
	std::set<std::uint32_t> objectIds;
	int gdiSpawns = 0;
	int nodSpawns = 0;
	int gdiBuildings = 0;
	int nodBuildings = 0;
	int pathfindStarts = 0;

	for(std::size_t index = 0; index < layout.Instances.size(); ++index)
	{
		const ModuleInstance &instance = layout.Instances[index];
		const ModuleDefinition *module = Find_Module(pack, instance.ModuleId);
		if(module == nullptr)
		{
			Add_Error(result, "unknown module instance: " + instance.ModuleId);
			continue;
		}
		if(module->FootprintWidth != 1 || module->FootprintHeight != 1)
		{
			Add_Error(result, "test client supports only one-cell footprints: " + instance.ModuleId);
		}
		if(!Has_Rotation(*module, instance.RotationDegrees))
		{
			Add_Error(result, "instance uses a disallowed rotation: " + instance.ModuleId);
		}
		if(std::abs(instance.GridX) > pack.HalfWidth || std::abs(instance.GridY) > pack.HalfHeight)
		{
			Add_Error(result, "instance is outside map bounds at " + std::to_string(instance.GridX) + "," + std::to_string(instance.GridY));
		}
		if(!cells.insert(std::make_pair(std::make_pair(instance.GridX, instance.GridY), index)).second)
		{
			Add_Error(result, "module overlap at " + std::to_string(instance.GridX) + "," + std::to_string(instance.GridY));
		}
		if(module->Dependencies.empty())
		{
			Add_Error(result, "module has no declared asset dependencies: " + instance.ModuleId);
		}
		for(const std::string &dependency : module->Dependencies)
		{
			if(dependency.empty()) Add_Error(result, "module has an empty asset dependency: " + instance.ModuleId);
		}
	}

	for(const ModuleInstance &instance : layout.Instances)
	{
		const ModuleDefinition *module = Find_Module(pack, instance.ModuleId);
		if(module == nullptr) continue;
		for(const SocketDefinition &socket : module->Sockets)
		{
			const Direction direction = Rotate_Direction(socket.DirectionValue, instance.RotationDegrees);
			const std::pair<int, int> offset = Direction_Offset(direction);
			auto found = cells.find(std::make_pair(instance.GridX + offset.first, instance.GridY + offset.second));
			if(found == cells.end() || !Socket_Connects(pack, instance, layout.Instances[found->second]))
			{
				Add_Error(result, "open or incompatible socket on " + instance.ModuleId + " at " + std::to_string(instance.GridX) + "," + std::to_string(instance.GridY));
			}
		}
	}

	for(const ModuleInstance &instance : layout.Instances)
	{
		if(instance.GridX >= 0) continue;
		auto mirror = cells.find(std::make_pair(-instance.GridX, instance.GridY));
		const ModuleDefinition *module = Find_Module(pack, instance.ModuleId);
		const int expectedRotation = module == nullptr ? -1 : Mirrored_Rotation(*module, instance.RotationDegrees);
		if(mirror == cells.end() || layout.Instances[mirror->second].ModuleId != instance.ModuleId || layout.Instances[mirror->second].RotationDegrees != expectedRotation)
		{
			Add_Error(result, "missing or incorrect mirror for " + instance.ModuleId + " at " + std::to_string(instance.GridX) + "," + std::to_string(instance.GridY));
		}
	}

	for(const GameplaySlot &slot : layout.Slots)
	{
		if(!objectIds.insert(slot.ObjectId).second)
		{
			Add_Error(result, "duplicate object id: " + std::to_string(slot.ObjectId));
		}
		if(slot.ModuleStableIndex < 0 || static_cast<std::size_t>(slot.ModuleStableIndex) >= layout.Instances.size())
		{
			Add_Error(result, "gameplay slot references an invalid module index: " + slot.Name);
			continue;
		}
		const ModuleInstance &instance = layout.Instances[static_cast<std::size_t>(slot.ModuleStableIndex)];
		const ModuleDefinition *module = Find_Module(pack, instance.ModuleId);
		if(slot.Kind == SlotKind::Spawn)
		{
			if(slot.Team == Faction::GDI) ++gdiSpawns;
			if(slot.Team == Faction::Nod) ++nodSpawns;
			if(module == nullptr || !module->HasFloorSupport || module->HeadroomMillimetres < 2200)
			{
				Add_Error(result, "spawn lacks declared floor support or headroom: " + slot.Name);
			}
		}
		else if(slot.Kind == SlotKind::Building)
		{
			if(slot.Team == Faction::GDI) ++gdiBuildings;
			if(slot.Team == Faction::Nod) ++nodBuildings;
		}
		else if(slot.Kind == SlotKind::PathfindStart)
		{
			++pathfindStarts;
		}
	}
	for(std::size_t left = 0; left < layout.Slots.size(); ++left)
	{
		for(std::size_t right = left + 1; right < layout.Slots.size(); ++right)
		{
			const GameplaySlot &leftSlot = layout.Slots[left];
			const GameplaySlot &rightSlot = layout.Slots[right];
			const std::int64_t deltaX = static_cast<std::int64_t>(leftSlot.WorldXMillimetres) - rightSlot.WorldXMillimetres;
			const std::int64_t deltaY = static_cast<std::int64_t>(leftSlot.WorldYMillimetres) - rightSlot.WorldYMillimetres;
			const std::int64_t clearance = static_cast<std::int64_t>(leftSlot.ClearanceRadiusMillimetres) + rightSlot.ClearanceRadiusMillimetres;
			if(deltaX * deltaX + deltaY * deltaY < clearance * clearance)
			{
				Add_Error(result, "reserved gameplay volumes overlap: " + leftSlot.Name + " and " + rightSlot.Name);
			}
		}
	}
	if(gdiSpawns != 2 || nodSpawns != 2) Add_Error(result, "each team must have exactly two spawn slots");
	if(gdiBuildings != 1 || nodBuildings != 1) Add_Error(result, "each team must have exactly one building target slot");
	if(pathfindStarts < 1) Add_Error(result, "connected layout has no pathfind start slot");
	if(!layout.Instances.empty())
	{
		for(std::size_t index = 1; index < layout.Instances.size(); ++index)
		{
			if(!Has_Path(pack, layout, 0, index, 0))
			{
				Add_Error(result, "layout contains a disconnected module at " +
					std::to_string(layout.Instances[index].GridX) + "," + std::to_string(layout.Instances[index].GridY));
			}
		}
	}

	std::size_t leftJunction = layout.Instances.size();
	std::size_t rightJunction = layout.Instances.size();
	for(std::size_t index = 0; index < layout.Instances.size(); ++index)
	{
		if(layout.Instances[index].ModuleId == "junction" ||
			layout.Instances[index].ModuleId == "cross_junction")
		{
			if(layout.Instances[index].GridX < 0) leftJunction = index;
			if(layout.Instances[index].GridX > 0) rightJunction = index;
		}
	}
	if(leftJunction == layout.Instances.size() || rightJunction == layout.Instances.size())
	{
		Add_Error(result, "mirrored route junctions are missing");
	}
	else
	{
		if(!Has_Path(pack, layout, leftJunction, rightJunction, 1)) Add_Error(result, "primary route is disconnected");
		if(!Has_Path(pack, layout, leftJunction, rightJunction, 2)) Add_Error(result, "infantry bypass is disconnected");
	}

	result.IsValid = result.Errors.empty();
	return result;
}

std::string Build_Canonical_Text(const ModulePack &pack, const LayoutResult &layout)
{
	std::ostringstream output;
	output << "procmap-layout-v1\n";
	output << "generator_version=" << layout.GeneratorVersion << "\n";
	output << "seed=" << layout.Seed << "\n";
	output << "module_pack_sha256=" << layout.ModulePackSha256 << "\n";
	output << "grid_metres=" << pack.GridMetres << "\n";
	output << "bounds=" << -pack.HalfWidth << ',' << -pack.HalfHeight << ',' << pack.HalfWidth << ',' << pack.HalfHeight << "\n";
	output << "search_attempts=" << layout.SearchAttempts << "\n";
	output << "backtracks=" << layout.Backtracks << "\n";
	output << "instance_count=" << layout.Instances.size() << "\n";
	for(const ModuleInstance &instance : layout.Instances)
	{
		output << "instance=" << instance.StableIndex << '|' << instance.ModuleId << '|'
			<< instance.GridX << '|' << instance.GridY << '|' << instance.RotationDegrees << '|'
			<< (instance.Mirrored ? 1 : 0) << "\n";
	}
	output << "slot_count=" << layout.Slots.size() << "\n";
	for(const GameplaySlot &slot : layout.Slots)
	{
		output << "slot=" << slot.ObjectId << '|' << slot.ModuleStableIndex << '|' << slot.Name << '|'
			<< Slot_Kind_Name(slot.Kind) << '|' << Faction_Name(slot.Team) << '|'
			<< slot.WorldXMillimetres << '|' << slot.WorldYMillimetres << '|'
			<< slot.ClearanceRadiusMillimetres << "\n";
	}
	return output.str();
}

bool Generate_Layout(const ModulePack &pack, std::uint64_t seed, LayoutResult &layout, std::string &error)
{
	std::vector<Candidate> candidates;
	for(int base = 4; base <= 8; ++base)
	{
		for(int branch = 2; branch < base; ++branch)
		{
			for(int height = 2; height <= 5; ++height)
			{
				candidates.push_back(Candidate{base, branch, height, 1, false});
				candidates.push_back(Candidate{base, branch, height, -1, false});
				if(height <= 4)
				{
					candidates.push_back(Candidate{base, branch, height, 1, true});
				}
			}
		}
	}
	Pcg32 random(seed ^ (static_cast<std::uint64_t>(pack.GeneratorVersion) << 32));
	for(std::size_t index = candidates.size(); index > 1; --index)
	{
		const std::size_t other = random.Bounded(static_cast<std::uint32_t>(index));
		std::swap(candidates[index - 1], candidates[other]);
	}

	const int attemptsAllowed = std::min(pack.SearchBudget, static_cast<int>(candidates.size()));
	std::vector<std::string> rejected;
	for(int attempt = 0; attempt < attemptsAllowed; ++attempt)
	{
		LayoutResult candidateLayout;
		if(!Build_Candidate(pack, seed, candidates[static_cast<std::size_t>(attempt)], candidateLayout, error))
		{
			return false;
		}
		candidateLayout.SearchAttempts = attempt + 1;
		candidateLayout.Backtracks = attempt;
		Assign_Stable_Indices(candidateLayout);
		Materialize_Slots(pack, candidateLayout);
		const ValidationResult validation = Validate_Layout(pack, candidateLayout);
		if(validation.IsValid)
		{
			candidateLayout.CanonicalText = Build_Canonical_Text(pack, candidateLayout);
			candidateLayout.LayoutSha256 = Sha256_Text(candidateLayout.CanonicalText);
			std::string shortHash = candidateLayout.LayoutSha256.substr(0, 8);
			std::transform(shortHash.begin(), shortHash.end(), shortHash.begin(), [](unsigned char character)
			{
				return static_cast<char>(std::toupper(character));
			});
			candidateLayout.MapIdentity = "C&C_ProcTest_v" + std::to_string(pack.GeneratorVersion) + "_" + shortHash;
			layout = candidateLayout;
			return true;
		}
		rejected.push_back(validation.Errors.empty() ? "unknown validation failure" : validation.Errors.front());
	}

	error = "search budget exhausted after " + std::to_string(attemptsAllowed) + " attempts";
	if(!rejected.empty()) error += "; last failure: " + rejected.back();
	return false;
}

std::string Build_Ascii_Map(const ModulePack &pack, const LayoutResult &layout)
{
	std::map<std::pair<int, int>, char> cells;
	for(const ModuleInstance &instance : layout.Instances)
	{
		char symbol = '?';
		if(instance.ModuleId == "base_cap") symbol = instance.GridX < 0 ? 'G' : 'N';
		else if(instance.ModuleId == "straight_route") symbol = instance.RotationDegrees == 90 ? '|' : '-';
		else if(instance.ModuleId == "corner") symbol = 'L';
		else if(instance.ModuleId == "junction") symbol = '+';
		else if(instance.ModuleId == "central_yard") symbol = 'Y';
		else if(instance.ModuleId == "infantry_bypass") symbol = '=';
		else if(instance.ModuleId == "blocker") symbol = 'X';
		cells[std::make_pair(instance.GridX, instance.GridY)] = symbol;
	}

	std::ostringstream output;
	output << "Legend: G=GDI N=Nod Y=central yard +=junction L=corner -=primary |=vertical ==bypass\n";
	for(int y = pack.HalfHeight; y >= 0; --y)
	{
		output << std::setw(2) << y << " ";
		for(int x = -pack.HalfWidth; x <= pack.HalfWidth; ++x)
		{
			auto found = cells.find(std::make_pair(x, y));
			output << (found == cells.end() ? ' ' : found->second);
		}
		output << "\n";
	}
	output << "   ";
	for(int x = -pack.HalfWidth; x <= pack.HalfWidth; ++x)
	{
		if(x == 0) output << '0';
		else output << (std::abs(x) % 10);
	}
	output << "\n";
	return output.str();
}

}
