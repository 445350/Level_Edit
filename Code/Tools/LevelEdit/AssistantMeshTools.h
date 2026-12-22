// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __ASSISTANT_MESH_TOOLS_H
#define __ASSISTANT_MESH_TOOLS_H

#include <string>

class AJson;

bool	AssistantMesh_Is_Tool (const std::string &name);
bool	AssistantMesh_Run (const std::string &name, const AJson &args, std::string &result, std::string &error);

#define MESH_ARGS	"{\"type\":\"object\",\"description\":\"The command's key=value settings (see mesh_help). Numbers stay numbers; " \
							"[x,y,z] becomes x,y,z; [[x,y],[x,y]] becomes x,y;x,y; text such as meshes=\\\"TERR*,!ROCK*\\\" is passed as it is.\"," \
							"\"additionalProperties\":{\"type\":[\"number\",\"string\",\"boolean\",\"array\"]}}"
#define MESH_REGION	"{\"type\":\"object\",\"description\":\"Where: {shape: box|zone|selection|cylinder|tube|profile|sphere|prism|path|inside|all, " \
							"plus that shape's values, e.g. min/max, center/size/heading, zone, radius/height, from/to, points, waypath, width. " \
							"inside = a building's rooms: solid=<its meshes>, solid_proxies=<interior proxies>; cut then removes ground only where it runs through them}\"," \
							"\"additionalProperties\":{\"type\":[\"number\",\"string\",\"boolean\",\"array\"]}}"

#define MESH_REPEAT	"{\"type\":\"object\",\"properties\":{\"along\":{\"type\":\"array\",\"minItems\":2,\"items\":{\"type\":\"array\"," \
							"\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3}},\"every\":{\"type\":\"number\",\"exclusiveMinimum\":0}," \
							"\"start\":{\"type\":\"number\",\"minimum\":0,\"description\":\"metres before the first copy (default 0)\"}}," \
							"\"required\":[\"along\",\"every\"],\"additionalProperties\":false}"

