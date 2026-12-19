// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#include "stdafx.h"
#include "procmapscenebuilder.h"

#include <map>

#include "assetpackagemgr.h"
#include "backgroundmgr.h"
#include "box3d.h"
#include "buildingnode.h"
#include "chunkio.h"
#include "collisiongroups.h"
#include "combat.h"
#include "combatchunkid.h"
#include "editorassetmgr.h"
#include "filemgr.h"
#include "gameobjmanager.h"
#include "lineseg.h"
#include "matrix3d.h"
#include "meshmdl.h"
#include "node.h"
#include "nodemgr.h"
#include "objectnode.h"
#include "pathfindstartnode.h"
#include "preset.h"
#include "presetmgr.h"
#include "physcoltest.h"
#include "ProcMap.h"
#include "pscene.h"
#include "rawfile.h"
#include "sceneeditor.h"
#include "shader.h"
#include "simplegameobj.h"
#include "spawnernode.h"
#include "terraindefinition.h"
#include "terrainnode.h"
#include "tilenode.h"
#include "texture.h"
#include "utils.h"
#include "vector2.h"
#include "vector3.h"
#include "vertmaterial.h"
#include "w3d_file.h"
#include "w3derr.h"
#include "waypathnode.h"
#include "weathermgr.h"
#include "zonenode.h"


namespace
{

const float PROC_MAP_PI = 3.14159265358979323846F;
CString ProcMapAssetSuffix;
int ProcMapPurchaseTerminalProxyCount = 0;
int ProcMapGDITerminalProxyCount = 0;
int ProcMapNodTerminalProxyCount = 0;
float ProcMapTerrainMinimumX = -416.0F;
float ProcMapTerrainMaximumX = 416.0F;
float ProcMapTerrainMinimumY = -320.0F;
float ProcMapTerrainMaximumY = 320.0F;


enum ProcMapCrossingKind
{
	PROC_MAP_CROSSING_BRIDGE,
	PROC_MAP_CROSSING_CAUSEWAY,
	PROC_MAP_CROSSING_FORD,
	PROC_MAP_CROSSING_CLIFF_ROAD,
	PROC_MAP_CROSSING_OVERPASS,
	PROC_MAP_CROSSING_TUNNEL
};


struct ProcMapCrossingPlan
{
	ProcMapCrossingKind Kind;
	float CenterX;
	float CenterY;
	float AxisX;
	float AxisY;
	float HalfLength;
	float HalfWidth;
};


struct ProcMapWorldPlan
{
	float Rotation;
	float AxialScale;
	float LateralScale;
	float BaseElevation;
	float TerrainRotation;
	float TerrainScaleX;
	float TerrainScaleY;
	float TerrainWarpStrength;
	float RouteInnerWidth;
	float RouteOuterWidth;
	float RouteCarveDepth;
	int TerrainLandmarkCount;
	struct TerrainLandmarkPlan
	{
		float CenterX;
		float CenterY;
		float RadiusX;
		float RadiusY;
		float Height;
	} TerrainLandmarks[8];
	int CrossingCount;
	ProcMapCrossingPlan Crossings[3];
	int EcologyClusterCount;
	int SettlementCount;
	struct SettlementPlan
	{
		int Variant;
		float CenterX;
		float CenterY;
		float Heading;
		float Radius;
	} Settlements[8];
};


ProcMapWorldPlan ProcMapWorld = {};


struct ProcMapGenerationOptions
{
	float WorldScale;
	float ReliefScale;
	float WaterScale;
	float PropScale;
	float SettlementScale;
	int TunnelChance;
	CString Region;
	CString TimeOfDay;
};


ProcMapGenerationOptions ProcMapOptions = { 1.0F, 1.0F, 1.0F, 1.0F, 1.0F, 34, "auto", "seeded" };


struct ProcMapGameplayValidation
{
	float MaximumBaseVariance;
	float MaximumRouteGrade;
	float MaximumFactoryExitGrade;
	int BlockedSightlineSamples;
	int SettlementOverlapCount;
};


ProcMapGameplayValidation ProcMapValidation = {};


struct ProcMapRouteSegment
{
	float StartX;
	float StartY;
	float EndX;
	float EndY;
};


std::vector<ProcMapRouteSegment> ProcMapRouteSegments;


float
Read_ProcMap_Option_Float (LPCTSTR path, LPCTSTR name, float default_value)
{
	char default_text[32];
	char value[64];
	::sprintf (default_text, "%.4f", default_value);
	::GetPrivateProfileString ("generation", name, default_text, value, sizeof (value), path);
	return static_cast<float> (::atof (value));
}


void
Load_ProcMap_Generation_Options (LPCTSTR path)
{
	ProcMapOptions.WorldScale = 1.0F;
	ProcMapOptions.ReliefScale = 1.0F;
	ProcMapOptions.WaterScale = 1.0F;
	ProcMapOptions.PropScale = 1.0F;
	ProcMapOptions.SettlementScale = 1.0F;
	ProcMapOptions.TunnelChance = 34;
	ProcMapOptions.Region = "auto";
	ProcMapOptions.TimeOfDay = "seeded";
	if (path == NULL || path[0] == 0) {
		return;
	}
	ProcMapOptions.WorldScale = max (0.78F, min (1.35F,
		Read_ProcMap_Option_Float (path, "world_scale", 1.0F)));
	ProcMapOptions.ReliefScale = max (0.45F, min (1.85F,
		Read_ProcMap_Option_Float (path, "relief_scale", 1.0F)));
	ProcMapOptions.WaterScale = max (0.25F, min (1.65F,
		Read_ProcMap_Option_Float (path, "water_scale", 1.0F)));
	ProcMapOptions.PropScale = max (0.25F, min (2.0F,
		Read_ProcMap_Option_Float (path, "prop_scale", 1.0F)));
	ProcMapOptions.SettlementScale = max (0.25F, min (1.75F,
		Read_ProcMap_Option_Float (path, "settlement_scale", 1.0F)));
	ProcMapOptions.TunnelChance = max (0, min (100,
		static_cast<int> (::GetPrivateProfileInt ("generation", "tunnel_chance", 34, path))));
	char text[64];
	::GetPrivateProfileString ("generation", "region", "auto", text, sizeof (text), path);
	ProcMapOptions.Region = text;
	::GetPrivateProfileString ("generation", "time_of_day", "seeded", text, sizeof (text), path);
	ProcMapOptions.TimeOfDay = text;
}


enum ProcMapBiomeKind
{
	PROC_MAP_BIOME_FOREST,
	PROC_MAP_BIOME_DESERT,
	PROC_MAP_BIOME_SNOW,
	PROC_MAP_BIOME_TIBERIUM_WASTELAND,
	PROC_MAP_BIOME_TROPICAL,
	PROC_MAP_BIOME_BADLANDS,
	PROC_MAP_BIOME_VOLCANIC,
	PROC_MAP_BIOME_ALPINE,
	PROC_MAP_BIOME_URBAN,
	PROC_MAP_BIOME_SUBURBAN
};


enum ProcMapHydrologyKind
{
	PROC_MAP_HYDROLOGY_NONE,
	PROC_MAP_HYDROLOGY_RIVER,
	PROC_MAP_HYDROLOGY_LAKE,
	PROC_MAP_HYDROLOGY_COAST,
	PROC_MAP_HYDROLOGY_ARCHIPELAGO
};


struct ProcMapBiomeProfile
{
	ProcMapBiomeKind Kind;
	ProcMapHydrologyKind Hydrology;
	LPCTSTR Name;
	LPCTSTR TerrainStyle;
	LPCTSTR SettlementStyle;
	int TextureRed;
	int TextureGreen;
	int TextureBlue;
	float TerrainRed;
	float TerrainGreen;
	float TerrainBlue;
	float BroadScale;
	float BroadAmplitude;
	float MediumScale;
	float MediumAmplitude;
	float DetailScale;
	float DetailAmplitude;
	float EdgeRidgeHeight;
	int PropTarget;
	float PropSpacing;
	int FieldVisualsPerField;
	float FieldVisualRadius;
	bool CliffDominant;
};


const ProcMapBiomeProfile &
Get_Biome_Profile (LPCTSTR biome)
{
	static const ProcMapBiomeProfile forest =
	{
		PROC_MAP_BIOME_FOREST, PROC_MAP_HYDROLOGY_NONE, "temperate_forest", "wooded_hills_and_clearings", "wilderness",
		58, 96, 42, 0.25F, 0.43F, 0.18F,
		180.0F, 14.0F, 86.0F, 6.0F, 42.0F, 2.5F, 28.0F,
		420, 6.5F, 12, 15.0F, false
	};
	static const ProcMapBiomeProfile desert =
	{
		PROC_MAP_BIOME_DESERT, PROC_MAP_HYDROLOGY_NONE, "hot_desert", "dunes_rock_and_dry_washes", "wilderness",
		174, 137, 78, 0.62F, 0.49F, 0.27F,
		210.0F, 18.0F, 105.0F, 7.5F, 56.0F, 1.8F, 34.0F,
		110, 10.5F, 12, 15.0F, false
	};
	static const ProcMapBiomeProfile snow =
	{
		PROC_MAP_BIOME_SNOW, PROC_MAP_HYDROLOGY_NONE, "subarctic_snow", "snow_drifts_rock_and_conifers", "wilderness",
		210, 220, 224, 0.72F, 0.78F, 0.82F,
		190.0F, 15.0F, 96.0F, 5.5F, 38.0F, 3.0F, 31.0F,
		300, 7.5F, 12, 15.0F, false
	};
	static const ProcMapBiomeProfile tiberium_wasteland =
	{
		PROC_MAP_BIOME_TIBERIUM_WASTELAND, PROC_MAP_HYDROLOGY_NONE, "tiberium_wasteland", "cracked_arid_wasteland_and_contamination", "industrial_ruins",
		112, 91, 57, 0.42F, 0.34F, 0.20F,
		205.0F, 19.0F, 92.0F, 8.5F, 34.0F, 3.4F, 36.0F,
		210, 8.5F, 28, 27.0F, false
	};
	static const ProcMapBiomeProfile islands =
	{
		PROC_MAP_BIOME_TROPICAL, PROC_MAP_HYDROLOGY_ARCHIPELAGO, "tropical_archipelago", "islands_shallow_sea_and_beaches", "wilderness",
		73, 126, 66, 0.30F, 0.53F, 0.28F,
		175.0F, 11.0F, 82.0F, 4.5F, 36.0F, 1.8F, 24.0F,
		280, 7.0F, 12, 15.0F, false
	};
	static const ProcMapBiomeProfile coastal =
	{
		PROC_MAP_BIOME_TROPICAL, PROC_MAP_HYDROLOGY_COAST, "warm_coast", "coastal_bluffs_beach_and_shallow_sea", "rural",
		104, 130, 72, 0.41F, 0.55F, 0.30F,
		190.0F, 13.0F, 90.0F, 5.5F, 38.0F, 2.1F, 28.0F,
		260, 7.5F, 12, 15.0F, true
	};
	static const ProcMapBiomeProfile lake =
	{
		PROC_MAP_BIOME_FOREST, PROC_MAP_HYDROLOGY_LAKE, "boreal_lake", "wooded_lakeshore_and_shallow_water", "wilderness",
		65, 104, 52, 0.28F, 0.46F, 0.22F,
		185.0F, 13.0F, 88.0F, 5.5F, 40.0F, 2.3F, 28.0F,
		350, 7.0F, 12, 15.0F, false
	};
	static const ProcMapBiomeProfile tropical =
	{
		PROC_MAP_BIOME_TROPICAL, PROC_MAP_HYDROLOGY_RIVER, "tropical_river", "dense_jungle_river_and_clearings", "wilderness",
		48, 120, 55, 0.23F, 0.51F, 0.24F,
		165.0F, 13.0F, 74.0F, 5.8F, 32.0F, 2.4F, 27.0F,
		460, 6.0F, 12, 15.0F, false
	};
	static const ProcMapBiomeProfile badlands =
	{
		PROC_MAP_BIOME_BADLANDS, PROC_MAP_HYDROLOGY_NONE, "continental_badlands", "mesas_canyons_and_major_cliffs", "wilderness",
		143, 91, 55, 0.56F, 0.34F, 0.19F,
		225.0F, 17.0F, 92.0F, 7.0F, 38.0F, 2.5F, 42.0F,
		125, 10.0F, 12, 15.0F, true
	};
	static const ProcMapBiomeProfile volcanic =
	{
		PROC_MAP_BIOME_VOLCANIC, PROC_MAP_HYDROLOGY_NONE, "volcanic", "dark_lava_fields_craters_and_ridges", "wilderness",
		67, 58, 52, 0.26F, 0.23F, 0.20F,
		190.0F, 18.0F, 82.0F, 8.0F, 31.0F, 3.2F, 39.0F,
		95, 11.0F, 12, 15.0F, true
	};
	static const ProcMapBiomeProfile alpine =
	{
		PROC_MAP_BIOME_ALPINE, PROC_MAP_HYDROLOGY_NONE, "alpine", "mountain_spines_cliffs_and_conifers", "wilderness",
		145, 151, 139, 0.55F, 0.60F, 0.54F,
		175.0F, 18.0F, 78.0F, 7.5F, 34.0F, 3.0F, 45.0F,
		245, 8.0F, 12, 15.0F, true
	};
	static const ProcMapBiomeProfile urban =
	{
		PROC_MAP_BIOME_URBAN, PROC_MAP_HYDROLOGY_NONE, "temperate_urban", "rolling_city_approaches_and_civic_blocks", "dense_urban",
		102, 104, 96, 0.40F, 0.41F, 0.38F,
		230.0F, 7.0F, 116.0F, 3.0F, 54.0F, 1.1F, 24.0F,
		90, 10.0F, 12, 15.0F, false
	};
	static const ProcMapBiomeProfile suburban =
	{
		PROC_MAP_BIOME_SUBURBAN, PROC_MAP_HYDROLOGY_NONE, "temperate_suburban", "rolling_green_belts_roads_and_small_settlements", "suburban",
		82, 112, 67, 0.33F, 0.48F, 0.27F,
		215.0F, 9.0F, 104.0F, 4.0F, 48.0F, 1.5F, 25.0F,
		190, 8.0F, 12, 15.0F, false
	};

	if (::lstrcmpi (biome, "desert") == 0) {
		return desert;
	}
	if (::lstrcmpi (biome, "snow") == 0) {
		return snow;
	}
	if (::lstrcmpi (biome, "tiberium") == 0) {
		return tiberium_wasteland;
	}
	if (::lstrcmpi (biome, "islands") == 0) {
		return islands;
	}
	if (::lstrcmpi (biome, "coastal") == 0) {
		return coastal;
	}
	if (::lstrcmpi (biome, "lake") == 0) {
		return lake;
	}
	if (::lstrcmpi (biome, "tropical") == 0) {
		return tropical;
	}
	if (::lstrcmpi (biome, "badlands") == 0) {
		return badlands;
	}
	if (::lstrcmpi (biome, "volcanic") == 0) {
		return volcanic;
	}
	if (::lstrcmpi (biome, "alpine") == 0) {
		return alpine;
	}
	if (::lstrcmpi (biome, "urban") == 0) {
		return urban;
	}
	if (::lstrcmpi (biome, "suburban") == 0) {
		return suburban;
	}
	return forest;
}


LPCTSTR
Get_Hydrology_Name (ProcMapHydrologyKind hydrology)
{
	switch (hydrology) {
		case PROC_MAP_HYDROLOGY_RIVER: return "river";
		case PROC_MAP_HYDROLOGY_LAKE: return "lake";
		case PROC_MAP_HYDROLOGY_COAST: return "coast";
		case PROC_MAP_HYDROLOGY_ARCHIPELAGO: return "archipelago";
		default: return "dry";
	}
}


void
Transform_Layout_Point (float source_x, float source_y, float &world_x, float &world_y)
{
	const float scaled_x = source_x * ProcMapWorld.AxialScale;
	const float scaled_y = source_y * ProcMapWorld.LateralScale;
	const float cosine = static_cast<float> (::cos (ProcMapWorld.Rotation));
	const float sine = static_cast<float> (::sin (ProcMapWorld.Rotation));
	world_x = (scaled_x * cosine) - (scaled_y * sine);
	world_y = (scaled_x * sine) + (scaled_y * cosine);
}


void
Transform_Base_Offset (float source_x, float source_y, float &world_x, float &world_y)
{
	const float cosine = static_cast<float> (::cos (ProcMapWorld.Rotation));
	const float sine = static_cast<float> (::sin (ProcMapWorld.Rotation));
	world_x = (source_x * cosine) - (source_y * sine);
	world_y = (source_x * sine) + (source_y * cosine);
}


void
Get_Module_World_Point (const ProcMap::ModuleInstance &instance, float &world_x, float &world_y)
{
	Transform_Layout_Point (instance.GridX * 64.0F, instance.GridY * 64.0F, world_x, world_y);
}


void
Configure_Procedural_Routes (const ProcMap::LayoutResult &layout)
{
	ProcMapRouteSegments.clear ();
	std::map<std::pair<int, int>, const ProcMap::ModuleInstance *> cells;
	for (std::size_t index = 0; index < layout.Instances.size (); index ++) {
		const ProcMap::ModuleInstance &instance = layout.Instances[index];
		cells[std::make_pair (instance.GridX, instance.GridY)] = &instance;
	}
	for (std::size_t index = 0; index < layout.Instances.size (); index ++) {
		const ProcMap::ModuleInstance &instance = layout.Instances[index];
		const int offsets[2][2] = { { 1, 0 }, { 0, 1 } };
		for (int direction = 0; direction < 2; direction ++) {
			const std::pair<int, int> cell = std::make_pair (
				instance.GridX + offsets[direction][0], instance.GridY + offsets[direction][1]);
			std::map<std::pair<int, int>, const ProcMap::ModuleInstance *>::const_iterator found = cells.find (cell);
			if (found == cells.end ()) {
				continue;
			}
			ProcMapRouteSegment segment;
			Get_Module_World_Point (instance, segment.StartX, segment.StartY);
			Get_Module_World_Point (*found->second, segment.EndX, segment.EndY);
			ProcMapRouteSegments.push_back (segment);
		}
	}
}


void
Get_Slot_World_Point (const ProcMap::GameplaySlot &slot, float &world_x, float &world_y)
{
	Transform_Layout_Point (slot.WorldXMillimetres / 1000.0F,
		slot.WorldYMillimetres / 1000.0F, world_x, world_y);
}


void
Configure_Terrain_Bounds (const ProcMap::LayoutResult &layout)
{
	float required_x = 416.0F;
	float required_y = 320.0F;
	for (std::size_t index = 0; index < layout.Instances.size (); index ++) {
		const ProcMap::ModuleInstance &instance = layout.Instances[index];
		float world_x = 0.0F;
		float world_y = 0.0F;
		Get_Module_World_Point (instance, world_x, world_y);
		required_x = max (required_x, static_cast<float> (::fabs (world_x)) + 96.0F);
		required_y = max (required_y, static_cast<float> (::fabs (world_y)) + 112.0F);
	}
	for (std::size_t index = 0; index < layout.Slots.size (); index ++) {
		const ProcMap::GameplaySlot &slot = layout.Slots[index];
		if (slot.Kind != ProcMap::SlotKind::Building) {
			continue;
		}
		float world_x = 0.0F;
		float world_y = 0.0F;
		Get_Slot_World_Point (slot, world_x, world_y);
		required_x = max (required_x, static_cast<float> (::fabs (world_x)) + 140.0F);
		required_y = max (required_y, static_cast<float> (::fabs (world_y)) + 140.0F);
	}
	for (int index = 0; index < ProcMapWorld.SettlementCount; index ++) {
		const ProcMapWorldPlan::SettlementPlan &settlement = ProcMapWorld.Settlements[index];
		required_x = max (required_x, static_cast<float> (::fabs (settlement.CenterX)) + settlement.Radius + 40.0F);
		required_y = max (required_y, static_cast<float> (::fabs (settlement.CenterY)) + settlement.Radius + 40.0F);
	}
	const float half_width = static_cast<float> (::ceil (required_x / 16.0F)) * 16.0F;
	const float half_height = static_cast<float> (::ceil (required_y / 16.0F)) * 16.0F;
	ProcMapTerrainMinimumX = -half_width;
	ProcMapTerrainMaximumX = half_width;
	ProcMapTerrainMinimumY = -half_height;
	ProcMapTerrainMaximumY = half_height;
}


CString
Make_ProcMap_Asset_Name (LPCTSTR prefix, LPCTSTR extension = "")
{
	CString name;
	name.Format ("%s%s%s", prefix, (LPCTSTR)ProcMapAssetSuffix, extension);
	return name;
}

class ProcMapRandomClass
{
public:
	explicit ProcMapRandomClass (std::uint64_t seed)
		: State (seed != 0 ? seed : 0x9E3779B97F4A7C15ULL)
	{
	}

	std::uint32_t Next (void)
	{
		State ^= State >> 12;
		State ^= State << 25;
		State ^= State >> 27;
		return static_cast<std::uint32_t> ((State * 2685821657736338717ULL) >> 32);
	}

	float Range (float minimum, float maximum)
	{
		const float fraction = static_cast<float> (Next ()) / 4294967295.0F;
		return minimum + ((maximum - minimum) * fraction);
	}

private:
	std::uint64_t State;
};


struct ProcMapAtmosphereProfile
{
	LPCTSTR Name;
	unsigned Hours;
	unsigned Minutes;
	float CloudCover;
	float CloudGloominess;
	float SkyTint;
	Vector3 FogColor;
	float FogStart;
	float FogEnd;
	Vector3 AmbientLight;
	float WindHeading;
	float WindSpeed;
	float WindVariability;
	float RainDensity;
	float SnowDensity;
	float AshDensity;
};


float
Clamp_Atmosphere_Unit (float value)
{
	return max (0.0F, min (1.0F, value));
}


ProcMapAtmosphereProfile
Get_Atmosphere_Profile (const ProcMapBiomeProfile &biome_profile, std::uint64_t seed)
{
	ProcMapAtmosphereProfile profile =
	{
		"temperate_clouds", 13, 30, 0.50F, 0.28F, 0.18F,
		Vector3 (0.58F, 0.66F, 0.60F), 300.0F, 980.0F,
		Vector3 (0.38F, 0.42F, 0.35F), 220.0F, 1.6F, 0.35F,
		0.0F, 0.0F, 0.0F
	};

	if (biome_profile.Kind == PROC_MAP_BIOME_DESERT) {
		profile.Name = "sun_bleached_dust_haze";
		profile.Hours = 16;
		profile.Minutes = 10;
		profile.CloudCover = 0.18F;
		profile.CloudGloominess = 0.10F;
		profile.SkyTint = 0.46F;
		profile.FogColor.Set (0.68F, 0.56F, 0.38F);
		profile.FogStart = 390.0F;
		profile.FogEnd = 1080.0F;
		profile.AmbientLight.Set (0.48F, 0.42F, 0.31F);
		profile.WindSpeed = 3.8F;
		profile.WindVariability = 0.58F;
	} else if (biome_profile.Kind == PROC_MAP_BIOME_SNOW) {
		profile.Name = "cold_overcast";
		profile.Hours = 11;
		profile.Minutes = 20;
		profile.CloudCover = 0.76F;
		profile.CloudGloominess = 0.50F;
		profile.SkyTint = 0.20F;
		profile.FogColor.Set (0.72F, 0.79F, 0.83F);
		profile.FogStart = 220.0F;
		profile.FogEnd = 820.0F;
		profile.AmbientLight.Set (0.47F, 0.51F, 0.55F);
		profile.WindSpeed = 2.4F;
		profile.WindVariability = 0.48F;
		profile.SnowDensity = 4.0F;
	} else if (biome_profile.Kind == PROC_MAP_BIOME_TIBERIUM_WASTELAND) {
		profile.Name = "poisoned_dust_haze";
		profile.Hours = 16;
		profile.Minutes = 35;
		profile.CloudCover = 0.92F;
		profile.CloudGloominess = 0.80F;
		profile.SkyTint = 0.78F;
		profile.FogColor.Set (0.37F, 0.40F, 0.20F);
		profile.FogStart = 55.0F;
		profile.FogEnd = 640.0F;
		profile.AmbientLight.Set (0.33F, 0.35F, 0.22F);
		profile.WindSpeed = 3.4F;
		profile.WindVariability = 0.70F;
		profile.AshDensity = 3.0F;
	} else if (biome_profile.Kind == PROC_MAP_BIOME_VOLCANIC) {
		profile.Name = "volcanic_ash_overcast";
		profile.Hours = 15;
		profile.Minutes = 45;
		profile.CloudCover = 0.88F;
		profile.CloudGloominess = 0.86F;
		profile.SkyTint = 0.72F;
		profile.FogColor.Set (0.30F, 0.25F, 0.22F);
		profile.FogStart = 90.0F;
		profile.FogEnd = 580.0F;
		profile.AmbientLight.Set (0.30F, 0.25F, 0.22F);
		profile.WindSpeed = 3.0F;
		profile.WindVariability = 0.72F;
		profile.AshDensity = 6.0F;
	} else if (biome_profile.Kind == PROC_MAP_BIOME_BADLANDS) {
		profile.Name = "continental_dust_haze";
		profile.Hours = 17;
		profile.Minutes = 5;
		profile.CloudCover = 0.32F;
		profile.CloudGloominess = 0.22F;
		profile.SkyTint = 0.55F;
		profile.FogColor.Set (0.60F, 0.42F, 0.29F);
		profile.FogStart = 320.0F;
		profile.FogEnd = 960.0F;
		profile.AmbientLight.Set (0.43F, 0.33F, 0.27F);
		profile.WindSpeed = 4.2F;
		profile.WindVariability = 0.68F;
	} else if (biome_profile.Kind == PROC_MAP_BIOME_ALPINE) {
		profile.Name = "high_altitude_clouds";
		profile.Hours = 10;
		profile.Minutes = 40;
		profile.CloudCover = 0.58F;
		profile.CloudGloominess = 0.32F;
		profile.SkyTint = 0.16F;
		profile.FogColor.Set (0.68F, 0.75F, 0.78F);
		profile.FogStart = 260.0F;
		profile.FogEnd = 920.0F;
		profile.AmbientLight.Set (0.43F, 0.47F, 0.48F);
		profile.WindSpeed = 4.6F;
		profile.WindVariability = 0.62F;
	} else if (biome_profile.Hydrology == PROC_MAP_HYDROLOGY_ARCHIPELAGO ||
		biome_profile.Hydrology == PROC_MAP_HYDROLOGY_COAST)
	{
		profile.Name = "marine_cumulus";
		profile.Hours = 14;
		profile.Minutes = 15;
		profile.CloudCover = 0.42F;
		profile.CloudGloominess = 0.16F;
		profile.SkyTint = 0.12F;
		profile.FogColor.Set (0.58F, 0.72F, 0.75F);
		profile.FogStart = 460.0F;
		profile.FogEnd = 1180.0F;
		profile.AmbientLight.Set (0.46F, 0.52F, 0.49F);
		profile.WindSpeed = 3.6F;
		profile.WindVariability = 0.52F;
	} else if (biome_profile.Hydrology == PROC_MAP_HYDROLOGY_LAKE) {
		profile.Name = "cool_lakeside_mist";
		profile.Hours = 9;
		profile.Minutes = 35;
		profile.CloudCover = 0.57F;
		profile.CloudGloominess = 0.30F;
		profile.SkyTint = 0.14F;
		profile.FogColor.Set (0.58F, 0.68F, 0.66F);
		profile.FogStart = 180.0F;
		profile.FogEnd = 760.0F;
		profile.AmbientLight.Set (0.39F, 0.45F, 0.40F);
		profile.WindSpeed = 1.2F;
		profile.WindVariability = 0.30F;
	} else if (biome_profile.Kind == PROC_MAP_BIOME_TROPICAL) {
		profile.Name = "humid_storm_build_up";
		profile.Hours = 13;
		profile.Minutes = 50;
		profile.CloudCover = 0.70F;
		profile.CloudGloominess = 0.38F;
		profile.SkyTint = 0.15F;
		profile.FogColor.Set (0.48F, 0.64F, 0.57F);
		profile.FogStart = 260.0F;
		profile.FogEnd = 840.0F;
		profile.AmbientLight.Set (0.37F, 0.48F, 0.39F);
		profile.WindSpeed = 2.0F;
		profile.WindVariability = 0.55F;
		profile.RainDensity = 3.0F;
	}

	std::uint64_t atmosphere_seed = seed ^ 0xA7F04D91C6B235E9ULL;
	for (LPCTSTR character = biome_profile.Name; character[0] != 0; character ++) {
		atmosphere_seed = (atmosphere_seed * 1099511628211ULL) ^
			static_cast<unsigned char> (character[0]);
	}
	ProcMapRandomClass random (atmosphere_seed);
	int minutes = static_cast<int> ((profile.Hours * 60U) + profile.Minutes) +
		static_cast<int> (random.Next () % 61U) - 30;
	minutes = (minutes + (24 * 60)) % (24 * 60);
	profile.Hours = static_cast<unsigned> (minutes / 60);
	profile.Minutes = static_cast<unsigned> (minutes % 60);
	profile.CloudCover = Clamp_Atmosphere_Unit (profile.CloudCover + random.Range (-0.06F, 0.06F));
	profile.CloudGloominess = Clamp_Atmosphere_Unit (profile.CloudGloominess + random.Range (-0.05F, 0.05F));
	profile.SkyTint = Clamp_Atmosphere_Unit (profile.SkyTint + random.Range (-0.04F, 0.04F));
	profile.FogStart *= random.Range (0.94F, 1.06F);
	profile.FogEnd *= random.Range (0.94F, 1.06F);
	profile.WindHeading = random.Range (0.0F, 359.9F);
	profile.WindSpeed *= random.Range (0.82F, 1.18F);
	profile.RainDensity *= random.Range (0.85F, 1.15F);
	profile.SnowDensity *= random.Range (0.85F, 1.15F);
	profile.AshDensity *= random.Range (0.85F, 1.15F);
	return profile;
}


bool
Configure_Atmosphere (const ProcMapAtmosphereProfile &profile, CString &error)
{
	if (!BackgroundMgrClass::Set_Time_Of_Day (profile.Hours, profile.Minutes) ||
		!BackgroundMgrClass::Set_Clouds (profile.CloudCover, profile.CloudGloominess) ||
		!BackgroundMgrClass::Set_Sky_Tint (profile.SkyTint) ||
		!WeatherMgrClass::Set_Fog_Range (profile.FogStart, profile.FogEnd) ||
		!WeatherMgrClass::Set_Wind (profile.WindHeading, profile.WindSpeed, profile.WindVariability) ||
		!WeatherMgrClass::Set_Precipitation (WeatherMgrClass::PRECIPITATION_RAIN, profile.RainDensity) ||
		!WeatherMgrClass::Set_Precipitation (WeatherMgrClass::PRECIPITATION_SNOW, profile.SnowDensity) ||
		!WeatherMgrClass::Set_Precipitation (WeatherMgrClass::PRECIPITATION_ASH, profile.AshDensity))
	{
		error.Format ("could not apply atmosphere profile: %s", profile.Name);
		return false;
	}

	BackgroundMgrClass::Set_Light_Source_Type (BackgroundMgrClass::LIGHT_SOURCE_TYPE_SUN);
	WeatherMgrClass::Set_Fog_Enable (true);
	::Get_Scene_Editor ()->Set_Fog_Enable (true);
	::Get_Scene_Editor ()->Set_Fog_Color (profile.FogColor);
	::Get_Scene_Editor ()->Set_Ambient_Light (profile.AmbientLight);
	::Get_Scene_Editor ()->Update_Lighting ();
	return true;
}


class ProcMapTerrainMeshModelClass : public MeshModelClass
{
public:
	TriIndex *Get_Mutable_Polygon_Array (void)
	{
		return get_polys ();
	}

