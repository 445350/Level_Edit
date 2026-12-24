// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_LIBRARY_H
#define __EDITOR_LIBRARY_H

#include <string>
#include <vector>

class AJson;
struct AssistantToolCall;
struct AssistantToolResult;

bool	EditorLibrary_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);

bool	EditorLibrary_Is_Tool (const std::string &name);
bool	EditorLibrary_Worker_Step (const AssistantToolCall &call, const volatile long &stop, bool first, AssistantToolResult &result);
bool	EditorLibrary_Editor_Step (bool (*ask) (const std::string &question), std::string &result, std::string &error);

bool	EditorLibrary_Is_Command (const std::string &line);

std::string	EditorLibrary_Mod_Folder (void);

namespace AssetLibrary { struct PlanStruct; struct FetchStruct; }
bool	EditorLibrary_Can_Install (const AssetLibrary::PlanStruct &plan, std::string &error);
bool	EditorLibrary_Import (const AssetLibrary::PlanStruct &plan, const AssetLibrary::FetchStruct &fetch, AJson &result, std::string &error);

void	EditorLibrary_Show_Settings (void);

#define LIBRARY_OBJ(props, req)	"{\"type\":\"object\",\"properties\":{" props "},\"required\":[" req "],\"additionalProperties\":false}"
#define LIBRARY_LIST(limits)	"{\"type\":\"array\"," limits ",\"items\":{\"type\":\"string\"}}"
#define LIBRARY_NAMES	"{\"type\":\"array\",\"items\":{\"type\":\"string\"}}"