#define ASSISTANT_MESH_TOOLS \
	{ "mesh_open", "Open a .w3d model for editing with the mesh tools: node = a terrain object's id (its model, in world " \
		"coordinates), or file = a .w3d path (relative to the mod folder; mix files are searched too), or model = a model name " \
		"placed in the level. Returns the meshes, textures and bounds. One model is open at a time.", \
		"{\"type\":\"object\",\"properties\":{\"node\":{\"type\":[\"integer\",\"string\"]},\"file\":{\"type\":\"string\"}," \
		"\"model\":{\"type\":\"string\"},\"placement\":{\"type\":\"boolean\",\"description\":\"false: model coordinates even when placed\"}," \
		"\"discard\":{\"type\":\"boolean\",\"description\":\"drop unsaved changes of the model open now\"}},\"additionalProperties\":false}", 0 }, \
	{ "mesh_edit", "Change the open model; the result shows in the editor at once and mesh_history can undo it. command: " \
		"cut (remove inside the region), crop (keep only inside), split (slice; into=NAME moves the inside to a new mesh), " \
		"delete-faces, subdivide (edge=), deform (op=move|raise|flatten|ramp|follow|smooth|noise|scale|rotate|terrace|drape|snap " \
		"with falloff=), add (type=grid|box|wall|ramp|plane|prism|cylinder|tube|road, texture=), paint (color=), uv, import (file=, meshes=, to=, heading=; replace=OLD* swaps a building in place; proxies=), delete-proxies (name=), " \
		"rename, model-rename, delete, duplicate, transform, flags, texture, merge, normals. New terrain: add type=grid, shape it " \
		"with deform, join it with deform op=drape onto=<other meshes>. mesh_history action=help lists every setting. " \
		"For two or more edits use mesh_batch, which is much faster.", \
		"{\"type\":\"object\",\"properties\":{\"command\":{\"type\":\"string\",\"enum\":[\"cut\",\"crop\",\"split\",\"delete-faces\"," \
		"\"subdivide\",\"deform\",\"add\",\"paint\",\"uv\",\"import\",\"delete-proxies\",\"rename\",\"model-rename\",\"delete\",\"duplicate\",\"transform\"," \
		"\"flags\",\"texture\",\"merge\",\"normals\"]},\"meshes\":{\"type\":\"string\",\"description\":\"which meshes, e.g. TERR*,!ROCK* (default all)\"}," \
		"\"region\":" MESH_REGION ",\"args\":" MESH_ARGS ",\"apply\":{\"type\":\"boolean\",\"description\":\"false: do not refresh the editor yet\"}}," \
		"\"required\":[\"command\"],\"additionalProperties\":false}", 0 }, \
	{ "mesh_batch", "Run many mesh edits (and queries) in one call, in order: much faster than one mesh_edit each, one undo step, " \
		"and the editor refreshes once at the end. Each edit is what mesh_edit takes: {command, meshes, region, args}. " \
		"repeat makes copies along a route, for frames, posts, fences or lamps: {along:[[x,y,z],...], every:<metres>}. It works for " \
		"add and import. Positions in the edit (center, from, to, points) are then relative to each stop: x = forward along the " \
		"route, y = left, z = up, and the copy turns with the route. Copies are named NAME_01, NAME_02... Give repeat once for the " \
		"whole batch, or on single edits. It stops at the first error; the edits before it stay, so send only the rest again.", \
		"{\"type\":\"object\",\"properties\":{\"edits\":{\"type\":\"array\",\"minItems\":1,\"maxItems\":200,\"items\":{\"type\":\"object\"," \
		"\"properties\":{\"command\":{\"type\":\"string\",\"description\":\"a mesh_edit or mesh_query command\"},\"meshes\":{\"type\":\"string\"}," \
		"\"region\":{\"type\":\"object\"},\"args\":{\"type\":\"object\"},\"repeat\":" MESH_REPEAT "},\"required\":[\"command\"]," \
		"\"additionalProperties\":false}},\"repeat\":" MESH_REPEAT "},\"required\":[\"edits\"],\"additionalProperties\":false}", 0 }, \
	{ "mesh_query", "Read the open model without changing it: info (meshes, triangles, textures, collision), height (ground z at x,y), " \
		"raycast (from, to), vertices (in a region), check (degenerate triangles, open edges), proxies (interiors, doors " \
		"and VIS the model places), inside (is x,y,z in the rooms of solid=/solid_proxies=).", \
		"{\"type\":\"object\",\"properties\":{\"command\":{\"type\":\"string\",\"enum\":[\"info\",\"height\",\"raycast\",\"vertices\",\"check\",\"proxies\",\"inside\"]}," \
		"\"meshes\":{\"type\":\"string\"},\"region\":" MESH_REGION ",\"args\":" MESH_ARGS "},\"required\":[\"command\"],\"additionalProperties\":false}", 0x01 }, \
	{ "mesh_history", "The open model: undo/redo (steps), apply (show it in the editor now), status, close (discard=true drops " \
		"unsaved changes and shows the saved file again), help (all mesh commands and settings).", \
		"{\"type\":\"object\",\"properties\":{\"action\":{\"type\":\"string\",\"enum\":[\"undo\",\"redo\",\"apply\",\"status\",\"close\",\"help\"]}," \
		"\"steps\":{\"type\":\"integer\",\"minimum\":1},\"discard\":{\"type\":\"boolean\"}},\"required\":[\"action\"],\"additionalProperties\":false}", 0 }, \
	{ "mesh_save", "Write the open model to its .w3d (or to file). rename = a new model name (renames the model inside; the file " \
		"becomes <name>.w3d unless file is given). For a new model, show=true also places it in the level (at 0,0,0, with a " \
		"temporary terrain preset), so this and every later edit is visible. The first overwrite keeps the original as .orig. Regenerate pathfind and VIS after " \
		"terrain changes.", \
		"{\"type\":\"object\",\"properties\":{\"file\":{\"type\":\"string\"},\"rename\":{\"type\":\"string\"},\"backup\":{\"type\":\"boolean\"},\"show\":{\"type\":\"boolean\"}}," \
		"\"additionalProperties\":false}", 0x02 }

#endif