	void Set_W3D_Attributes (std::uint32_t attributes)
	{
		W3dAttributes = attributes;
	}

	void Compute_Geometry_Bounds (void)
	{
		Compute_Bounds (NULL);
	}

	void Install_Texture_Coordinates (Vector2 *coordinates, int count)
	{
		CurMatDesc->Install_UV_Array (0, 0, coordinates, count);
	}

	void Compute_Lighting_Normals (void)
	{
		Compute_Vertex_Normals (get_vert_normals ());
	}
};


Matrix3D
Make_Transform (float x, float y, float z, float rotation)
{
	Matrix3D transform (1);
	transform.Rotate_Z (rotation);
	transform.Set_Translation (Vector3 (x, y, z));
	return transform;
}


NodeClass *
Create_Preset_Node (LPCTSTR preset_name, const Matrix3D &transform, CString &error)
{
	PresetClass *preset = PresetMgrClass::Find_Preset (preset_name);
	if (preset == NULL) {
		error.Format ("required preset is missing: %s", preset_name);
		return NULL;
	}

	Matrix3D mutable_transform = transform;
	NodeClass *node = ::Get_Scene_Editor ()->Create_Node (preset, &mutable_transform, 0, true);
	if (node == NULL) {
		error.Format ("could not create node from preset: %s", preset_name);
	}

	return node;
}


NodeClass *
Create_Typed_Preset_Node (uint32 class_id, LPCTSTR preset_name, const Matrix3D &transform, CString &error)
{
	PresetClass *preset = NULL;
	for (PresetClass *candidate = PresetMgrClass::Get_First (); candidate != NULL;
		candidate = PresetMgrClass::Get_Next (candidate))
	{
		if (candidate->Get_Class_ID () == class_id && ::lstrcmpi (candidate->Get_Name (), preset_name) == 0) {
			preset = candidate;
			break;
		}
	}
	if (preset == NULL) {
		error.Format ("required typed preset is missing: %s (class %u)", preset_name, class_id);
		return NULL;
	}

	Matrix3D mutable_transform = transform;
	NodeClass *node = ::Get_Scene_Editor ()->Create_Node (preset, &mutable_transform, 0, true);
	if (node == NULL) {
		error.Format ("could not create node from typed preset: %s (class %u)", preset_name, class_id);
	}

	return node;
}


int
Count_Renderable_Models (NodeClass *node)
{
	if (node == NULL) {
		return 0;
	}

	int count = node->Peek_Render_Obj () != NULL ? 1 : 0;
	TerrainNodeClass *terrain_node = node->As_TerrainNodeClass ();
	if (terrain_node != NULL) {
		for (int index = 0; index < terrain_node->Get_Sub_Node_Count (); index ++) {
			count += Count_Renderable_Models (terrain_node->Get_Sub_Node (index));
		}
	}

	return count;
}


int
Count_Distinct_Direct_Terrain_Proxy_Locations (TerrainNodeClass *terrain_node)
{
	if (terrain_node == NULL) {
		return 0;
	}

	std::vector<Vector3> locations;
	for (int index = 0; index < terrain_node->Get_Sub_Node_Count (); index ++) {
		NodeClass *sub_node = terrain_node->Get_Sub_Node (index);
		TerrainNodeClass *proxy = sub_node != NULL ? sub_node->As_TerrainNodeClass () : NULL;
		if (proxy == NULL || !sub_node->Is_Proxied ()) {
			continue;
		}

		Vector3 location;
		proxy->Get_Transform ().Get_Translation (&location);
		bool duplicate = false;
		for (std::size_t location_index = 0; location_index < locations.size (); location_index ++) {
			const Vector3 delta = location - locations[location_index];
			if ((delta.X * delta.X) + (delta.Y * delta.Y) < 1.0F) {
				duplicate = true;
				break;
			}
		}
		if (!duplicate) {
			locations.push_back (location);
		}
	}

	return static_cast<int> (locations.size ());
}


int
Count_Purchase_Terminal_Proxies (NodeClass *node)
{
	if (node == NULL) {
		return 0;
	}

	int count = 0;
	PresetClass *preset = node->Get_Preset ();
	if (preset != NULL && node->Is_Proxied ()) {
		CString name = preset->Get_Name ();
		name.MakeUpper ();
		PlayerTerminalClass::TYPE expected_type = PlayerTerminalClass::TYPE_NONE;
		if (name == "PCT_ZONE_GDI") {
			expected_type = PlayerTerminalClass::TYPE_GDI;
		} else if (name == "PCT_ZONE_NOD") {
			expected_type = PlayerTerminalClass::TYPE_NOD;
		}
		ObjectNodeClass *object_node = node->As_ObjectNodeClass ();
		PhysicalGameObj *physical_object = object_node != NULL ? object_node->Peek_Game_Obj () : NULL;
		SimpleGameObj *simple_object = physical_object != NULL ? physical_object->As_SimpleGameObj () : NULL;
		if (expected_type != PlayerTerminalClass::TYPE_NONE && simple_object != NULL &&
			simple_object->Get_Definition ().Get_Player_Terminal_Type () == expected_type)
		{
			count ++;
			if (expected_type == PlayerTerminalClass::TYPE_GDI) {
				ProcMapGDITerminalProxyCount ++;
			} else {
				ProcMapNodTerminalProxyCount ++;
			}
		}
	}
	for (int index = 0; index < node->Get_Sub_Node_Count (); index ++) {
		count += Count_Purchase_Terminal_Proxies (node->Get_Sub_Node (index));
	}
	return count;
}


void
Get_Biome_Terrain_Color (LPCTSTR biome, Vector3 &color)
{
	const ProcMapBiomeProfile &profile = Get_Biome_Profile (biome);
	color.Set (profile.TerrainRed, profile.TerrainGreen, profile.TerrainBlue);
}


float
Clamp_Unit (float value)
{
	if (value < 0.0F) {
		return 0.0F;
	}
	if (value > 1.0F) {
		return 1.0F;
	}
	return value;
}


float
Smooth_Unit (float value)
{
	value = Clamp_Unit (value);
	return value * value * (3.0F - (2.0F * value));
}


std::uint32_t
Terrain_Hash (std::uint64_t seed, int x, int y)
{
	std::uint64_t value = seed;
	value ^= static_cast<std::uint64_t> (static_cast<std::int64_t> (x)) * 0x9E3779B185EBCA87ULL;
	value ^= static_cast<std::uint64_t> (static_cast<std::int64_t> (y)) * 0xC2B2AE3D27D4EB4FULL;
	value ^= value >> 30;
	value *= 0xBF58476D1CE4E5B9ULL;
	value ^= value >> 27;
	value *= 0x94D049BB133111EBULL;
	value ^= value >> 31;
	return static_cast<std::uint32_t> (value >> 32);
}


float
Seeded_Terrain_Range (std::uint64_t seed, std::uint64_t salt, int index,
	float minimum_value, float maximum_value)
{
	const std::uint32_t value = Terrain_Hash (seed ^ salt, index, (index * 37) + 11);
	const float unit = static_cast<float> (value) / 4294967295.0F;
	return minimum_value + ((maximum_value - minimum_value) * unit);
}


void
Configure_World_Transform (std::uint64_t seed)
{
	const std::uint32_t variation = Terrain_Hash (seed ^ 0x6C44198CULL, 0, 0);
	ProcMapWorld.Rotation = static_cast<float> (variation % 8) * (PROC_MAP_PI * 0.25F);
	ProcMapWorld.AxialScale = 0.88F + (static_cast<float> ((variation >> 4) % 5) * 0.08F);
	ProcMapWorld.LateralScale = 0.86F + (static_cast<float> ((variation >> 8) % 5) * 0.07F);
	ProcMapWorld.AxialScale *= ProcMapOptions.WorldScale;
	ProcMapWorld.LateralScale *= ProcMapOptions.WorldScale;
	ProcMapWorld.BaseElevation = -3.0F + (static_cast<float> ((variation >> 12) % 4) * 2.5F);
	ProcMapWorld.CrossingCount = 0;
	ProcMapWorld.EcologyClusterCount = max (2, static_cast<int> (
		(5 + static_cast<int> ((variation >> 16) % 5)) * ProcMapOptions.PropScale));
	ProcMapWorld.SettlementCount = 0;
}


void
Configure_Terrain_Composition (std::uint64_t seed)
{
	const std::uint32_t variation = Terrain_Hash (seed ^ 0x49A3C28DULL, 0, 0);
	const float angular_step = PROC_MAP_PI / 16.0F;
	ProcMapWorld.TerrainRotation = ProcMapWorld.Rotation +
		(static_cast<float> (variation % 16U) * angular_step);
	ProcMapWorld.TerrainScaleX = 0.72F + (static_cast<float> ((variation >> 4) % 7U) * 0.11F);
	ProcMapWorld.TerrainScaleY = 0.74F + (static_cast<float> ((variation >> 8) % 7U) * 0.10F);
	ProcMapWorld.TerrainWarpStrength = 20.0F +
		(static_cast<float> ((variation >> 12) % 7U) * 6.0F);
	ProcMapWorld.RouteInnerWidth = 15.0F +
		(static_cast<float> ((variation >> 16) % 5U) * 2.0F);
	ProcMapWorld.RouteOuterWidth = ProcMapWorld.RouteInnerWidth + 14.0F +
		(static_cast<float> ((variation >> 19) % 4U) * 3.0F);
	ProcMapWorld.RouteCarveDepth = 0.30F +
		(static_cast<float> ((variation >> 21) % 6U) * 0.25F);
	ProcMapWorld.TerrainLandmarkCount = 3 + static_cast<int> ((variation >> 24) % 6U);
	for (int index = 0; index < ProcMapWorld.TerrainLandmarkCount; index ++) {
		ProcMapWorldPlan::TerrainLandmarkPlan &landmark = ProcMapWorld.TerrainLandmarks[index];
		landmark.CenterX = Seeded_Terrain_Range (seed, 0xD0E89D2DULL, index, -286.0F, 286.0F);
		landmark.CenterY = Seeded_Terrain_Range (seed, 0xA8F15D67ULL, index, -252.0F, 252.0F);
		landmark.RadiusX = Seeded_Terrain_Range (seed, 0x734C51A9ULL, index, 48.0F, 118.0F);
		landmark.RadiusY = Seeded_Terrain_Range (seed, 0x91E72B4FULL, index, 42.0F, 126.0F);
		landmark.Height = Seeded_Terrain_Range (seed, 0xC35A8E91ULL, index, 13.0F, 34.0F);
	}
}


void
Transform_Terrain_Point (float world_x, float world_y, float &terrain_x, float &terrain_y)
{
	const float cosine = static_cast<float> (::cos (ProcMapWorld.TerrainRotation));
	const float sine = static_cast<float> (::sin (ProcMapWorld.TerrainRotation));
	terrain_x = ((world_x * cosine) + (world_y * sine)) / ProcMapWorld.TerrainScaleX;
	terrain_y = ((-world_x * sine) + (world_y * cosine)) / ProcMapWorld.TerrainScaleY;
}


LPCTSTR
Get_Base_Axis_Name ()
{
	static LPCTSTR names[8] =
	{
		"west_east", "southwest_northeast", "south_north", "southeast_northwest",
		"east_west", "northeast_southwest", "north_south", "northwest_southeast"
	};
	const int index = static_cast<int> ((ProcMapWorld.Rotation / (PROC_MAP_PI * 0.25F)) + 0.5F) & 7;
	return names[index];
}


void
Get_Base_Centers (const ProcMap::LayoutResult &layout, float &gdi_x, float &gdi_y,
	float &nod_x, float &nod_y)
{
	gdi_x = -308.0F;
	gdi_y = 0.0F;
	nod_x = 308.0F;
	nod_y = 0.0F;
	for (std::size_t index = 0; index < layout.Slots.size (); index ++) {
		const ProcMap::GameplaySlot &slot = layout.Slots[index];
		if (slot.Kind != ProcMap::SlotKind::Building) {
			continue;
		}
		float world_x = 0.0F;
		float world_y = 0.0F;
		Get_Slot_World_Point (slot, world_x, world_y);
		if (slot.Team == ProcMap::Faction::GDI) {
			gdi_x = world_x;
			gdi_y = world_y;
		} else if (slot.Team == ProcMap::Faction::Nod) {
			nod_x = world_x;
			nod_y = world_y;
		}
	}
}


void
Get_Seeded_Field_Centers (const ProcMap::LayoutResult &layout, std::uint64_t seed,
	float &gdi_x, float &gdi_y, float &nod_x, float &nod_y)
{
	float gdi_base_x = 0.0F;
	float gdi_base_y = 0.0F;
	float nod_base_x = 0.0F;
	float nod_base_y = 0.0F;
	Get_Base_Centers (layout, gdi_base_x, gdi_base_y, nod_base_x, nod_base_y);
	const std::uint32_t variation = Terrain_Hash (seed ^ 0x243185BEULL, 0, 0);
	const float inward = 100.0F + ((variation % 3) * 18.0F);
	const float lateral = 58.0F + (((variation >> 3) % 3) * 24.0F);
	const float side = (variation & 0x40) != 0 ? 1.0F : -1.0F;
	float axis_x = nod_base_x - gdi_base_x;
	float axis_y = nod_base_y - gdi_base_y;
	const float axis_length = static_cast<float> (::sqrt ((axis_x * axis_x) + (axis_y * axis_y)));
	if (axis_length > 0.001F) {
		axis_x /= axis_length;
		axis_y /= axis_length;
	} else {
		axis_x = 1.0F;
		axis_y = 0.0F;
	}
	const float lateral_x = -axis_y;
	const float lateral_y = axis_x;
	gdi_x = gdi_base_x + (axis_x * inward) + (lateral_x * lateral * side);
	gdi_y = gdi_base_y + (axis_y * inward) + (lateral_y * lateral * side);
	nod_x = nod_base_x - (axis_x * inward) - (lateral_x * lateral * side);
	nod_y = nod_base_y - (axis_y * inward) - (lateral_y * lateral * side);
}


LPCTSTR
Get_Crossing_Kind_Name (ProcMapCrossingKind kind)
{
	switch (kind) {
		case PROC_MAP_CROSSING_BRIDGE: return "bridge";
		case PROC_MAP_CROSSING_CAUSEWAY: return "causeway";
		case PROC_MAP_CROSSING_FORD: return "ford";
		case PROC_MAP_CROSSING_CLIFF_ROAD: return "cliff_road";
		case PROC_MAP_CROSSING_TUNNEL: return "tunnel";
		default: return "overpass";
	}
}


bool
Crossing_Uses_Mesh (ProcMapCrossingKind kind)
{
	return kind == PROC_MAP_CROSSING_BRIDGE || kind == PROC_MAP_CROSSING_OVERPASS;
}


float
Distance_To_Crossing (const ProcMapCrossingPlan &crossing, float x, float y)
{
	const float relative_x = x - crossing.CenterX;
	const float relative_y = y - crossing.CenterY;
	const float along = (relative_x * crossing.AxisX) + (relative_y * crossing.AxisY);
	const float clamped_along = max (-crossing.HalfLength, min (crossing.HalfLength, along));
	const float nearest_x = crossing.CenterX + (crossing.AxisX * clamped_along);
	const float nearest_y = crossing.CenterY + (crossing.AxisY * clamped_along);
	const float delta_x = x - nearest_x;
	const float delta_y = y - nearest_y;
	return static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
}


void
Configure_Crossings (const ProcMap::LayoutResult &layout, std::uint64_t seed,
	const ProcMapBiomeProfile &profile)
{
	float gdi_x = 0.0F;
	float gdi_y = 0.0F;
	float nod_x = 0.0F;
	float nod_y = 0.0F;
	Get_Base_Centers (layout, gdi_x, gdi_y, nod_x, nod_y);
	float axis_x = nod_x - gdi_x;
	float axis_y = nod_y - gdi_y;
	const float axis_length = static_cast<float> (::sqrt ((axis_x * axis_x) + (axis_y * axis_y)));
	if (axis_length > 0.001F) {
		axis_x /= axis_length;
		axis_y /= axis_length;
	} else {
		axis_x = 1.0F;
		axis_y = 0.0F;
	}
	const float lateral_x = -axis_y;
	const float lateral_y = axis_x;
	const float middle_x = (gdi_x + nod_x) * 0.5F;
	const float middle_y = (gdi_y + nod_y) * 0.5F;
	const std::uint32_t variation = Terrain_Hash (seed ^ 0x5BE0CD19ULL, 0, 0);
	const bool tunnel_eligible = profile.Kind == PROC_MAP_BIOME_DESERT ||
		profile.Kind == PROC_MAP_BIOME_TIBERIUM_WASTELAND ||
		profile.Kind == PROC_MAP_BIOME_BADLANDS || profile.Kind == PROC_MAP_BIOME_ALPINE;
	const bool use_tunnel = tunnel_eligible &&
		static_cast<int> ((variation >> 12) % 100U) < ProcMapOptions.TunnelChance;
	if (profile.Hydrology == PROC_MAP_HYDROLOGY_ARCHIPELAGO) {
		ProcMapWorld.CrossingCount = 2;
	} else if (profile.Hydrology != PROC_MAP_HYDROLOGY_NONE) {
		ProcMapWorld.CrossingCount = 1 + static_cast<int> (variation % 2);
	} else {
		ProcMapWorld.CrossingCount = static_cast<int> (variation % 3);
		if (use_tunnel && ProcMapWorld.CrossingCount == 0) {
			ProcMapWorld.CrossingCount = 1;
		}
	}
	if (use_tunnel && ProcMapOptions.TunnelChance >= 75 && ProcMapWorld.CrossingCount < 2) {
		ProcMapWorld.CrossingCount = 2;
	}

	for (int index = 0; index < ProcMapWorld.CrossingCount; index ++) {
		ProcMapCrossingPlan &crossing = ProcMapWorld.Crossings[index];
		const float lane = ProcMapWorld.CrossingCount == 1 ? 0.0F :
			(index == 0 ? -104.0F : 104.0F);
		const float jitter = static_cast<float> (static_cast<int> ((variation >> (6 + (index * 5))) % 81) - 40);
		crossing.CenterX = middle_x + (lateral_x * (lane + jitter)) +
			(axis_x * static_cast<float> (static_cast<int> ((variation >> (18 + (index * 3))) % 41) - 20));
		crossing.CenterY = middle_y + (lateral_y * (lane + jitter)) +
			(axis_y * static_cast<float> (static_cast<int> ((variation >> (18 + (index * 3))) % 41) - 20));
		crossing.AxisX = axis_x;
		crossing.AxisY = axis_y;
		crossing.HalfLength = use_tunnel && index == 0 ? 92.0F : 144.0F;
		crossing.HalfWidth = 12.0F;
		if (use_tunnel && (index == 0 || (ProcMapOptions.TunnelChance >= 90 && index == 1))) {
			crossing.Kind = PROC_MAP_CROSSING_TUNNEL;
		} else if (profile.Hydrology == PROC_MAP_HYDROLOGY_ARCHIPELAGO) {
			crossing.Kind = index == 0 ? PROC_MAP_CROSSING_BRIDGE : PROC_MAP_CROSSING_CAUSEWAY;
		} else if (profile.Hydrology == PROC_MAP_HYDROLOGY_RIVER) {
			crossing.Kind = index == 0 ? PROC_MAP_CROSSING_BRIDGE :
				((variation & 0x80000000U) != 0 ? PROC_MAP_CROSSING_FORD : PROC_MAP_CROSSING_CAUSEWAY);
		} else if (profile.Hydrology == PROC_MAP_HYDROLOGY_LAKE) {
			crossing.Kind = index == 0 ? PROC_MAP_CROSSING_CAUSEWAY : PROC_MAP_CROSSING_BRIDGE;
		} else if (profile.Hydrology == PROC_MAP_HYDROLOGY_COAST) {
			crossing.Kind = index == 0 ? PROC_MAP_CROSSING_CLIFF_ROAD : PROC_MAP_CROSSING_CAUSEWAY;
		} else {
			crossing.Kind = (variation & (1U << (index + 1))) != 0 ?
				PROC_MAP_CROSSING_OVERPASS : PROC_MAP_CROSSING_CLIFF_ROAD;
		}
	}
}


void
Configure_Settlements (const ProcMap::LayoutResult &layout, std::uint64_t seed,
	const ProcMapBiomeProfile &profile)
{
	ProcMapWorld.SettlementCount = 0;
	if (profile.Kind != PROC_MAP_BIOME_URBAN && profile.Kind != PROC_MAP_BIOME_SUBURBAN) {
		return;
	}

	float gdi_x = 0.0F;
	float gdi_y = 0.0F;
	float nod_x = 0.0F;
	float nod_y = 0.0F;
	Get_Base_Centers (layout, gdi_x, gdi_y, nod_x, nod_y);
	float axis_x = nod_x - gdi_x;
	float axis_y = nod_y - gdi_y;
	const float axis_length = static_cast<float> (::sqrt ((axis_x * axis_x) + (axis_y * axis_y)));
	if (axis_length > 0.001F) {
		axis_x /= axis_length;
		axis_y /= axis_length;
	}
	const float lateral_x = -axis_y;
	const float lateral_y = axis_x;
	const float middle_x = (gdi_x + nod_x) * 0.5F;
	const float middle_y = (gdi_y + nod_y) * 0.5F;
	const std::uint32_t variation = Terrain_Hash (seed ^ 0xD6E8FEB8ULL, 0, 0);
	const float base_heading = static_cast<float> (::atan2 (axis_y, axis_x));

	if (profile.Kind == PROC_MAP_BIOME_URBAN) {
		static const float axial_offsets[4] = { -128.0F, 122.0F, -72.0F, 78.0F };
		static const float lateral_offsets[4] = { 176.0F, -184.0F, -246.0F, 238.0F };
		ProcMapWorld.SettlementCount = 4;
		for (int index = 0; index < ProcMapWorld.SettlementCount; index ++) {
			ProcMapWorldPlan::SettlementPlan &settlement = ProcMapWorld.Settlements[index];
			settlement.Variant = (index + static_cast<int> (variation % 4U)) % 4;
			const float jitter = static_cast<float> (static_cast<int> (
				(variation >> (4 + (index * 5))) % 31U) - 15);
			settlement.CenterX = middle_x + (axis_x * (axial_offsets[index] + jitter)) +
				(lateral_x * lateral_offsets[index]);
			settlement.CenterY = middle_y + (axis_y * (axial_offsets[index] + jitter)) +
				(lateral_y * lateral_offsets[index]);
			settlement.Heading = base_heading + (((variation >> (22 + index)) & 1U) != 0 ?
				PROC_MAP_PI : 0.0F);
			settlement.Radius = settlement.Variant < 2 ? 116.0F : 102.0F;
		}
	} else {
		ProcMapWorld.SettlementCount = 8;
		for (int index = 0; index < ProcMapWorld.SettlementCount; index ++) {
			ProcMapWorldPlan::SettlementPlan &settlement = ProcMapWorld.Settlements[index];
			const float angle = base_heading + (PROC_MAP_PI * 0.25F * index) +
				(static_cast<float> (static_cast<int> ((variation >> (index * 3)) % 13U) - 6) *
					(PROC_MAP_PI / 180.0F));
			const float radius = 174.0F + static_cast<float> ((variation >> (index * 2)) % 4U) * 24.0F;
			settlement.Variant = (index + static_cast<int> (variation % 4U)) % 4;
			settlement.CenterX = middle_x + (static_cast<float> (::cos (angle)) * radius);
			settlement.CenterY = middle_y + (static_cast<float> (::sin (angle)) * radius);
			settlement.Heading = angle + (PROC_MAP_PI * 0.5F);
			settlement.Radius = 30.0F;
		}
	}
	ProcMapWorld.SettlementCount = max (1, min (8, static_cast<int> (
		ProcMapWorld.SettlementCount * ProcMapOptions.SettlementScale)));
}


float Terrain_Value_Noise (std::uint64_t seed, float x, float y, float scale);
float Clearing_Strength (float distance, float inner_radius, float outer_radius);
void Get_Domain_Warped_Terrain_Point (std::uint64_t seed, float world_x, float world_y,
	float &terrain_x, float &terrain_y);


int
Get_Terrain_Archetype (std::uint64_t seed, LPCTSTR biome)
{
	const ProcMapBiomeProfile &profile = Get_Biome_Profile (biome);
	const std::uint32_t variation = Terrain_Hash (seed ^ 0x9B05688CULL, 0, 0);
	if (profile.Kind == PROC_MAP_BIOME_ALPINE) {
		return 7 + static_cast<int> (variation % 2);
	}
	if (profile.CliffDominant) {
		return 4 + static_cast<int> (variation % 5);
	}
	return static_cast<int> (variation % 10);
}


LPCTSTR
Get_Terrain_Archetype_Name (std::uint64_t seed, LPCTSTR biome)
{
	switch (Get_Terrain_Archetype (seed, biome)) {
		case 0: return "central_basin";
		case 1: return "diagonal_rift";
		case 2: return "twin_highlands";
		case 3: return "broken_ridges";
		case 4: return "escarpment";
		case 5: return "canyonlands";
		case 6: return "mesa_field";
		case 7: return "mountain_spine";
		case 8: return "coastal_bluffs";
		default: return "rolling_plateaus";
	}
}


LPCTSTR
Get_Regional_Palette_Name (std::uint64_t seed, const ProcMapBiomeProfile &profile)
{
	if (ProcMapOptions.Region.CompareNoCase ("auto") != 0) {
		return ProcMapOptions.Region;
	}
	const std::uint32_t variation = Terrain_Hash (seed ^ 0xCBBB9D5DULL, 0, 0) % 3;
	if (profile.Kind == PROC_MAP_BIOME_FOREST) {
		static LPCTSTR names[3] = { "atlantic_temperate", "continental_pine", "pacific_wetland" };
		return names[variation];
	}
	if (profile.Kind == PROC_MAP_BIOME_DESERT) {
		static LPCTSTR names[3] = { "saharan_erg", "sonoran_scrub", "arabian_hamada" };
		return names[variation];
	}
	if (profile.Kind == PROC_MAP_BIOME_SNOW) {
		static LPCTSTR names[3] = { "arctic_tundra", "boreal_winter", "glacial_plateau" };
		return names[variation];
	}
	if (profile.Kind == PROC_MAP_BIOME_TIBERIUM_WASTELAND) {
		static LPCTSTR names[3] = { "poisoned_desert", "industrial_exclusion_zone", "crystal_badlands" };
		return names[variation];
	}
	if (profile.Kind == PROC_MAP_BIOME_TROPICAL) {
		static LPCTSTR names[3] = { "equatorial_jungle", "monsoon_coast", "volcanic_islands" };
		return names[variation];
	}
	if (profile.Kind == PROC_MAP_BIOME_BADLANDS) {
		static LPCTSTR names[3] = { "colorado_plateau", "anatolian_steppe", "australian_outback" };
		return names[variation];
	}
	if (profile.Kind == PROC_MAP_BIOME_VOLCANIC) {
		static LPCTSTR names[3] = { "basalt_caldera", "ash_waste", "obsidian_rift" };
		return names[variation];
	}
	if (profile.Kind == PROC_MAP_BIOME_URBAN) {
		static LPCTSTR names[3] = { "industrial_belt", "continental_city", "coastal_metropolis" };
		return names[variation];
	}
	if (profile.Kind == PROC_MAP_BIOME_SUBURBAN) {
		static LPCTSTR names[3] = { "temperate_suburb", "dry_exurb", "wooded_commuter_belt" };
		return names[variation];
	}
	static LPCTSTR names[3] = { "alpine_valley", "rocky_highland", "himalayan_shelf" };
	return names[variation];
}


float
Terrain_Feature_Falloff (float distance, float radius)
{
	return 1.0F - Smooth_Unit (distance / radius);
}


float
Get_Seeded_Macro_Relief (std::uint64_t seed, LPCTSTR biome, float x, float y)
{
	const int archetype = Get_Terrain_Archetype (seed, biome);
	const std::uint32_t variation = Terrain_Hash (seed ^ 0x1F83D9ABULL, 0, 0);
	const float direction = (variation & 1) != 0 ? 1.0F : -1.0F;
	float terrain_x = 0.0F;
	float terrain_y = 0.0F;
	Get_Domain_Warped_Terrain_Point (seed, x, y, terrain_x, terrain_y);
	x = terrain_x;
	y = terrain_y;
	if (archetype == 0) {
		const ProcMapWorldPlan::TerrainLandmarkPlan &center = ProcMapWorld.TerrainLandmarks[0];
		const float delta_x = x - (center.CenterX * 0.35F);
		const float delta_y = y - (center.CenterY * 0.35F);
		const float distance = static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
		const float radius = 178.0F + (center.RadiusX * 0.55F);
		const float basin = Terrain_Feature_Falloff (distance, radius);
		const float rim = Terrain_Feature_Falloff (::fabs (distance - (radius * 0.86F)), radius * 0.25F);
		return (rim * (5.0F + (center.Height * 0.12F))) - (basin * (9.0F + (center.Height * 0.18F)));
	}
	if (archetype == 1) {
		const float phase = (variation % 6283U) / 1000.0F;
		const float bend = (static_cast<float> (::sin ((y / 96.0F) + phase)) * 58.0F) +
			(static_cast<float> (::sin ((y / 41.0F) - phase)) * 17.0F);
		const float width = 54.0F + static_cast<float> ((variation >> 5) % 43U);
		const float rift_distance = ::fabs (x - (bend * direction));
		const float rift = Terrain_Feature_Falloff (rift_distance, width);
		const float shoulders = Terrain_Feature_Falloff (::fabs (rift_distance - (width + 24.0F)), 42.0F);
		return (shoulders * 9.0F) - (rift * 16.0F);
	}
	if (archetype == 2) {
		float highlands = 0.0F;
		const int count = min (ProcMapWorld.TerrainLandmarkCount, 3);
		for (int index = 0; index < count; index ++) {
			const ProcMapWorldPlan::TerrainLandmarkPlan &landmark = ProcMapWorld.TerrainLandmarks[index];
			const float delta_x = (x - landmark.CenterX) / (landmark.RadiusX * 1.55F);
			const float delta_y = (y - landmark.CenterY) / (landmark.RadiusY * 1.55F);
			const float distance = static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
			highlands = max (highlands, Terrain_Feature_Falloff (distance, 1.0F) * landmark.Height);
		}
		return highlands;
	}

	if (archetype == 3) {
		const float phase = (variation % 6283U) / 1000.0F;
		const float bend = static_cast<float> (::sin ((x / 112.0F) + phase)) * 34.0F;
		const float spacing = 92.0F + static_cast<float> ((variation >> 8) % 61U);
		const float ridge_distance = min (::fabs (y - bend - spacing), ::fabs (y - bend + spacing));
		const float ridge = Terrain_Feature_Falloff (ridge_distance, 70.0F);
		const ProcMapWorldPlan::TerrainLandmarkPlan &first_landmark = ProcMapWorld.TerrainLandmarks[0];
		const ProcMapWorldPlan::TerrainLandmarkPlan &second_landmark = ProcMapWorld.TerrainLandmarks[1];
		const float first_gap_x = x - first_landmark.CenterX;
		const float first_gap_y = y - first_landmark.CenterY;
		const float second_gap_x = x - second_landmark.CenterX;
		const float second_gap_y = y - second_landmark.CenterY;
		const float first_gap = Terrain_Feature_Falloff (
			static_cast<float> (::sqrt ((first_gap_x * first_gap_x) + (first_gap_y * first_gap_y))), 62.0F);
		const float second_gap = Terrain_Feature_Falloff (
			static_cast<float> (::sqrt ((second_gap_x * second_gap_x) + (second_gap_y * second_gap_y))), 62.0F);
		return ridge * (1.0F - max (first_gap, second_gap)) * 13.0F;
	}
	if (archetype == 4) {
		const float phase = (variation % 6283U) / 1000.0F;
		const float waviness = (static_cast<float> (::sin ((y / 104.0F) + phase)) * 42.0F) +
			(static_cast<float> (::sin ((y / 43.0F) - phase)) * 11.0F);
		const float offset = Seeded_Terrain_Range (seed, 0x61C88647ULL, 0, -96.0F, 96.0F);
		const float edge = (x * direction) - waviness - offset;
		return Smooth_Unit ((edge + 30.0F) / 60.0F) *
			Seeded_Terrain_Range (seed, 0xB5297A4DULL, 0, 22.0F, 38.0F);
	}
	if (archetype == 5) {
		const float phase = (variation % 6283U) / 1000.0F;
		const float canyon_center = ((static_cast<float> (::sin ((y / 112.0F) + phase)) * 92.0F) +
			(static_cast<float> (::sin ((y / 47.0F) - (phase * 0.7F))) * 24.0F)) * direction;
		const float canyon_distance = ::fabs (x - canyon_center);
		const float width = 38.0F + static_cast<float> ((variation >> 9) % 35U);
		const float cut = Terrain_Feature_Falloff (canyon_distance, width);
		const float shoulders = Terrain_Feature_Falloff (::fabs (canyon_distance - (width + 22.0F)), 34.0F);
		return (shoulders * 15.0F) - (cut * 21.0F);
	}
	if (archetype == 6) {
		float mesas = 0.0F;
		for (int index = 0; index < ProcMapWorld.TerrainLandmarkCount; index ++) {
			const ProcMapWorldPlan::TerrainLandmarkPlan &landmark = ProcMapWorld.TerrainLandmarks[index];
			const float delta_x = (x - landmark.CenterX) / landmark.RadiusX;
			const float delta_y = (y - landmark.CenterY) / landmark.RadiusY;
			const float distance = static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
			const float edge_noise = Terrain_Value_Noise (seed ^ 0x4CF5AD43ULL,
				x + (index * 71.0F), y - (index * 53.0F), 44.0F) * 0.16F;
			const float mesa = 1.0F - Smooth_Unit ((distance - 0.72F - edge_noise) / 0.28F);
			mesas = max (mesas, mesa * landmark.Height);
		}
		return mesas;
	}
	if (archetype == 7) {
		const float phase = (variation % 6283U) / 1000.0F;
		const float spine_center = (x * 0.18F * direction) +
			(static_cast<float> (::sin ((x / 126.0F) + phase)) * 48.0F);
		const float spine = ::fabs (y - spine_center);
		const float ridge = Terrain_Feature_Falloff (spine, 96.0F);
		const float crest = Terrain_Feature_Falloff (spine, 32.0F);
		float relief = (ridge * 19.0F) + (crest * 20.0F);
		const int count = min (ProcMapWorld.TerrainLandmarkCount, 3);
		for (int index = 0; index < count; index ++) {
			const ProcMapWorldPlan::TerrainLandmarkPlan &landmark = ProcMapWorld.TerrainLandmarks[index];
			const float delta_x = x - landmark.CenterX;
			const float delta_y = y - landmark.CenterY;
			relief += Terrain_Feature_Falloff (static_cast<float> (::sqrt (
				(delta_x * delta_x) + (delta_y * delta_y))), landmark.RadiusX) * (landmark.Height * 0.35F);
		}
		return relief;
	}
	if (archetype == 8) {
		const float phase = (variation % 6283U) / 1000.0F;
		const float bluff_curve = (static_cast<float> (::sin ((x / 126.0F) + phase)) * 46.0F) +
			(static_cast<float> (::sin ((x / 51.0F) - phase)) * 13.0F);
		const float offset = Seeded_Terrain_Range (seed, 0xE6546B64ULL, 0, -118.0F, 118.0F);
		const float bluff_line = (y * direction) - bluff_curve - offset;
		const float first_tier = Smooth_Unit ((bluff_line + 24.0F) / 48.0F) * 18.0F;
		const float second_tier = Smooth_Unit ((bluff_line - 74.0F) / 54.0F) * 13.0F;
		return first_tier + second_tier;
	}

	const float terraces = static_cast<float> (::floor ((Terrain_Value_Noise (
		seed ^ 0xBB67AE85ULL, x, y, 112.0F) + 1.0F) * 3.0F)) * 4.5F;
	return terraces + (Terrain_Value_Noise (seed ^ 0x3C6EF372ULL, x, y, 54.0F) * 5.0F);
}


float
Get_Procedural_Water_Level (const ProcMapBiomeProfile &profile)
{
	return profile.Hydrology == PROC_MAP_HYDROLOGY_NONE ? -10000.0F : -1.25F;
}


float
Get_Hydrology_Protection (const ProcMap::LayoutResult &layout, std::uint64_t seed,
	float x, float y)
{
	float protection = 0.0F;
	for (std::size_t index = 0; index < layout.Slots.size (); index ++) {
		const ProcMap::GameplaySlot &slot = layout.Slots[index];
		if (slot.Kind != ProcMap::SlotKind::Building) {
			continue;
		}
		float slot_x = 0.0F;
		float slot_y = 0.0F;
		Get_Slot_World_Point (slot, slot_x, slot_y);
		const float delta_x = x - slot_x;
		const float delta_y = y - slot_y;
		const float distance = static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
		protection = max (protection, Clearing_Strength (distance, 112.0F, 152.0F));
	}

	float gdi_field_x = 0.0F;
	float gdi_field_y = 0.0F;
	float nod_field_x = 0.0F;
	float nod_field_y = 0.0F;
	Get_Seeded_Field_Centers (layout, seed, gdi_field_x, gdi_field_y, nod_field_x, nod_field_y);
	const float field_centers[2][2] = { { gdi_field_x, gdi_field_y }, { nod_field_x, nod_field_y } };
	for (int index = 0; index < 2; index ++) {
		const float delta_x = x - field_centers[index][0];
		const float delta_y = y - field_centers[index][1];
		const float distance = static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
		protection = max (protection, Clearing_Strength (distance, 44.0F, 72.0F));
	}
	for (int index = 0; index < ProcMapWorld.CrossingCount; index ++) {
		const ProcMapCrossingPlan &crossing = ProcMapWorld.Crossings[index];
		if (crossing.Kind != PROC_MAP_CROSSING_CAUSEWAY &&
			crossing.Kind != PROC_MAP_CROSSING_CLIFF_ROAD)
		{
			continue;
		}
		const float distance = Distance_To_Crossing (crossing, x, y);
		protection = max (protection, Clearing_Strength (distance,
			crossing.HalfWidth, crossing.HalfWidth + 18.0F));
	}
	return Clamp_Unit (protection);
}


float
Get_Route_Corridor_Strength (const ProcMap::LayoutResult &layout, float x, float y)
{
	float route = 0.0F;
	for (std::size_t index = 0; index < layout.Instances.size (); index ++) {
		const ProcMap::ModuleInstance &instance = layout.Instances[index];
		float module_x = 0.0F;
		float module_y = 0.0F;
		Get_Module_World_Point (instance, module_x, module_y);
		const float delta_x = x - module_x;
		const float delta_y = y - module_y;
		const float distance = static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
		route = max (route, Clearing_Strength (distance,
			ProcMapWorld.RouteInnerWidth, ProcMapWorld.RouteOuterWidth));
	}
	for (std::size_t index = 0; index < ProcMapRouteSegments.size (); index ++) {
		const ProcMapRouteSegment &segment = ProcMapRouteSegments[index];
		const float segment_x = segment.EndX - segment.StartX;
		const float segment_y = segment.EndY - segment.StartY;
		const float segment_length_squared = (segment_x * segment_x) + (segment_y * segment_y);
		float along = segment_length_squared > 0.001F ?
			(((x - segment.StartX) * segment_x) + ((y - segment.StartY) * segment_y)) /
			segment_length_squared : 0.0F;
		along = max (0.0F, min (1.0F, along));
		const float nearest_x = segment.StartX + (segment_x * along);
		const float nearest_y = segment.StartY + (segment_y * along);
		const float segment_delta_x = x - nearest_x;
		const float segment_delta_y = y - nearest_y;
		const float segment_distance = static_cast<float> (::sqrt (
			(segment_delta_x * segment_delta_x) + (segment_delta_y * segment_delta_y)));
		route = max (route, Clearing_Strength (segment_distance,
			ProcMapWorld.RouteInnerWidth, ProcMapWorld.RouteOuterWidth));
	}
	return Clamp_Unit (route);
}


float
Get_Hydrology_Strength (const ProcMap::LayoutResult &layout, std::uint64_t seed,
	const ProcMapBiomeProfile &profile, float x, float y)
{
	float water = 0.0F;
	const std::uint32_t variation = Terrain_Hash (seed ^ 0xA4093822ULL, 0, 0);
	const float direction = (variation & 1) != 0 ? 1.0F : -1.0F;
	const float phase = (variation % 6283) / 1000.0F;
	float terrain_x = 0.0F;
	float terrain_y = 0.0F;
	Get_Domain_Warped_Terrain_Point (seed ^ 0x3C79AC49ULL, x, y, terrain_x, terrain_y);
	if (profile.Hydrology == PROC_MAP_HYDROLOGY_RIVER) {
		const float river_center = ((static_cast<float> (::sin ((terrain_y / 112.0F) + phase)) * 76.0F) +
			(static_cast<float> (::sin ((terrain_y / 43.0F) - phase)) * 18.0F)) * direction;
		const float river_width = 31.0F + static_cast<float> ((variation >> 7) % 25U);
		const float primary = Terrain_Feature_Falloff (::fabs (terrain_x - river_center), river_width);
		const float tributary_center = static_cast<float> (::sin ((terrain_x / 86.0F) - phase)) * 58.0F;
		const float tributary = ((variation & 0x400U) != 0) ?
			Terrain_Feature_Falloff (::fabs (terrain_y - tributary_center), river_width * 0.55F) *
			Terrain_Feature_Falloff (::fabs (terrain_x), 230.0F) : 0.0F;
		water = max (primary, tributary);
	} else if (profile.Hydrology == PROC_MAP_HYDROLOGY_LAKE) {
		const ProcMapWorldPlan::TerrainLandmarkPlan &lake = ProcMapWorld.TerrainLandmarks[0];
		const float delta_x = (terrain_x - (lake.CenterX * 0.55F)) / (lake.RadiusX * 1.35F);
		const float delta_y = (terrain_y - (lake.CenterY * 0.55F)) / (lake.RadiusY * 1.35F);
		const float distance = static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
		const float irregularity = Terrain_Value_Noise (seed ^ 0x1C69B3F7ULL,
			terrain_x, terrain_y, 58.0F) * 0.18F;
		water = Terrain_Feature_Falloff (distance + irregularity, 1.0F);
	} else if (profile.Hydrology == PROC_MAP_HYDROLOGY_COAST) {
		const float shore_offset = Seeded_Terrain_Range (seed, 0xF1357AEAULL, 0, 74.0F, 172.0F);
		const float shore = shore_offset + (static_cast<float> (::sin ((terrain_x / 128.0F) + phase)) * 48.0F) +
			(static_cast<float> (::sin ((terrain_x / 49.0F) - phase)) * 15.0F);
		water = Smooth_Unit (((terrain_y * direction) - shore) / 46.0F);
	} else if (profile.Hydrology == PROC_MAP_HYDROLOGY_ARCHIPELAGO) {
		float land = 0.0F;
		float gdi_base_x = 0.0F;
		float gdi_base_y = 0.0F;
		float nod_base_x = 0.0F;
		float nod_base_y = 0.0F;
		Get_Base_Centers (layout, gdi_base_x, gdi_base_y, nod_base_x, nod_base_y);
		const float base_centers[2][2] = { { gdi_base_x, gdi_base_y }, { nod_base_x, nod_base_y } };
		for (int index = 0; index < 2; index ++) {
			const float delta_x = x - base_centers[index][0];
			const float delta_y = y - base_centers[index][1];
			const float distance = static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
			const float coast_noise = Terrain_Value_Noise (seed ^ 0x6D2B79F5ULL,
				x + (index * 113.0F), y - (index * 89.0F), 64.0F) * 24.0F;
			land = max (land, Clearing_Strength (distance, 198.0F + coast_noise, 226.0F + coast_noise));
		}
		const int island_count = min (ProcMapWorld.TerrainLandmarkCount, 5);
		for (int index = 0; index < island_count; index ++) {
			const ProcMapWorldPlan::TerrainLandmarkPlan &island = ProcMapWorld.TerrainLandmarks[index];
			const float delta_x = (terrain_x - island.CenterX) / island.RadiusX;
			const float delta_y = (terrain_y - island.CenterY) / island.RadiusY;
			const float distance = static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
			const float coast_noise = Terrain_Value_Noise (seed ^ 0x94D049BBULL,
				terrain_x + (index * 67.0F), terrain_y - (index * 43.0F), 48.0F) * 0.15F;
			land = max (land, 1.0F - Smooth_Unit ((distance - 0.72F - coast_noise) / 0.28F));
		}
		water = 1.0F - land;
	}
	if (profile.Hydrology == PROC_MAP_HYDROLOGY_ARCHIPELAGO) {
		return Clamp_Unit (water);
	}
	return Clamp_Unit (water * (1.0F - Get_Hydrology_Protection (layout, seed, x, y)));
}


float
Apply_Hydrology_To_Height (const ProcMap::LayoutResult &layout, std::uint64_t seed,
	const ProcMapBiomeProfile &profile, float x, float y, float terrain_height)
{
	if (profile.Hydrology == PROC_MAP_HYDROLOGY_NONE) {
		return terrain_height;
	}
	const float strength = Clamp_Unit (Get_Hydrology_Strength (layout, seed, profile, x, y) *
		ProcMapOptions.WaterScale);
	float depth = 1.35F;
	if (profile.Hydrology == PROC_MAP_HYDROLOGY_LAKE) {
		depth = 2.2F;
	} else if (profile.Hydrology == PROC_MAP_HYDROLOGY_COAST) {
		depth = 2.8F;
	} else if (profile.Hydrology == PROC_MAP_HYDROLOGY_ARCHIPELAGO) {
		const float route = Get_Route_Corridor_Strength (layout, x, y);
		depth = 20.0F + ((0.85F - 20.0F) * route);
	}
	const float target = Get_Procedural_Water_Level (profile) - depth;
	const float lowered = min (terrain_height, target);
	float hydrated_height = terrain_height + ((lowered - terrain_height) * strength);
	for (int index = 0; index < ProcMapWorld.CrossingCount; index ++) {
		const ProcMapCrossingPlan &crossing = ProcMapWorld.Crossings[index];
		if (crossing.Kind != PROC_MAP_CROSSING_FORD) {
			continue;
		}
		const float ford = Clearing_Strength (Distance_To_Crossing (crossing, x, y),
			crossing.HalfWidth, crossing.HalfWidth + 16.0F);
		const float ford_height = Get_Procedural_Water_Level (profile) - 0.45F;
		hydrated_height += ((max (hydrated_height, ford_height) - hydrated_height) * ford);
	}
	return hydrated_height;
}


float Get_Terrain_Height (const ProcMap::LayoutResult &layout, std::uint64_t seed, LPCTSTR biome,
	float x, float y);


bool
Is_Wasteland_Crack (std::uint64_t seed, float world_x, float world_y)
{
	const float cell_size = 34.0F;
	const int center_x = static_cast<int> (::floor (world_x / cell_size));
	const int center_y = static_cast<int> (::floor (world_y / cell_size));
	float nearest = 1000000.0F;
	float second_nearest = 1000000.0F;
	for (int cell_y = center_y - 1; cell_y <= center_y + 1; cell_y ++) {
		for (int cell_x = center_x - 1; cell_x <= center_x + 1; cell_x ++) {
			const std::uint32_t hash_x = Terrain_Hash (seed ^ 0xA54FF53AULL, cell_x, cell_y);
			const std::uint32_t hash_y = Terrain_Hash (seed ^ 0x510E527FULL, cell_x, cell_y);
			const float site_x = (cell_x + (static_cast<float> (hash_x & 0xFFFF) / 65535.0F)) * cell_size;
			const float site_y = (cell_y + (static_cast<float> (hash_y & 0xFFFF) / 65535.0F)) * cell_size;
			const float delta_x = world_x - site_x;
			const float delta_y = world_y - site_y;
			const float distance = (delta_x * delta_x) + (delta_y * delta_y);
			if (distance < nearest) {
				second_nearest = nearest;
				nearest = distance;
			} else if (distance < second_nearest) {
				second_nearest = distance;
			}
		}
	}
	return static_cast<float> (::sqrt (second_nearest)) -
		static_cast<float> (::sqrt (nearest)) < 1.15F;
}


unsigned char
Clamp_Texture_Channel (int value)
{
	if (value < 0) {
		return 0;
	}
	if (value > 255) {
		return 255;
	}
	return static_cast<unsigned char> (value);
}


float Terrain_Lattice_Value (std::uint64_t seed, int x, int y);
float Terrain_Value_Noise (std::uint64_t seed, float x, float y, float scale);


bool
Write_Procedural_Terrain_Texture (const ProcMap::LayoutResult &layout, std::uint64_t seed,
	LPCTSTR biome, CString &texture_path, CString &error)
{
	const ProcMapBiomeProfile &profile = Get_Biome_Profile (biome);
	float gdi_field_x = 0.0F;
	float gdi_field_y = 0.0F;
	float nod_field_x = 0.0F;
	float nod_field_y = 0.0F;
	Get_Seeded_Field_Centers (layout, seed, gdi_field_x, gdi_field_y, nod_field_x, nod_field_y);
	const int texture_size = 1024;
	const int surface_mask_size = 256;
	std::vector<float> route_mask (surface_mask_size * surface_mask_size);
	std::vector<float> settlement_mask (surface_mask_size * surface_mask_size);
	const std::uint32_t palette_variation = Terrain_Hash (seed ^ 0xCBBB9D5DULL, 0, 0) % 3U;
	for (int mask_y = 0; mask_y < surface_mask_size; mask_y ++) {
		for (int mask_x = 0; mask_x < surface_mask_size; mask_x ++) {
			const float world_x = ProcMapTerrainMinimumX + ((static_cast<float> (mask_x) /
				(surface_mask_size - 1)) * (ProcMapTerrainMaximumX - ProcMapTerrainMinimumX));
			const float world_y = ProcMapTerrainMinimumY + ((static_cast<float> (mask_y) /
				(surface_mask_size - 1)) * (ProcMapTerrainMaximumY - ProcMapTerrainMinimumY));
			const int offset = (mask_y * surface_mask_size) + mask_x;
			route_mask[offset] = Get_Route_Corridor_Strength (layout, world_x, world_y);
			float settlement = 0.0F;
			for (int index = 0; index < ProcMapWorld.SettlementCount; index ++) {
				const ProcMapWorldPlan::SettlementPlan &plan = ProcMapWorld.Settlements[index];
				const float delta_x = world_x - plan.CenterX;
				const float delta_y = world_y - plan.CenterY;
				const float distance = static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
				const float cosine = static_cast<float> (::cos (plan.Heading));
				const float sine = static_cast<float> (::sin (plan.Heading));
				const float local_x = (delta_x * cosine) + (delta_y * sine);
				const float local_y = (-delta_x * sine) + (delta_y * cosine);
				float street_distance = min (static_cast<float> (::fabs (local_x)),
					static_cast<float> (::fabs (local_y)));
				if (profile.Kind == PROC_MAP_BIOME_URBAN) {
					street_distance = min (street_distance, min (
						static_cast<float> (::fabs (::fabs (local_x) - 46.0F)),
						static_cast<float> (::fabs (::fabs (local_y) - 46.0F))));
				}
				const float radial = Clearing_Strength (distance, plan.Radius * 0.72F, plan.Radius);
				settlement = max (settlement,
					Clearing_Strength (street_distance, 5.0F, 12.0F) * radial);
			}
			settlement_mask[offset] = settlement;
		}
	}
	const CString texture_name = Make_ProcMap_Asset_Name ("px", ".tga");
	texture_path = ::Make_Path (AssetPackageMgrClass::Get_Current_Package_Path (), texture_name);

	unsigned char header[18];
	::memset (header, 0, sizeof (header));
	header[2] = 2;
	header[12] = static_cast<unsigned char> (texture_size & 0xFF);
	header[13] = static_cast<unsigned char> ((texture_size >> 8) & 0xFF);
	header[14] = static_cast<unsigned char> (texture_size & 0xFF);
	header[15] = static_cast<unsigned char> ((texture_size >> 8) & 0xFF);
	header[16] = 24;
	header[17] = 0x20;

	std::vector<unsigned char> pixels (texture_size * texture_size * 3);
	for (int y = 0; y < texture_size; y ++) {
		for (int x = 0; x < texture_size; x ++) {
			const std::uint32_t fine_hash = Terrain_Hash (seed ^ 0x71374491ULL, x, y);
			const float world_x = ProcMapTerrainMinimumX + ((static_cast<float> (x) /
				(texture_size - 1)) * (ProcMapTerrainMaximumX - ProcMapTerrainMinimumX));
			const float world_y = ProcMapTerrainMinimumY + ((static_cast<float> (y) /
				(texture_size - 1)) * (ProcMapTerrainMaximumY - ProcMapTerrainMinimumY));
			float terrain_x = 0.0F;
			float terrain_y = 0.0F;
			Get_Domain_Warped_Terrain_Point (seed, world_x, world_y, terrain_x, terrain_y);
			const float coarse_noise = Terrain_Value_Noise (seed ^ 0xB5C0FBCFULL,
				terrain_x, terrain_y, 76.0F);
			const float patch_noise = Terrain_Value_Noise (seed ^ 0x6A09E667ULL,
				terrain_x, terrain_y, 118.0F);
			const int fine = static_cast<int> (fine_hash % 23) - 11;
			const int coarse = static_cast<int> (coarse_noise * 18.0F);
			int pixel_red = profile.TextureRed + fine + coarse;
			int pixel_green = profile.TextureGreen + fine + coarse;
			int pixel_blue = profile.TextureBlue + fine + (coarse / 2);
			if (palette_variation == 1U || ProcMapOptions.Region.CompareNoCase ("lush") == 0) {
				pixel_red -= 9;
				pixel_green += 13;
				pixel_blue += 3;
			} else if (palette_variation == 2U || ProcMapOptions.Region.CompareNoCase ("arid") == 0) {
				pixel_red += 15;
				pixel_green += 5;
				pixel_blue -= 9;
			}

			if (profile.Kind == PROC_MAP_BIOME_FOREST || profile.Kind == PROC_MAP_BIOME_TROPICAL) {
				const float soil = Smooth_Unit ((patch_noise - 0.08F) / 0.72F);
				pixel_red += static_cast<int> (soil * (profile.Kind == PROC_MAP_BIOME_TROPICAL ? 24.0F : 34.0F));
				pixel_green -= static_cast<int> (soil * (profile.Kind == PROC_MAP_BIOME_TROPICAL ? 18.0F : 28.0F));
				pixel_blue -= static_cast<int> (soil * 17.0F);
			} else if (profile.Kind == PROC_MAP_BIOME_DESERT || profile.Kind == PROC_MAP_BIOME_BADLANDS) {
				const int dune_band = static_cast<int> ((::sin ((terrain_x + (terrain_y * 0.42F)) / 24.0F) + 1.0F) * 11.0F);
				pixel_red += profile.Kind == PROC_MAP_BIOME_DESERT ? dune_band : dune_band / 2;
				pixel_green += profile.Kind == PROC_MAP_BIOME_DESERT ? dune_band / 2 : dune_band / 5;
				pixel_blue -= dune_band / 3;
				const float rock = Smooth_Unit ((patch_noise - 0.34F) / 0.48F);
				pixel_red -= static_cast<int> (rock * 35.0F);
				pixel_green -= static_cast<int> (rock * 31.0F);
				pixel_blue -= static_cast<int> (rock * 22.0F);
			} else if (profile.Kind == PROC_MAP_BIOME_SNOW || profile.Kind == PROC_MAP_BIOME_ALPINE) {
				const int wind_streak = static_cast<int> ((::sin ((terrain_x - (terrain_y * 0.18F)) / 17.0F) + 1.0F) * 9.0F);
				pixel_red += profile.Kind == PROC_MAP_BIOME_SNOW ? wind_streak : wind_streak / 2;
				pixel_green += profile.Kind == PROC_MAP_BIOME_SNOW ? wind_streak : wind_streak / 2;
				pixel_blue += profile.Kind == PROC_MAP_BIOME_SNOW ? wind_streak : wind_streak / 2;
				const float exposed_rock = Smooth_Unit ((patch_noise - 0.28F) / 0.52F);
				pixel_red -= static_cast<int> (exposed_rock * (profile.Kind == PROC_MAP_BIOME_SNOW ? 52.0F : 38.0F));
				pixel_green -= static_cast<int> (exposed_rock * (profile.Kind == PROC_MAP_BIOME_SNOW ? 45.0F : 34.0F));
				pixel_blue -= static_cast<int> (exposed_rock * (profile.Kind == PROC_MAP_BIOME_SNOW ? 34.0F : 30.0F));
			} else if (profile.Kind == PROC_MAP_BIOME_TIBERIUM_WASTELAND) {
				const float gdi_delta_x = world_x - gdi_field_x;
				const float gdi_delta_y = world_y - gdi_field_y;
				const float nod_delta_x = world_x - nod_field_x;
				const float nod_delta_y = world_y - nod_field_y;
				const float field_distance = min (
					static_cast<float> (::sqrt ((gdi_delta_x * gdi_delta_x) + (gdi_delta_y * gdi_delta_y))),
					static_cast<float> (::sqrt ((nod_delta_x * nod_delta_x) + (nod_delta_y * nod_delta_y))));
				const float contamination = 1.0F - Smooth_Unit ((field_distance - 18.0F) / 62.0F);
				pixel_red = static_cast<int> (pixel_red + ((47 - pixel_red) * contamination));
				pixel_green = static_cast<int> (pixel_green + ((126 - pixel_green) * contamination));
				pixel_blue = static_cast<int> (pixel_blue + ((42 - pixel_blue) * contamination));
				if (Is_Wasteland_Crack (seed, world_x, world_y)) {
					pixel_red -= 48;
					pixel_green -= 44;
					pixel_blue -= 35;
				}
			} else {
				const float cooled_lava = Smooth_Unit ((patch_noise - 0.12F) / 0.64F);
				pixel_red -= static_cast<int> (cooled_lava * 24.0F);
				pixel_green -= static_cast<int> (cooled_lava * 22.0F);
				pixel_blue -= static_cast<int> (cooled_lava * 20.0F);
				const float lava_seam = 1.0F - Smooth_Unit (::fabs (static_cast<float> (::sin (
					(terrain_x + (terrain_y * 0.37F)) / 31.0F))) / 0.14F);
				pixel_red += static_cast<int> (lava_seam * 62.0F);
				pixel_green += static_cast<int> (lava_seam * 17.0F);
			}

			if (profile.Hydrology != PROC_MAP_HYDROLOGY_NONE) {
				const float terrain_height = Get_Terrain_Height (layout, seed, biome, world_x, world_y);
				const float water_level = Get_Procedural_Water_Level (profile);
				const float beach = 1.0F - Smooth_Unit (::fabs (terrain_height - water_level) / 3.2F);
				pixel_red = static_cast<int> (pixel_red + ((183 - pixel_red) * beach));
				pixel_green = static_cast<int> (pixel_green + ((158 - pixel_green) * beach));
				pixel_blue = static_cast<int> (pixel_blue + ((104 - pixel_blue) * beach));
			}

			const int mask_x = (x * (surface_mask_size - 1)) / (texture_size - 1);
			const int mask_y = (y * (surface_mask_size - 1)) / (texture_size - 1);
			const int mask_offset = (mask_y * surface_mask_size) + mask_x;
			const float road = route_mask[mask_offset];
			const float developed = settlement_mask[mask_offset];
			if (road > 0.08F) {
				const float blend = min (0.82F, road * 0.82F);
				const int road_red = (profile.Kind == PROC_MAP_BIOME_URBAN ||
					profile.Kind == PROC_MAP_BIOME_SUBURBAN) ? 78 : 105;
				const int road_green = (profile.Kind == PROC_MAP_BIOME_URBAN ||
					profile.Kind == PROC_MAP_BIOME_SUBURBAN) ? 80 : 94;
				const int road_blue = (profile.Kind == PROC_MAP_BIOME_URBAN ||
					profile.Kind == PROC_MAP_BIOME_SUBURBAN) ? 78 : 73;
				pixel_red = static_cast<int> (pixel_red + ((road_red - pixel_red) * blend));
				pixel_green = static_cast<int> (pixel_green + ((road_green - pixel_green) * blend));
				pixel_blue = static_cast<int> (pixel_blue + ((road_blue - pixel_blue) * blend));
			}
			if (developed > 0.10F) {
				const float blend = min (0.68F, developed * 0.68F);
				pixel_red = static_cast<int> (pixel_red + ((91 - pixel_red) * blend));
				pixel_green = static_cast<int> (pixel_green + ((91 - pixel_green) * blend));
				pixel_blue = static_cast<int> (pixel_blue + ((87 - pixel_blue) * blend));
			}

			const int offset = ((y * texture_size) + x) * 3;
			pixels[offset] = Clamp_Texture_Channel (pixel_blue);
			pixels[offset + 1] = Clamp_Texture_Channel (pixel_green);
			pixels[offset + 2] = Clamp_Texture_Channel (pixel_red);
		}
	}

	RawFileClass texture_file (texture_path);
	if (!texture_file.Open (RawFileClass::WRITE)) {
		error.Format ("could not create procedural terrain texture: %s", (LPCTSTR)texture_path);
		return false;
	}
	const bool saved = texture_file.Write (header, sizeof (header)) == sizeof (header) &&
		texture_file.Write (&pixels[0], static_cast<int> (pixels.size ())) == static_cast<int> (pixels.size ());
	texture_file.Close ();
	if (!saved) {
		error.Format ("could not save procedural terrain texture: %s", (LPCTSTR)texture_path);
		return false;
	}

	::Get_File_Mgr ()->Add_File (texture_path);
	return true;
}


float
Terrain_Lattice_Value (std::uint64_t seed, int x, int y)
{
	return (static_cast<float> (Terrain_Hash (seed, x, y)) / 2147483647.5F) - 1.0F;
}


float
Terrain_Value_Noise (std::uint64_t seed, float x, float y, float scale)
{
	const float scaled_x = x / scale;
	const float scaled_y = y / scale;
	const int x0 = static_cast<int> (::floor (scaled_x));
	const int y0 = static_cast<int> (::floor (scaled_y));
	const int x1 = x0 + 1;
	const int y1 = y0 + 1;
	const float blend_x = Smooth_Unit (scaled_x - x0);
	const float blend_y = Smooth_Unit (scaled_y - y0);
	const float lower = Terrain_Lattice_Value (seed, x0, y0) +
		((Terrain_Lattice_Value (seed, x1, y0) - Terrain_Lattice_Value (seed, x0, y0)) * blend_x);
	const float upper = Terrain_Lattice_Value (seed, x0, y1) +
		((Terrain_Lattice_Value (seed, x1, y1) - Terrain_Lattice_Value (seed, x0, y1)) * blend_x);
	return lower + ((upper - lower) * blend_y);
}


void
Get_Domain_Warped_Terrain_Point (std::uint64_t seed, float world_x, float world_y,
	float &terrain_x, float &terrain_y)
{
	Transform_Terrain_Point (world_x, world_y, terrain_x, terrain_y);
	const float broad_x = Terrain_Value_Noise (seed ^ 0xDB4F0B91ULL,
		terrain_x, terrain_y, 238.0F);
	const float broad_y = Terrain_Value_Noise (seed ^ 0xBBE05633ULL,
		terrain_x + 137.0F, terrain_y - 91.0F, 254.0F);
	const float detail_x = Terrain_Value_Noise (seed ^ 0xA0F2EC75ULL,
		terrain_x - 53.0F, terrain_y + 79.0F, 94.0F);
	const float detail_y = Terrain_Value_Noise (seed ^ 0x89E18285ULL,
		terrain_x + 61.0F, terrain_y + 47.0F, 88.0F);
	terrain_x += (broad_x + (detail_x * 0.36F)) * ProcMapWorld.TerrainWarpStrength;
	terrain_y += (broad_y + (detail_y * 0.36F)) * ProcMapWorld.TerrainWarpStrength;
}


float
Clearing_Strength (float distance, float inner_radius, float outer_radius)
{
	if (distance <= inner_radius) {
		return 1.0F;
	}
	if (distance >= outer_radius) {
		return 0.0F;
	}
	return 1.0F - Smooth_Unit ((distance - inner_radius) / (outer_radius - inner_radius));
}


float
Oriented_Footprint_Strength (float x, float y, float center_x, float center_y,
	float heading, float radius_x, float radius_y, float feather)
{
	const float delta_x = x - center_x;
	const float delta_y = y - center_y;
	const float cosine = static_cast<float> (::cos (heading));
	const float sine = static_cast<float> (::sin (heading));
	const float local_x = (delta_x * cosine) + (delta_y * sine);
	const float local_y = (-delta_x * sine) + (delta_y * cosine);
	const float normalized = static_cast<float> (::sqrt (
		((local_x * local_x) / (radius_x * radius_x)) +
		((local_y * local_y) / (radius_y * radius_y))));
	if (normalized <= 1.0F) {
		return 1.0F;
	}
	return 1.0F - Smooth_Unit ((normalized - 1.0F) / feather);
}


float
Get_Terrain_Flattening (const ProcMap::LayoutResult &layout, std::uint64_t seed, LPCTSTR biome,
	float x, float y)
{
	float flattening = Get_Route_Corridor_Strength (layout, x, y);

	for (std::size_t index = 0; index < layout.Slots.size (); index ++) {
		const ProcMap::GameplaySlot &slot = layout.Slots[index];
		if (slot.Kind != ProcMap::SlotKind::Building) {
			continue;
		}
		float slot_x = 0.0F;
		float slot_y = 0.0F;
		Get_Slot_World_Point (slot, slot_x, slot_y);
		flattening = max (flattening, Oriented_Footprint_Strength (x, y, slot_x, slot_y,
			ProcMapWorld.Rotation, 112.0F, 86.0F, 0.28F));
	}

	float gdi_field_x = 0.0F;
	float gdi_field_y = 0.0F;
	float nod_field_x = 0.0F;
	float nod_field_y = 0.0F;
	Get_Seeded_Field_Centers (layout, seed, gdi_field_x, gdi_field_y, nod_field_x, nod_field_y);
	const float field_centers[2][2] = { { gdi_field_x, gdi_field_y }, { nod_field_x, nod_field_y } };
	for (int index = 0; index < 2; index ++) {
		const float delta_x = x - field_centers[index][0];
		const float delta_y = y - field_centers[index][1];
		const float distance = static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
		flattening = max (flattening, Clearing_Strength (distance, 38.0F, 62.0F));
	}

	for (int index = 0; index < ProcMapWorld.CrossingCount; index ++) {
		const ProcMapCrossingPlan &crossing = ProcMapWorld.Crossings[index];
		const float distance = Distance_To_Crossing (crossing, x, y);
		flattening = max (flattening, Clearing_Strength (distance,
			crossing.HalfWidth + 4.0F, crossing.HalfWidth + 28.0F));
	}
	for (int index = 0; index < ProcMapWorld.SettlementCount; index ++) {
		const ProcMapWorldPlan::SettlementPlan &settlement = ProcMapWorld.Settlements[index];
		const float lateral_radius = settlement.Radius *
			(Get_Biome_Profile (biome).Kind == PROC_MAP_BIOME_URBAN ? 0.68F : 0.76F);
		flattening = max (flattening, Oriented_Footprint_Strength (x, y,
			settlement.CenterX, settlement.CenterY, settlement.Heading,
			settlement.Radius, lateral_radius, 0.24F));
	}
	return Clamp_Unit (flattening);
}


float
Get_Seeded_Drainage_Relief (std::uint64_t seed, float x, float y)
{
	const std::uint32_t variation = Terrain_Hash (seed ^ 0x27D4EB2FULL, 0, 0);
	const float phase = (variation % 6283U) / 1000.0F;
	float terrain_x = 0.0F;
	float terrain_y = 0.0F;
	Get_Domain_Warped_Terrain_Point (seed ^ 0x165667B1ULL, x, y, terrain_x, terrain_y);
	const float primary_center = (static_cast<float> (::sin ((terrain_y / 138.0F) + phase)) * 94.0F) +
		(static_cast<float> (::sin ((terrain_y / 57.0F) - phase)) * 19.0F);
	const float primary_width = 28.0F + static_cast<float> ((variation >> 7) % 29U);
	float drainage = Terrain_Feature_Falloff (::fabs (terrain_x - primary_center), primary_width) *
		Seeded_Terrain_Range (seed, 0x85EBCA77ULL, 0, 1.5F, 5.5F);
	if ((variation & 0x1000U) != 0) {
		const float secondary_center = static_cast<float> (::sin ((terrain_x / 104.0F) - phase)) * 72.0F;
		const float secondary = Terrain_Feature_Falloff (::fabs (terrain_y - secondary_center),
			primary_width * 0.62F) * Terrain_Feature_Falloff (::fabs (terrain_x), 270.0F);
		drainage = max (drainage, secondary * Seeded_Terrain_Range (
			seed, 0xC2B2AE3DULL, 0, 1.0F, 3.8F));
	}
	return -drainage;
}


float
Get_Terrain_Height (const ProcMap::LayoutResult &layout, std::uint64_t seed, LPCTSTR biome,
	float x, float y)
{
	const ProcMapBiomeProfile &profile = Get_Biome_Profile (biome);
	float terrain_x = 0.0F;
	float terrain_y = 0.0F;
	Get_Domain_Warped_Terrain_Point (seed, x, y, terrain_x, terrain_y);
	const float broad = Terrain_Value_Noise (seed ^ 0x3A19D57EULL,
		terrain_x, terrain_y, profile.BroadScale) *
		profile.BroadAmplitude;
	const float medium = Terrain_Value_Noise (seed ^ 0x8F4C2B91ULL,
		terrain_x, terrain_y, profile.MediumScale) *
		profile.MediumAmplitude;
	const float detail = Terrain_Value_Noise (seed ^ 0xD1B54A32ULL,
		terrain_x, terrain_y, profile.DetailScale) *
		profile.DetailAmplitude;
	const float macro_relief = Get_Seeded_Macro_Relief (seed, biome, x, y);
	const float drainage_relief = Get_Seeded_Drainage_Relief (seed, x, y);
	float biome_relief = 0.0F;
	if (profile.Kind == PROC_MAP_BIOME_DESERT) {
		const float phase = (Terrain_Hash (seed ^ 0x550C7DC3ULL, 0, 0) % 6283) / 1000.0F;
		const float direction = (Terrain_Hash (seed ^ 0x72BE5D74ULL, 0, 0) & 1) != 0 ? 0.35F : -0.35F;
		biome_relief = static_cast<float> (::sin (((terrain_x + (terrain_y * direction)) / 42.0F) + phase)) * 3.0F;
	} else if (profile.Kind == PROC_MAP_BIOME_SNOW) {
		const float phase = (Terrain_Hash (seed ^ 0x80DEB1FEULL, 0, 0) % 6283) / 1000.0F;
		const float direction = (Terrain_Hash (seed ^ 0x9BDC06A7ULL, 0, 0) & 1) != 0 ? 0.22F : -0.22F;
		biome_relief = static_cast<float> (::fabs (::sin (((terrain_x + (terrain_y * direction)) / 58.0F) + phase))) * 2.4F;
	} else if (profile.Kind == PROC_MAP_BIOME_TIBERIUM_WASTELAND) {
		const float offset_x = static_cast<float> (static_cast<int> (
			Terrain_Hash (seed ^ 0xC19BF174ULL, 0, 0) % 81) - 40);
		const float offset_y = static_cast<float> (static_cast<int> (
			Terrain_Hash (seed ^ 0xE49B69C1ULL, 0, 0) % 81) - 40);
		const float scar_centers[3][3] =
		{
			{ -92.0F + offset_x, -154.0F + offset_y, 72.0F },
			{ 104.0F - offset_x, 164.0F - offset_y, 84.0F },
			{ 74.0F + (offset_y * 0.5F), -176.0F - (offset_x * 0.5F), 58.0F }
		};
		for (int index = 0; index < 3; index ++) {
			const float delta_x = terrain_x - scar_centers[index][0];
			const float delta_y = terrain_y - scar_centers[index][1];
			const float distance = static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
			const float radius = scar_centers[index][2];
			const float bowl = 1.0F - Smooth_Unit (distance / radius);
			const float rim = 1.0F - Smooth_Unit (::fabs (distance - radius) / 16.0F);
			biome_relief += (rim * 3.5F) - (bowl * 7.5F);
		}
	} else if (profile.Kind == PROC_MAP_BIOME_BADLANDS) {
		const float phase = (Terrain_Hash (seed ^ 0x94D049BBULL, 0, 0) % 6283U) / 1000.0F;
		biome_relief = (static_cast<float> (::sin (((terrain_x - (terrain_y * 0.31F)) / 29.0F) + phase)) * 2.8F) +
			(Terrain_Value_Noise (seed ^ 0x2545F491ULL, terrain_x, terrain_y, 72.0F) * 2.2F);
	} else if (profile.Kind == PROC_MAP_BIOME_VOLCANIC) {
		const ProcMapWorldPlan::TerrainLandmarkPlan &crater_landmark = ProcMapWorld.TerrainLandmarks[0];
		const float crater_x = terrain_x - crater_landmark.CenterX;
		const float crater_y = terrain_y - crater_landmark.CenterY;
		const float crater_distance = static_cast<float> (::sqrt ((crater_x * crater_x) + (crater_y * crater_y)));
		const float crater_radius = (crater_landmark.RadiusX + crater_landmark.RadiusY) * 0.42F;
		const float crater = Terrain_Feature_Falloff (crater_distance, crater_radius);
		const float rim = Terrain_Feature_Falloff (::fabs (crater_distance - crater_radius), crater_radius * 0.3F);
		biome_relief = (rim * 9.0F) - (crater * 12.0F);
	} else if (profile.Kind == PROC_MAP_BIOME_ALPINE) {
		const float phase = (Terrain_Hash (seed ^ 0x369DEA0FULL, 0, 0) % 6283U) / 1000.0F;
		biome_relief = static_cast<float> (::fabs (::sin (
			((terrain_x + (terrain_y * 0.18F)) / 47.0F) + phase))) * 3.2F;
	}
	const float west_distance = x - ProcMapTerrainMinimumX;
	const float east_distance = ProcMapTerrainMaximumX - x;
	const float south_distance = y - ProcMapTerrainMinimumY;
	const float north_distance = ProcMapTerrainMaximumY - y;
	const float edge_distance = min (min (west_distance, east_distance), min (south_distance, north_distance));
	const float containment_ridge = (1.0F - Smooth_Unit (edge_distance / 68.0F)) *
		profile.EdgeRidgeHeight;
	float base_depression = 0.0F;
	for (std::size_t index = 0; index < layout.Slots.size (); index ++) {
		const ProcMap::GameplaySlot &slot = layout.Slots[index];
		if (slot.Kind != ProcMap::SlotKind::Building) {
			continue;
		}
		float slot_x = 0.0F;
		float slot_y = 0.0F;
		Get_Slot_World_Point (slot, slot_x, slot_y);
		const float delta_x = x - slot_x;
		const float delta_y = y - slot_y;
		const float distance = static_cast<float> (::sqrt ((delta_x * delta_x) + (delta_y * delta_y)));
		base_depression = max (base_depression, Clearing_Strength (distance, 86.0F, 106.0F));
	}
	const float route_strength = Get_Route_Corridor_Strength (layout, x, y);
	const float terrain_height = (((macro_relief + broad + medium + detail + biome_relief + drainage_relief) *
		ProcMapOptions.ReliefScale) *
		(1.0F - Get_Terrain_Flattening (layout, seed, biome, x, y))) +
		(containment_ridge * ProcMapOptions.ReliefScale) + (base_depression * ProcMapWorld.BaseElevation) - (base_depression * 0.35F) -
		(route_strength * (1.0F - base_depression) * ProcMapWorld.RouteCarveDepth);
	return Apply_Hydrology_To_Height (layout, seed, profile, x, y, terrain_height);
}


void
Add_Quad (std::vector<Vector3> &vertices, std::vector<TriIndex> &polygons,
	const Vector3 &a, const Vector3 &b, const Vector3 &c, const Vector3 &d);


void
Add_Box (std::vector<Vector3> &vertices, std::vector<TriIndex> &polygons,
	float minimum_x, float maximum_x, float minimum_y, float maximum_y, float minimum_z, float maximum_z);


bool
Save_Procedural_Boundary_Mesh (LPCTSTR biome, bool physical_collision, CString &boundary_mesh_path, CString &error)
{
	std::vector<Vector3> boundary_vertices;
	std::vector<TriIndex> boundary_polygons;
	const float minimum_x = ProcMapTerrainMinimumX + 4.0F;
	const float maximum_x = ProcMapTerrainMaximumX - 4.0F;
	const float minimum_y = ProcMapTerrainMinimumY + 4.0F;
	const float maximum_y = ProcMapTerrainMaximumY - 4.0F;
	Add_Quad (boundary_vertices, boundary_polygons,
		Vector3 (minimum_x, minimum_y, -32.0F), Vector3 (minimum_x, maximum_y, -32.0F),
		Vector3 (minimum_x, maximum_y, 76.0F), Vector3 (minimum_x, minimum_y, 76.0F));
	Add_Quad (boundary_vertices, boundary_polygons,
		Vector3 (maximum_x, maximum_y, -32.0F), Vector3 (maximum_x, minimum_y, -32.0F),
		Vector3 (maximum_x, minimum_y, 76.0F), Vector3 (maximum_x, maximum_y, 76.0F));
	Add_Quad (boundary_vertices, boundary_polygons,
		Vector3 (minimum_x, minimum_y, -32.0F), Vector3 (minimum_x, minimum_y, 76.0F),
		Vector3 (maximum_x, minimum_y, 76.0F), Vector3 (maximum_x, minimum_y, -32.0F));
	Add_Quad (boundary_vertices, boundary_polygons,
		Vector3 (minimum_x, maximum_y, -32.0F), Vector3 (maximum_x, maximum_y, -32.0F),
		Vector3 (maximum_x, maximum_y, 76.0F), Vector3 (minimum_x, maximum_y, 76.0F));

	ProcMapTerrainMeshModelClass boundary_model;
	boundary_model.Reset (static_cast<int> (boundary_polygons.size ()), static_cast<int> (boundary_vertices.size ()), 1);
	const CString boundary_mesh_name = Make_ProcMap_Asset_Name ("pb");
	boundary_model.Set_Name (boundary_mesh_name);
	unsigned int attributes = W3D_MESH_FLAG_CAST_SHADOW | W3D_MESH_FLAG_TWO_SIDED;
	if (physical_collision) {
		attributes |= W3D_MESH_FLAG_COLLISION_TYPE_PHYSICAL;
	}
	boundary_model.Set_W3D_Attributes (attributes);
	Vector3 *boundary_model_vertices = boundary_model.Get_Vertex_Array ();
	for (std::size_t index = 0; index < boundary_vertices.size (); index ++) {
		boundary_model_vertices[index] = boundary_vertices[index];
	}
	TriIndex *boundary_model_polygons = boundary_model.Get_Mutable_Polygon_Array ();
	for (std::size_t index = 0; index < boundary_polygons.size (); index ++) {
		boundary_model_polygons[index] = boundary_polygons[index];
	}
	Vector3 terrain_color;
	Get_Biome_Terrain_Color (biome, terrain_color);
	VertexMaterialClass *boundary_material = new VertexMaterialClass;
	boundary_material->Set_Ambient (terrain_color * 0.33F);
	boundary_material->Set_Diffuse (terrain_color * 0.72F);
	boundary_model.Set_Single_Material (boundary_material);
	boundary_material->Release_Ref ();
	boundary_model.Set_Single_Shader (ShaderClass::_PresetOpaqueSolidShader);
	boundary_model.Compute_Lighting_Normals ();
	boundary_model.Compute_Geometry_Bounds ();

	const CString boundary_mesh_filename = Make_ProcMap_Asset_Name ("pb", ".w3d");
	boundary_mesh_path = ::Make_Path (AssetPackageMgrClass::Get_Current_Package_Path (), boundary_mesh_filename);
	RawFileClass boundary_mesh_file (boundary_mesh_path);
	if (!boundary_mesh_file.Open (RawFileClass::WRITE)) {
		error.Format ("could not create generated boundary mesh: %s", (LPCTSTR)boundary_mesh_path);
		return false;
	}
	ChunkSaveClass boundary_mesh_save (&boundary_mesh_file);
	const bool boundary_mesh_saved = boundary_mesh_save.Begin_Chunk (W3D_CHUNK_MESH) &&
		(boundary_model.Save_W3D (boundary_mesh_save) == WW3D_ERROR_OK) && boundary_mesh_save.End_Chunk ();
	boundary_mesh_file.Close ();
	if (!boundary_mesh_saved) {
		error.Format ("could not save generated boundary mesh: %s", (LPCTSTR)boundary_mesh_path);
		return false;
	}
	return true;
}


bool
Create_Procedural_Terrain (const ProcMap::LayoutResult &layout, std::uint64_t seed, LPCTSTR biome, CString &error)
{
	const ProcMapBiomeProfile &profile = Get_Biome_Profile (biome);
	const bool has_water = profile.Hydrology != PROC_MAP_HYDROLOGY_NONE;
	const float spacing = 16.0F;
	const int columns = static_cast<int> ((ProcMapTerrainMaximumX - ProcMapTerrainMinimumX) / spacing) + 1;
	const int rows = static_cast<int> ((ProcMapTerrainMaximumY - ProcMapTerrainMinimumY) / spacing) + 1;
	const int vertex_count = columns * rows;
	const int polygon_count = (columns - 1) * (rows - 1) * 2;
	const float minimum_x = ProcMapTerrainMinimumX;
	const float minimum_y = ProcMapTerrainMinimumY;
	CString terrain_texture_path;
	if (!Write_Procedural_Terrain_Texture (layout, seed, biome, terrain_texture_path, error)) {
		return false;
	}
	const CString terrain_texture_name = ::Get_Filename_From_Path (terrain_texture_path);
	const CString terrain_mesh_name = Make_ProcMap_Asset_Name ("pm");
	const CString terrain_mesh_filename = Make_ProcMap_Asset_Name ("pm", ".w3d");
	const CString terrain_collision_name = Make_ProcMap_Asset_Name ("pc");
	const CString terrain_collision_filename = Make_ProcMap_Asset_Name ("pc", ".w3d");
	const CString water_mesh_name = Make_ProcMap_Asset_Name ("pw");
	const CString water_mesh_filename = Make_ProcMap_Asset_Name ("pw", ".w3d");
	const CString boundary_mesh_name = Make_ProcMap_Asset_Name ("pb");
	const CString terrain_name = Make_ProcMap_Asset_Name ("pt");
	const CString terrain_filename = Make_ProcMap_Asset_Name ("pt", ".w3d");

	ProcMapTerrainMeshModelClass model;
	model.Reset (polygon_count, vertex_count, 1);
	model.Set_Name (terrain_mesh_name);
	model.Set_W3D_Attributes (W3D_MESH_FLAG_COLLISION_TYPE_PHYSICAL |
		W3D_MESH_FLAG_COLLISION_TYPE_PROJECTILE | W3D_MESH_FLAG_COLLISION_TYPE_VIS |
		W3D_MESH_FLAG_COLLISION_TYPE_CAMERA | W3D_MESH_FLAG_COLLISION_TYPE_VEHICLE |
		W3D_MESH_FLAG_TWO_SIDED | W3D_MESH_FLAG_CAST_SHADOW);

	Vector3 *vertices = model.Get_Vertex_Array ();
	for (int row = 0; row < rows; row ++) {
		for (int column = 0; column < columns; column ++) {
			const float x = minimum_x + (column * spacing);
			const float y = minimum_y + (row * spacing);
			vertices[(row * columns) + column].Set (x, y,
				Get_Terrain_Height (layout, seed, biome, x, y));
		}
	}

	TriIndex *polygons = model.Get_Mutable_Polygon_Array ();
	int polygon_index = 0;
	for (int row = 0; row < rows - 1; row ++) {
		for (int column = 0; column < columns - 1; column ++) {
			const int lower_left = (row * columns) + column;
			const int lower_right = lower_left + 1;
			const int upper_left = lower_left + columns;
			const int upper_right = upper_left + 1;
			polygons[polygon_index++] = TriIndex (lower_left, lower_right, upper_right);
			polygons[polygon_index++] = TriIndex (lower_left, upper_right, upper_left);
		}
	}
	uint8 *surface_types = model.Get_Poly_Surface_Type_Array ();
	polygon_index = 0;
	for (int row = 0; row < rows - 1; row ++) {
		for (int column = 0; column < columns - 1; column ++) {
			uint8 surface_type = SURFACE_TYPE_DEFAULT;
			if (has_water) {
				const float center_x = minimum_x + ((column + 0.5F) * spacing);
				const float center_y = minimum_y + ((row + 0.5F) * spacing);
				const float center_height = Get_Terrain_Height (layout, seed, biome, center_x, center_y);
				if (center_height < Get_Procedural_Water_Level (profile) - 3.0F) {
					surface_type = SURFACE_TYPE_WATER;
				} else if (center_height < Get_Procedural_Water_Level (profile) - 0.05F) {
					surface_type = SURFACE_TYPE_UNDERWATER_DIRT;
				}
			}
			surface_types[polygon_index ++] = surface_type;
			surface_types[polygon_index ++] = surface_type;
		}
	}
	Vector2 *texture_coordinates = new Vector2[vertex_count];
	for (int row = 0; row < rows; row ++) {
		for (int column = 0; column < columns; column ++) {
			texture_coordinates[(row * columns) + column].Set (
				static_cast<float> (column) / (columns - 1),
				static_cast<float> (row) / (rows - 1));
		}
	}
	model.Install_Texture_Coordinates (texture_coordinates, vertex_count);
	delete[] texture_coordinates;

	Vector3 terrain_color;
	Get_Biome_Terrain_Color (biome, terrain_color);
	VertexMaterialClass *material = new VertexMaterialClass;
	material->Set_Ambient (terrain_color * 0.45F);
	material->Set_Diffuse (terrain_color);
	model.Set_Single_Material (material);
	material->Release_Ref ();
	model.Set_Single_Shader (ShaderClass::_PresetOpaqueShader);
	TextureClass *texture = _pThe3DAssetManager->Get_Texture (terrain_texture_name);
	if (texture == NULL) {
		error.Format ("could not load biome terrain texture: %s", terrain_texture_name);
		return false;
	}
	model.Set_Single_Texture (texture);
	texture->Release_Ref ();

	model.Compute_Lighting_Normals ();
	model.Compute_Geometry_Bounds ();
	AABoxClass terrain_bounds;
	model.Get_Bounding_Box (&terrain_bounds);
	CString terrain_mesh_path = ::Make_Path (AssetPackageMgrClass::Get_Current_Package_Path (), terrain_mesh_filename);
	CString terrain_path = ::Make_Path (AssetPackageMgrClass::Get_Current_Package_Path (), terrain_filename);
	RawFileClass terrain_mesh_file (terrain_mesh_path);
	if (!terrain_mesh_file.Open (RawFileClass::WRITE)) {
		error.Format ("could not create generated terrain mesh: %s", (LPCTSTR)terrain_mesh_path);
		return false;
	}

	ChunkSaveClass terrain_mesh_save (&terrain_mesh_file);
	const bool mesh_saved = terrain_mesh_save.Begin_Chunk (W3D_CHUNK_MESH) &&
		(model.Save_W3D (terrain_mesh_save) == WW3D_ERROR_OK) && terrain_mesh_save.End_Chunk ();
	terrain_mesh_file.Close ();
	if (!mesh_saved) {
		error.Format ("could not save generated terrain mesh: %s", (LPCTSTR)terrain_mesh_path);
		return false;
	}

	ProcMapTerrainMeshModelClass collision_model;
	collision_model.Reset (polygon_count, vertex_count, 1);
	collision_model.Set_Name (terrain_collision_name);
	collision_model.Set_W3D_Attributes (W3D_MESH_FLAG_COLLISION_TYPE_PHYSICAL |
		W3D_MESH_FLAG_COLLISION_TYPE_VIS | W3D_MESH_FLAG_COLLISION_TYPE_CAMERA |
		W3D_MESH_FLAG_COLLISION_TYPE_VEHICLE | W3D_MESH_FLAG_HIDDEN);
	Vector3 *collision_vertices = collision_model.Get_Vertex_Array ();
	for (int index = 0; index < vertex_count; index ++) {
		collision_vertices[index] = vertices[index];
	}
	TriIndex *collision_polygons = collision_model.Get_Mutable_Polygon_Array ();
	for (int index = 0; index < polygon_count; index ++) {
		collision_polygons[index] = polygons[index];
	}
	uint8 *collision_surface_types = collision_model.Get_Poly_Surface_Type_Array ();
	for (int index = 0; index < polygon_count; index ++) {
		collision_surface_types[index] = surface_types[index];
	}
	VertexMaterialClass *collision_material = new VertexMaterialClass;
	collision_material->Set_Ambient (Vector3 (0.0F, 0.0F, 0.0F));
	collision_material->Set_Diffuse (Vector3 (0.0F, 0.0F, 0.0F));
	collision_model.Set_Single_Material (collision_material);
	collision_material->Release_Ref ();
	collision_model.Set_Single_Shader (ShaderClass::_PresetOpaqueSolidShader);
	collision_model.Compute_Lighting_Normals ();
	collision_model.Compute_Geometry_Bounds ();
	CString terrain_collision_path = ::Make_Path (
		AssetPackageMgrClass::Get_Current_Package_Path (), terrain_collision_filename);
	RawFileClass terrain_collision_file (terrain_collision_path);
	if (!terrain_collision_file.Open (RawFileClass::WRITE)) {
		error.Format ("could not create generated terrain collision mesh: %s", (LPCTSTR)terrain_collision_path);
		return false;
	}
	ChunkSaveClass terrain_collision_save (&terrain_collision_file);
	const bool collision_saved = terrain_collision_save.Begin_Chunk (W3D_CHUNK_MESH) &&
		(collision_model.Save_W3D (terrain_collision_save) == WW3D_ERROR_OK) &&
		terrain_collision_save.End_Chunk ();
	terrain_collision_file.Close ();
	if (!collision_saved) {
		error.Format ("could not save generated terrain collision mesh: %s", (LPCTSTR)terrain_collision_path);
		return false;
	}

	CString water_mesh_path;
	if (has_water) {
		ProcMapTerrainMeshModelClass water_model;
		water_model.Reset (2, 4, 1);
		water_model.Set_Name (water_mesh_name);
		water_model.Set_W3D_Attributes (W3D_MESH_FLAG_COLLISION_TYPE_PROJECTILE |
			W3D_MESH_FLAG_TWO_SIDED);
		Vector3 *water_vertices = water_model.Get_Vertex_Array ();
		const float water_z = Get_Procedural_Water_Level (profile);
		water_vertices[0].Set (ProcMapTerrainMinimumX, ProcMapTerrainMinimumY, water_z);
		water_vertices[1].Set (ProcMapTerrainMaximumX, ProcMapTerrainMinimumY, water_z);
		water_vertices[2].Set (ProcMapTerrainMaximumX, ProcMapTerrainMaximumY, water_z);
		water_vertices[3].Set (ProcMapTerrainMinimumX, ProcMapTerrainMaximumY, water_z);
		TriIndex *water_polygons = water_model.Get_Mutable_Polygon_Array ();
		water_polygons[0] = TriIndex (0, 1, 2);
		water_polygons[1] = TriIndex (0, 2, 3);
		uint8 *water_surface_types = water_model.Get_Poly_Surface_Type_Array ();
		water_surface_types[0] = SURFACE_TYPE_WATER_PERMEABLE;
		water_surface_types[1] = SURFACE_TYPE_WATER_PERMEABLE;
		VertexMaterialClass *water_material = new VertexMaterialClass;
		water_material->Set_Ambient (Vector3 (0.10F, 0.28F, 0.34F));
		water_material->Set_Diffuse (Vector3 (0.18F, 0.52F, 0.62F));
		water_material->Set_Opacity (0.64F);
		water_model.Set_Single_Material (water_material);
		water_material->Release_Ref ();
		water_model.Set_Single_Shader (ShaderClass::_PresetAlphaSolidShader);
		water_model.Set_Sort_Level (1);
		water_model.Compute_Lighting_Normals ();
		water_model.Compute_Geometry_Bounds ();
		water_mesh_path = ::Make_Path (AssetPackageMgrClass::Get_Current_Package_Path (), water_mesh_filename);
		RawFileClass water_mesh_file (water_mesh_path);
		if (!water_mesh_file.Open (RawFileClass::WRITE)) {
			error.Format ("could not create generated water mesh: %s", (LPCTSTR)water_mesh_path);
			return false;
		}
		ChunkSaveClass water_mesh_save (&water_mesh_file);
		const bool water_saved = water_mesh_save.Begin_Chunk (W3D_CHUNK_MESH) &&
			(water_model.Save_W3D (water_mesh_save) == WW3D_ERROR_OK) && water_mesh_save.End_Chunk ();
		water_mesh_file.Close ();
		if (!water_saved) {
			error.Format ("could not save generated water mesh: %s", (LPCTSTR)water_mesh_path);
			return false;
		}
	}

	CString boundary_mesh_path;
	if (!Save_Procedural_Boundary_Mesh (biome, false, boundary_mesh_path, error)) {
		return false;
	}

	RawFileClass terrain_file (terrain_path);
	if (!terrain_file.Open (RawFileClass::WRITE)) {
		error.Format ("could not create generated terrain collection: %s", (LPCTSTR)terrain_path);
		return false;
	}
	W3dCollectionHeaderStruct header;
	::memset (&header, 0, sizeof (header));
	header.Version = W3D_CURRENT_COLLECTION_VERSION;
	::lstrcpyn (header.Name, terrain_name, W3D_NAME_LEN);
	header.RenderObjectCount = has_water ? 3 : 2;
	ChunkSaveClass terrain_save (&terrain_file);
	const int terrain_mesh_name_length = terrain_mesh_name.GetLength () + 1;
	const int boundary_mesh_name_length = boundary_mesh_name.GetLength () + 1;
	bool collection_saved = terrain_save.Begin_Chunk (W3D_CHUNK_COLLECTION) &&
		terrain_save.Begin_Chunk (W3D_CHUNK_COLLECTION_HEADER) &&
		terrain_save.Write (&header, sizeof (header)) == sizeof (header) &&
		terrain_save.End_Chunk () &&
		terrain_save.Begin_Chunk (W3D_CHUNK_COLLECTION_OBJ_NAME) &&
		terrain_save.Write ((LPCTSTR)terrain_mesh_name, terrain_mesh_name_length) == terrain_mesh_name_length &&
		terrain_save.End_Chunk () &&
		terrain_save.Begin_Chunk (W3D_CHUNK_COLLECTION_OBJ_NAME) &&
		terrain_save.Write ((LPCTSTR)boundary_mesh_name, boundary_mesh_name_length) == boundary_mesh_name_length &&
		terrain_save.End_Chunk ();
	if (collection_saved && has_water) {
		const int water_mesh_name_length = water_mesh_name.GetLength () + 1;
		collection_saved = terrain_save.Begin_Chunk (W3D_CHUNK_COLLECTION_OBJ_NAME) &&
			terrain_save.Write ((LPCTSTR)water_mesh_name, water_mesh_name_length) == water_mesh_name_length &&
			terrain_save.End_Chunk ();
	}
	collection_saved = collection_saved && terrain_save.End_Chunk ();
	terrain_file.Close ();
	if (!collection_saved) {
		error.Format ("could not save generated terrain collection: %s", (LPCTSTR)terrain_path);
		return false;
	}

	::Get_File_Mgr ()->Add_File (terrain_mesh_path);
	::Get_File_Mgr ()->Add_File (terrain_collision_path);
	if (has_water) {
		::Get_File_Mgr ()->Add_File (water_mesh_path);
	}
	::Get_File_Mgr ()->Add_File (boundary_mesh_path);
	::Get_File_Mgr ()->Add_File (terrain_path);
	if (!_pThe3DAssetManager->Load_3D_Assets (terrain_mesh_path)) {
		error.Format ("could not load generated terrain mesh: %s", (LPCTSTR)terrain_mesh_path);
		return false;
	}
	if (!_pThe3DAssetManager->Load_3D_Assets (terrain_collision_path)) {
		error.Format ("could not load generated terrain collision mesh: %s", (LPCTSTR)terrain_collision_path);
		return false;
	}
	if (has_water && !_pThe3DAssetManager->Load_3D_Assets (water_mesh_path)) {
		error.Format ("could not load generated water mesh: %s", (LPCTSTR)water_mesh_path);
		return false;
	}
	if (!_pThe3DAssetManager->Load_3D_Assets (boundary_mesh_path)) {
		error.Format ("could not load generated boundary mesh: %s", (LPCTSTR)boundary_mesh_path);
		return false;
	}
	if (!_pThe3DAssetManager->Load_3D_Assets (terrain_path)) {
		error.Format ("could not load generated terrain collection: %s", (LPCTSTR)terrain_path);
		return false;
	}
	const bool has_mesh_prototype = _pThe3DAssetManager->Find_Prototype (terrain_mesh_name) != NULL;
	const bool has_collision_prototype = _pThe3DAssetManager->Find_Prototype (terrain_collision_name) != NULL;
	const bool has_water_prototype = !has_water || _pThe3DAssetManager->Find_Prototype (water_mesh_name) != NULL;
	const bool has_boundary_prototype = _pThe3DAssetManager->Find_Prototype (boundary_mesh_name) != NULL;
	const bool has_collection_prototype = _pThe3DAssetManager->Find_Prototype (terrain_name) != NULL;
	if (!has_mesh_prototype || !has_collision_prototype || !has_water_prototype ||
		!has_boundary_prototype || !has_collection_prototype)
	{
		error.Format ("generated terrain asset prototype registration failed (mesh=%d collision=%d water=%d boundary=%d collection=%d)",
			has_mesh_prototype ? 1 : 0, has_collision_prototype ? 1 : 0,
			has_water_prototype ? 1 : 0, has_boundary_prototype ? 1 : 0,
			has_collection_prototype ? 1 : 0);
		return false;
	}

	PresetClass *terrain_preset = PresetMgrClass::Find_Preset ("Big Terrain");
	if (terrain_preset == NULL || terrain_preset->Get_Class_ID () != CLASSID_TERRAIN) {
		error = "required terrain template preset is missing";
		return false;
	}
	TerrainDefinitionClass *definition = static_cast<TerrainDefinitionClass *> (terrain_preset->Get_Definition ());
	if (definition == NULL) {
		error = "terrain template has no definition";
		return false;
	}
	definition->Set_Model_Name (terrain_filename);
	return Create_Preset_Node ("Big Terrain", Make_Transform (0.0F, 0.0F, 0.0F, 0.0F), error) != NULL;
}


void
Add_Quad (std::vector<Vector3> &vertices, std::vector<TriIndex> &polygons,
	const Vector3 &a, const Vector3 &b, const Vector3 &c, const Vector3 &d)
{
	const int first = static_cast<int> (vertices.size ());
	vertices.push_back (a);
	vertices.push_back (b);
	vertices.push_back (c);
	vertices.push_back (d);
	polygons.push_back (TriIndex (first, first + 1, first + 2));
	polygons.push_back (TriIndex (first, first + 2, first + 3));
}


void
Add_Box (std::vector<Vector3> &vertices, std::vector<TriIndex> &polygons,
	float minimum_x, float maximum_x, float minimum_y, float maximum_y, float minimum_z, float maximum_z)
{
	Add_Quad (vertices, polygons,
		Vector3 (minimum_x, minimum_y, maximum_z), Vector3 (maximum_x, minimum_y, maximum_z),
		Vector3 (maximum_x, maximum_y, maximum_z), Vector3 (minimum_x, maximum_y, maximum_z));
	Add_Quad (vertices, polygons,
		Vector3 (maximum_x, minimum_y, minimum_z), Vector3 (minimum_x, minimum_y, minimum_z),
		Vector3 (minimum_x, maximum_y, minimum_z), Vector3 (maximum_x, maximum_y, minimum_z));
	Add_Quad (vertices, polygons,
		Vector3 (minimum_x, minimum_y, minimum_z), Vector3 (maximum_x, minimum_y, minimum_z),
		Vector3 (maximum_x, minimum_y, maximum_z), Vector3 (minimum_x, minimum_y, maximum_z));
	Add_Quad (vertices, polygons,
		Vector3 (maximum_x, maximum_y, minimum_z), Vector3 (minimum_x, maximum_y, minimum_z),
		Vector3 (minimum_x, maximum_y, maximum_z), Vector3 (maximum_x, maximum_y, maximum_z));
	Add_Quad (vertices, polygons,
		Vector3 (minimum_x, maximum_y, minimum_z), Vector3 (minimum_x, minimum_y, minimum_z),
		Vector3 (minimum_x, minimum_y, maximum_z), Vector3 (minimum_x, maximum_y, maximum_z));
	Add_Quad (vertices, polygons,
		Vector3 (maximum_x, minimum_y, minimum_z), Vector3 (maximum_x, maximum_y, minimum_z),
		Vector3 (maximum_x, maximum_y, maximum_z), Vector3 (maximum_x, minimum_y, maximum_z));
}


bool
Create_Procedural_Crossing_Meshes (CString &error)
{
	int mesh_crossing_count = 0;
	for (int index = 0; index < ProcMapWorld.CrossingCount; index ++) {
		if (Crossing_Uses_Mesh (ProcMapWorld.Crossings[index].Kind)) {
			mesh_crossing_count ++;
		}
	}
	if (mesh_crossing_count == 0) {
		return true;
	}

	static const float section_y[] =
	{
		-144.0F, -112.0F, -80.0F, -48.0F, -16.0F,
		16.0F, 48.0F, 80.0F, 112.0F, 144.0F
	};
	static const float section_z[] =
	{
		0.25F, 4.0F, 8.0F, 13.0F, 18.0F,
		18.0F, 13.0F, 8.0F, 4.0F, 0.25F
	};
	const int section_count = sizeof (section_y) / sizeof (section_y[0]);
	const float half_width = 9.0F;
	const float deck_thickness = 1.5F;
	std::vector<Vector3> vertices;
	std::vector<TriIndex> polygons;

	for (int index = 0; index < section_count - 1; index ++) {
		Add_Quad (vertices, polygons,
			Vector3 (-half_width, section_y[index], section_z[index]),
			Vector3 (half_width, section_y[index], section_z[index]),
			Vector3 (half_width, section_y[index + 1], section_z[index + 1]),
			Vector3 (-half_width, section_y[index + 1], section_z[index + 1]));
		Add_Quad (vertices, polygons,
			Vector3 (-half_width, section_y[index + 1], section_z[index + 1] - deck_thickness),
			Vector3 (-half_width, section_y[index], section_z[index] - deck_thickness),
			Vector3 (-half_width, section_y[index], section_z[index]),
			Vector3 (-half_width, section_y[index + 1], section_z[index + 1]));
		Add_Quad (vertices, polygons,
			Vector3 (half_width, section_y[index], section_z[index] - deck_thickness),
			Vector3 (half_width, section_y[index + 1], section_z[index + 1] - deck_thickness),
			Vector3 (half_width, section_y[index + 1], section_z[index + 1]),
			Vector3 (half_width, section_y[index], section_z[index]));
	}

	Add_Box (vertices, polygons, -7.5F, -5.0F, -26.0F, -21.0F, -24.0F, 18.0F);
	Add_Box (vertices, polygons, 5.0F, 7.5F, -26.0F, -21.0F, -24.0F, 18.0F);
	Add_Box (vertices, polygons, -7.5F, -5.0F, 21.0F, 26.0F, -24.0F, 18.0F);
	Add_Box (vertices, polygons, 5.0F, 7.5F, 21.0F, 26.0F, -24.0F, 18.0F);

	ProcMapTerrainMeshModelClass model;
	model.Reset (static_cast<int> (polygons.size ()), static_cast<int> (vertices.size ()), 1);
	const CString bridge_mesh_name = Make_ProcMap_Asset_Name ("om");
	const CString bridge_mesh_filename = Make_ProcMap_Asset_Name ("om", ".w3d");
	const CString overpass_name = Make_ProcMap_Asset_Name ("ov");
	const CString overpass_filename = Make_ProcMap_Asset_Name ("ov", ".w3d");
	model.Set_Name (bridge_mesh_name);
	model.Set_W3D_Attributes (W3D_MESH_FLAG_COLLISION_TYPE_PHYSICAL |
		W3D_MESH_FLAG_COLLISION_TYPE_VIS | W3D_MESH_FLAG_CAST_SHADOW);
	Vector3 *model_vertices = model.Get_Vertex_Array ();
	for (std::size_t index = 0; index < vertices.size (); index ++) {
		model_vertices[index] = vertices[index];
	}
	TriIndex *model_polygons = model.Get_Mutable_Polygon_Array ();
	for (std::size_t index = 0; index < polygons.size (); index ++) {
		model_polygons[index] = polygons[index];
	}

	VertexMaterialClass *material = new VertexMaterialClass;
	material->Set_Ambient (Vector3 (0.17F, 0.18F, 0.16F));
	material->Set_Diffuse (Vector3 (0.43F, 0.45F, 0.41F));
	model.Set_Single_Material (material);
	material->Release_Ref ();
	model.Set_Single_Shader (ShaderClass::_PresetOpaqueSolidShader);
	model.Compute_Lighting_Normals ();
	model.Compute_Geometry_Bounds ();

	CString mesh_path = ::Make_Path (AssetPackageMgrClass::Get_Current_Package_Path (), bridge_mesh_filename);
	RawFileClass mesh_file (mesh_path);
	if (!mesh_file.Open (RawFileClass::WRITE)) {
		error.Format ("could not create generated overpass mesh: %s", (LPCTSTR)mesh_path);
		return false;
	}
	ChunkSaveClass mesh_save (&mesh_file);
	const bool mesh_saved = mesh_save.Begin_Chunk (W3D_CHUNK_MESH) &&
		(model.Save_W3D (mesh_save) == WW3D_ERROR_OK) && mesh_save.End_Chunk ();
	mesh_file.Close ();
	if (!mesh_saved) {
		error.Format ("could not save generated overpass mesh: %s", (LPCTSTR)mesh_path);
		return false;
	}

	CString collection_path = ::Make_Path (AssetPackageMgrClass::Get_Current_Package_Path (), overpass_filename);
	RawFileClass collection_file (collection_path);
	if (!collection_file.Open (RawFileClass::WRITE)) {
		error.Format ("could not create generated overpass collection: %s", (LPCTSTR)collection_path);
		return false;
	}
	W3dCollectionHeaderStruct header;
	::memset (&header, 0, sizeof (header));
	header.Version = W3D_CURRENT_COLLECTION_VERSION;
	::lstrcpyn (header.Name, overpass_name, W3D_NAME_LEN);
	header.RenderObjectCount = 1;
	ChunkSaveClass collection_save (&collection_file);
	const int bridge_mesh_name_length = bridge_mesh_name.GetLength () + 1;
	const bool collection_saved = collection_save.Begin_Chunk (W3D_CHUNK_COLLECTION) &&
		collection_save.Begin_Chunk (W3D_CHUNK_COLLECTION_HEADER) &&
		collection_save.Write (&header, sizeof (header)) == sizeof (header) &&
		collection_save.End_Chunk () &&
		collection_save.Begin_Chunk (W3D_CHUNK_COLLECTION_OBJ_NAME) &&
		collection_save.Write ((LPCTSTR)bridge_mesh_name, bridge_mesh_name_length) == bridge_mesh_name_length &&
		collection_save.End_Chunk () && collection_save.End_Chunk ();
	collection_file.Close ();
	if (!collection_saved) {
		error.Format ("could not save generated overpass collection: %s", (LPCTSTR)collection_path);
		return false;
	}

	::Get_File_Mgr ()->Add_File (mesh_path);
	::Get_File_Mgr ()->Add_File (collection_path);
	const bool mesh_loaded = _pThe3DAssetManager->Load_3D_Assets (mesh_path);
	const bool collection_loaded = _pThe3DAssetManager->Load_3D_Assets (collection_path);
	const bool has_mesh_prototype = _pThe3DAssetManager->Find_Prototype (bridge_mesh_name) != NULL;
	const bool has_collection_prototype = _pThe3DAssetManager->Find_Prototype (overpass_name) != NULL;
	if (!mesh_loaded || !collection_loaded || !has_mesh_prototype || !has_collection_prototype)
	{
		error.Format ("generated overpass asset registration failed (mesh_load=%d collection_load=%d mesh=%d collection=%d)",
			mesh_loaded ? 1 : 0, collection_loaded ? 1 : 0,
			has_mesh_prototype ? 1 : 0, has_collection_prototype ? 1 : 0);
		return false;
	}

	PresetClass *overpass_preset = PresetMgrClass::Find_Preset ("Bumpy Big Terrain");
	if (overpass_preset == NULL || overpass_preset->Get_Class_ID () != CLASSID_TERRAIN) {
		error = "required overpass terrain template preset is missing: Bumpy Big Terrain";
		return false;
	}
	TerrainDefinitionClass *definition = static_cast<TerrainDefinitionClass *> (overpass_preset->Get_Definition ());
	if (definition == NULL) {
		error = "overpass template has no terrain definition";
		return false;
	}
	definition->Set_Model_Name (overpass_filename);
	for (int index = 0; index < ProcMapWorld.CrossingCount; index ++) {
		const ProcMapCrossingPlan &crossing = ProcMapWorld.Crossings[index];
		if (!Crossing_Uses_Mesh (crossing.Kind)) {
			continue;
		}
		const float heading = static_cast<float> (::atan2 (crossing.AxisY, crossing.AxisX)) -
			(PROC_MAP_PI * 0.5F);
		if (Create_Typed_Preset_Node (CLASSID_TERRAIN, "Bumpy Big Terrain",
			Make_Transform (crossing.CenterX, crossing.CenterY, 0.0F, heading), error) == NULL)
		{
			return false;
		}
	}
	return true;
}


bool
Create_Procedural_Tunnel_Meshes (CString &error)
{
	int tunnel_count = 0;
	for (int index = 0; index < ProcMapWorld.CrossingCount; index ++) {
		tunnel_count += ProcMapWorld.Crossings[index].Kind == PROC_MAP_CROSSING_TUNNEL ? 1 : 0;
	}
	if (tunnel_count == 0) {
		return true;
	}

	const float half_width = 10.0F;
	const float half_length = 92.0F;
	const float spring_height = 4.0F;
	const float arch_radius = 10.0F;
	const int arch_segments = 10;
	std::vector<Vector3> vertices;
	std::vector<TriIndex> polygons;
	Add_Quad (vertices, polygons,
		Vector3 (-half_width, -half_length, 0.18F), Vector3 (half_width, -half_length, 0.18F),
		Vector3 (half_width, half_length, 0.18F), Vector3 (-half_width, half_length, 0.18F));
	Add_Quad (vertices, polygons,
		Vector3 (-half_width, half_length, 0.18F), Vector3 (-half_width, -half_length, 0.18F),
		Vector3 (-half_width, -half_length, spring_height),
		Vector3 (-half_width, half_length, spring_height));
	Add_Quad (vertices, polygons,
		Vector3 (half_width, -half_length, 0.18F), Vector3 (half_width, half_length, 0.18F),
		Vector3 (half_width, half_length, spring_height),
		Vector3 (half_width, -half_length, spring_height));
	for (int segment = 0; segment < arch_segments; segment ++) {
		const float first_angle = PROC_MAP_PI - (PROC_MAP_PI * segment / arch_segments);
		const float second_angle = PROC_MAP_PI - (PROC_MAP_PI * (segment + 1) / arch_segments);
		const float first_x = static_cast<float> (::cos (first_angle)) * arch_radius;
		const float first_z = spring_height + (static_cast<float> (::sin (first_angle)) * arch_radius);
		const float second_x = static_cast<float> (::cos (second_angle)) * arch_radius;
		const float second_z = spring_height + (static_cast<float> (::sin (second_angle)) * arch_radius);
		Add_Quad (vertices, polygons,
			Vector3 (first_x, -half_length, first_z), Vector3 (second_x, -half_length, second_z),
			Vector3 (second_x, half_length, second_z), Vector3 (first_x, half_length, first_z));
	}
	Add_Box (vertices, polygons, -15.0F, -10.0F, -98.0F, -88.0F, -1.0F, 14.5F);
	Add_Box (vertices, polygons, 10.0F, 15.0F, -98.0F, -88.0F, -1.0F, 14.5F);
	Add_Box (vertices, polygons, -10.0F, 10.0F, -98.0F, -88.0F, 13.5F, 16.5F);
	Add_Box (vertices, polygons, -15.0F, -10.0F, 88.0F, 98.0F, -1.0F, 14.5F);
	Add_Box (vertices, polygons, 10.0F, 15.0F, 88.0F, 98.0F, -1.0F, 14.5F);
	Add_Box (vertices, polygons, -10.0F, 10.0F, 88.0F, 98.0F, 13.5F, 16.5F);
	Add_Box (vertices, polygons, -23.0F, -10.0F, -82.0F, 82.0F, -2.0F, 6.0F);
	Add_Box (vertices, polygons, 10.0F, 23.0F, -82.0F, 82.0F, -2.0F, 6.0F);

	const CString tunnel_mesh_name = Make_ProcMap_Asset_Name ("tm");
	const CString tunnel_mesh_filename = Make_ProcMap_Asset_Name ("tm", ".w3d");
	const CString tunnel_name = Make_ProcMap_Asset_Name ("tv");
	const CString tunnel_filename = Make_ProcMap_Asset_Name ("tv", ".w3d");
	ProcMapTerrainMeshModelClass model;
	model.Reset (static_cast<int> (polygons.size ()), static_cast<int> (vertices.size ()), 1);
	model.Set_Name (tunnel_mesh_name);
	model.Set_W3D_Attributes (W3D_MESH_FLAG_COLLISION_TYPE_PHYSICAL |
		W3D_MESH_FLAG_COLLISION_TYPE_PROJECTILE | W3D_MESH_FLAG_COLLISION_TYPE_VIS |
		W3D_MESH_FLAG_COLLISION_TYPE_CAMERA | W3D_MESH_FLAG_COLLISION_TYPE_VEHICLE |
		W3D_MESH_FLAG_TWO_SIDED | W3D_MESH_FLAG_CAST_SHADOW);
	Vector3 *model_vertices = model.Get_Vertex_Array ();
	for (std::size_t index = 0; index < vertices.size (); index ++) {
		model_vertices[index] = vertices[index];
	}
	TriIndex *model_polygons = model.Get_Mutable_Polygon_Array ();
	for (std::size_t index = 0; index < polygons.size (); index ++) {
		model_polygons[index] = polygons[index];
	}
	Vector2 *texture_coordinates = new Vector2[vertices.size ()];
	for (std::size_t index = 0; index < vertices.size (); index ++) {
		texture_coordinates[index].Set ((vertices[index].X + 24.0F) / 48.0F,
			(vertices[index].Y + half_length) / (half_length * 2.0F));
	}
	model.Install_Texture_Coordinates (texture_coordinates, static_cast<int> (vertices.size ()));
	delete[] texture_coordinates;
	VertexMaterialClass *material = new VertexMaterialClass;
	material->Set_Ambient (Vector3 (0.24F, 0.24F, 0.22F));
	material->Set_Diffuse (Vector3 (0.62F, 0.60F, 0.54F));
	model.Set_Single_Material (material);
	material->Release_Ref ();
	model.Set_Single_Shader (ShaderClass::_PresetOpaqueShader);
	const CString terrain_texture_name = Make_ProcMap_Asset_Name ("px", ".tga");
	TextureClass *texture = _pThe3DAssetManager->Get_Texture (terrain_texture_name);
	if (texture == NULL) {
		error.Format ("could not load tunnel terrain texture: %s", (LPCTSTR)terrain_texture_name);
		return false;
	}
	model.Set_Single_Texture (texture);
	texture->Release_Ref ();
	model.Compute_Lighting_Normals ();
	model.Compute_Geometry_Bounds ();

	const CString mesh_path = ::Make_Path (
		AssetPackageMgrClass::Get_Current_Package_Path (), tunnel_mesh_filename);
	RawFileClass mesh_file (mesh_path);
	if (!mesh_file.Open (RawFileClass::WRITE)) {
		error.Format ("could not create generated tunnel mesh: %s", (LPCTSTR)mesh_path);
		return false;
	}
	ChunkSaveClass mesh_save (&mesh_file);
	const bool mesh_saved = mesh_save.Begin_Chunk (W3D_CHUNK_MESH) &&
		(model.Save_W3D (mesh_save) == WW3D_ERROR_OK) && mesh_save.End_Chunk ();
	mesh_file.Close ();
	if (!mesh_saved) {
		error.Format ("could not save generated tunnel mesh: %s", (LPCTSTR)mesh_path);
		return false;
	}

	const CString collection_path = ::Make_Path (
		AssetPackageMgrClass::Get_Current_Package_Path (), tunnel_filename);
	RawFileClass collection_file (collection_path);
	if (!collection_file.Open (RawFileClass::WRITE)) {
		error.Format ("could not create generated tunnel collection: %s", (LPCTSTR)collection_path);
		return false;
	}
	W3dCollectionHeaderStruct header;
	::memset (&header, 0, sizeof (header));
	header.Version = W3D_CURRENT_COLLECTION_VERSION;
	::lstrcpyn (header.Name, tunnel_name, W3D_NAME_LEN);
	header.RenderObjectCount = 1;
	ChunkSaveClass collection_save (&collection_file);
	const int mesh_name_length = tunnel_mesh_name.GetLength () + 1;
	const bool collection_saved = collection_save.Begin_Chunk (W3D_CHUNK_COLLECTION) &&
		collection_save.Begin_Chunk (W3D_CHUNK_COLLECTION_HEADER) &&
		collection_save.Write (&header, sizeof (header)) == sizeof (header) &&
		collection_save.End_Chunk () &&
		collection_save.Begin_Chunk (W3D_CHUNK_COLLECTION_OBJ_NAME) &&
		collection_save.Write ((LPCTSTR)tunnel_mesh_name, mesh_name_length) == mesh_name_length &&
		collection_save.End_Chunk () && collection_save.End_Chunk ();
	collection_file.Close ();
	if (!collection_saved) {
		error.Format ("could not save generated tunnel collection: %s", (LPCTSTR)collection_path);
		return false;
	}

	::Get_File_Mgr ()->Add_File (mesh_path);
	::Get_File_Mgr ()->Add_File (collection_path);
	if (!_pThe3DAssetManager->Load_3D_Assets (mesh_path) ||
		!_pThe3DAssetManager->Load_3D_Assets (collection_path) ||
		_pThe3DAssetManager->Find_Prototype (tunnel_mesh_name) == NULL ||
		_pThe3DAssetManager->Find_Prototype (tunnel_name) == NULL)
	{
		error = "generated tunnel asset registration failed";
		return false;
	}
	PresetClass *preset = PresetMgrClass::Find_Preset ("Bumpy Big Terrain");
	if (preset == NULL || preset->Get_Class_ID () != CLASSID_TERRAIN) {
		error = "required tunnel terrain template preset is missing: Bumpy Big Terrain";
		return false;
	}
	TerrainDefinitionClass *definition = static_cast<TerrainDefinitionClass *> (preset->Get_Definition ());
	if (definition == NULL) {
		error = "tunnel template has no terrain definition";
		return false;
	}
	definition->Set_Model_Name (tunnel_filename);
	for (int index = 0; index < ProcMapWorld.CrossingCount; index ++) {
		const ProcMapCrossingPlan &crossing = ProcMapWorld.Crossings[index];
		if (crossing.Kind != PROC_MAP_CROSSING_TUNNEL) {
			continue;
		}
		const float heading = static_cast<float> (::atan2 (crossing.AxisY, crossing.AxisX)) -
			(PROC_MAP_PI * 0.5F);
		if (Create_Typed_Preset_Node (CLASSID_TERRAIN, "Bumpy Big Terrain",
			Make_Transform (crossing.CenterX, crossing.CenterY, 0.0F, heading), error) == NULL)
		{
			return false;
		}
	}
	return true;
}


bool
Create_Tiberium_Field (LPCTSTR preset_name, float x, float y, float ground_z, CString &error)
{
	Matrix3D transform = Make_Transform (x, y, ground_z + 3.0F, 0.0F);
	NodeClass *node = Create_Preset_Node (preset_name, transform, error);
	if (node == NULL) {
		return false;
	}

	if (node->Get_Type () != NODE_TYPE_ZONE) {
		error.Format ("Tiberium field preset did not create a zone: %s", preset_name);
		return false;
	}

	ZoneNodeClass *zone = static_cast<ZoneNodeClass *> (node);
	Box3DClass *box = zone->Get_Box ();
	if (box == NULL) {
		error.Format ("Tiberium field zone has no editor box: %s", preset_name);
		return false;
	}

	box->Set_Dimensions (Vector3 (32.0F, 32.0F, 6.0F));
	zone->Set_Transform (transform);
	return true;
}


bool
Create_Vehicle_Construction_Zone (float x, float y, float ground_z, CString &error)
{
	Matrix3D transform = Make_Transform (x, y, ground_z + 4.0F, 0.0F);
	NodeClass *node = Create_Preset_Node ("Vehicle_Construction", transform, error);
	if (node == NULL) {
		return false;
	}
	if (node->Get_Type () != NODE_TYPE_ZONE) {
		error = "Vehicle_Construction preset did not create a zone";
		return false;
	}

	ZoneNodeClass *zone = static_cast<ZoneNodeClass *> (node);
	Box3DClass *box = zone->Get_Box ();
	if (box == NULL) {
		error = "Vehicle_Construction zone has no editor box";
		return false;
	}
	box->Set_Dimensions (Vector3 (28.0F, 28.0F, 8.0F));
	zone->Set_Transform (transform);
	return true;
}


struct ProcMapWaypathPoint
{
	float X;
	float Y;
	float Z;
};


bool
Create_Vehicle_Delivery_Waypaths (float center_x, float center_y, float ground_z,
	ProcMap::Faction team, CString &error)
{
	static const ProcMapWaypathPoint gdi_paths[3][3] =
	{
		{ { 38.788864F, -29.328543F, 0.206414F }, { 39.726837F, -18.798574F, 0.212777F }, { 49.897369F, -18.597811F, 0.209562F } },
		{ { 38.003448F, -29.510792F, 0.206414F }, { 38.941422F, -18.980824F, 0.212777F }, { 48.154633F, -7.814753F, 0.209562F } },
		{ { 37.375000F, -29.577000F, 0.204000F }, { 37.730911F, -18.658724F, 0.204474F }, { 37.696686F, -7.220987F, 0.204580F } }
	};
	static const ProcMapWaypathPoint nod_paths[3][3] =
	{
		{ { -16.060837F, -29.558468F, 2.237000F }, { -18.393143F, -12.745546F, 1.989718F }, { -34.345413F, -0.704677F, 1.839145F } },
		{ { -18.043579F, -29.691525F, 2.237000F }, { -25.814728F, -21.013218F, 1.989718F }, { -34.741898F, -16.558168F, 1.839131F } },
		{ { -17.263000F, -29.702000F, 2.237000F }, { -22.586258F, -16.320999F, 1.989705F }, { -34.222061F, -8.743372F, 1.839131F } }
	};
	const ProcMapWaypathPoint (*paths)[3] = team == ProcMap::Faction::GDI ? gdi_paths : nod_paths;

	for (int path_index = 0; path_index < 3; path_index ++) {
		const ProcMapWaypathPoint &start = paths[path_index][0];
		float start_x = 0.0F;
		float start_y = 0.0F;
		Transform_Base_Offset (start.X, start.Y, start_x, start_y);
		NodeClass *node = Create_Typed_Preset_Node (CLASSID_WAYPATH, "Vehicle Only Waypath",
			Make_Transform (center_x + start_x, center_y + start_y, ground_z + start.Z,
				ProcMapWorld.Rotation), error);
		if (node == NULL || node->Get_Type () != NODE_TYPE_WAYPATH) {
			if (node != NULL) {
				error = "Vehicle Only Waypath preset created the wrong node type";
			}
			return false;
		}

		WaypathNodeClass *waypath = static_cast<WaypathNodeClass *> (node);
		waypath->Set_Flags (WaypathNodeClass::FLAG_TWO_WAY |
			WaypathNodeClass::FLAG_GROUND_VEHICLE |
			WaypathNodeClass::FLAG_INNATE_PATHFIND);
		for (int point_index = 1; point_index < 3; point_index ++) {
			const ProcMapWaypathPoint &point = paths[path_index][point_index];
			float point_x = 0.0F;
			float point_y = 0.0F;
			Transform_Base_Offset (point.X, point.Y, point_x, point_y);
			waypath->Add_Point (Vector3 (
				center_x + point_x, center_y + point_y, ground_z + point.Z));
		}
	}

	return true;
}


struct ProcMapSpawnPoint
{
	float X;
	float Y;
	float Z;
};


bool
Create_Stock_Base_Spawners (float center_x, float center_y, float base_z,
	ProcMap::Faction team, CString &error)
{
	static const ProcMapSpawnPoint gdi_spawns[] =
	{
		{ -30.325455F, 16.728693F, 0.026001F },
		{ -31.456879F, 12.698969F, 0.026000F },
		{ -29.859573F, 32.781994F, 0.105519F },
		{ -37.555344F, 36.648495F, 0.105519F },
		{ -30.183914F, -37.180325F, 0.073000F },
		{ -35.255295F, -39.686279F, 0.073000F },
		{ -29.163239F, -41.044922F, 0.073000F },
		{ -35.578003F, -41.453999F, 0.073000F },
		{ 26.436859F, -44.187107F, 0.093000F },
		{ 22.417892F, -43.092777F, 0.093000F },
		{ 27.340225F, -22.588106F, 0.348000F },
		{ 26.244034F, -18.788828F, 0.348000F }
	};
	static const ProcMapSpawnPoint nod_spawns[] =
	{
		{ 31.280365F, -23.925755F, 0.001323F },
		{ 29.648117F, -21.437078F, 0.001325F },
		{ 35.804153F, -17.408722F, -0.021000F },
		{ 38.570435F, -18.772604F, -0.021000F },
		{ 35.255524F, 34.339718F, 0.102993F },
		{ 36.490265F, 38.198792F, 0.102994F },
		{ 33.748886F, 25.929911F, 0.022000F },
		{ 36.104065F, 24.343735F, 0.022000F },
		{ -47.222366F, 22.558517F, 0.038531F },
		{ -46.125458F, 24.957424F, 0.038531F },
		{ -51.864273F, 22.709572F, 0.007072F },
		{ -54.476700F, 24.816282F, 0.007073F }
	};
	const ProcMapSpawnPoint *spawns = team == ProcMap::Faction::GDI ? gdi_spawns : nod_spawns;
	const int spawn_count = team == ProcMap::Faction::GDI ?
		static_cast<int> (sizeof (gdi_spawns) / sizeof (gdi_spawns[0])) :
		static_cast<int> (sizeof (nod_spawns) / sizeof (nod_spawns[0]));
	LPCTSTR preset_name = team == ProcMap::Faction::GDI ? "GDI Spawner" : "Nod Spawner";

	for (int index = 0; index < spawn_count; index ++) {
		const ProcMapSpawnPoint &spawn = spawns[index];
		float spawn_x = 0.0F;
		float spawn_y = 0.0F;
		Transform_Base_Offset (spawn.X, spawn.Y, spawn_x, spawn_y);
		NodeClass *node = Create_Preset_Node (preset_name, Make_Transform (
			center_x + spawn_x, center_y + spawn_y, base_z + spawn.Z,
			(-PROC_MAP_PI * 0.5F) + ProcMapWorld.Rotation), error);
		if (node == NULL || node->Get_Type () != NODE_TYPE_SPAWNER) {
			if (node != NULL) {
				error.Format ("player spawner preset created the wrong node type: %s", preset_name);
			}
			return false;
		}
	}

	return true;
}


bool
Create_Pathfind_Start (float x, float y, CString &error)
{
	const Vector3 ray_start (x, y, 512.0F);
	const Vector3 ray_end (x, y, -512.0F);
	CastResultStruct result;
	PhysRayCollisionTestClass ray_test (LineSegClass (ray_start, ray_end), &result,
		STATIC_OBJ_COLLISION_GROUP, COLLISION_TYPE_PHYSICAL);
	ray_test.CheckStaticObjs = true;
	ray_test.CheckDynamicObjs = false;
	PhysicsSceneClass::Get_Instance ()->Cast_Ray (ray_test);
	if (ray_test.CollidedPhysObj == NULL || result.Fraction >= 1.0F || result.Normal.Z <= 0.71F) {
		error.Format ("no walkable terrain below pathfind start at %.1f, %.1f (hit=%d fraction=%.3f normal_z=%.3f)",
			x, y, ray_test.CollidedPhysObj != NULL ? 1 : 0, result.Fraction, result.Normal.Z);
		return false;
	}
	const float ground_z = ray_start.Z + ((ray_end.Z - ray_start.Z) * result.Fraction);

	PathfindStartNodeClass *node = new PathfindStartNodeClass;
	if (node == NULL) {
		error = "could not allocate a pathfind start node";
		return false;
	}

	node->Initialize ();
	NodeMgrClass::Setup_Node_Identity (*node);
	node->Set_Transform (Make_Transform (x, y, ground_z + 0.05F, 0.0F));
	NodeMgrClass::Add_Node (node);
	node->Release_Ref ();
	return true;
}


bool
Create_Pathfind_Start_At_Height (float x, float y, float z, CString &error)
{
	PathfindStartNodeClass *node = new PathfindStartNodeClass;
	if (node == NULL) {
		error = "could not allocate an explicit-height pathfind start node";
		return false;
	}
	node->Initialize ();
	NodeMgrClass::Setup_Node_Identity (*node);
	node->Set_Transform (Make_Transform (x, y, z, 0.0F));
	NodeMgrClass::Add_Node (node);
	node->Release_Ref ();
	return true;
}


LPCTSTR
Select_Prop (LPCTSTR biome, std::uint32_t value)
{
	static LPCTSTR forest_props[12] =
	{
		"pine_green", "pine_grn", "pine_green", "pine_grn", "tree", "jtree",
		"tree", "jtree", "bushleaf_lrg", "bushleaf_sml", "dsp_Small_Bush", "dsp_Bush"
	};
	static LPCTSTR desert_props[12] =
	{
		"dsp_CnC_Rock01", "dsp_CnC_Rock02", "dsp_CnC_Rock03", "dsp_CnC_Rock04",
		"dsp_CnC_Rock05", "dsp_Small_Dead_Bush", "dsp_Dead_Bush", "deadtree",
		"dedpartree", "palm_a", "palm_b", "dsp_small_palm"
	};
	static LPCTSTR snow_props[12] =
	{
		"pine_sno", "pine_sno", "pine_dsno", "pine_dsno", "pine_deadsno", "pine_deadsno",
		"pine_green", "pine_dead", "deadtreeb", "dsp_Small_Dead_Bush", "dsp_CnC_Rock02", "dsp_CnC_Rock04"
	};
	static LPCTSTR tiberium_props[12] =
	{
		"dsp_CnC_Rock01", "dsp_CnC_Rock03", "dsp_CnC_Rock05", "dsp_Small_Dead_Bush",
		"dsp_Dead_Bush", "deadtree", "dedpartree", "pine_dead", "dsp_TibTreeSm", "dsp_TibTree2",
		"dsp_Tiberium_Barrel_Spill", "dsp_Tiberium_Container"
	};
	static LPCTSTR tropical_props[12] =
	{
		"palm_a", "palm_b", "dsp_small_palm", "tree", "jtree", "tree",
		"jtree", "bushleaf_lrg", "bushleaf_sml", "dsp_Small_Bush", "dsp_Bush", "dsp_Bush"
	};
	static LPCTSTR badlands_props[12] =
	{
		"dsp_CnC_Rock01", "dsp_CnC_Rock02", "dsp_CnC_Rock03", "dsp_CnC_Rock04",
		"dsp_CnC_Rock05", "dsp_CnC_Rock03", "dsp_CnC_Rock04", "dsp_Small_Dead_Bush",
		"dsp_Dead_Bush", "deadtree", "dedpartree", "dsp_CnC_Rock02"
	};
	static LPCTSTR volcanic_props[12] =
	{
		"dsp_CnC_Rock01", "dsp_CnC_Rock03", "dsp_CnC_Rock05", "dsp_CnC_Rock01",
		"dsp_CnC_Rock03", "dsp_CnC_Rock05", "dsp_Small_Dead_Bush", "dsp_Dead_Bush",
		"deadtree", "dedpartree", "pine_dead", "deadtreeb"
	};
	static LPCTSTR alpine_props[12] =
	{
		"pine_green", "pine_grn", "pine_sno", "pine_dsno", "pine_dead", "pine_deadsno",
		"dsp_CnC_Rock01", "dsp_CnC_Rock02", "dsp_CnC_Rock03", "dsp_CnC_Rock04",
		"dsp_CnC_Rock05", "dsp_Small_Dead_Bush"
	};
	static LPCTSTR urban_props[12] =
	{
		"tree", "jtree", "tree", "jtree", "bushleaf_lrg", "bushleaf_sml",
		"dsp_Small_Bush", "dsp_Bush", "dsp_CnC_Rock01", "tree", "jtree", "dsp_Bush"
	};
	static LPCTSTR suburban_props[12] =
	{
		"tree", "jtree", "pine_green", "pine_grn", "tree", "jtree",
		"bushleaf_lrg", "bushleaf_sml", "dsp_Small_Bush", "dsp_Bush", "tree", "jtree"
	};

	const ProcMapBiomeProfile &profile = Get_Biome_Profile (biome);
	LPCTSTR *props = forest_props;
	if (profile.Kind == PROC_MAP_BIOME_DESERT) {
		props = desert_props;
	} else if (profile.Kind == PROC_MAP_BIOME_SNOW) {
		props = snow_props;
	} else if (profile.Kind == PROC_MAP_BIOME_TIBERIUM_WASTELAND) {
		props = tiberium_props;
	} else if (profile.Kind == PROC_MAP_BIOME_TROPICAL) {
		props = tropical_props;
	} else if (profile.Kind == PROC_MAP_BIOME_BADLANDS) {
		props = badlands_props;
	} else if (profile.Kind == PROC_MAP_BIOME_VOLCANIC) {
		props = volcanic_props;
	} else if (profile.Kind == PROC_MAP_BIOME_ALPINE) {
		props = alpine_props;
	} else if (profile.Kind == PROC_MAP_BIOME_URBAN) {
		props = urban_props;
	} else if (profile.Kind == PROC_MAP_BIOME_SUBURBAN) {
		props = suburban_props;
	}

	return props[value % 12];
}


bool
Is_Biome_Clearing (LPCTSTR biome, std::uint64_t seed, float x, float y)
{
	const ProcMapBiomeProfile &profile = Get_Biome_Profile (biome);
	if (profile.Kind != PROC_MAP_BIOME_FOREST) {
		return false;
	}

	const float offset = static_cast<float> ((seed >> 8) % 31ULL) - 15.0F;
	const float clearings[3][3] =
	{
		{ -116.0F + offset, 172.0F, 34.0F },
		{ 128.0F, -162.0F - offset, 30.0F },
		{ 96.0F + (offset * 0.4F), 208.0F, 26.0F }
	};
	for (int index = 0; index < 3; index ++) {
		const float delta_x = x - clearings[index][0];
		const float delta_y = y - clearings[index][1];
		if ((delta_x * delta_x) + (delta_y * delta_y) < (clearings[index][2] * clearings[index][2])) {
			return true;
		}
	}
	return false;
}


const ProcMap::GameplaySlot *
Find_Slot (const ProcMap::LayoutResult &layout, ProcMap::SlotKind kind, ProcMap::Faction team,
	int occurrence)
{
	for (std::size_t index = 0; index < layout.Slots.size (); index ++) {
		const ProcMap::GameplaySlot &slot = layout.Slots[index];
		if (slot.Kind == kind && slot.Team == team) {
			if (occurrence == 0) {
				return &slot;
			}
			occurrence --;
		}
	}

	return NULL;
}


bool
Create_Procedural_Base_Exterior (const ProcMap::LayoutResult &layout, std::uint64_t seed,
	LPCTSTR biome, ProcMap::Faction team, CString &error)
{
	const ProcMap::GameplaySlot *building = Find_Slot (layout, ProcMap::SlotKind::Building, team, 0);
	if (building == NULL) {
		error = team == ProcMap::Faction::GDI ? "layout has no GDI building slot" : "layout has no Nod building slot";
		return false;
	}

	const bool is_gdi = team == ProcMap::Faction::GDI;
	float center_x = 0.0F;
	float center_y = 0.0F;
	Get_Slot_World_Point (*building, center_x, center_y);
	const float base_z = Get_Terrain_Height (layout, seed, biome, center_x, center_y) + 0.04F;
	const CString collection_filename = Make_ProcMap_Asset_Name (is_gdi ? "bg" : "bn", ".w3d");
	const CString collection_path = ::Make_Path (AssetPackageMgrClass::Get_Current_Package_Path (), collection_filename);
	if (!::Get_File_Mgr ()->Add_File (collection_path) ||
		!_pThe3DAssetManager->Load_3D_Assets (collection_path))
	{
		error = is_gdi ? "could not load stock GDI base exterior collection" : "could not load stock Nod base exterior collection";
		return false;
	}

	LPCTSTR preset_name = is_gdi ? "mp_GDI_Power_Plant" : "mp_Nod_Power_Plant";
	PresetClass *preset = NULL;
	for (PresetClass *candidate = PresetMgrClass::Get_First (); candidate != NULL;
		candidate = PresetMgrClass::Get_Next (candidate))
	{
		if (candidate->Get_Class_ID () == CLASSID_TERRAIN && ::lstrcmpi (candidate->Get_Name (), preset_name) == 0) {
			preset = candidate;
			break;
		}
	}
	if (preset == NULL) {
		error.Format ("required stock base carrier preset is missing: %s", preset_name);
		return false;
	}
	TerrainDefinitionClass *definition = static_cast<TerrainDefinitionClass *> (preset->Get_Definition ());
	if (definition == NULL) {
		error.Format ("stock base carrier preset has no terrain definition: %s", preset_name);
		return false;
	}
	definition->Set_Model_Name (collection_filename);
	NodeClass *geometry = Create_Typed_Preset_Node (
		CLASSID_TERRAIN, preset_name,
		Make_Transform (center_x, center_y, base_z,
			(-PROC_MAP_PI * 0.5F) + ProcMapWorld.Rotation), error);
	if (geometry == NULL) {
		return false;
	}
	if (Count_Renderable_Models (geometry) == 0) {
		error.Format ("stock base exterior has no renderable model: %s", collection_filename);
		return false;
	}
	TerrainNodeClass *terrain_geometry = geometry->As_TerrainNodeClass ();
	const int proxy_location_count = Count_Distinct_Direct_Terrain_Proxy_Locations (terrain_geometry);
	if (proxy_location_count < 4) {
		error.Format ("stock base terrain proxies collapsed to %d distinct locations: %s",
			proxy_location_count, collection_filename);
		return false;
	}
	ProcMapPurchaseTerminalProxyCount += Count_Purchase_Terminal_Proxies (geometry);

	return true;
}


bool
Create_Stock_Districts (const ProcMap::LayoutResult &layout, std::uint64_t seed,
	LPCTSTR biome, CString &error)
{
	if (ProcMapWorld.SettlementCount == 0) {
		return true;
	}

	const ProcMapBiomeProfile &profile = Get_Biome_Profile (biome);
	const bool urban = profile.Kind == PROC_MAP_BIOME_URBAN;
	PresetClass *preset = PresetMgrClass::Find_Preset ("Bumpy Big Terrain");
	if (preset == NULL || preset->Get_Class_ID () != CLASSID_TERRAIN) {
		error = "required stock district carrier preset is missing: Bumpy Big Terrain";
		return false;
	}
	TerrainDefinitionClass *definition = static_cast<TerrainDefinitionClass *> (preset->Get_Definition ());
	if (definition == NULL) {
		error = "stock district carrier preset has no terrain definition";
		return false;
	}

	for (int index = 0; index < ProcMapWorld.SettlementCount; index ++) {
		const ProcMapWorldPlan::SettlementPlan &settlement = ProcMapWorld.Settlements[index];
		CString prefix;
		prefix.Format (urban ? "u%d" : "s%d", settlement.Variant);
		const CString collection_filename = Make_ProcMap_Asset_Name (prefix, ".w3d");
		const CString collection_path = ::Make_Path (
			AssetPackageMgrClass::Get_Current_Package_Path (), collection_filename);
		if (!::Get_File_Mgr ()->Add_File (collection_path) ||
			!_pThe3DAssetManager->Load_3D_Assets (collection_path))
		{
			error.Format ("could not load stock district collection: %s", (LPCTSTR)collection_filename);
			return false;
		}
		definition->Set_Model_Name (collection_filename);
		const float ground_z = Get_Terrain_Height (
			layout, seed, biome, settlement.CenterX, settlement.CenterY) + 0.04F;
		NodeClass *district = Create_Typed_Preset_Node (
			CLASSID_TERRAIN, "Bumpy Big Terrain",
			Make_Transform (settlement.CenterX, settlement.CenterY, ground_z,
				settlement.Heading), error);
		if (district == NULL) {
			return false;
		}
		if (Count_Renderable_Models (district) == 0) {
			error.Format ("stock district collection has no renderable model: %s",
				(LPCTSTR)collection_filename);
			return false;
		}
	}
	return true;
}


bool
Create_Team_Base (const ProcMap::LayoutResult &layout, std::uint64_t seed,
	LPCTSTR biome, ProcMap::Faction team, CString &error)
{
	const ProcMap::GameplaySlot *building = Find_Slot (layout, ProcMap::SlotKind::Building, team, 0);
	if (building == NULL) {
		error = team == ProcMap::Faction::GDI ? "layout has no GDI building slot" : "layout has no Nod building slot";
		return false;
	}

	float center_x = 0.0F;
	float center_y = 0.0F;
	Get_Slot_World_Point (*building, center_x, center_y);
	const float base_ground_z = Get_Terrain_Height (layout, seed, biome, center_x, center_y);
	const float base_z = base_ground_z + 0.04F;
	const float rotation = (team == ProcMap::Faction::GDI ? 0.0F : PROC_MAP_PI) +
		ProcMapWorld.Rotation;
	LPCTSTR controller_presets[4];
	uint32 controller_class_ids[4];
	if (team == ProcMap::Faction::GDI) {
		controller_presets[0] = "mp_GDI_Power_Plant";
		controller_presets[1] = "mp_GDI_Barracks";
		controller_presets[2] = "mp_GDI_Refinery";
		controller_presets[3] = "mp_GDI_War_Factory";
		controller_class_ids[0] = CLASSID_GAME_OBJECT_DEF_POWERPLANT;
		controller_class_ids[1] = CLASSID_GAME_OBJECT_DEF_SOLDIER_FACTORY;
		controller_class_ids[2] = CLASSID_GAME_OBJECT_DEF_REFINERY;
		controller_class_ids[3] = CLASSID_GAME_OBJECT_DEF_WARFACTORY;
	} else {
		controller_presets[0] = "mp_Nod_Power_Plant";
		controller_presets[1] = "mp_Hand_of_Nod";
		controller_presets[2] = "mp_Nod_Refinery";
		controller_presets[3] = "mp_Nod_Airstrip";
		controller_class_ids[0] = CLASSID_GAME_OBJECT_DEF_POWERPLANT;
		controller_class_ids[1] = CLASSID_GAME_OBJECT_DEF_SOLDIER_FACTORY;
		controller_class_ids[2] = CLASSID_GAME_OBJECT_DEF_REFINERY;
		controller_class_ids[3] = CLASSID_GAME_OBJECT_DEF_AIRSTRIP;
	}

	const float gdi_offsets[4][2] =
	{
		{ -28.4F, 24.6F },
		{ 31.7F, 28.1F },
		{ -30.5F, -25.6F },
		{ 32.3F, -28.1F }
	};
	const float nod_offsets[4][2] =
	{
		{ 35.8F, -22.6F },
		{ -49.7F, 20.0F },
		{ 35.7F, 22.4F },
		{ -29.7F, 0.4F }
	};
	const float (*offsets)[2] = team == ProcMap::Faction::GDI ? gdi_offsets : nod_offsets;
	const float gdi_child_offsets[2][4] =
	{
		{ -20.162598F, -28.673048F, -0.017412F, 0.0F },
		{ 37.498795F, -33.925180F, 0.004473F, PROC_MAP_PI * 0.5F }
	};
	const float nod_child_offsets[2][4] =
	{
		{ 26.711380F, 25.510370F, 0.022086F, PROC_MAP_PI },
		{ -17.014008F, -33.568157F, 3.276554F, -PROC_MAP_PI * 0.5F }
	};
	const float (*child_offsets)[4] = team == ProcMap::Faction::GDI ? gdi_child_offsets : nod_child_offsets;
	float factory_creation_x = 0.0F;
	float factory_creation_y = 0.0F;
	for (int index = 0; index < 4; index ++) {
		float offset_x = 0.0F;
		float offset_y = 0.0F;
		Transform_Base_Offset (offsets[index][0], offsets[index][1], offset_x, offset_y);
		const float building_x = center_x + offset_x;
		const float building_y = center_y + offset_y;
		const Matrix3D building_transform = Make_Transform (building_x, building_y, base_z, rotation);
		NodeClass *controller = Create_Typed_Preset_Node (
			controller_class_ids[index], controller_presets[index], building_transform, error);
		if (controller == NULL || controller->Get_Type () != NODE_TYPE_BUILDING) {
			if (controller != NULL) {
				error.Format ("building controller preset created the wrong node type: %s", controller_presets[index]);
			}
			return false;
		}

		if (index >= 2) {
			BuildingNodeClass *building_node = static_cast<BuildingNodeClass *> (controller);
			if (!building_node->Can_Add_Child_Nodes ()) {
				error.Format ("building controller did not accept its required child transform: %s", controller_presets[index]);
				return false;
			}
			const float *child = child_offsets[index - 2];
			float child_x = 0.0F;
			float child_y = 0.0F;
			Transform_Base_Offset (child[0], child[1], child_x, child_y);
			building_node->Add_Child_Node (Make_Transform (
				center_x + child_x, center_y + child_y, base_z + child[2],
				child[3] + ProcMapWorld.Rotation));
			if (index == 3) {
				factory_creation_x = center_x + child_x;
				factory_creation_y = center_y + child_y;
			}
		}
	}
	if (!Create_Vehicle_Construction_Zone (factory_creation_x, factory_creation_y, base_ground_z, error) ||
		!Create_Vehicle_Delivery_Waypaths (center_x, center_y, base_ground_z, team, error) ||
		!Create_Stock_Base_Spawners (center_x, center_y, base_z, team, error))
	{
		return false;
	}

	return true;
}


bool
Create_Seeded_Vehicles (const ProcMap::LayoutResult &layout, std::uint64_t seed,
	LPCTSTR biome, ProcMap::Faction team, CString &error)
{
	const ProcMap::GameplaySlot *building = Find_Slot (layout, ProcMap::SlotKind::Building, team, 0);
	if (building == NULL) {
		error = team == ProcMap::Faction::GDI ? "layout has no GDI vehicle staging area" : "layout has no Nod vehicle staging area";
		return false;
	}

	LPCTSTR vehicle_spawner = team == ProcMap::Faction::GDI ?
		"CnC_Spawner_GDI_Humm-vee" : "CnC_Spawner_Nod_Buggy";
	ProcMapRandomClass random (seed ^ (team == ProcMap::Faction::GDI ?
		0x4744495645484943ULL : 0x4E4F445645484943ULL));
	const float inward = team == ProcMap::Faction::GDI ? 1.0F : -1.0F;
	const float rotation = (team == ProcMap::Faction::GDI ? 0.0F : PROC_MAP_PI) +
		ProcMapWorld.Rotation;
	float center_x = 0.0F;
	float center_y = 0.0F;
	Get_Slot_World_Point (*building, center_x, center_y);
	const float axis_x = static_cast<float> (::cos (ProcMapWorld.Rotation));
	const float axis_y = static_cast<float> (::sin (ProcMapWorld.Rotation));
	const float lateral_x = -axis_y;
	const float lateral_y = axis_x;
	for (int index = 0; index < 2; index ++) {
		const float forward = (76.0F + random.Range (-3.0F, 3.0F)) * inward;
		const float lateral = (index == 0 ? -18.0F : 18.0F) + random.Range (-2.0F, 2.0F);
		const float x = center_x + (axis_x * forward) + (lateral_x * lateral);
		const float y = center_y + (axis_y * forward) + (lateral_y * lateral);
		const float z = Get_Terrain_Height (layout, seed, biome, x, y) + 0.25F;
		if (Create_Preset_Node (vehicle_spawner, Make_Transform (x, y, z, rotation), error) == NULL)
		{
			return false;
		}
	}

	return true;
}


bool
Is_Clear_Of_Gameplay (const ProcMap::LayoutResult &layout, std::uint64_t seed, LPCTSTR biome,
	float x, float y)
{
	for (std::size_t index = 0; index < layout.Instances.size (); index ++) {
		const ProcMap::ModuleInstance &instance = layout.Instances[index];
		float module_x = 0.0F;
		float module_y = 0.0F;
		Get_Module_World_Point (instance, module_x, module_y);
		const float delta_x = x - module_x;
		const float delta_y = y - module_y;
		if ((delta_x * delta_x) + (delta_y * delta_y) < (46.0F * 46.0F)) {
			return false;
		}
	}

	for (std::size_t index = 0; index < layout.Slots.size (); index ++) {
		const ProcMap::GameplaySlot &slot = layout.Slots[index];
		float slot_x = 0.0F;
		float slot_y = 0.0F;
		Get_Slot_World_Point (slot, slot_x, slot_y);
		const float delta_x = x - slot_x;
		const float delta_y = y - slot_y;
		const float radius = slot.Kind == ProcMap::SlotKind::Building ? 122.0F : 34.0F;
		if ((delta_x * delta_x) + (delta_y * delta_y) < (radius * radius)) {
			return false;
		}
	}

	float gdi_field_x = 0.0F;
	float gdi_field_y = 0.0F;
	float nod_field_x = 0.0F;
	float nod_field_y = 0.0F;
	Get_Seeded_Field_Centers (layout, seed, gdi_field_x, gdi_field_y, nod_field_x, nod_field_y);
	const float field_centers[2][2] = { { gdi_field_x, gdi_field_y }, { nod_field_x, nod_field_y } };
	for (int index = 0; index < 2; index ++) {
		const float delta_x = x - field_centers[index][0];
		const float delta_y = y - field_centers[index][1];
		if ((delta_x * delta_x) + (delta_y * delta_y) < (58.0F * 58.0F)) {
			return false;
		}
	}

	if ((x * x) + (y * y) < (82.0F * 82.0F)) {
		return false;
	}
	for (int index = 0; index < ProcMapWorld.CrossingCount; index ++) {
		const ProcMapCrossingPlan &crossing = ProcMapWorld.Crossings[index];
		if (Distance_To_Crossing (crossing, x, y) < crossing.HalfWidth + 24.0F) {
			return false;
		}
	}
	for (int index = 0; index < ProcMapWorld.SettlementCount; index ++) {
		const ProcMapWorldPlan::SettlementPlan &settlement = ProcMapWorld.Settlements[index];
		const float delta_x = x - settlement.CenterX;
		const float delta_y = y - settlement.CenterY;
		const float radius = settlement.Radius + 24.0F;
		if ((delta_x * delta_x) + (delta_y * delta_y) < (radius * radius)) {
			return false;
		}
	}

	return true;
}


bool
Validate_Procedural_Gameplay (const ProcMap::LayoutResult &layout, std::uint64_t seed,
	LPCTSTR biome, CString &error)
{
	ProcMapValidation = ProcMapGameplayValidation ();
	for (std::size_t index = 0; index < layout.Slots.size (); index ++) {
		const ProcMap::GameplaySlot &slot = layout.Slots[index];
		if (slot.Kind != ProcMap::SlotKind::Building) {
			continue;
		}
		float center_x = 0.0F;
		float center_y = 0.0F;
		Get_Slot_World_Point (slot, center_x, center_y);
		const float center_height = Get_Terrain_Height (layout, seed, biome, center_x, center_y);
		for (int sample_y = -1; sample_y <= 1; sample_y ++) {
			for (int sample_x = -1; sample_x <= 1; sample_x ++) {
				const float height = Get_Terrain_Height (layout, seed, biome,
					center_x + (sample_x * 38.0F), center_y + (sample_y * 38.0F));
				ProcMapValidation.MaximumBaseVariance = max (ProcMapValidation.MaximumBaseVariance,
					static_cast<float> (::fabs (height - center_height)));
			}
		}
		const float direction = slot.Team == ProcMap::Faction::GDI ? 1.0F : -1.0F;
		float previous_height = center_height;
		for (int sample = 1; sample <= 6; sample ++) {
			float offset_x = 0.0F;
			float offset_y = 0.0F;
			Transform_Base_Offset (direction * sample * 15.0F, 0.0F, offset_x, offset_y);
			const float height = Get_Terrain_Height (layout, seed, biome,
				center_x + offset_x, center_y + offset_y);
			ProcMapValidation.MaximumFactoryExitGrade = max (
				ProcMapValidation.MaximumFactoryExitGrade,
				static_cast<float> (::fabs (height - previous_height)) / 15.0F);
			previous_height = height;
		}
	}

	for (std::size_t left = 0; left < layout.Instances.size (); left ++) {
		for (std::size_t right = left + 1; right < layout.Instances.size (); right ++) {
			const ProcMap::ModuleInstance &left_instance = layout.Instances[left];
			const ProcMap::ModuleInstance &right_instance = layout.Instances[right];
			if (::abs (left_instance.GridX - right_instance.GridX) +
				::abs (left_instance.GridY - right_instance.GridY) != 1) {
				continue;
			}
			float left_x = 0.0F;
			float left_y = 0.0F;
			float right_x = 0.0F;
			float right_y = 0.0F;
			Get_Module_World_Point (left_instance, left_x, left_y);
			Get_Module_World_Point (right_instance, right_x, right_y);
			const float distance = static_cast<float> (::sqrt (
				((right_x - left_x) * (right_x - left_x)) + ((right_y - left_y) * (right_y - left_y))));
			const float height_delta = ::fabs (Get_Terrain_Height (layout, seed, biome, right_x, right_y) -
				Get_Terrain_Height (layout, seed, biome, left_x, left_y));
			if (distance > 0.001F) {
				ProcMapValidation.MaximumRouteGrade = max (
					ProcMapValidation.MaximumRouteGrade, height_delta / distance);
			}
		}
	}

	float gdi_x = 0.0F;
	float gdi_y = 0.0F;
	float nod_x = 0.0F;
	float nod_y = 0.0F;
	Get_Base_Centers (layout, gdi_x, gdi_y, nod_x, nod_y);
	const float gdi_height = Get_Terrain_Height (layout, seed, biome, gdi_x, gdi_y);
	const float nod_height = Get_Terrain_Height (layout, seed, biome, nod_x, nod_y);
	for (int sample = 1; sample < 24; sample ++) {
		const float amount = sample / 24.0F;
		const float x = gdi_x + ((nod_x - gdi_x) * amount);
		const float y = gdi_y + ((nod_y - gdi_y) * amount);
		const float sightline_height = gdi_height + ((nod_height - gdi_height) * amount) + 10.0F;
		ProcMapValidation.BlockedSightlineSamples +=
			Get_Terrain_Height (layout, seed, biome, x, y) > sightline_height ? 1 : 0;
	}
	for (int left = 0; left < ProcMapWorld.SettlementCount; left ++) {
		for (int right = left + 1; right < ProcMapWorld.SettlementCount; right ++) {
			const float delta_x = ProcMapWorld.Settlements[left].CenterX - ProcMapWorld.Settlements[right].CenterX;
			const float delta_y = ProcMapWorld.Settlements[left].CenterY - ProcMapWorld.Settlements[right].CenterY;
			const float minimum_distance = (ProcMapWorld.Settlements[left].Radius +
				ProcMapWorld.Settlements[right].Radius) * 0.42F;
			ProcMapValidation.SettlementOverlapCount +=
				(delta_x * delta_x) + (delta_y * delta_y) < (minimum_distance * minimum_distance) ? 1 : 0;
		}
	}
	if (ProcMapValidation.MaximumBaseVariance > 1.25F) {
		error.Format ("gameplay validation failed: base platform variance %.3f exceeds 1.25",
			ProcMapValidation.MaximumBaseVariance);
		return false;
	}
	if (ProcMapValidation.MaximumFactoryExitGrade > 0.26F ||
		ProcMapValidation.MaximumRouteGrade > 0.28F) {
		error.Format ("gameplay validation failed: route grades %.3f/%.3f exceed limits",
			ProcMapValidation.MaximumFactoryExitGrade, ProcMapValidation.MaximumRouteGrade);
		return false;
	}
	if (ProcMapValidation.SettlementOverlapCount > 0) {
		error.Format ("gameplay validation failed: %d settlement footprint overlaps",
			ProcMapValidation.SettlementOverlapCount);
		return false;
	}
	return true;
}


bool
Create_Procedural_Landmark_Clusters (const ProcMap::LayoutResult &layout, std::uint64_t seed,
	LPCTSTR biome, int &landmark_prop_count, CString &error)
{
	landmark_prop_count = 0;
	ProcMapRandomClass random (seed ^ 0x6A09E667F3BCC909ULL);
	const int landmark_count = min (ProcMapWorld.TerrainLandmarkCount, 5);
	for (int index = 0; index < landmark_count; index ++) {
		const ProcMapWorldPlan::TerrainLandmarkPlan &landmark = ProcMapWorld.TerrainLandmarks[index];
		for (int member = 0; member < 4; member ++) {
			const float angle = ((index * 1.91F) + (member * (PROC_MAP_PI * 0.5F)));
			const float radius = min (landmark.RadiusX, landmark.RadiusY) * (0.18F + (member * 0.08F));
			const float x = landmark.CenterX + (static_cast<float> (::cos (angle)) * radius);
			const float y = landmark.CenterY + (static_cast<float> (::sin (angle)) * radius);
			if (!Is_Clear_Of_Gameplay (layout, seed, biome, x, y)) {
				continue;
			}
			const float z = Get_Terrain_Height (layout, seed, biome, x, y);
			if (Create_Preset_Node (Select_Prop (biome, random.Next () + index + member),
				Make_Transform (x, y, z, angle + random.Range (-0.35F, 0.35F)), error) == NULL)
			{
				return false;
			}
			landmark_prop_count ++;
		}
	}
	return true;
}

}