#define ASSISTANT_LIBRARY_TOOLS \
	{ "library_status", "Whether the optional online asset library is on, its address, and whether this editor is connected to it. Only a " \
		"person can turn it on or change its address (Tools > Asset Library). account is who it is connected as.", \
		LIBRARY_OBJ ("", ""), 0x01 }, \
	{ "library_find_packages", "Search the packages of the online asset library by words, for example a unit, an author or a kind of thing (25 a page). " \
		"Start here when you do not have an exact file name: it looks in package names, authors, descriptions, file names and preset names. No q " \
		"lists every package. Each has id, version, type, author, rights and bytes; library_package tells more, library_install installs it.", \
		LIBRARY_OBJ ("\"q\":{\"type\":\"string\"},\"type\":{\"type\":\"string\",\"enum\":[\"Buildings\",\"Vehicles\",\"Weapons\",\"Props\",\"Textures\",\"Sounds\"," \
			"\"Levels\",\"Characters\",\"Mods\",\"Demos\",\"Tools\"]},\"page\":{\"type\":\"integer\",\"minimum\":1}", ""), 0x01 }, \
	{ "library_find_presets", "Look up presets by name in the online asset library (50 a page). presets: what its packages have, with each package's " \
		"id, version, author and rights. in_game: presets the unmodified game already has, which need no download. source=game lists the game's own presets instead, all of them or by q. For packages by words use library_find_packages.", \
		LIBRARY_OBJ ("\"q\":{\"type\":\"string\",\"description\":\"words that must all be in the name\"},\"class_id\":{\"type\":\"integer\",\"minimum\":0}," \
			"\"page\":{\"type\":\"integer\",\"minimum\":1},\"source\":{\"type\":\"string\",\"enum\":[\"library\",\"game\"]}", ""), 0x01 }, \
	{ "library_find_files", "Who has a file, by its exact name, its SHA-256 or both: which packages of the online asset library, and in_game: which of " \
		"the unmodified game's archives (no download needed). For words instead of an exact name use library_find_packages.", \
		LIBRARY_OBJ ("\"name\":{\"type\":\"string\"},\"sha256\":{\"type\":\"string\"},\"kind\":{\"type\":\"string\",\"enum\":[\"model\",\"texture\",\"sound\",\"text\",\"source\",\"level\",\"picture\"]},\"page\":{\"type\":\"integer\",\"minimum\":1}", ""), 0x01 }, \
	{ "library_find_textures", "The same for textures: use it when a texture is missing. A .dds answers for a .tga and the other way round.", \
		LIBRARY_OBJ ("\"name\":{\"type\":\"string\"},\"sha256\":{\"type\":\"string\"},\"page\":{\"type\":\"integer\",\"minimum\":1}", ""), 0x01 }, \
	{ "library_check_files", "For models, textures and sounds on this PC: is each one the game's own, in a library package, or unknown? paths can be " \
		"files or folders (at most 1000 files). Only SHA-256 values are sent, not names or contents. Gives each file's SHA-256.", \
		LIBRARY_OBJ ("\"paths\":" LIBRARY_LIST ("\"minItems\":1,\"maxItems\":200"), "\"paths\""), 0x01 }, \
	{ "library_updates", "Whether packages that were installed in this mod from the asset library have a newer version. It installs nothing.", \
		LIBRARY_OBJ ("", ""), 0x01 }, \
	{ "library_update_plan", "What updating an installed package from the asset library to its newest version would change in this mod: downloads it " \
		"beside the mod and compares. Changes nothing in the mod. Each item has a state: update (as installed), add, unchanged, changed_by_you, " \
		"maybe_changed_by_you, name_clash (the mod's own, not from the package), removed_by_you, no_longer_in_package (stays), cannot. Those in " \
		"needs_an_answer: ask the person for each whether to keep what the mod has (the default) or take the package's.", \
		LIBRARY_OBJ ("\"id\":{\"type\":\"string\"}", "\"id\""), 0x01 }, \
	{ "library_update_apply", "Update the package as planned, in place: placed objects stay linked. It asks the person first. plan: from " \
		"library_update_plan. take, keep: the item codes of needs_an_answer, as the person chose; every one needs an answer, or set rest_keep. " \
		"Refused when the mod changed since the plan. Afterwards save the presets when the person wants that.", \
		LIBRARY_OBJ ("\"plan\":{\"type\":\"string\"},\"take\":" LIBRARY_NAMES ",\"keep\":" LIBRARY_NAMES ",\"rest_keep\":{\"type\":\"boolean\"}", "\"plan\""), 0 }, \
	{ "library_update_undo", "Undo the last package update from the asset library in this mod: presets, files, texts and the note of the installed " \
		"version. It asks the person first.", LIBRARY_OBJ ("", ""), 0 }, \
	{ "library_my_uploads", "What the connected person has uploaded to the asset library, with its review status.", \
		LIBRARY_OBJ ("", ""), 0x01 }, \
	{ "library_disconnect", "End this editor's connection to the asset library: the library cancels its key, and it is deleted from this PC. Only when " \
		"the person asks.", LIBRARY_OBJ ("", ""), 0 }, \
	{ "library_resolve", "Which packages in the online asset library have these missing files and presets (up to 500 files, 200 presets). Get the " \
		"names from presets_check_files or preset_files. in_game and in_game_presets need no download.", \
		LIBRARY_OBJ ("\"files\":" LIBRARY_LIST ("\"maxItems\":500") ",\"presets\":" LIBRARY_LIST ("\"maxItems\":200"), ""), 0x01 }, \
	{ "library_package", "One package of the online asset library: author, rights, size, what it lacks, its presets and files.", \
		LIBRARY_OBJ ("\"id\":{\"type\":\"string\"}", "\"id\""), 0x01 }, \
	{ "library_install", "Install a package from the online asset library into this mod: it asks the person first, downloads, checks and " \
		"unpacks it, and imports its presets or files. It never replaces what the mod has; for a newer version of something the mod " \
		"has, use library_update_plan. files: only these files (not for preset packages). Use the id and version from the other library tools.", \
		LIBRARY_OBJ ("\"id\":{\"type\":\"string\"},\"version\":{\"type\":\"integer\",\"minimum\":1},\"files\":" LIBRARY_NAMES, "\"id\",\"version\""), 0 }, \
	{ "library_connect", "Connect this editor to the asset library, for a private library or your own drafts. The first call gives a code and a web " \
		"address: tell the person to open it, sign in and allow the code. Call again after that. again=true gets a new code.", \
		LIBRARY_OBJ ("\"again\":{\"type\":\"boolean\"}", ""), 0 }

#endif