bool
Finalize_ProcMap_Boundary_Asset (LPCTSTR biome, CString &error)
{
	CString boundary_mesh_path;
	return Save_Procedural_Boundary_Mesh (biome, true, boundary_mesh_path, error);
}


bool
Build_ProcMap_Scene (std::uint64_t seed, LPCTSTR biome, LPCTSTR module_pack_path, LPCTSTR options_path,
	CString &summary, CString &metadata, CString &error)
{
	if (module_pack_path == NULL || module_pack_path[0] == 0) {
		error = "missing -procmap-modules argument";
		return false;
	}

	ProcMap::ModulePack pack;
	ProcMap::LayoutResult layout;
	std::string layout_error;
	if (!ProcMap::Load_Module_Pack (module_pack_path, pack, layout_error) ||
		!ProcMap::Generate_Layout (pack, seed, layout, layout_error))
	{
		error = layout_error.c_str ();
		return false;
	}

	const ProcMap::ValidationResult validation = ProcMap::Validate_Layout (pack, layout);
	if (!validation.IsValid) {
		error = validation.Errors.empty () ? "layout validation failed" : validation.Errors[0].c_str ();
		return false;
	}
	Load_ProcMap_Generation_Options (options_path);
	Configure_World_Transform (seed);
	Configure_Procedural_Routes (layout);
	Configure_Terrain_Composition (seed);
	const ProcMapBiomeProfile &profile = Get_Biome_Profile (biome);
	Configure_Crossings (layout, seed, profile);
	Configure_Settlements (layout, seed, profile);
	Configure_Terrain_Bounds (layout);
	if (!Validate_Procedural_Gameplay (layout, seed, biome, error)) {
		return false;
	}
	ProcMapAssetSuffix = layout.LayoutSha256.substr (0, 8).c_str ();
	ProcMapPurchaseTerminalProxyCount = 0;
	ProcMapGDITerminalProxyCount = 0;
	ProcMapNodTerminalProxyCount = 0;

	ProcMapAtmosphereProfile atmosphere = Get_Atmosphere_Profile (profile, seed);
	if (ProcMapOptions.TimeOfDay.CompareNoCase ("dawn") == 0) {
		atmosphere.Hours = 6;
		atmosphere.Minutes = 15;
	} else if (ProcMapOptions.TimeOfDay.CompareNoCase ("day") == 0) {
		atmosphere.Hours = 13;
		atmosphere.Minutes = 0;
	} else if (ProcMapOptions.TimeOfDay.CompareNoCase ("dusk") == 0) {
		atmosphere.Hours = 19;
		atmosphere.Minutes = 20;
	} else if (ProcMapOptions.TimeOfDay.CompareNoCase ("night") == 0) {
		atmosphere.Hours = 23;
		atmosphere.Minutes = 15;
		atmosphere.CloudGloominess = min (1.0F, atmosphere.CloudGloominess + 0.18F);
		atmosphere.AmbientLight *= 0.42F;
	}
	const bool has_water = profile.Hydrology != PROC_MAP_HYDROLOGY_NONE;
	const bool has_river = profile.Hydrology == PROC_MAP_HYDROLOGY_RIVER;
	const bool has_lake = profile.Hydrology == PROC_MAP_HYDROLOGY_LAKE;
	const bool has_coast = profile.Hydrology == PROC_MAP_HYDROLOGY_COAST;
	const bool has_islands = profile.Hydrology == PROC_MAP_HYDROLOGY_ARCHIPELAGO;
	int landmark_prop_count = 0;
	if (!Configure_Atmosphere (atmosphere, error) ||
		!Create_Procedural_Terrain (layout, seed, biome, error) ||
		!Create_Procedural_Crossing_Meshes (error) ||
		!Create_Procedural_Tunnel_Meshes (error) ||
		!Create_Procedural_Landmark_Clusters (layout, seed, biome, landmark_prop_count, error) ||
		!Create_Stock_Districts (layout, seed, biome, error) ||
		!Create_Procedural_Base_Exterior (layout, seed, biome, ProcMap::Faction::GDI, error) ||
		!Create_Procedural_Base_Exterior (layout, seed, biome, ProcMap::Faction::Nod, error) ||
		!Create_Team_Base (layout, seed, biome, ProcMap::Faction::GDI, error) ||
		!Create_Team_Base (layout, seed, biome, ProcMap::Faction::Nod, error) ||
		!Create_Seeded_Vehicles (layout, seed, biome, ProcMap::Faction::GDI, error) ||
		!Create_Seeded_Vehicles (layout, seed, biome, ProcMap::Faction::Nod, error))
	{
		return false;
	}
	if (ProcMapGDITerminalProxyCount != 13 || ProcMapNodTerminalProxyCount != 12) {
		error.Format ("stock building purchase terminals are incomplete (GDI=%d Nod=%d)",
			ProcMapGDITerminalProxyCount, ProcMapNodTerminalProxyCount);
		return false;
	}

	int building_controller_count = 0;
	int building_exterior_mesh_count = 0;
	int building_aggregate_count = 0;
	int building_mct_count = 0;
	for (SLNode<BuildingGameObj> *node = GameObjManager::Get_Building_Game_Obj_List ()->Head ();
		node != NULL; node = node->Next ())
	{
		BuildingGameObj *building_object = node->Data ();
		building_object->Collect_Building_Components ();
		const int exterior_count = building_object->Get_Exterior_Mesh_Count ();
		const int aggregate_count = building_object->Get_Aggregate_Count ();
		const int mct_count = building_object->Get_MCT_Count ();
		if (exterior_count == 0 || aggregate_count == 0 || mct_count == 0) {
			error.Format ("building controller %s has incomplete stock components (exterior=%d aggregate=%d mct=%d)",
				building_object->Get_Name_Prefix (), exterior_count, aggregate_count, mct_count);
			return false;
		}
		building_exterior_mesh_count += exterior_count;
		building_aggregate_count += aggregate_count;
		building_mct_count += mct_count;
		building_controller_count ++;
	}
	if (building_controller_count != 8) {
		error.Format ("expected 8 live building controllers before export, found %d", building_controller_count);
		return false;
	}

	float gdi_field_x = 0.0F;
	float gdi_field_y = 0.0F;
	float nod_field_x = 0.0F;
	float nod_field_y = 0.0F;
	Get_Seeded_Field_Centers (layout, seed, gdi_field_x, gdi_field_y, nod_field_x, nod_field_y);
	const float gdi_field_z = Get_Terrain_Height (layout, seed, biome, gdi_field_x, gdi_field_y);
	const float nod_field_z = Get_Terrain_Height (layout, seed, biome, nod_field_x, nod_field_y);
	if (!Create_Tiberium_Field ("Tiberium_Field_GDI", gdi_field_x, gdi_field_y, gdi_field_z, error) ||
		!Create_Tiberium_Field ("Tiberium_Field_Nod", nod_field_x, nod_field_y, nod_field_z, error))
	{
		return false;
	}

	int pathfind_start_count = 0;
	for (std::size_t index = 0; index < layout.Slots.size (); index ++) {
		const ProcMap::GameplaySlot &slot = layout.Slots[index];
		if (slot.Kind == ProcMap::SlotKind::PathfindStart) {
			float start_x = 0.0F;
			float start_y = 0.0F;
			Get_Slot_World_Point (slot, start_x, start_y);
			if (!Create_Pathfind_Start (start_x, start_y, error)) {
				return false;
			}
			pathfind_start_count ++;
		}
	}
	float gdi_base_x = 0.0F;
	float gdi_base_y = 0.0F;
	float nod_base_x = 0.0F;
	float nod_base_y = 0.0F;
	Get_Base_Centers (layout, gdi_base_x, gdi_base_y, nod_base_x, nod_base_y);
	float base_axis_x = nod_base_x - gdi_base_x;
	float base_axis_y = nod_base_y - gdi_base_y;
	const float base_axis_length = static_cast<float> (::sqrt (
		(base_axis_x * base_axis_x) + (base_axis_y * base_axis_y)));
	if (base_axis_length > 0.001F) {
		base_axis_x /= base_axis_length;
		base_axis_y /= base_axis_length;
	}
	if (!Create_Pathfind_Start (gdi_base_x + (base_axis_x * 28.0F),
			gdi_base_y + (base_axis_y * 28.0F), error) ||
		!Create_Pathfind_Start (nod_base_x - (base_axis_x * 28.0F),
			nod_base_y - (base_axis_y * 28.0F), error)) {
		return false;
	}
	pathfind_start_count += 2;
	for (int index = 0; index < ProcMapWorld.CrossingCount; index ++) {
		const ProcMapCrossingPlan &crossing = ProcMapWorld.Crossings[index];
		const bool is_tunnel = crossing.Kind == PROC_MAP_CROSSING_TUNNEL;
		const float start_distance = crossing.HalfLength + (is_tunnel ? 14.0F : -16.0F);
		if (!Create_Pathfind_Start (crossing.CenterX - (crossing.AxisX * start_distance),
				crossing.CenterY - (crossing.AxisY * start_distance), error) ||
			(is_tunnel ? !Create_Pathfind_Start_At_Height (
				crossing.CenterX, crossing.CenterY, 0.28F, error) :
				!Create_Pathfind_Start (crossing.CenterX, crossing.CenterY, error)) ||
			!Create_Pathfind_Start (crossing.CenterX + (crossing.AxisX * start_distance),
				crossing.CenterY + (crossing.AxisY * start_distance), error))
		{
			return false;
		}
		pathfind_start_count += 3;
	}

	std::uint64_t biome_seed = seed;
	for (LPCTSTR character = biome; character != NULL && character[0] != 0; character ++) {
		biome_seed = (biome_seed * 1099511628211ULL) ^ static_cast<unsigned char> (character[0]);
	}
	ProcMapRandomClass random (biome_seed);
	const int prop_target = max (24, static_cast<int> (profile.PropTarget * ProcMapOptions.PropScale));
	int prop_count = 0;
	int clustered_prop_count = 0;
	int edge_prop_count = 0;
	int shore_prop_count = 0;
	int contamination_prop_count = 0;
	std::vector<Vector3> prop_positions;
	std::vector<Vector2> ecology_clusters;
	for (int index = 0; index < ProcMapWorld.EcologyClusterCount; index ++) {
		ecology_clusters.push_back (Vector2 (
			random.Range (ProcMapTerrainMinimumX + 92.0F, ProcMapTerrainMaximumX - 92.0F),
			random.Range (ProcMapTerrainMinimumY + 92.0F, ProcMapTerrainMaximumY - 92.0F)));
	}
	int prop_attempts = 0;
	while (prop_count < prop_target && prop_attempts < prop_target * 80) {
		prop_attempts ++;
		float x = random.Range (ProcMapTerrainMinimumX + 44.0F, ProcMapTerrainMaximumX - 44.0F);
		float y = random.Range (ProcMapTerrainMinimumY + 44.0F, ProcMapTerrainMaximumY - 44.0F);
		const bool clustered = !ecology_clusters.empty () && (random.Next () % 100) < 78;
		if (clustered) {
			const Vector2 &cluster = ecology_clusters[random.Next () % ecology_clusters.size ()];
			const float angle = random.Range (0.0F, PROC_MAP_PI * 2.0F);
			const float radius = static_cast<float> (::sqrt (random.Range (0.0F, 1.0F))) *
				(profile.Kind == PROC_MAP_BIOME_FOREST ? 82.0F : 108.0F);
			x = cluster.X + (static_cast<float> (::cos (angle)) * radius);
			y = cluster.Y + (static_cast<float> (::sin (angle)) * radius);
		}
		if (x < ProcMapTerrainMinimumX + 40.0F || x > ProcMapTerrainMaximumX - 40.0F ||
			y < ProcMapTerrainMinimumY + 40.0F || y > ProcMapTerrainMaximumY - 40.0F)
		{
			continue;
		}
		if (!Is_Clear_Of_Gameplay (layout, seed, biome, x, y) ||
			Is_Biome_Clearing (biome, seed, x, y))
		{
			continue;
		}
		const float z = Get_Terrain_Height (layout, seed, biome, x, y);
		if (profile.Hydrology != PROC_MAP_HYDROLOGY_NONE &&
			z < Get_Procedural_Water_Level (profile) + 0.2F)
		{
			continue;
		}

		bool overlaps = false;
		for (std::size_t position_index = 0; position_index < prop_positions.size (); position_index ++) {
			const float delta_x = x - prop_positions[position_index].X;
			const float delta_y = y - prop_positions[position_index].Y;
			if ((delta_x * delta_x) + (delta_y * delta_y) <
				(profile.PropSpacing * profile.PropSpacing)) {
				overlaps = true;
				break;
			}
		}
		if (overlaps) {
			continue;
		}

		LPCTSTR prop_name = Select_Prop (biome, random.Next ());
		bool shore = false;
		bool contaminated = false;
		if (profile.Hydrology != PROC_MAP_HYDROLOGY_NONE &&
			z < Get_Procedural_Water_Level (profile) + 4.2F &&
			profile.Kind == PROC_MAP_BIOME_TROPICAL)
		{
			prop_name = (random.Next () & 1U) != 0 ? "palm_a" : "palm_b";
			shore = true;
		}
		if (profile.Kind == PROC_MAP_BIOME_TIBERIUM_WASTELAND) {
			const float gdi_distance = static_cast<float> (::sqrt (
				((x - gdi_field_x) * (x - gdi_field_x)) + ((y - gdi_field_y) * (y - gdi_field_y))));
			const float nod_distance = static_cast<float> (::sqrt (
				((x - nod_field_x) * (x - nod_field_x)) + ((y - nod_field_y) * (y - nod_field_y))));
			if (min (gdi_distance, nod_distance) < 104.0F) {
				prop_name = (random.Next () & 1U) != 0 ? "dsp_TibTreeSm" : "dsp_TibTree2";
				contaminated = true;
			}
		}
		if (Create_Preset_Node (prop_name,
			Make_Transform (x, y, z, random.Range (0.0F, PROC_MAP_PI * 2.0F)), error) == NULL)
		{
			return false;
		}
		prop_positions.push_back (Vector3 (x, y, z));
		prop_count ++;
		clustered_prop_count += clustered ? 1 : 0;
		edge_prop_count += clustered ? 0 : 1;
		shore_prop_count += shore ? 1 : 0;
		contamination_prop_count += contaminated ? 1 : 0;
	}
	if (prop_count != prop_target) {
		error.Format ("could place only %d of %d biome props after %d deterministic attempts",
			prop_count, prop_target, prop_attempts);
		return false;
	}

	static LPCTSTR tiberium_visuals[] =
	{
		"dsp_Tiberium_Small_Double", "dsp_Tiberium_Med_Single_1", "dsp_Tiberium_Med_Triple", "dsp_Tiberium_Large"
	};
	const int tiberium_visual_count = profile.FieldVisualsPerField * 2;
	for (int team = 0; team < 2; team ++) {
		float center_x = team == 0 ? gdi_field_x : nod_field_x;
		float center_y = team == 0 ? gdi_field_y : nod_field_y;
		for (int index = 0; index < profile.FieldVisualsPerField; index ++) {
			LPCTSTR preset_name = tiberium_visuals[random.Next () % 4];
			const float angle = random.Range (0.0F, PROC_MAP_PI * 2.0F);
			const float radius = static_cast<float> (::sqrt (random.Range (0.0F, 1.0F))) *
				profile.FieldVisualRadius;
			const float x = center_x + (static_cast<float> (::cos (angle)) * radius);
			const float y = center_y + (static_cast<float> (::sin (angle)) * radius);
			NodeClass *visual = Create_Preset_Node (preset_name,
				Make_Transform (x, y, Get_Terrain_Height (layout, seed, biome, x, y),
					random.Range (0.0F, PROC_MAP_PI * 2.0F)), error);
			if (visual == NULL)
			{
				return false;
			}
			if (visual->Get_Type () != NODE_TYPE_TILE) {
				error.Format ("tiberium visual preset created the wrong node type: %s", preset_name);
				return false;
			}
			static_cast<TileNodeClass *> (visual)->Set_Export_Collision_Group (UNCOLLIDEABLE_GROUP);
		}
	}

	int mesh_crossing_count = 0;
	int bridge_count = 0;
	int causeway_count = 0;
	int ford_count = 0;
	int cliff_road_count = 0;
	int tunnel_count = 0;
	CString crossing_types;
	for (int index = 0; index < ProcMapWorld.CrossingCount; index ++) {
		const ProcMapCrossingKind kind = ProcMapWorld.Crossings[index].Kind;
		if (!crossing_types.IsEmpty ()) {
			crossing_types += ",";
		}
		crossing_types += Get_Crossing_Kind_Name (kind);
		mesh_crossing_count += Crossing_Uses_Mesh (kind) ? 1 : 0;
		bridge_count += kind == PROC_MAP_CROSSING_BRIDGE ? 1 : 0;
		causeway_count += kind == PROC_MAP_CROSSING_CAUSEWAY ? 1 : 0;
		ford_count += kind == PROC_MAP_CROSSING_FORD ? 1 : 0;
		cliff_road_count += kind == PROC_MAP_CROSSING_CLIFF_ROAD ? 1 : 0;
		tunnel_count += kind == PROC_MAP_CROSSING_TUNNEL ? 1 : 0;
	}
	if (crossing_types.IsEmpty ()) {
		crossing_types = "none";
	}
	const float base_delta_x = nod_base_x - gdi_base_x;
	const float base_delta_y = nod_base_y - gdi_base_y;
	const float base_separation = static_cast<float> (::sqrt (
		(base_delta_x * base_delta_x) + (base_delta_y * base_delta_y)));
	int road_segment_count = 0;
	int bypass_sign = 0;
	int bypass_mask = 0;
	for (std::size_t left = 0; left < layout.Instances.size (); left ++) {
		if (layout.Instances[left].ModuleId == "infantry_bypass" && layout.Instances[left].GridY != 0) {
			bypass_sign = layout.Instances[left].GridY > 0 ? 1 : -1;
			bypass_mask |= layout.Instances[left].GridY > 0 ? 1 : 2;
		}
		for (std::size_t right = left + 1; right < layout.Instances.size (); right ++) {
			road_segment_count += (::abs (layout.Instances[left].GridX - layout.Instances[right].GridX) +
				::abs (layout.Instances[left].GridY - layout.Instances[right].GridY) == 1) ? 1 : 0;
		}
	}
	LPCTSTR layout_family = bypass_mask == 3 ? "dual_loop" :
		(bypass_sign < 0 ? "southern_bypass" : "northern_bypass");

	summary.Format ("seed=%I64u biome=%s biome_profile=%s terrain_style=%s terrain_archetype=%s hydrology=%s settlement=%s identity=%s layout_sha256=%s base_separation=%.0f terrain_bounds=%.0f,%.0f,%.0f,%.0f gdi_field=%.0f,%.0f nod_field=%.0f,%.0f nodes=%d bases=2 buildings=8 building_geometry=8 building_proxies=83 associated_exteriors=%d associated_aggregates=%d associated_mcts=%d purchase_terminal_proxies=%d gdi_purchase_terminals=%d nod_purchase_terminals=%d spawns=24 fields=2 harvesters=2 harvester_spawners=0 factory_zones=2 delivery_waypaths=6 vehicles=4 vehicle_spawners=4 props=%d districts=%d overpasses=%d boundaries=1 shallow_water=%d water_surfaces=%d beaches=%d rivers=%d lakes=%d coastlines=%d islands=%d tunnels=%d underground=%d pathfind_starts=%d draw_distance=1200",
		seed, biome, profile.Name, profile.TerrainStyle, Get_Terrain_Archetype_Name (seed, biome),
		Get_Hydrology_Name (profile.Hydrology), profile.SettlementStyle,
		layout.MapIdentity.c_str (), layout.LayoutSha256.c_str (), base_separation,
		ProcMapTerrainMinimumX, ProcMapTerrainMinimumY, ProcMapTerrainMaximumX, ProcMapTerrainMaximumY,
		gdi_field_x, gdi_field_y, nod_field_x, nod_field_y,
		1 + (has_water ? 1 : 0) + mesh_crossing_count + tunnel_count + ProcMapWorld.SettlementCount + 10 + 4 + 2 + 2 + 2 + 4 + pathfind_start_count + prop_count + tiberium_visual_count,
		building_exterior_mesh_count, building_aggregate_count, building_mct_count,
		ProcMapPurchaseTerminalProxyCount, ProcMapGDITerminalProxyCount, ProcMapNodTerminalProxyCount,
		prop_count + tiberium_visual_count, ProcMapWorld.SettlementCount, mesh_crossing_count, has_water ? 1 : 0,
		has_water ? 1 : 0, has_water ? 1 : 0, has_river ? 1 : 0, has_lake ? 1 : 0,
		has_coast ? 1 : 0, has_islands ? 1 : 0, tunnel_count, tunnel_count, pathfind_start_count);
	metadata.Format ("[procmap]\r\ngenerator_version=%d\r\nbiome_profile_version=4\r\nfeature_policy_version=6\r\nseed=%I64u\r\nbiome=%s\r\nbiome_profile=%s\r\nterrain_style=%s\r\nterrain_archetype=%s\r\nhydrology=%s\r\nsettlement=%s\r\nbase_separation=%.3f\r\nterrain_min_x=%.3f\r\nterrain_min_y=%.3f\r\nterrain_max_x=%.3f\r\nterrain_max_y=%.3f\r\ngdi_field_x=%.3f\r\ngdi_field_y=%.3f\r\nnod_field_x=%.3f\r\nnod_field_y=%.3f\r\nmap_identity=%s\r\nmodule_pack_sha256=%s\r\nlayout_sha256=%s\r\nmodule_instances=%u\r\nbases=2\r\nbuildings=8\r\nbuilding_geometry=8\r\nbuilding_proxies=83\r\nassociated_exteriors=%d\r\nassociated_aggregates=%d\r\nassociated_mcts=%d\r\npurchase_terminal_proxies=%d\r\ngdi_purchase_terminals=%d\r\nnod_purchase_terminals=%d\r\nspawns=24\r\ntiberium_fields=2\r\nnoncolliding_tiberium_visuals=%d\r\nharvesters=2\r\nharvester_spawners=0\r\nharvester_system=refinery_managed\r\nfactory_zones=2\r\ndelivery_waypaths=6\r\nvehicles=4\r\nvehicle_spawners=4\r\nprops=%d\r\ndistricts=%d\r\noverpasses=%d\r\nboundary_containment=1\r\ndraw_distance=1200\r\nshallow_water=%d\r\nwater_surfaces=%d\r\nbeaches=%d\r\nrivers=%d\r\nlakes=%d\r\ncoastlines=%d\r\nislands=%d\r\ntunnels=%d\r\nunderground=%d\r\npathfind_starts=%d\r\n",
		layout.GeneratorVersion, seed, biome, profile.Name, profile.TerrainStyle,
		Get_Terrain_Archetype_Name (seed, biome), Get_Hydrology_Name (profile.Hydrology),
		profile.SettlementStyle, base_separation, ProcMapTerrainMinimumX,
		ProcMapTerrainMinimumY, ProcMapTerrainMaximumX, ProcMapTerrainMaximumY,
		gdi_field_x, gdi_field_y, nod_field_x, nod_field_y,
		layout.MapIdentity.c_str (), layout.ModulePackSha256.c_str (),
		layout.LayoutSha256.c_str (), static_cast<unsigned int> (layout.Instances.size ()),
		building_exterior_mesh_count, building_aggregate_count, building_mct_count,
		ProcMapPurchaseTerminalProxyCount, ProcMapGDITerminalProxyCount,
		ProcMapNodTerminalProxyCount, tiberium_visual_count, prop_count + tiberium_visual_count,
		ProcMapWorld.SettlementCount, mesh_crossing_count, has_water ? 1 : 0, has_water ? 1 : 0, has_water ? 1 : 0,
		has_river ? 1 : 0, has_lake ? 1 : 0, has_coast ? 1 : 0, has_islands ? 1 : 0,
		tunnel_count, tunnel_count, pathfind_start_count);
	CString world_summary;
	world_summary.Format (" regional_palette=%s base_axis=%s world_rotation=%.0f axial_scale=%.2f lateral_scale=%.2f base_elevation=%.1f terrain_rotation=%.0f terrain_scale=%.2f,%.2f terrain_warp=%.0f terrain_landmarks=%d route_width=%.0f,%.0f crossings=%d crossing_types=%s ecology_clusters=%d",
		Get_Regional_Palette_Name (seed, profile), Get_Base_Axis_Name (),
		ProcMapWorld.Rotation * (180.0F / PROC_MAP_PI), ProcMapWorld.AxialScale,
		ProcMapWorld.LateralScale, ProcMapWorld.BaseElevation,
		ProcMapWorld.TerrainRotation * (180.0F / PROC_MAP_PI), ProcMapWorld.TerrainScaleX,
		ProcMapWorld.TerrainScaleY, ProcMapWorld.TerrainWarpStrength,
		ProcMapWorld.TerrainLandmarkCount, ProcMapWorld.RouteInnerWidth,
		ProcMapWorld.RouteOuterWidth, ProcMapWorld.CrossingCount,
		(LPCTSTR)crossing_types, ProcMapWorld.EcologyClusterCount);
	summary += world_summary;
	CString world_metadata;
	world_metadata.Format ("world_plan_version=3\r\nregional_palette=%s\r\nbase_axis=%s\r\nworld_rotation_degrees=%.3f\r\naxial_scale=%.4f\r\nlateral_scale=%.4f\r\nbase_elevation=%.3f\r\nterrain_rotation_degrees=%.3f\r\nterrain_scale_x=%.4f\r\nterrain_scale_y=%.4f\r\nterrain_warp_strength=%.3f\r\nterrain_landmarks=%d\r\nroute_inner_width=%.3f\r\nroute_outer_width=%.3f\r\nroute_carve_depth=%.3f\r\ncrossings=%d\r\ncrossing_types=%s\r\nbridges=%d\r\ncauseways=%d\r\nfords=%d\r\ncliff_roads=%d\r\ntunnel_crossings=%d\r\nsettlement_districts=%d\r\necology_clusters=%d\r\n",
		Get_Regional_Palette_Name (seed, profile), Get_Base_Axis_Name (),
		ProcMapWorld.Rotation * (180.0F / PROC_MAP_PI), ProcMapWorld.AxialScale,
		ProcMapWorld.LateralScale, ProcMapWorld.BaseElevation,
		ProcMapWorld.TerrainRotation * (180.0F / PROC_MAP_PI), ProcMapWorld.TerrainScaleX,
		ProcMapWorld.TerrainScaleY, ProcMapWorld.TerrainWarpStrength,
		ProcMapWorld.TerrainLandmarkCount, ProcMapWorld.RouteInnerWidth,
		ProcMapWorld.RouteOuterWidth, ProcMapWorld.RouteCarveDepth, ProcMapWorld.CrossingCount,
		(LPCTSTR)crossing_types, bridge_count, causeway_count, ford_count,
		cliff_road_count, tunnel_count, ProcMapWorld.SettlementCount,
		ProcMapWorld.EcologyClusterCount);
	metadata += world_metadata;
	CString feature_summary;
	feature_summary.Format (" layout_family=%s road_segments=%d terrain_material_layers=5 landmark_clusters=%d landmark_props=%d ecology_rules=cluster_edge_shore_contamination ecology_zones=%d,%d,%d,%d gameplay_validation=passed max_base_variance=%.3f max_route_grade=%.3f max_factory_exit_grade=%.3f sightline_blockers=%d generation_preset=%s,%s,%s",
		layout_family, road_segment_count, ProcMapWorld.TerrainLandmarkCount, landmark_prop_count,
		clustered_prop_count, edge_prop_count, shore_prop_count, contamination_prop_count,
		ProcMapValidation.MaximumBaseVariance, ProcMapValidation.MaximumRouteGrade,
		ProcMapValidation.MaximumFactoryExitGrade, ProcMapValidation.BlockedSightlineSamples,
		(LPCTSTR)ProcMapOptions.Region, (LPCTSTR)ProcMapOptions.TimeOfDay,
		ProcMapOptions.ReliefScale > 1.05F ? "high_relief" :
			(ProcMapOptions.ReliefScale < 0.95F ? "low_relief" : "normal_relief"));
	summary += feature_summary;
	CString feature_metadata;
	feature_metadata.Format ("generation_options_version=1\r\nworld_scale=%.4f\r\nrelief_scale=%.4f\r\nwater_scale=%.4f\r\nprop_scale=%.4f\r\nsettlement_scale=%.4f\r\ntunnel_chance=%d\r\nregion_override=%s\r\ntime_override=%s\r\nlayout_family=%s\r\nroad_segments=%d\r\nterrain_material_layers=5\r\nterrain_materials=base,rock,soil,road,shore\r\nlandform_modules=macro_archetype,ridge,basin,drainage,landmark\r\nlandmark_clusters=%d\r\nlandmark_props=%d\r\necological_placement=cluster_edge_shore_contamination\r\necological_cluster_props=%d\r\necological_edge_props=%d\r\necological_shore_props=%d\r\necological_contamination_props=%d\r\ngameplay_validation=passed\r\nvalidation_max_base_variance=%.4f\r\nvalidation_max_route_grade=%.4f\r\nvalidation_max_factory_exit_grade=%.4f\r\nvalidation_sightline_blockers=%d\r\nvalidation_settlement_overlaps=%d\r\n",
		ProcMapOptions.WorldScale, ProcMapOptions.ReliefScale, ProcMapOptions.WaterScale,
		ProcMapOptions.PropScale, ProcMapOptions.SettlementScale, ProcMapOptions.TunnelChance,
		(LPCTSTR)ProcMapOptions.Region, (LPCTSTR)ProcMapOptions.TimeOfDay, layout_family,
		road_segment_count, ProcMapWorld.TerrainLandmarkCount, landmark_prop_count,
		clustered_prop_count, edge_prop_count, shore_prop_count, contamination_prop_count,
		ProcMapValidation.MaximumBaseVariance, ProcMapValidation.MaximumRouteGrade,
		ProcMapValidation.MaximumFactoryExitGrade, ProcMapValidation.BlockedSightlineSamples,
		ProcMapValidation.SettlementOverlapCount);
	metadata += feature_metadata;
	CString atmosphere_summary;
	atmosphere_summary.Format (" atmosphere=%s time=%02u:%02u clouds=%.2f,%.2f sky_tint=%.2f fog=%.0f,%.0f wind=%.0f,%.1f,%.2f precipitation=%.1f,%.1f,%.1f",
		atmosphere.Name, atmosphere.Hours, atmosphere.Minutes, atmosphere.CloudCover,
		atmosphere.CloudGloominess, atmosphere.SkyTint, atmosphere.FogStart, atmosphere.FogEnd,
		atmosphere.WindHeading, atmosphere.WindSpeed, atmosphere.WindVariability,
		atmosphere.RainDensity, atmosphere.SnowDensity, atmosphere.AshDensity);
	summary += atmosphere_summary;
	CString atmosphere_metadata;
	atmosphere_metadata.Format ("atmosphere_profile_version=1\r\natmosphere=%s\r\ntime_of_day=%02u:%02u\r\ncloud_cover=%.4f\r\ncloud_gloominess=%.4f\r\nsky_tint=%.4f\r\nfog_enabled=1\r\nfog_red=%.4f\r\nfog_green=%.4f\r\nfog_blue=%.4f\r\nfog_start=%.3f\r\nfog_end=%.3f\r\nambient_red=%.4f\r\nambient_green=%.4f\r\nambient_blue=%.4f\r\nwind_heading=%.3f\r\nwind_speed=%.3f\r\nwind_variability=%.4f\r\nrain_density=%.3f\r\nsnow_density=%.3f\r\nash_density=%.3f\r\n",
		atmosphere.Name, atmosphere.Hours, atmosphere.Minutes, atmosphere.CloudCover,
		atmosphere.CloudGloominess, atmosphere.SkyTint, atmosphere.FogColor.X,
		atmosphere.FogColor.Y, atmosphere.FogColor.Z, atmosphere.FogStart, atmosphere.FogEnd,
		atmosphere.AmbientLight.X, atmosphere.AmbientLight.Y, atmosphere.AmbientLight.Z,
		atmosphere.WindHeading, atmosphere.WindSpeed, atmosphere.WindVariability,
		atmosphere.RainDensity, atmosphere.SnowDensity, atmosphere.AshDensity);
	metadata += atmosphere_metadata;
	return true;
}
