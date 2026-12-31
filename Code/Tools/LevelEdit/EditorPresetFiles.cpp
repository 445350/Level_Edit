// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorkeptsettings.h"
#include "editorpresetpackage.h"
#include "editorcollab.h"
#include "editorpresetcommands.h"
#include "editorcommands.h"
#include "editorbatch.h"
#include "editorassetmgr.h"
#include "assistantjson.h"
#include "assistantnet.h"
#include "meshedit.h"
#include "mixfiledatabase.h"
#include "leveledit.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "preset.h"
#include "presetmgr.h"
#include "definition.h"
#include "definitionmgr.h"
#include "definitionfactory.h"
#include "definitionfactorymgr.h"
#include "definitionclassids.h"
#include "parameter.h"
#include "simpleparameter.h"
#include "combatchunkid.h"
#include "vehicle.h"
#include "transitiongameobj.h"
#include "saveload.h"
#include "saveloadsubsystem.h"
#include "persistfactory.h"
#include "chunkio.h"
#include "rawfile.h"
#include "translatedb.h"
#include "translateobj.h"
#include "tdbcategory.h"
#include "stringsmgr.h"
#include "texture.h"
#include "EditorTextures.h"
#include "utils.h"
#include "filemgr.h"
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <set>

namespace
{

typedef std::vector<unsigned char>	Bytes;

const char * const	IMPORT_FOLDER = "Imported";
const char * const	PACKAGE_FORMAT = "renegade-preset-package";
const uint32			PACKAGE_CHUNK = 0x50525031;
const char * const	LISTING_NOTE = "Not listed: animations the game picks in code for soldiers, dazzle.ini and other shared tables, and conversations.";


std::string
Lower (const std::string &text)
{
	std::string out = text;
	for (size_t index = 0; index < out.size (); index ++) {
		out[index] = (char)::tolower ((unsigned char)out[index]);
	}
	return out;
}

bool
Same (const std::string &a, const std::string &b)
{
	return Lower (a) == Lower (b);
}

std::string
File_Part (const std::string &path)
{
	size_t slash = path.find_last_of ("\\/");
	return (slash == std::string::npos) ? path : path.substr (slash + 1);
}

std::string
Folder_Part (const std::string &path)
{
	size_t slash = path.find_last_of ("\\/");
	return (slash == std::string::npos) ? std::string () : path.substr (0, slash);
}

std::string
Extension (const std::string &path)
{
	std::string name = File_Part (path);
	size_t dot = name.find_last_of ('.');
	return (dot == std::string::npos) ? std::string () : Lower (name.substr (dot + 1));
}

std::string
Without_Extension (const std::string &name)
{
	size_t dot = name.find_last_of ('.');
	return (dot == std::string::npos) ? name : name.substr (0, dot);
}

std::string
Join_Path (const std::string &folder, const std::string &name)
{
	if (folder.empty ()) {
		return name;
	}
	char last = folder[folder.size () - 1];
	return (last == '\\' || last == '/') ? folder + name : folder + "\\" + name;
}

bool
File_Exists (const std::string &path)
{
	DWORD attributes = ::GetFileAttributes (path.c_str ());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool
Folder_Exists (const std::string &path)
{
	DWORD attributes = ::GetFileAttributes (path.c_str ());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

std::string
Mod_Folder (void)
{
	std::string base = ::Get_File_Mgr ()->Get_Base_Path ();
	while (!base.empty () && (base[base.size () - 1] == '\\' || base[base.size () - 1] == '/')) {
		base.erase (base.size () - 1);
	}
	return base;
}

std::string
Full_Path (const std::string &path)
{
	char buffer[MAX_PATH * 4] = { 0 };
	DWORD length = ::GetFullPathName (path.c_str (), sizeof (buffer), buffer, NULL);
	return (length > 0 && length < sizeof (buffer)) ? std::string (buffer) : std::string ();
}

std::string
Relative_To (const std::string &folder, const std::string &path)
{
	std::string full = Full_Path (path);
	std::string start = Lower (Full_Path (folder)) + "\\";
	if (full.size () <= start.size () || Lower (full).compare (0, start.size (), start) != 0) {
		return std::string ();
	}
	return full.substr (start.size ());
}

bool
Make_Folders (const std::string &folder)
{
	if (folder.empty () || Folder_Exists (folder)) {
		return !folder.empty ();
	}
	std::string parent = Folder_Part (folder);
	if (!parent.empty () && parent != folder && !Folder_Exists (parent) && !Make_Folders (parent)) {
		return false;
	}
	return ::CreateDirectory (folder.c_str (), NULL) != FALSE || Folder_Exists (folder);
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
	bool ok = (size >= 0);
	if (size > 0) {
		data.resize (size);
		ok = (::fread (&data[0], 1, size, file) == (size_t)size);
	}
	::fclose (file);
	return ok;
}

bool
Write_Disk (const std::string &path, const Bytes &data, std::string &error)
{
	std::string temp = path + ".new";
	FILE *file = ::fopen (temp.c_str (), "wb");
	bool ok = (file != NULL);
	if (ok && !data.empty ()) {
		ok = (::fwrite (&data[0], 1, data.size (), file) == data.size ());
	}
	if (file != NULL) {
		ok = (::fclose (file) == 0) && ok;
	}
	ok = ok && ::MoveFileEx (temp.c_str (), path.c_str (), MOVEFILE_REPLACE_EXISTING);
	if (!ok) {
		::DeleteFile (temp.c_str ());
		error = "could not write " + path;
	}
	return ok;
}

bool
Is_Asset_Type (const std::string &name)
{
	static const char *types[] = { "w3d", "tga", "dds", "wav", "mp3", "txt" };
	std::string extension = Extension (name);
	for (int index = 0; index < 6; index ++) {
		if (extension == types[index]) {
			return true;
		}
	}
	return false;
}

bool
Is_Texture_Name (const std::string &name)
{
	std::string extension = Extension (name);
	return extension == "tga" || extension == "dds";
}

bool
Is_Sound_Name (const std::string &name)
{
	std::string extension = Extension (name);
	return extension == "wav" || extension == "mp3";
}

std::string
Texture_Partner (const std::string &name)
{
	return Without_Extension (name) + ((Extension (name) == "tga") ? ".dds" : ".tga");
}

const char *
Kind_Of (const std::string &name)
{
	return (Extension (name) == "w3d") ? "model" : (Is_Texture_Name (name) ? "texture" : (Is_Sound_Name (name) ? "sound" : "file"));
}

bool
Safe_Mod_Path (const std::string &given, std::string &relative, std::string &error)
{
	relative = given;
	std::replace (relative.begin (), relative.end (), '/', '\\');
	while (!relative.empty () && relative[relative.size () - 1] == '\\') {
		relative.erase (relative.size () - 1);
	}
	const char *why = NULL;
	if (relative.empty ()) {
		why = "it is empty";
	} else if (relative[0] == '\\' || relative.find (':') != std::string::npos) {
		why = "it must be a folder or file inside the mod, without a drive or a leading backslash";
	} else if (relative.find_first_of ("*?\"<>|\r\n\t") != std::string::npos) {
		why = "it has characters that a file name cannot have";
	} else if (relative.size () > 160) {
		why = "it is too long";
	}
	std::string walked = Mod_Folder ();
	bool first = true;
	for (size_t start = 0; why == NULL && start <= relative.size (); ) {
		size_t end = relative.find ('\\', start);
		std::string part = relative.substr (start, (end == std::string::npos) ? std::string::npos : end - start);
		if (part.empty () || part[0] == '.' || part[part.size () - 1] == '.' || part[part.size () - 1] == ' ') {
			why = "\"..\" and names that start or end with a dot are not allowed";
		} else if (first && (Same (part, "presets") || Same (part, "EditorCache"))) {
			why = "the presets and EditorCache folders belong to the editor";
		}
		walked += "\\" + part;
		DWORD attributes = ::GetFileAttributes (walked.c_str ());
		if (why == NULL && attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
			why = "it goes through a link to another folder";
		}
		first = false;
		if (end == std::string::npos) {
			break;
		}
		start = end + 1;
	}
	if (why == NULL && Relative_To (Mod_Folder (), Join_Path (Mod_Folder (), relative)).empty ()) {
		why = "it is outside the mod";
	}
	if (why != NULL) {
		error = "cannot use the path " + given + ": " + why;
		return false;
	}
	return true;
}


struct W3dInfo
{
	bool						Ok;
	std::string				Error;
	std::set<std::string>	Defined;
	std::set<std::string>	Skeletons;
	std::vector<std::string>	Meshes;
	std::vector<std::string>	Animations;
	std::set<std::string>	Textures;
	std::set<std::string>	Sounds;
	std::set<std::string>	Models;
	std::set<std::string>	NeedSkeletons;
	std::vector<std::string>	Proxies;
	std::set<std::string>	TexturePaths;
	std::set<std::string>	BumpTextures;

	W3dInfo (void) : Ok (false) {}
};

std::string
Fixed_Text (const Bytes &data, size_t offset, size_t length)
{
	std::string text;
	for (size_t index = offset; index < offset + length && index < data.size () && data[index] != 0; index ++) {
		text += (char)data[index];
	}
	return text;
}

void
Scan_Names (const MeshEdit::Chunk &chunk, W3dInfo &info)
{
	std::string word;
	for (size_t index = 0; index <= chunk.Data.size (); index ++) {
		unsigned char ch = (index < chunk.Data.size ()) ? chunk.Data[index] : 0;
		if (ch >= 32 && ch < 127) {
			word += (char)ch;
			continue;
		}
		std::string name = File_Part (word);
		if (name.size () > 4 && Is_Texture_Name (name)) {
			info.Textures.insert (Lower (name));
		} else if (name.size () > 4 && Is_Sound_Name (name)) {
			info.Sounds.insert (Lower (name));
		}
		word.erase ();
	}
	for (size_t index = 0; index < chunk.Children.size (); index ++) {
		Scan_Names (chunk.Children[index], info);
	}
	return ;
}

struct W3dReader
{
	W3dInfo &						Info;
	std::vector<std::string>	Uses;

	W3dReader (W3dInfo &info) : Info (info) {}

	void	Define (const std::string &name)
	{
		if (!name.empty ()) {
			Info.Defined.insert (Lower (name));
		}
	}

	void	Use (const std::string &name)
	{
		if (!name.empty ()) {
			Uses.push_back (Lower (name));
		}
	}

	void	Skeleton (const std::string &name)
	{
		if (!name.empty ()) {
			Info.NeedSkeletons.insert (Lower (name));
		}
	}

	void	Read (const std::vector<MeshEdit::Chunk> &chunks, const std::string &owner);
};

void
W3dReader::Read (const std::vector<MeshEdit::Chunk> &chunks, const std::string &owner)
{
	std::string name = owner;
	for (size_t index = 0; index < chunks.size (); index ++) {
		const MeshEdit::Chunk &chunk = chunks[index];
		const Bytes &data = chunk.Data;
		switch (chunk.Id)
		{
			case 0x1F:
				{
					std::string mesh = Fixed_Text (data, 8, 16);
					std::string container = Fixed_Text (data, 24, 16);
					Define (container.empty () ? mesh : container + "." + mesh);
					Info.Meshes.push_back (mesh);
				}
				break;
			case 0x31:
				{
					std::string texture;
					for (size_t child = 0; child < chunk.Children.size (); child ++) {
						const MeshEdit::Chunk &part = chunk.Children[child];
						if (part.Id == 0x32) {
							texture = Lower (Fixed_Text (part.Data, 0, part.Data.size ()));
							Info.TexturePaths.insert (texture);
						} else if (part.Id == 0x33 && part.Data.size () >= 2 && (part.Data[1] & 0x10) != 0) {
							Info.BumpTextures.insert (File_Part (texture));
						}
					}
				}
				break;
			case 0x32:
				{
					std::string texture = File_Part (Fixed_Text (data, 0, data.size ()));
					if (!texture.empty ()) {
						Info.Textures.insert (Lower (texture));
					}
				}
				break;
			case 0x101:
				Define (Fixed_Text (data, 4, 16));
				Info.Skeletons.insert (Lower (Fixed_Text (data, 4, 16)));
				break;
			case 0x201:
			case 0x281:
			case 0x2C1:
				Info.Animations.push_back (Fixed_Text (data, 20, 16) + "." + Fixed_Text (data, 4, 16));
				Define (Info.Animations.back ());
				Skeleton (Fixed_Text (data, 20, 16));
				break;
			case 0x301:
				name = Fixed_Text (data, 4, 16);
				Define (name);
				Skeleton (Fixed_Text (data, 20, 16));
				break;
			case 0x302:
			case 0x303:
			case 0x304:
				Use (name + "." + Fixed_Text (data, 0, 16));
				break;
			case 0x401:
				Define (Fixed_Text (data, 4, 16));
				break;
			case 0x402:
				Use (Fixed_Text (data, 0, 32));
				break;
			case 0x421:
				Define (Fixed_Text (data, 4, 16));
				break;
			case 0x422:
				Use (Fixed_Text (data, 0, data.size ()));
				break;
			case 0x423:
				Info.Proxies.push_back (Fixed_Text (data, 56, data.size ()));
				break;
			case 0x424:
				{
					std::string model = File_Part (Fixed_Text (data, 56, data.size ()));
					if (!model.empty ()) {
						Info.Models.insert (Lower ((Extension (model) == "w3d") ? Without_Extension (model) : model));
					}
				}
				break;
			case 0x501:
			case 0xA01:
				Define (Fixed_Text (data, 4, 16));
				break;
			case 0x503:
				{
					std::string texture = File_Part (Fixed_Text (data, 0, 260));
					if (!texture.empty ()) {
						Info.Textures.insert (Lower (texture));
					}
				}
				break;
			case 0x601:
				Define (Fixed_Text (data, 4, 16));
				break;
			case 0x602:
				Use (Fixed_Text (data, 0, 32));
				for (size_t offset = 36; offset + 64 <= data.size (); offset += 64) {
					Use (Fixed_Text (data, offset, 32));
				}
				break;
			case 0x603:
				for (size_t offset = 4; offset + 1492 <= data.size (); offset += 1492) {
					std::string texture = File_Part (Fixed_Text (data, offset + 1220, 260));
					if (!texture.empty ()) {
						Info.Textures.insert (Lower (texture));
					}
				}
				break;
			case 0x701:
				Define (Fixed_Text (data, 8, 16));
				Skeleton (Fixed_Text (data, 24, 16));
				break;
			case 0x706:
				for (size_t child = 0; child < chunk.Children.size (); child ++) {
					if (chunk.Children[child].Id == 0x704) {
						Info.Proxies.push_back (Fixed_Text (chunk.Children[child].Data, 4, 32));
					}
				}
				continue;
			case 0x704:
				Use (Fixed_Text (data, 4, 32));
				break;
			case 0x740:
				Define (Fixed_Text (data, 8, 32));
				break;
			case 0x750:
				Define (Fixed_Text (data, 16, 32));
				break;
			case 0x741:
			case 0x742:
				{
					const MeshEdit::Chunk *body = &chunk;
					while (body->Data.empty () && !body->Children.empty ()) {
						body = &body->Children[0];
					}
					Define (Fixed_Text (body->Data, 8, 32));
					Scan_Names (chunk, Info);
				}
				continue;
			case 0x901:
				Define (Fixed_Text (data, 0, data.size ()));
				break;
			case 0xA02:
				Scan_Names (chunk, Info);
				continue;
		}
		if (!chunk.Children.empty ()) {
			Read (chunk.Children, name);
		}
	}
	return ;
}

void
Read_W3d (const Bytes &data, W3dInfo &info)
{
	info = W3dInfo ();
	std::vector<MeshEdit::Chunk> chunks;
	if (data.empty () || !MeshEdit::Parse_Chunks (&data[0], data.size (), chunks, info.Error)) {
		info.Error = data.empty () ? "the file is empty" : info.Error;
		return ;
	}
	W3dReader reader (info);
	reader.Read (chunks, "");
	info.Ok = true;

	std::set<std::string> own;
	for (std::set<std::string>::iterator entry = info.Defined.begin (); entry != info.Defined.end (); ++ entry) {
		own.insert (entry->substr (0, entry->find ('.')));
	}
	for (size_t index = 0; index < reader.Uses.size (); index ++) {
		const std::string &name = reader.Uses[index];
		std::string file = name.substr (0, name.find ('.'));
		if (info.Defined.count (name) == 0 && (own.count (file) == 0 || name == file)) {
			info.Models.insert (file);
		}
	}
	for (std::set<std::string>::iterator entry = info.Skeletons.begin (); entry != info.Skeletons.end (); ++ entry) {
		info.NeedSkeletons.erase (*entry);
	}
	return ;
}


struct PlaceStruct
{
	enum STATUS { MISSING = 0, MOD, GAME, MISPLACED };

	STATUS		Status;
	std::string	Where;
	std::string	Path;
	std::string	Name;

	PlaceStruct (void) : Status (MISSING) {}
};

const char *
Status_Text (PlaceStruct::STATUS status)
{
	static const char *names[] = { "missing", "mod", "game", "misplaced" };
	return names[status];
}

class FinderClass
{
public:
	FinderClass (void) : Indexed (false) {}

	PlaceStruct			Find (const std::string &name, const std::string &near_file);
	const W3dInfo &	Read (const std::string &name, const std::string &near_file);
	bool					Bytes_Of (const PlaceStruct &place, Bytes &data);

	std::vector<std::string>	In_Mod (const std::string &name);

	static bool			In_Game (const std::string &name, std::string &archive, std::string &found_name);

private:
	void					Index_Folder (const std::string &folder, const std::string &relative, int depth);
	bool					Try (const std::string &folder, const std::string &name, PlaceStruct &place);

	bool														Indexed;
	std::map<std::string, std::vector<std::string> >	Index;
	std::map<std::string, W3dInfo>							Models;
	std::map<std::string, PlaceStruct>						Places;
};

bool
FinderClass::In_Game (const std::string &name, std::string &archive, std::string &found_name)
{
	MixFileDatabaseClass *database = MixFileDatabaseClass::Get_Instance ();
	StringClass from;
	StringClass found;
	if (database == NULL || !database->Find_In_Archives (name.c_str (), from, found)) {
		return false;
	}
	archive = (const char *)from;
	found_name = (const char *)found;
	return true;
}

void
FinderClass::Index_Folder (const std::string &folder, const std::string &relative, int depth)
{
	WIN32_FIND_DATA info = { 0 };
	HANDLE find = ::FindFirstFile ((folder + "\\*").c_str (), &info);
	if (find == INVALID_HANDLE_VALUE) {
		return ;
	}
	do {
		std::string name = info.cFileName;
		if (name[0] == '.' || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
			continue;
		}
		std::string path = relative.empty () ? name : relative + "\\" + name;
		if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
			if (depth < 12 && !Same (path, "Levels\\Shared")) {
				Index_Folder (folder + "\\" + name, path, depth + 1);
			}
		} else if (Is_Asset_Type (name)) {
			Index[Lower (name)].push_back (path);
		}
	} while (::FindNextFile (find, &info));
	::FindClose (find);
	return ;
}

std::vector<std::string>
FinderClass::In_Mod (const std::string &name)
{
	if (!Indexed) {
		Indexed = true;
		Index_Folder (Mod_Folder (), "", 0);
	}
	std::map<std::string, std::vector<std::string> >::iterator found = Index.find (Lower (File_Part (name)));
	return (found != Index.end ()) ? found->second : std::vector<std::string> ();
}

bool
FinderClass::Try (const std::string &folder, const std::string &name, PlaceStruct &place)
{
	std::string found = name;
	if (!File_Exists (Join_Path (folder, found))) {
		if (!Is_Texture_Name (name)) {
			return false;
		}
		found = Texture_Partner (name);
		if (!File_Exists (Join_Path (folder, found))) {
			return false;
		}
	}
	place.Path = Join_Path (folder, found);
	place.Name = File_Part (found);
	place.Where = Relative_To (Mod_Folder (), place.Path);
	if (place.Where.empty ()) {
		place.Where = place.Path;
	}
	place.Status = PlaceStruct::MOD;

	std::string archive;
	std::string game_name;
	if (Lower (place.Where).compare (0, 12, "editorcache\\") == 0 && In_Game (place.Name, archive, game_name)) {
		place.Status = PlaceStruct::GAME;
		place.Where = archive;
	}
	return true;
}

PlaceStruct
FinderClass::Find (const std::string &name, const std::string &near_file)
{
	std::string near_folder = Folder_Part (near_file);
	std::string key = Lower (name) + "|" + Lower (near_folder);
	std::map<std::string, PlaceStruct>::iterator known = Places.find (key);
	if (known != Places.end ()) {
		return known->second;
	}

	PlaceStruct place;
	std::string file = File_Part (name);
	bool found = (file != name) && Try (Mod_Folder (), name, place);
	if (!found && !near_folder.empty ()) {
		found = Try (near_folder, file, place) || Try (Folder_Part (near_folder), file, place);
	}
	DynamicVectorClass<StringClass> &folders = EditorFileFactoryClass::Get_Search_Path ();
	for (int index = 0; index < folders.Count () && !found; index ++) {
		found = Try ((const char *)folders[index], file, place);
	}
	if (!found) {
		std::string archive;
		std::string game_name;
		if (In_Game (file, archive, game_name)) {
			place.Status = PlaceStruct::GAME;
			place.Where = archive;
			place.Name = game_name;
			found = true;
		}
	}
	if (!found) {
		std::vector<std::string> others = In_Mod (file);
		if (others.empty () && Is_Texture_Name (file)) {
			others = In_Mod (Texture_Partner (file));
		}
		if (!others.empty ()) {
			place.Status = PlaceStruct::MISPLACED;
			place.Where = others[0];
			place.Path = Join_Path (Mod_Folder (), others[0]);
			place.Name = File_Part (others[0]);
		}
	}
	Places[key] = place;
	return place;
}

bool
FinderClass::Bytes_Of (const PlaceStruct &place, Bytes &data)
{
	if (!place.Path.empty ()) {
		return Read_Disk (place.Path, data);
	}
	MixFileDatabaseClass *database = MixFileDatabaseClass::Get_Instance ();
	return place.Status == PlaceStruct::GAME && database != NULL && database->Read_From_Archives (place.Name.c_str (), data);
}

const W3dInfo &
FinderClass::Read (const std::string &name, const std::string &near_file)
{
	PlaceStruct place = Find (name, near_file);
	std::string key = Lower (place.Path.empty () ? "game|" + place.Name : place.Path);
	std::map<std::string, W3dInfo>::iterator known = Models.find (key);
	if (known == Models.end ()) {
		W3dInfo info;
		Bytes data;
		if (Bytes_Of (place, data)) {
			Read_W3d (data, info);
		}
		known = Models.insert (std::make_pair (key, info)).first;
	}
	return known->second;
}


struct FileStruct
{
	std::string	Kind;
	std::string	Name;
	std::string	NeededBy;
	std::string	Preset;
	PlaceStruct	Place;
};

struct StringStruct
{
	int			Id;
	std::string	NeededBy;
};

class NeedsClass
{
public:
	NeedsClass (FinderClass &finder, bool deep) : Finder (finder), Deep (deep) {}

	void		Add_Preset (PresetClass *preset);
	void		Add_Node_Script (const std::string &owner, const char *name, const char *params)
	{
		Current = owner;
		Add_Script (name, params);
	}

	FinderClass &						Finder;
	bool									Deep;
	std::vector<FileStruct>			Files;
	std::vector<PresetClass *>		Presets;
	std::vector<StringStruct>		Strings;
	std::set<std::string>			Scripts;
	std::vector<std::pair<std::string, std::string> >	ScriptUses;
	std::vector<std::string>		Broken;

private:
	void		Add_Definition (DefinitionClass *definition);
	void		Add_Reference (int id, const char *parameter);
	void		Add_File (const std::string &kind, const std::string &name, const std::string &needed_by, const std::string &near_file);
	void		Add_Model (const std::string &name, const std::string &needed_by, const std::string &near_file)
	{
		Add_File ("model", (Extension (name) == "w3d") ? name : name + ".w3d", needed_by, near_file);
	}
	void		Add_Animation (const std::string &name, const std::string &needed_by);
	void		Add_Value (const std::string &value, const std::string &parameter, bool model_name);
	void		Add_Script (const char *name, const char *params);
	void		Add_String (int id, const std::string &needed_by);

	std::set<std::string>			SeenFiles;
	std::set<PresetClass *>			SeenPresets;
	std::set<int>						SeenStrings;
	std::set<int>						SeenBroken;
	std::string							Current;
};

void
NeedsClass::Add_File (const std::string &kind, const std::string &name, const std::string &needed_by, const std::string &near_file)
{
	std::string file = File_Part (name);
	if (file.empty () || !SeenFiles.insert (Lower (file)).second) {
		return ;
	}
	FileStruct entry;
	entry.Kind = kind;
	entry.Name = name;
	entry.NeededBy = needed_by;
	entry.Preset = Current;
	entry.Place = Finder.Find (name, near_file);
	Files.push_back (entry);
	if (Extension (file) != "w3d" || entry.Place.Status == PlaceStruct::MISSING) {
		return ;
	}

	const W3dInfo info = Finder.Read (name, near_file);
	if (!info.Ok) {
		Broken.push_back (file + " could not be read" + (info.Error.empty () ? "" : ": " + info.Error));
		return ;
	}
	std::string here = entry.Place.Path;
	for (std::set<std::string>::const_iterator each = info.Textures.begin (); each != info.Textures.end (); ++ each) {
		Add_File ("texture", *each, file, here);
	}
	for (std::set<std::string>::const_iterator each = info.Sounds.begin (); each != info.Sounds.end (); ++ each) {
		Add_File ("sound", *each, file, here);
	}
	for (std::set<std::string>::const_iterator each = info.NeedSkeletons.begin (); each != info.NeedSkeletons.end (); ++ each) {
		Add_File ("skeleton", *each + ".w3d", file, here);
	}
	for (std::set<std::string>::const_iterator each = info.Models.begin (); each != info.Models.end (); ++ each) {
		Add_File ("model", *each + ".w3d", file, here);
	}
	for (size_t index = 0; index < info.Proxies.size (); index ++) {
		PresetClass *preset = PresetMgrClass::Find_Preset (info.Proxies[index].c_str ());
		if (preset != NULL && Deep) {
			std::string before = Current;
			Add_Preset (preset);
			Current = before;
		}
	}
	return ;
}

void
NeedsClass::Add_Animation (const std::string &name, const std::string &needed_by)
{
	std::string text = File_Part (name);
	if (Extension (text) == "w3d") {
		text = Without_Extension (text);
	}
	size_t dot = text.find ('.');
	if (dot == std::string::npos) {
		if (!text.empty ()) {
			Add_File ("animation", text + ".w3d", needed_by, "");
		}
		return ;
	}

	for (size_t index = 0; index < Files.size (); index ++) {
		if (Extension (Files[index].Name) == "w3d" && Files[index].Place.Status != PlaceStruct::MISSING &&
			 Finder.Read (Files[index].Name, "").Defined.count (Lower (text)) != 0) {
			return ;
		}
	}
	Add_File ("animation", text.substr (dot + 1) + ".w3d", needed_by, "");
	if (dot > 0) {
		Add_File ("skeleton", text.substr (0, dot) + ".w3d", needed_by, "");
	}
	return ;
}

void
NeedsClass::Add_Value (const std::string &value, const std::string &parameter, bool model_name)
{
	if (value.empty () || Same (value, "NULL") || Same (value, "none") || value.find_first_not_of (" \t") == std::string::npos) {
		return ;
	}
	std::string needed_by = Current + " (" + parameter + ")";
	std::string low = Lower (parameter);
	if (Is_Asset_Type (value)) {
		if (low.find ("anim") != std::string::npos && Extension (value) == "w3d") {
			Add_Animation (value, needed_by);
		} else {
			Add_File (Kind_Of (value), value, needed_by, "");
		}
	} else if (model_name || low.find ("model") != std::string::npos) {
		Add_Model (value, needed_by, "");
	} else if (low.find ("anim") != std::string::npos && value.find (' ') == std::string::npos) {
		Add_Animation (value, needed_by);
	}
	return ;
}

void
NeedsClass::Add_Script (const char *name, const char *params)
{
	if (name != NULL && name[0] != 0) {
		Scripts.insert (name);
		ScriptUses.push_back (std::make_pair (std::string (name), Current));
	}
	std::string text = (params != NULL) ? params : "";
	std::string value;
	for (size_t index = 0; index <= text.size (); index ++) {
		char ch = (index < text.size ()) ? text[index] : ',';
		if (ch != ',') {
			value += ch;
			continue;
		}
		size_t first = value.find_first_not_of (" \t\"");
		size_t last = value.find_last_not_of (" \t\"");
		if (first != std::string::npos) {
			value = value.substr (first, last - first + 1);
			if (Is_Asset_Type (value)) {
				Add_File (Kind_Of (value), value, Current + " (script " + ((name != NULL) ? name : "") + ")", "");
			} else if (Deep && value.find_first_not_of ("0123456789.- ") != std::string::npos) {
				PresetClass *preset = PresetMgrClass::Find_Preset (value.c_str ());
				if (preset != NULL) {
					std::string before = Current;
					Add_Preset (preset);
					Current = before;
				}
			}
		}
		value.erase ();
	}
	return ;
}

void
NeedsClass::Add_String (int id, const std::string &needed_by)
{
	if (id <= 0 || !SeenStrings.insert (id).second) {
		return ;
	}
	StringStruct entry;
	entry.Id = id;
	entry.NeededBy = needed_by;
	Strings.push_back (entry);
	TDBObjClass *object = TranslateDBClass::Find_Object ((uint32)id);
	if (object != NULL) {
		if (object->Get_Sound_ID () != 0) {
			Add_Reference ((int)object->Get_Sound_ID (), "sound of a string");
		}
		std::string animation = (const char *)object->Get_Animation_Name ();
		if (!animation.empty ()) {
			Add_Animation (animation, std::string ("string ") + (const char *)object->Get_ID_Desc ());
		}
	}
	return ;
}

void
NeedsClass::Add_Reference (int id, const char *parameter)
{
	if (id == 0) {
		return ;
	}
	DefinitionClass *definition = DefinitionMgrClass::Find_Definition ((uint32)id, false);
	if (definition == NULL) {
		if (id > 0 && SeenBroken.insert (id).second) {
			char text[64];
			::sprintf (text, " refers to preset %d, which does not exist", id);
			Broken.push_back (Current + " (" + ((parameter != NULL) ? parameter : "?") + ")" + text);
		}
		return ;
	}
	if (Preset_Is_Physics (definition)) {
		Add_Definition (definition);
		return ;
	}
	PresetClass *preset = PresetMgrClass::Find_Preset ((uint32)id);
	if (preset != NULL && Deep) {
		std::string before = Current;
		Add_Preset (preset);
		Current = before;
	}
	return ;
}

void
NeedsClass::Add_Definition (DefinitionClass *definition)
{
	int count = definition->Get_Parameter_Count ();
	bool physics = Preset_Is_Physics (definition);
	std::vector<std::pair<int, std::string> > references;
	for (int index = 0; index < count; index ++) {
		ParameterClass *parameter = definition->Lock_Parameter (index);
		if (parameter == NULL) {
			definition->Unlock_Parameter (index);
			continue;
		}
		std::string name = (parameter->Get_Name () != NULL) ? parameter->Get_Name () : "?";
		int id = 0;
		switch (parameter->Get_Type ())
		{
			case ParameterClass::TYPE_FILENAME:
			case ParameterClass::TYPE_SOUND_FILENAME:
			case ParameterClass::TYPE_STRING:
				{
					const char *value = ((StringParameterClass *)parameter)->Get_String ();
					Add_Value ((value != NULL) ? value : "", name, physics && Same (name, "ModelName"));
				}
				break;
			case ParameterClass::TYPE_FILENAMELIST:
				{
					DynamicVectorClass<StringClass> &list = ((FilenameListParameterClass *)parameter)->Get_List ();
					for (int entry = 0; entry < list.Count (); entry ++) {
						Add_Value ((const char *)list[entry], name, false);
					}
				}
				break;
			case ParameterClass::TYPE_DEFINITIONIDLIST:
				{
					DynamicVectorClass<int> &list = ((DefIDListParameterClass *)parameter)->Get_List ();
					for (int entry = 0; entry < list.Count (); entry ++) {
						references.push_back (std::make_pair (list[entry], name));
					}
				}
				break;
			case ParameterClass::TYPE_SCRIPT:
				Add_Script (((ScriptParameterClass *)parameter)->Get_Script_Name (), ((ScriptParameterClass *)parameter)->Get_Params ());
				break;
			case ParameterClass::TYPE_SCRIPTLIST:
				{
					DynamicVectorClass<StringClass> &names = ((ScriptListParameterClass *)parameter)->Get_Name_List ();
					DynamicVectorClass<StringClass> &params = ((ScriptListParameterClass *)parameter)->Get_Param_List ();
					for (int entry = 0; entry < names.Count (); entry ++) {
						Add_Script (names[entry], (entry < params.Count ()) ? (const char *)params[entry] : "");
					}
				}
				break;
			case ParameterClass::TYPE_STRINGSDB_ID:
				Add_String (((StringsDBEntryParameterClass *)parameter)->Get_Value (), Current + " (" + name + ")");
				break;
			default:
				if (Preset_Get_Definition_Id (parameter, id)) {
					references.push_back (std::make_pair (id, name));
				}
				break;
		}
		definition->Unlock_Parameter (index);
	}
	for (size_t index = 0; index < references.size (); index ++) {
		Add_Reference (references[index].first, references[index].second.c_str ());
	}
	return ;
}

void
NeedsClass::Add_Preset (PresetClass *preset)
{
	if (preset == NULL || preset->Get_Definition () == NULL || !SeenPresets.insert (preset).second) {
		return ;
	}
	Presets.push_back (preset);
	Current = (preset->Get_Name () != NULL) ? preset->Get_Name () : "?";
	DefinitionClass *definition = preset->Get_Definition ();
	Add_Definition (definition);

	TRANSITION_DATA_LIST *transitions = NULL;
	if (definition->Get_Class_ID () == CLASSID_GAME_OBJECT_DEF_VEHICLE) {
		transitions = ((VehicleGameObjDef *)definition)->Get_Transition_List ();
	} else if (definition->Get_Class_ID () == CLASSID_GAME_OBJECT_DEF_TRANSITION) {
		transitions = ((TransitionGameObjDef *)definition)->Get_Transition_List ();
	}
	for (int index = 0; transitions != NULL && index < transitions->Count (); index ++) {
		const char *animation = (*transitions)[index]->Get_Animation_Name ();
		if (animation != NULL && animation[0] != 0) {
			Add_Animation (animation, Current + " (transition)");
		}
	}

	STRING_LIST extra;
	preset->Get_Manual_Dependencies (extra);
	for (int index = 0; index < extra.Count (); index ++) {
		std::string name = (LPCTSTR)extra[index];
		Add_File (Kind_Of (name), name, Current + " (dependencies)", "");
	}
	std::string here = Current;
	NODE_LIST &nodes = preset->Get_Node_List ();
	for (int index = 0; Deep && index < nodes.Count (); index ++) {
		if (nodes[index] != NULL) {
			Add_Preset (nodes[index]->Get_Preset ());
			Current = here;
		}
	}
	return ;
}


void
File_Json (JsonWriterClass &json, const FileStruct &file)
{
	json.Begin_Object ();
	json.String ("kind", file.Kind.c_str ());
	json.String ("name", file.Name.c_str ());
	json.String ("status", Status_Text (file.Place.Status));
	if (!file.Place.Where.empty ()) {
		json.String ((file.Place.Status == PlaceStruct::GAME) ? "archive" : "path", file.Place.Where.c_str ());
	}
	if (!file.Place.Name.empty () && !Same (file.Place.Name, File_Part (file.Name))) {
		json.String ("found_as", file.Place.Name.c_str ());
	}
	json.String ("needed_by", file.NeededBy.c_str ());
	json.End_Object ();
	return ;
}

bool
List_Files (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	bool deep = true;
	if (tokens.size () == 3 && Same (tokens[2], "deep=no")) {
		deep = false;
	} else if (tokens.size () != 2 && !(tokens.size () == 3 && Same (tokens[2], "deep=yes"))) {
		error = "usage: preset-files <preset> [deep=no]";
		return false;
	}
	PresetClass *preset = EditorCommandsClass::Find_Preset (tokens[1].c_str ());
	if (preset == NULL || preset->Get_Definition () == NULL) {
		error = "no preset with name or ID " + tokens[1];
		return false;
	}
	FinderClass finder;
	NeedsClass needs (finder, deep);
	needs.Add_Preset (preset);

	int counts[4] = { 0, 0, 0, 0 };
	for (size_t index = 0; index < needs.Files.size (); index ++) {
		counts[needs.Files[index].Place.Status] ++;
	}
	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("preset", preset->Get_Name ());
	json.String ("class", Preset_Class_Name (preset->Get_Class_ID ()));
	json.Integer ("files_needed", (int)needs.Files.size ());
	json.Integer ("in_the_mod", counts[PlaceStruct::MOD]);
	json.Integer ("in_the_game", counts[PlaceStruct::GAME]);
	json.Integer ("missing", counts[PlaceStruct::MISSING]);
	json.Integer ("misplaced", counts[PlaceStruct::MISPLACED]);
	if (counts[PlaceStruct::MISPLACED] > 0) {
		json.String ("misplaced_means", "the mod has the file, in a folder where the editor does not look for it");
	}

	static const PlaceStruct::STATUS order[] = { PlaceStruct::MISSING, PlaceStruct::MISPLACED, PlaceStruct::MOD, PlaceStruct::GAME };
	json.Begin_Array ("files");
	for (int pass = 0; pass < 4; pass ++) {
		for (size_t index = 0; index < needs.Files.size (); index ++) {
			if (needs.Files[index].Place.Status == order[pass]) {
				File_Json (json, needs.Files[index]);
			}
		}
	}
	json.End_Array ();
	json.Begin_Array ("other_presets");
	for (size_t index = 1; index < needs.Presets.size (); index ++) {
		json.String (NULL, needs.Presets[index]->Get_Name ());
	}
	json.End_Array ();
	json.Begin_Array ("strings");
	for (size_t index = 0; index < needs.Strings.size (); index ++) {
		TDBObjClass *object = TranslateDBClass::Find_Object ((uint32)needs.Strings[index].Id);
		json.Begin_Object ();
		json.Integer ("id", needs.Strings[index].Id);
		if (object != NULL) {
			json.String ("name", object->Get_ID_Desc ());
			json.String ("english", object->Get_English_String ());
		} else {
			json.Bool ("missing", true);
		}
		json.String ("needed_by", needs.Strings[index].NeededBy.c_str ());
		json.End_Object ();
	}
	json.End_Array ();
	json.Begin_Array ("scripts");
	for (std::set<std::string>::iterator each = needs.Scripts.begin (); each != needs.Scripts.end (); ++ each) {
		json.String (NULL, each->c_str ());
	}
	json.End_Array ();
	json.Begin_Array ("problems");
	for (size_t index = 0; index < needs.Broken.size () && index < 100; index ++) {
		json.String (NULL, needs.Broken[index].c_str ());
	}
	json.End_Array ();
	bool model = false;
	for (size_t index = 0; index < needs.Files.size (); index ++) {
		model = model || needs.Files[index].Kind == "model";
	}
	if (!model && preset->Get_Definition () != NULL) {
		int children = 0;
		std::string names;
		for (PresetClass *other = PresetMgrClass::Get_First (); other != NULL; other = PresetMgrClass::Get_Next (other)) {
			if (other->Get_Parent () == preset) {
				if (++ children <= 10) {
					names += ((children == 1) ? "" : ", ") + std::string (other->Get_Name ());
				}
			}
		}
		if (children > 0) {
			json.String ("no_model_of_its_own", ("look at its child presets: " + names + ((children > 10) ? " ..." : "")).c_str ());
		}
	}
	json.String ("note", LISTING_NOTE);
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}

bool
Check_Files (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	std::string filter = (tokens.size () > 1) ? Lower (tokens[1]) : std::string ();
	int limit = (tokens.size () > 2) ? ::atoi (tokens[2].c_str ()) : 200;
	if (tokens.size () > 3 || limit <= 0) {
		error = "usage: preset-files-check [text in the name] [most files to list, default 200]";
		return false;
	}

	struct MissingStruct
	{
		FileStruct						File;
		std::vector<std::string>	Presets;
	};
	std::map<std::string, MissingStruct> missing;
	FinderClass finder;
	int total = 0;
	int done = 0;
	int checked = 0;
	int bad_presets = 0;
	bool cancelled = false;
	std::vector<std::string> broken;
	for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
		total ++;
	}
	for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL && !cancelled; preset = PresetMgrClass::Get_Next (preset)) {
		if ((++ done % 100) == 0) {
			EditorJobsClass::Progress ("checking the files presets need", (float)done / (float)total);
			cancelled = EditorJobsClass::Cancel_Requested ();
		}
		std::string name = (preset->Get_Name () != NULL) ? preset->Get_Name () : "";
		if (preset->Get_Definition () == NULL || Lower (name).find (filter) == std::string::npos) {
			continue;
		}
		checked ++;
		NeedsClass needs (finder, false);
		needs.Add_Preset (preset);
		bool bad = false;
		for (size_t index = 0; index < needs.Files.size (); index ++) {
			const FileStruct &file = needs.Files[index];
			if (file.Place.Status == PlaceStruct::MISSING || file.Place.Status == PlaceStruct::MISPLACED) {
				MissingStruct &entry = missing[Lower (File_Part (file.Name))];
				if (entry.Presets.empty ()) {
					entry.File = file;
				}
				entry.Presets.push_back (name);
				bad = true;
			}
		}
		bad_presets += bad ? 1 : 0;
		for (size_t index = 0; index < needs.Broken.size () && broken.size () < 50; index ++) {
			if (std::find (broken.begin (), broken.end (), needs.Broken[index]) == broken.end ()) {
				broken.push_back (needs.Broken[index]);
			}
		}
	}

	std::vector<const MissingStruct *> list;
	for (std::map<std::string, MissingStruct>::iterator each = missing.begin (); each != missing.end (); ++ each) {
		list.push_back (&each->second);
	}
	std::stable_sort (list.begin (), list.end (), [] (const MissingStruct *a, const MissingStruct *b) { return a->Presets.size () > b->Presets.size (); });

	JsonWriterClass json;
	json.Begin_Object ();
	json.Integer ("presets_checked", checked);
	json.Integer ("presets_with_missing_files", bad_presets);
	json.Integer ("missing_files", (int)list.size ());
	json.Bool ("cancelled", cancelled);
	json.Begin_Array ("files");
	for (size_t index = 0; index < list.size () && index < (size_t)limit; index ++) {
		const MissingStruct &entry = *list[index];
		json.Begin_Object ();
		json.String ("name", entry.File.Name.c_str ());
		json.String ("kind", entry.File.Kind.c_str ());
		json.String ("status", Status_Text (entry.File.Place.Status));
		if (!entry.File.Place.Where.empty ()) {
			json.String ("path", entry.File.Place.Where.c_str ());
		}
		json.String ("needed_by", entry.File.NeededBy.c_str ());
		json.Integer ("presets", (int)entry.Presets.size ());
		json.Begin_Array ("preset_names");
		for (size_t each = 0; each < entry.Presets.size () && each < 6; each ++) {
			json.String (NULL, entry.Presets[each].c_str ());
		}
		json.End_Array ();
		json.End_Object ();
	}
	json.End_Array ();
	json.Begin_Array ("problems");
	for (size_t index = 0; index < broken.size (); index ++) {
		json.String (NULL, broken[index].c_str ());
	}
	json.End_Array ();
	json.String ("note", "Each preset's own files only; preset_files also follows its weapons, explosions and other presets.");
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}


struct CopyStruct
{
	std::string	Source;
	std::string	Target;
	Bytes			Data;
	bool			Replaces;
	bool			Same;
	std::string	InGame;
	std::string	Backup;

	CopyStruct (void) : Replaces (false), Same (false) {}
};

std::string
Backup_Folder (void)
{
	SYSTEMTIME now;
	::GetLocalTime (&now);
	char text[64];
	::sprintf (text, ".backups\\import-%04d%02d%02d-%02d%02d%02d-%03d", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
	return text;
}

bool
Check_Copy (CopyStruct &copy, FinderClass &finder, bool overwrite, std::string &error)
{
	std::string full = Join_Path (Mod_Folder (), copy.Target);
	if (Folder_Exists (full)) {
		error = copy.Target + " is a folder";
		return false;
	}
	if (File_Exists (full)) {
		Bytes old;
		copy.Same = Read_Disk (full, old) && old == copy.Data;
		copy.Replaces = !copy.Same;
		if (copy.Replaces && !overwrite) {
			error = "the mod already has " + copy.Target + ", with other contents. Nothing was copied. Use overwrite to replace it (the old file is kept in .backups)";
			return false;
		}
		return true;
	}

	if (Extension (copy.Target) == "w3d") {
		W3dInfo info;
		Read_W3d (copy.Data, info);
		if (!info.Ok) {
			error = File_Part (copy.Target) + " is not a W3D model that can be read (" + info.Error + "). Nothing was copied";
			return false;
		}
	}

	std::string name = File_Part (copy.Target);
	std::vector<std::string> others = finder.In_Mod (name);
	for (size_t index = 0; index < others.size (); index ++) {
		if (Lower (others[index]).compare (0, 12, "editorcache\\") != 0) {
			error = "the mod already has a file of that name: " + others[index] + ". The game finds files by name only, so " + copy.Target + " was not added. Nothing was copied";
			return false;
		}
	}
	std::string archive;
	std::string game_name;
	if (FinderClass::In_Game (name, archive, game_name) && Same (game_name, name)) {
		Bytes stock;
		PlaceStruct place;
		place.Status = PlaceStruct::GAME;
		place.Name = game_name;
		if (finder.Bytes_Of (place, stock) && stock == copy.Data) {
			copy.Same = true;
			copy.InGame = archive;
			return true;
		}
		if (!overwrite) {
			error = name + " is the name of one of the game's own files (" + archive + "); a mod file of that name replaces it everywhere in this mod. "
				"Nothing was copied. Rename the file, or use overwrite if that is what you want";
			return false;
		}
	}
	return true;
}

bool
Copy_All (std::vector<CopyStruct> &copies, std::string &error)
{
	std::string base = Mod_Folder ();
	std::string backup = Backup_Folder ();
	std::vector<size_t> written;
	bool ok = true;
	for (size_t index = 0; index < copies.size () && ok; index ++) {
		CopyStruct &copy = copies[index];
		if (copy.Same) {
			continue;
		}
		std::string full = Join_Path (base, copy.Target);
		ok = Make_Folders (Folder_Part (full));
		if (!ok) {
			error = "could not make the folder for " + copy.Target;
			break;
		}
		if (copy.Replaces) {
			std::string keep = Join_Path (base, backup + "\\" + copy.Target);
			ok = Make_Folders (Folder_Part (keep)) && ::CopyFile (full.c_str (), keep.c_str (), TRUE) != FALSE;
			if (!ok) {
				error = "could not keep a backup of " + copy.Target;
				break;
			}
			copy.Backup = backup + "\\" + copy.Target;
		}

		std::string cached = Join_Path (base, "EditorCache\\" + File_Part (copy.Target));
		if (File_Exists (cached)) {
			std::string keep = Join_Path (base, backup + "\\EditorCache\\" + File_Part (copy.Target));
			ok = Make_Folders (Folder_Part (keep)) && ::MoveFile (cached.c_str (), keep.c_str ()) != FALSE;
			if (!ok) {
				error = "could not move the cached copy of " + File_Part (copy.Target) + " out of the way";
				break;
			}
		}
		ok = Write_Disk (full, copy.Data, error);
		if (ok) {
			written.push_back (index);
		}
	}
	if (!ok) {
		for (size_t index = written.size (); index -- > 0; ) {
			CopyStruct &copy = copies[written[index]];
			std::string full = Join_Path (base, copy.Target);
			if (copy.Backup.empty ()) {
				::DeleteFile (full.c_str ());
			} else {
				::CopyFile (Join_Path (base, copy.Backup).c_str (), full.c_str (), FALSE);
			}
		}
		error += "; the files copied before that were taken out again";
	}
	return ok;
}

void
Show_New_Files (const std::vector<CopyStruct> &copies, int &rebuilt, bool &restart_needed)
{
	rebuilt = 0;
	restart_needed = false;
	DynamicVectorClass<StringClass> &searched = EditorFileFactoryClass::Get_Search_Path ();
	std::set<std::string> known;
	for (int index = 0; index < searched.Count (); index ++) {
		known.insert (Lower (Full_Path ((const char *)searched[index])));
	}
	for (size_t index = 0; index < copies.size (); index ++) {
		std::string folder = Folder_Part (Join_Path (Mod_Folder (), copies[index].Target));
		if (Folder_Exists (folder) && known.insert (Lower (Full_Path (folder))).second) {
			EditorFileFactoryClass::Add_Search_Path (folder.c_str ());
		}
	}

	FileMgrClass::Forget_Load_Disk_State ();
	WW3DAssetManager *assets = WW3DAssetManager::Get_Instance ();
	std::set<std::string> changed;
	for (size_t index = 0; index < copies.size (); index ++) {
		if (copies[index].Same) {
			continue;
		}
		std::string name = Lower (File_Part (copies[index].Target));
		EditorTextures_Forget (name);
		changed.insert (name);
		if (assets == NULL) {
			continue;
		}
		if (Is_Texture_Name (name)) {
			std::string names[2] = { name, Texture_Partner (name) };
			changed.insert (names[1]);
			for (int each = 0; each < 2; each ++) {
				TextureClass *texture = assets->Texture_Hash ().Get (StringClass (names[each].c_str ()));
				if (texture != NULL) {
					texture->Set_Full_Path (Join_Path (Folder_Part (Join_Path (Mod_Folder (), copies[index].Target)), names[each]).c_str ());
					texture->Invalidate ();
				}
			}
		} else if (Extension (name) == "w3d") {
			W3dInfo info;
			Read_W3d (copies[index].Data, info);
			for (std::set<std::string>::iterator each = info.Defined.begin (); each != info.Defined.end (); ++ each) {
				if (info.Skeletons.count (*each) == 0 && assets->Render_Obj_Exists (each->c_str ())) {
					assets->Remove_Prototype (each->c_str ());
				}
			}
			restart_needed = restart_needed || (copies[index].Replaces && (!info.Skeletons.empty () || !info.Animations.empty ()));
		}
	}
	if (changed.empty () || ::Get_Scene_Editor () == NULL) {
		return ;
	}

	FinderClass finder;
	std::map<PresetClass *, bool> uses;
	std::vector<uint32> nodes;
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		PresetClass *preset = node->Get_Preset ();
		if (preset == NULL) {
			continue;
		}
		std::map<PresetClass *, bool>::iterator known = uses.find (preset);
		if (known == uses.end ()) {
			NeedsClass needs (finder, false);
			needs.Add_Preset (preset);
			bool found = false;
			for (size_t index = 0; index < needs.Files.size () && !found; index ++) {
				found = changed.count (Lower (File_Part (needs.Files[index].Name))) != 0;
			}
			known = uses.insert (std::make_pair (preset, found)).first;
		}
		if (known->second) {
			nodes.push_back (node->Get_ID ());
		}
	}
	for (size_t index = 0; index < nodes.size (); index ++) {
		NodeClass *node = NodeMgrClass::Find_Node (nodes[index]);
		if (node != NULL) {
			node->Reload ();
			rebuilt ++;
		}
	}
	::Refresh_Main_View ();
	return ;
}

void
Check_New_Textures (const std::vector<CopyStruct> &copies, std::vector<std::string> &warnings)
{
	int count = 0;
	for (size_t index = 0; index < copies.size (); index ++) {
		std::string warning;
		if (Is_Texture_Name (copies[index].Target) && !EditorTextures_Check (Join_Path (Mod_Folder (), copies[index].Target), warning)) {
			count ++;
			if (count <= 20) {
				warnings.push_back (warning);
			}
		}
	}
	if (count > 20) {
		char text[80];
		::sprintf (text, "%d more textures cannot be used", count - 20);
		warnings.push_back (text);
	}
	return ;
}


void
Still_Missing_Json (JsonWriterClass &json, const std::vector<CopyStruct> &copies)
{
	FinderClass finder;
	std::set<std::string> seen;
	json.Begin_Array ("still_missing");
	std::vector<std::string> waiting;
	for (size_t index = 0; index < copies.size (); index ++) {
		if (Extension (copies[index].Target) == "w3d") {
			waiting.push_back (copies[index].Target);
		}
	}
	for (size_t index = 0; index < waiting.size (); index ++) {
		const W3dInfo info = finder.Read (waiting[index], "");
		std::string here = finder.Find (waiting[index], "").Path;
		std::vector<std::pair<const char *, std::string> > needs;
		for (std::set<std::string>::const_iterator each = info.Textures.begin (); each != info.Textures.end (); ++ each) {
			needs.push_back (std::make_pair ("texture", *each));
		}
		for (std::set<std::string>::const_iterator each = info.Sounds.begin (); each != info.Sounds.end (); ++ each) {
			needs.push_back (std::make_pair ("sound", *each));
		}
		for (std::set<std::string>::const_iterator each = info.NeedSkeletons.begin (); each != info.NeedSkeletons.end (); ++ each) {
			needs.push_back (std::make_pair ("skeleton", *each + ".w3d"));
		}
		for (std::set<std::string>::const_iterator each = info.Models.begin (); each != info.Models.end (); ++ each) {
			needs.push_back (std::make_pair ("model", *each + ".w3d"));
		}
		for (size_t each = 0; each < needs.size (); each ++) {
			if (!seen.insert (needs[each].second).second) {
				continue;
			}
			PlaceStruct place = finder.Find (needs[each].second, here);
			if (place.Status == PlaceStruct::MISSING || place.Status == PlaceStruct::MISPLACED) {
				json.Begin_Object ();
				json.String ("kind", needs[each].first);
				json.String ("name", needs[each].second.c_str ());
				json.String ("status", Status_Text (place.Status));
				json.String ("needed_by", File_Part (waiting[index]).c_str ());
				json.End_Object ();
			}
		}
	}
	json.End_Array ();
	return ;
}

void
Copies_Json (JsonWriterClass &json, const std::vector<CopyStruct> &copies)
{
	json.Begin_Array ("files");
	for (size_t index = 0; index < copies.size (); index ++) {
		const CopyStruct &copy = copies[index];
		json.Begin_Object ();
		json.String ("path", copy.Target.c_str ());
		json.String ("kind", Kind_Of (copy.Target));
		json.Integer ("bytes", (int)copy.Data.size ());
		json.String ("result", !copy.InGame.empty () ? ("not copied: the game has the same file in " + copy.InGame).c_str () : copy.Same ? "already there, unchanged" : (copy.Replaces ? "replaced" : "added"));
		if (!copy.Backup.empty ()) {
			json.String ("backup", copy.Backup.c_str ());
		}
		json.End_Object ();
	}
	json.End_Array ();
	return ;
}

void
Collect_Sources (const std::string &folder, int depth, std::vector<std::string> &files, int &skipped)
{
	WIN32_FIND_DATA info = { 0 };
	HANDLE find = ::FindFirstFile ((folder + "\\*").c_str (), &info);
	if (find == INVALID_HANDLE_VALUE) {
		return ;
	}
	do {
		std::string name = info.cFileName;
		if (name[0] == '.' || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
			continue;
		}
		if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
			if (depth < 8) {
				Collect_Sources (folder + "\\" + name, depth + 1, files, skipped);
			}
		} else if (Is_Asset_Type (name) && Extension (name) != "txt") {
			files.push_back (folder + "\\" + name);
		} else {
			skipped ++;
		}
	} while (::FindNextFile (find, &info));
	::FindClose (find);
	return ;
}

bool
Import_Files (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	std::string to = IMPORT_FOLDER;
	bool to_given = false;
	bool overwrite = false;
	std::vector<std::string> sources;
	int skipped = 0;
	for (size_t index = 1; index < tokens.size (); index ++) {
		std::string low = Lower (tokens[index]);
		if (low.compare (0, 3, "to=") == 0) {
			if (!Safe_Mod_Path (tokens[index].substr (3), to, error)) {
				return false;
			}
			to_given = true;
		} else if (low == "overwrite=yes") {
			overwrite = true;
		} else if (low == "overwrite=no") {
			overwrite = false;
		} else {
			std::string path = Full_Path (tokens[index]);
			if (Folder_Exists (path)) {
				Collect_Sources (path, 0, sources, skipped);
			} else if (!File_Exists (path)) {
				error = "the file does not exist: " + tokens[index];
				return false;
			} else if (!Is_Asset_Type (path)) {
				error = "cannot import " + File_Part (path) + ": only .w3d, .tga, .dds, .wav, .mp3 and .txt files";
				return false;
			} else {
				sources.push_back (path);
			}
		}
	}
	if (sources.empty ()) {
		error = (tokens.size () < 2) ? "usage: preset-file-import [to=<folder in the mod>] [overwrite=yes] <file or folder...>" : "there are no models, textures or sounds to import there";
		return false;
	}
	if (sources.size () > 2000) {
		error = "that folder has more than 2000 files; import a smaller one";
		return false;
	}

	FinderClass finder;
	std::vector<CopyStruct> copies;
	std::map<std::string, size_t> names;
	double total = 0;
	for (size_t index = 0; index < sources.size (); index ++) {
		CopyStruct copy;
		copy.Source = sources[index];
		if (!Read_Disk (copy.Source, copy.Data)) {
			error = "could not read " + copy.Source + ". Nothing was copied";
			return false;
		}
		total += (double)copy.Data.size ();
		if (copy.Data.empty () || total > 1024.0 * 1024.0 * 1024.0) {
			error = copy.Data.empty () ? copy.Source + " is empty. Nothing was copied" : std::string ("that is more than 1 GB. Nothing was copied");
			return false;
		}
		std::string name = File_Part (copy.Source);
		std::map<std::string, size_t>::iterator twin = names.find (Lower (name));
		if (twin != names.end ()) {
			if (copies[twin->second].Data == copy.Data) {
				continue;
			}
			error = "there are two different files called " + name + " (" + copies[twin->second].Source + " and " + copy.Source + "). Nothing was copied";
			return false;
		}
		copy.Target = to + "\\" + name;

		std::vector<std::string> others = finder.In_Mod (name);
		if (!to_given && overwrite && others.size () == 1 && Lower (others[0]).compare (0, 12, "editorcache\\") != 0) {
			copy.Target = others[0];
		}
		std::string checked;
		if (!Safe_Mod_Path (copy.Target, checked, error) || !Check_Copy (copy, finder, overwrite, error)) {
			return false;
		}
		names[Lower (name)] = copies.size ();
		copies.push_back (copy);
	}
	if (Relative_To (Mod_Folder (), copies[0].Source) == copies[0].Target && copies.size () == 1) {
		error = "that file is already in the mod: " + copies[0].Target;
		return false;
	}
	if (!Copy_All (copies, error)) {
		return false;
	}

	int rebuilt = 0;
	bool restart_needed = false;
	Show_New_Files (copies, rebuilt, restart_needed);

	std::vector<std::string> warnings;
	Check_New_Textures (copies, warnings);
	JsonWriterClass json;
	json.Begin_Object ();
	Copies_Json (json, copies);
	json.Begin_Array ("models");
	for (size_t index = 0; index < copies.size (); index ++) {
		if (Extension (copies[index].Target) != "w3d") {
			continue;
		}
		W3dInfo info;
		Read_W3d (copies[index].Data, info);
		std::string name = File_Part (copies[index].Target);
		std::string base = Lower (Without_Extension (name));
		json.Begin_Object ();
		json.String ("use_as_ModelName", copies[index].Target.c_str ());
		json.Integer ("meshes", (int)info.Meshes.size ());
		json.Integer ("animations", (int)info.Animations.size ());
		json.End_Object ();
		if (!info.Ok) {
			warnings.push_back (name + " could not be read as a model: " + info.Error);
		} else if (info.Meshes.empty () && !info.Animations.empty ()) {
		} else if (info.Defined.count (base) == 0) {
			std::string inside = info.Defined.empty () ? "nothing" : info.Defined.begin ()->substr (0, info.Defined.begin ()->find ('.'));
			warnings.push_back (name + " will not show: the model inside is called " + inside + ", and it must have the same name as the file. Rename the file to " + inside + ".w3d (or rename the model with mesh_open and mesh_edit)");
		}
		if (base.size () > 15) {
			warnings.push_back (name + ": model names can be 15 characters at most");
		}
	}
	json.End_Array ();
	Still_Missing_Json (json, copies);
	json.Integer ("objects_rebuilt", rebuilt);
	json.Bool ("restart_needed", restart_needed);
	if (restart_needed) {
		warnings.push_back ("a replaced skeleton or animation that was already loaded shows only after the editor is started again");
	}
	if (skipped > 0) {
		json.Integer ("other_files_left_out", skipped);
	}
	if (to_given && Lower (to + "\\").compare (0, 9, "imported\\") != 0) {
		warnings.push_back ("after a restart the editor finds files in " + to + " only through a preset that names them with their folder; the Imported folder is always searched");
	}
	json.Begin_Array ("warnings");
	for (size_t index = 0; index < warnings.size (); index ++) {
		json.String (NULL, warnings[index].c_str ());
	}
	json.End_Array ();
	json.String ("undo", "importing files is not undone by undo or preset_undo; replaced files are in .backups in the mod folder");
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}


\
class PackageDefinitionsClass : public SaveLoadSubSystemClass
{
public:
	virtual uint32			Chunk_ID (void) const	{ return PACKAGE_CHUNK; }

	std::vector<DefinitionClass *>	List;

protected:
	virtual const char *	Name (void) const			{ return "PackageDefinitionsClass"; }
	virtual bool			Contains_Data (void) const	{ return !List.empty (); }

	virtual bool			Save (ChunkSaveClass &csave)
	{
		for (size_t index = 0; index < List.size (); index ++) {
			csave.Begin_Chunk (List[index]->Get_Factory ().Chunk_ID ());
			List[index]->Get_Factory ().Save (csave, List[index]);
			csave.End_Chunk ();
		}
		return true;
	}

	virtual bool			Load (ChunkLoadClass &cload)
	{
		while (cload.Open_Chunk ()) {
			PersistFactoryClass *factory = SaveLoadSystemClass::Find_Persist_Factory (cload.Cur_Chunk_ID ());
			DefinitionClass *definition = (factory != NULL) ? dynamic_cast<DefinitionClass *> (factory->Load (cload)) : NULL;
			if (definition != NULL) {
				List.push_back (definition);
			}
			cload.Close_Chunk ();
		}
		return true;
	}
};

PackageDefinitionsClass	PackageDefinitions;

uint32
Read_U32 (const Bytes &data, size_t offset)
{
	uint32 value = 0;
	if (offset + 4 <= data.size ()) {
		::memcpy (&value, &data[offset], 4);
	}
	return value;
}

bool
Check_Presets_File (const Bytes &data, std::string &error)
{
	std::set<uint32> allowed;
	for (DefinitionFactoryClass *factory = DefinitionFactoryMgrClass::Get_First (); factory != NULL; factory = DefinitionFactoryMgrClass::Get_Next (factory)) {
		DefinitionClass *definition = factory->Create ();
		if (definition != NULL) {
			allowed.insert (definition->Get_Factory ().Chunk_ID ());
			delete definition;
		}
	}
	error = "presets.bin is damaged or is not a preset package file";
	if (data.size () < 8 || Read_U32 (data, 0) != PACKAGE_CHUNK || (size_t)(Read_U32 (data, 4) & 0x7FFFFFFF) != data.size () - 8) {
		return false;
	}
	for (size_t offset = 8; offset < data.size (); ) {
		if (offset + 8 > data.size ()) {
			return false;
		}
		size_t size = Read_U32 (data, offset + 4) & 0x7FFFFFFF;
		if (size > data.size () - offset - 8) {
			return false;
		}
		if (allowed.count (Read_U32 (data, offset)) == 0) {
			error = "presets.bin holds a kind of preset this editor does not know";
			return false;
		}
		offset += 8 + size;
	}
	error.erase ();
	return true;
}

std::string
To_Utf8 (const std::string &text)
{
	return AssistantNet::Ansi_To_Utf8 (text);
}

std::string
From_Utf8 (const std::string &text)
{
	return AssistantNet::Utf8_To_Ansi (text);
}

AJson
Text_Json (const std::string &ansi)
{
	return AJson::Make_String (To_Utf8 (ansi));
}

bool
Export_Package (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	if (tokens.size () < 3) {
		error = "usage: preset-package-export <new folder> <preset...> [children] [retail]";
		return false;
	}
	bool children = false;
	bool retail = false;
	std::vector<PresetClass *> roots;
	for (size_t index = 2; index < tokens.size (); index ++) {
		PresetClass *preset = EditorCommandsClass::Find_Preset (tokens[index].c_str ());
		if (preset != NULL && preset->Get_Definition () != NULL) {
			if (std::find (roots.begin (), roots.end (), preset) == roots.end ()) {
				roots.push_back (preset);
			}
		} else if (Same (tokens[index], "children")) {
			children = true;
		} else if (Same (tokens[index], "retail")) {
			retail = true;
		} else {
			error = "no preset with name or ID " + tokens[index];
			return false;
		}
	}
	if (roots.empty ()) {
		error = "name at least one preset";
		return false;
	}
	std::string folder = Full_Path (tokens[1]);
	while (!folder.empty () && folder[folder.size () - 1] == '\\') {
		folder.erase (folder.size () - 1);
	}
	if (folder.empty () || Same (folder, Mod_Folder ()) || !Relative_To (Mod_Folder (), folder).empty ()) {
		error = "choose a folder outside the mod for the package";
		return false;
	}
	if (File_Exists (folder)) {
		error = "there is a file with that name: " + folder;
		return false;
	}
	if (Folder_Exists (folder)) {
		WIN32_FIND_DATA info = { 0 };
		HANDLE find = ::FindFirstFile ((folder + "\\*").c_str (), &info);
		bool empty = true;
		if (find != INVALID_HANDLE_VALUE) {
			do {
				empty = empty && (::strcmp (info.cFileName, ".") == 0 || ::strcmp (info.cFileName, "..") == 0);
			} while (::FindNextFile (find, &info));
			::FindClose (find);
		}
		if (!empty) {
			error = "the folder already has files in it: " + folder + " (give a new folder)";
			return false;
		}
	}

	if (children) {
		for (size_t index = 0; index < roots.size (); index ++) {
			for (PresetClass *child = PresetMgrClass::Get_First (); child != NULL; child = PresetMgrClass::Get_Next (child)) {
				if (child->Get_Parent () == roots[index] && std::find (roots.begin (), roots.end (), child) == roots.end ()) {
					roots.push_back (child);
				}
			}
		}
	}
	FinderClass finder;
	NeedsClass needs (finder, true);
	for (size_t index = 0; index < roots.size (); index ++) {
		needs.Add_Preset (roots[index]);
	}

	AJson manifest = AJson::Make_Object ();
	manifest.Set ("format", AJson::Make_String (PACKAGE_FORMAT));
	manifest.Set ("version", AJson::Make_Number (1));
	AJson presets = AJson::Make_Array ();
	PackageDefinitions.List.clear ();
	std::set<DefinitionClass *> added;
	int left_out_objects = 0;
	for (size_t index = 0; index < needs.Presets.size (); index ++) {
		PresetClass *preset = needs.Presets[index];
		std::vector<DefinitionClass *> own;
		Preset_Own_Definitions (preset, own);
		for (size_t each = 0; each < own.size (); each ++) {
			if (added.insert (own[each]).second) {
				PackageDefinitions.List.push_back (own[each]);
			}
		}
		AJson entry = AJson::Make_Object ();
		entry.Set ("id", AJson::Make_Number (preset->Get_ID ()));
		entry.Set ("name", Text_Json (preset->Get_Name ()));
		entry.Set ("class_id", AJson::Make_Number (preset->Get_Class_ID ()));
		entry.Set ("asked_for", AJson::Make_Bool (std::find (roots.begin (), roots.end (), preset) != roots.end ()));
		if (preset->Get_Parent () != NULL) {
			entry.Set ("parent", Text_Json (preset->Get_Parent ()->Get_Name ()));
		}
		if (preset->Get_Comments () != NULL && preset->Get_Comments ()[0] != 0) {
			entry.Set ("comments", Text_Json (preset->Get_Comments ()));
		}
		STRING_LIST extra;
		preset->Get_Manual_Dependencies (extra);
		AJson dependencies = AJson::Make_Array ();
		for (int each = 0; each < extra.Count (); each ++) {
			dependencies.Add (Text_Json ((LPCTSTR)extra[each]));
		}
		entry.Set ("dependencies", dependencies);
		left_out_objects += preset->Get_Node_List ().Count ();
		presets.Add (entry);
	}
	manifest.Set ("presets", presets);

	AJson files = AJson::Make_Array ();
	AJson game_files = AJson::Make_Array ();
	AJson missing_files = AJson::Make_Array ();
	std::vector<std::pair<std::string, Bytes> > contents;
	std::vector<std::string> game_names;
	std::vector<std::string> missing_names;
	for (size_t index = 0; index < needs.Files.size (); index ++) {
		const FileStruct &file = needs.Files[index];
		if (file.Place.Status == PlaceStruct::MISSING) {
			missing_files.Add (Text_Json (file.Name));
			missing_names.push_back (file.Name);
			continue;
		}
		if (file.Place.Status == PlaceStruct::GAME) {
			game_files.Add (Text_Json (file.Place.Name));
			game_names.push_back (file.Place.Name);
			if (!retail) {
				continue;
			}
		}
		std::string target = file.Place.Where;
		if (file.Place.Status == PlaceStruct::GAME || Lower (target).compare (0, 12, "editorcache\\") == 0 || target.find (':') != std::string::npos) {
			target = std::string (IMPORT_FOLDER) + "\\" + file.Place.Name;
		}
		Bytes data;
		if (!finder.Bytes_Of (file.Place, data) || data.empty ()) {
			error = "could not read " + file.Place.Where + "; nothing was exported";
			PackageDefinitions.List.clear ();
			return false;
		}
		AJson entry = AJson::Make_Object ();
		entry.Set ("path", Text_Json (target));
		entry.Set ("bytes", AJson::Make_Number ((double)data.size ()));
		files.Add (entry);
		contents.push_back (std::make_pair (target, data));
	}
	manifest.Set ("files", files);
	manifest.Set ("game_files", game_files);
	manifest.Set ("missing_files", missing_files);

	AJson strings = AJson::Make_Array ();
	for (size_t index = 0; index < needs.Strings.size (); index ++) {
		TDBObjClass *object = TranslateDBClass::Find_Object ((uint32)needs.Strings[index].Id);
		if (object != NULL) {
			AJson entry = AJson::Make_Object ();
			entry.Set ("id", AJson::Make_Number (needs.Strings[index].Id));
			entry.Set ("name", Text_Json ((const char *)object->Get_ID_Desc ()));
			entry.Set ("english", Text_Json ((const char *)object->Get_English_String ()));
			TDBCategoryClass *category = TranslateDBClass::Find_Category (object->Get_Category_ID ());
			entry.Set ("category", Text_Json ((category != NULL) ? (const char *)category->Get_Name () : ""));
			entry.Set ("sound_id", AJson::Make_Number (object->Get_Sound_ID ()));
			entry.Set ("animation", Text_Json ((const char *)object->Get_Animation_Name ()));
			strings.Add (entry);
		}
	}
	manifest.Set ("strings", strings);
	AJson scripts = AJson::Make_Array ();
	for (std::set<std::string>::iterator each = needs.Scripts.begin (); each != needs.Scripts.end (); ++ each) {
		scripts.Add (Text_Json (*each));
	}
	manifest.Set ("scripts", scripts);

	if (!Make_Folders (folder)) {
		error = "could not make the folder " + folder;
		PackageDefinitions.List.clear ();
		return false;
	}
	bool ok = true;
	{
		RawFileClass file ((folder + "\\presets.bin").c_str ());
		ok = file.Open (FileClass::WRITE) != 0;
		if (ok) {
			ChunkSaveClass csave (&file);
			ok = SaveLoadSystemClass::Save (csave, PackageDefinitions);
			file.Close ();
		}
	}
	int definitions = (int)PackageDefinitions.List.size ();
	PackageDefinitions.List.clear ();
	if (!ok) {
		error = "could not write presets.bin in " + folder;
		return false;
	}
	double total = 0;
	for (size_t index = 0; index < contents.size (); index ++) {
		std::string path = folder + "\\files\\" + contents[index].first;
		if (!Make_Folders (Folder_Part (path)) || !Write_Disk (path, contents[index].second, error)) {
			error = "could not write " + path;
			return false;
		}
		total += (double)contents[index].second.size ();
	}
	std::string text = manifest.Dump ();
	if (!Write_Disk (folder + "\\package.json", Bytes (text.begin (), text.end ()), error)) {
		return false;
	}

	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("folder", folder.c_str ());
	json.Integer ("presets", (int)needs.Presets.size ());
	json.Integer ("presets_asked_for", (int)roots.size ());
	json.Integer ("definitions", definitions);
	json.Begin_Array ("preset_names");
	for (size_t index = 0; index < needs.Presets.size () && index < 100; index ++) {
		json.String (NULL, needs.Presets[index]->Get_Name ());
	}
	json.End_Array ();
	json.Integer ("files", (int)contents.size ());
	json.Number ("bytes", total);
	json.Begin_Array ("file_names");
	for (size_t index = 0; index < contents.size () && index < 200; index ++) {
		json.String (NULL, contents[index].first.c_str ());
	}
	json.End_Array ();
	json.Integer ("strings", (int)strings.Items.size ());
	json.Begin_Array (retail ? "game_files_included" : "game_files_left_out");
	for (size_t index = 0; index < game_names.size () && index < 300; index ++) {
		json.String (NULL, game_names[index].c_str ());
	}
	json.End_Array ();
	json.Begin_Array ("missing_files");
	for (size_t index = 0; index < missing_names.size (); index ++) {
		json.String (NULL, missing_names[index].c_str ());
	}
	json.End_Array ();
	json.Begin_Array ("scripts_the_other_mod_needs");
	for (std::set<std::string>::iterator each = needs.Scripts.begin (); each != needs.Scripts.end (); ++ each) {
		json.String (NULL, each->c_str ());
	}
	json.End_Array ();
	if (left_out_objects > 0) {
		json.Integer ("built_in_objects_left_out", left_out_objects);
	}
	json.String ("note", LISTING_NOTE);
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}

int
Physics_Id_Of (DefinitionClass *definition)
{
	int id = 0;
	int count = definition->Get_Parameter_Count ();
	for (int index = 0; index < count && id == 0; index ++) {
		ParameterClass *parameter = definition->Lock_Parameter (index);
		if (parameter != NULL && parameter->Get_Type () == ParameterClass::TYPE_MODELDEFINITIONID) {
			id = ((ModelDefParameterClass *)parameter)->Get_Value ();
		}
		definition->Unlock_Parameter (index);
	}
	return id;
}

void
Remap (DefinitionClass *definition, const std::map<int, int> &ids, const std::map<int, int> &strings, std::set<int> &unknown)
{
	int count = definition->Get_Parameter_Count ();
	for (int index = 0; index < count; index ++) {
		ParameterClass *parameter = definition->Lock_Parameter (index);
		int id = 0;
		if (parameter == NULL) {
		} else if (parameter->Get_Type () == ParameterClass::TYPE_DEFINITIONIDLIST) {
			DynamicVectorClass<int> &list = ((DefIDListParameterClass *)parameter)->Get_List ();
			for (int entry = 0; entry < list.Count (); entry ++) {
				std::map<int, int>::const_iterator found = ids.find (list[entry]);
				if (found != ids.end ()) {
					list[entry] = found->second;
				} else if (list[entry] != 0) {
					unknown.insert (list[entry]);
				}
			}
		} else if (parameter->Get_Type () == ParameterClass::TYPE_STRINGSDB_ID) {
			StringsDBEntryParameterClass *text = (StringsDBEntryParameterClass *)parameter;
			std::map<int, int>::const_iterator found = strings.find (text->Get_Value ());
			if (found != strings.end ()) {
				text->Set_Value (found->second);
			}
		} else if (Preset_Get_Definition_Id (parameter, id) && id != 0) {
			std::map<int, int>::const_iterator found = ids.find (id);
			if (found != ids.end ()) {
				Preset_Set_Definition_Id (parameter, found->second);
			} else if (id > 0) {
				unknown.insert (id);
			}
		}
		definition->Unlock_Parameter (index);
	}
	EditorKeptSettings_Remap (definition, ids);
	return ;
}

bool
Import_Package (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	bool overwrite = false;
	bool temporary = false;
	for (size_t index = 2; index < tokens.size (); index ++) {
		if (Same (tokens[index], "overwrite")) {
			overwrite = true;
		} else if (Same (tokens[index], "temp")) {
			temporary = true;
		} else {
			error = "unknown option " + tokens[index];
			return false;
		}
	}
	if (tokens.size () < 2) {
		error = "usage: preset-package-import <folder> [overwrite] [temp]";
		return false;
	}
	if (temporary && ::Get_Scene_Editor () == NULL) {
		error = "temporary presets belong to a level, and no level is open";
		return false;
	}
	PresetPackageClass package;
	if (!PresetPackage_Read (Full_Path (tokens[1]), package, error)) {
		return false;
	}
	const std::string &folder = package.Folder;
	const AJson &manifest = package.Manifest;
	std::vector<PackagePreset> &presets = package.Presets;
	LoadedDefinitions &loaded = package.Definitions;
	for (size_t index = 0; index < presets.size (); index ++) {
		PackagePreset &preset = presets[index];
		PresetClass *existing = PresetMgrClass::Find_Preset (preset.Name.c_str ());
		if (existing != NULL && preset.AskedFor) {
			error = "this mod already has a preset called " + preset.Name + ". Nothing was imported. Rename or delete it first";
			return false;
		}
		if (existing != NULL && existing->Get_Class_ID () != preset.ClassId) {
			error = "this mod has a preset called " + preset.Name + " of another kind. Nothing was imported. Rename it first";
			return false;
		}
		preset.Existing = existing;
		if (temporary == false && existing != NULL && existing->Get_IsTemporary ()) {
			error = "the package uses " + preset.Name + ", which this mod only has as a temporary preset. Import with temp, or make that preset permanent first";
			return false;
		}
	}

	FinderClass finder;
	std::vector<CopyStruct> copies;
	for (size_t index = 0; index < package.Files.size (); index ++) {
		CopyStruct copy;
		copy.Target = package.Files[index];
		copy.Source = folder + "\\files\\" + copy.Target;
		if (!Read_Disk (copy.Source, copy.Data) || copy.Data.empty ()) {
			error = "the package is missing files\\" + copy.Target + ". Nothing was imported";
			return false;
		}
		if (!Check_Copy (copy, finder, overwrite, error)) {
			return false;
		}
		copies.push_back (copy);
	}
	bool undo_check_out = false;
	for (size_t index = 0; index < presets.size () && !temporary; index ++) {
		if (presets[index].Existing == NULL && !PresetMgrClass::Check_Out_Database (presets[index].ClassId, &undo_check_out)) {
			error = "could not check out the preset database. Nothing was imported";
			return false;
		}
	}

	if (!Copy_All (copies, error)) {
		return false;
	}
	std::map<int, int> string_ids;
	std::vector<std::pair<TDBObjClass *, int> > new_strings;
	std::vector<std::string> new_string_names;
	std::vector<std::string> warnings;
	const AJson *list = manifest.Get ("strings");
	for (size_t index = 0; list != NULL && list->Is_Array () && index < list->Items.size (); index ++) {
		const AJson &entry = list->Items[index];
		std::string name = From_Utf8 (entry.Get_String ("name"));
		int id = (int)entry.Get_Number ("id");
		if (name.empty () || id <= 0) {
			continue;
		}
		TDBObjClass *object = TranslateDBClass::Find_Object (name.c_str ());
		if (object == NULL) {
			if (new_strings.empty () && !StringsMgrClass::Check_Out ()) {
				warnings.push_back ("the strings database could not be opened for writing, so the texts of these presets were not added");
				break;
			}
			std::string english = From_Utf8 (entry.Get_String ("english"));
			std::string category_name = From_Utf8 (entry.Get_String ("category"));
			object = new TDBObjClass;
			object->Set_ID_Desc (name.c_str ());
			object->Set_English_String (english.c_str ());
			WideStringClass wide;
			wide.Convert_From (english.c_str ());
			object->Set_String (TranslateDBClass::Get_Current_Language (), wide);
			object->Set_Animation_Name (From_Utf8 (entry.Get_String ("animation")).c_str ());
			if (!category_name.empty ()) {
				TDBCategoryClass *category = TranslateDBClass::Find_Category (category_name.c_str ());
				if (category == NULL) {
					category = TranslateDBClass::Add_Category (category_name.c_str ());
				}
				object->Set_Category_ID (category->Get_ID ());
			}
			TranslateDBClass::Add_Object (object);
			new_strings.push_back (std::make_pair (object, (int)entry.Get_Number ("sound_id")));
			new_string_names.push_back (name);
		}
		string_ids[id] = (int)object->Get_ID ();
	}

	std::map<int, int> ids;
	std::vector<DefinitionClass *> added;
	std::vector<PackagePreset *> made;
	std::vector<std::string> used;
	for (size_t index = 0; index < presets.size (); index ++) {
		PackagePreset &preset = presets[index];
		if (preset.Existing != NULL) {
			ids[(int)preset.Id] = (int)preset.Existing->Get_ID ();
			used.push_back (preset.Name);
			continue;
		}
		DefinitionClass *own[2] = { preset.Definition, PresetPackage_Physics (package, preset) };
		for (int each = 0; each < 2; each ++) {
			if (own[each] == NULL) {
				continue;
			}
			uint32 old_id = own[each]->Get_ID ();
			uint32 new_id = old_id;
			if (temporary || !Preset_Id_Is_Free (old_id) || old_id < own[each]->Get_Class_ID () || !EditorCollabClass::May_Take_Preset_ID (old_id)) {
				new_id = Preset_New_Id (own[each]->Get_Class_ID (), temporary);
			}
			own[each]->Set_ID (new_id);
			own[each]->Set_User_Data (0);
			DefinitionMgrClass::Register_Definition (own[each]);
			loaded.Keep (own[each]);
			added.push_back (own[each]);
			ids[(int)old_id] = (int)new_id;
		}
		made.push_back (&preset);
	}
	std::set<int> unknown;
	for (size_t index = 0; index < added.size (); index ++) {
		Remap (added[index], ids, string_ids, unknown);
	}
	for (size_t index = 0; index < new_strings.size (); index ++) {
		std::map<int, int>::iterator sound = ids.find (new_strings[index].second);
		new_strings[index].first->Set_Sound_ID ((sound != ids.end ()) ? sound->second : 0);
	}
	if (!new_strings.empty ()) {
		StringsMgrClass::Save_Translation_Database ();
	}

	std::vector<uint32> new_ids;
	std::vector<PackagePreset *> waiting = made;
	while (!waiting.empty ()) {
		std::vector<PackagePreset *> later;
		for (size_t index = 0; index < waiting.size (); index ++) {
			PackagePreset &preset = *waiting[index];
			bool parent_waits = false;
			for (size_t each = 0; each < waiting.size (); each ++) {
				parent_waits = parent_waits || (each != index && Same (waiting[each]->Name, preset.Parent));
			}
			if (parent_waits && PresetMgrClass::Find_Preset (preset.Parent.c_str ()) == NULL) {
				later.push_back (&preset);
				continue;
			}
			PresetClass *fresh = new PresetClass;
			fresh->Set_Definition (preset.Definition);
			fresh->Set_IsTemporary (temporary);
			fresh->Set_Name (preset.Name.c_str ());
			fresh->Set_Comments (preset.Comments.c_str ());
			fresh->Set_Manual_Dependencies (preset.Dependencies);
			PresetMgrClass::Add_Preset (fresh);
			PresetClass *parent = preset.Parent.empty () ? NULL : PresetMgrClass::Find_Preset (preset.Parent.c_str ());
			if (parent != NULL && parent->Get_Class_ID () == fresh->Get_Class_ID () && (temporary || !parent->Get_IsTemporary ())) {
				fresh->Set_Parent (parent);
				parent->Add_Child_Preset (fresh->Get_ID ());
			} else if (!preset.Parent.empty ()) {
				warnings.push_back (preset.Name + " was a child of " + preset.Parent + ", which this mod does not have; it is now at the top of its class");
			}
			new_ids.push_back (fresh->Get_ID ());
		}
		if (later.size () == waiting.size ()) {
			later[0]->Parent.erase ();
		}
		waiting.swap (later);
	}
	Preset_Made (new_ids);

	int rebuilt = 0;
	bool restart_needed = false;
	Show_New_Files (copies, rebuilt, restart_needed);
	Check_New_Textures (copies, warnings);
	for (std::set<int>::iterator each = unknown.begin (); each != unknown.end (); ++ each) {
		char number[96];
		::sprintf (number, "a preset refers to preset %d, which was not in the package", *each);
		warnings.push_back (number);
	}
	const AJson *missing = manifest.Get ("missing_files");
	for (size_t index = 0; missing != NULL && missing->Is_Array () && index < missing->Items.size (); index ++) {
		warnings.push_back (From_Utf8 (missing->Items[index].String) + " was already missing when the package was made");
	}

	JsonWriterClass json;
	json.Begin_Object ();
	json.Begin_Array ("presets_added");
	for (size_t index = 0; index < new_ids.size (); index ++) {
		PresetClass *preset = PresetMgrClass::Find_Preset (new_ids[index]);
		json.Begin_Object ();
		json.Unsigned ("id", new_ids[index]);
		json.String ("name", (preset != NULL) ? preset->Get_Name () : "?");
		json.End_Object ();
	}
	json.End_Array ();
	json.Begin_Array ("presets_this_mod_already_had");
	for (size_t index = 0; index < used.size () && index < 100; index ++) {
		json.String (NULL, used[index].c_str ());
	}
	json.End_Array ();
	Copies_Json (json, copies);
	json.Begin_Array ("strings_added");
	for (size_t index = 0; index < new_string_names.size (); index ++) {
		json.String (NULL, new_string_names[index].c_str ());
	}
	json.End_Array ();
	json.Bool ("temporary", temporary);
	json.Bool ("saved", temporary);
	json.Bool ("restart_needed", restart_needed);
	json.Begin_Array ("warnings");
	for (size_t index = 0; index < warnings.size () && index < 100; index ++) {
		json.String (NULL, warnings[index].c_str ());
	}
	json.End_Array ();
	json.String ("undo", "preset_undo takes the presets out again; the copied files and added strings stay");
	if (!temporary) {
		json.String ("note", "the presets are not on disk yet: save the presets (presets_save)");
	}
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}

}


bool
Preset_Tidy_File_Value (std::string &value, std::string &warning, std::string &error)
{
	if (value.empty ()) {
		return true;
	}
	std::replace (value.begin (), value.end (), '/', '\\');
	if (value.find (':') != std::string::npos || value.compare (0, 2, "\\\\") == 0) {
		std::string relative = Relative_To (Mod_Folder (), value);
		if (relative.empty ()) {
			error = "that file is outside the mod: " + value + ". Import it first (preset_file_import), then use the path it gives";
			return false;
		}
		value = relative;
	}
	if (value.find ("..") != std::string::npos) {
		error = "the path cannot have \"..\" in it";
		return false;
	}
	std::string name = Extension (value).empty () ? value + ".w3d" : value;
	if (!Same (value, "NULL")) {
		FinderClass finder;
		PlaceStruct place = finder.Find (name, "");
		if (place.Status == PlaceStruct::MISSING) {
			warning = "neither the mod nor the game has " + name;
		} else if (place.Status == PlaceStruct::MISPLACED) {
			warning = "the editor will not find it there; the mod has it as " + place.Where;
		}
	}
	return true;
}


bool
Preset_W3d_Summary (const std::string &file, const std::string &file_name, std::string &text, std::string &error)
{
	Bytes data;
	W3dInfo info;
	if (!Read_Disk (file, data)) {
		error = "it could not be read";
		return false;
	}
	Read_W3d (data, info);
	if (!info.Ok) {
		error = "it is not a Westwood 3D model: " + info.Error;
		return false;
	}
	std::function<std::string (const std::vector<std::string> &)> names = [] (const std::vector<std::string> &list) {
		std::string line;
		for (size_t index = 0; index < list.size () && index < 40; index ++) {
			line += (index ? ", " : "") + list[index];
		}
		return line + ((list.size () > 40) ? " ..." : "");
	};
	char count[64];
	::sprintf (count, "%u meshes", (unsigned)info.Meshes.size ());
	text = count + (info.Meshes.empty () ? std::string () : ": " + names (info.Meshes));
	text += "\ntextures: " + (info.Textures.empty () ? std::string ("none") : names (std::vector<std::string> (info.Textures.begin (), info.Textures.end ())));
	text += "\nanimations: " + (info.Animations.empty () ? std::string ("none") : names (info.Animations));
	if (!info.Models.empty ()) {
		text += "\nother models it uses: " + names (std::vector<std::string> (info.Models.begin (), info.Models.end ()));
	}
	if (!info.NeedSkeletons.empty ()) {
		text += "\nskeletons from other files: " + names (std::vector<std::string> (info.NeedSkeletons.begin (), info.NeedSkeletons.end ()));
	}
	std::string base = Lower (Without_Extension (File_Part (file_name)));
	if (!info.Meshes.empty () && info.Defined.count (base) == 0) {
		text += "\nwarning: no model inside is called " + base + ", so the game will not find it under this file name";
	}
	return true;
}


bool
EditorPresetFiles_Write (const std::string &path, const std::string &data, std::string &error)
{
	std::string base = Mod_Folder ();
	std::string full = Join_Path (base, path);
	if (!Make_Folders (Folder_Part (full))) {
		error = "could not make the folder for " + path;
		return false;
	}
	DWORD attributes = ::GetFileAttributes (full.c_str ());
	if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY)) {
		::SetFileAttributes (full.c_str (), attributes & ~FILE_ATTRIBUTE_READONLY);
	}
	if (!Write_Disk (full, Bytes (data.begin (), data.end ()), error)) {
		return false;
	}

	::DeleteFile (Join_Path (base, "EditorCache\\" + File_Part (path)).c_str ());
	return true;
}


void
EditorPresetFiles_Show (const std::vector<std::string> &paths, const std::set<std::string> &replaced, int &rebuilt, bool &restart_needed)
{
	std::vector<CopyStruct> copies (paths.size ());
	for (size_t index = 0; index < paths.size (); index ++) {
		copies[index].Target = paths[index];
		copies[index].Replaces = (replaced.count (paths[index]) != 0);
		if (Extension (paths[index]) == "w3d") {
			Read_Disk (Join_Path (Mod_Folder (), paths[index]), copies[index].Data);
		}
	}
	Show_New_Files (copies, rebuilt, restart_needed);
	return ;
}


void
EditorPresetFiles_Of (PresetClass *preset, std::vector<std::string> &paths)
{
	FinderClass finder;
	NeedsClass needs (finder, true);
	needs.Add_Preset (preset);
	for (size_t index = 0; index < needs.Files.size (); index ++) {
		const PlaceStruct &place = needs.Files[index].Place;
		if (place.Status == PlaceStruct::MOD || place.Status == PlaceStruct::MISPLACED) {
			paths.push_back (place.Where);
		}
	}
	return ;
}


static bool
Is_Lightmap_Page (const FileStruct &file)
{
	std::string name = File_Part (file.Name);
	size_t digits = 0;
	while (digits < name.size () && ::isdigit ((unsigned char)name[digits])) {
		digits ++;
	}
	return file.Kind == "texture" && digits > 0 && digits < name.size () && name[digits] == '.' && Lower (file.NeededBy).find (".w3d") != std::string::npos;
}


static bool
Lightmap_Page_Exists (FinderClass &finder, const std::string &page)
{
	std::string stem = page.substr (0, page.find_last_of ('.'));
	static const char *endings[] = { ".tga", ".dds" };
	for (int index = 0; index < 2; index ++) {
		std::string path = Lower (stem + endings[index]);
		std::string archive;
		std::string found_name;
		if (FinderClass::In_Game (path, archive, found_name)) {
			return true;
		}
		std::vector<std::string> places = finder.In_Mod (File_Part (path));
		for (size_t place = 0; place < places.size (); place ++) {
			std::string where = Lower (places[place]);
			if (where.size () >= path.size () && where.compare (where.size () - path.size (), path.size (), path) == 0) {
				return true;
			}
		}
	}
	return false;
}


void
EditorPresetFiles_Of_Level (const std::vector<PresetClass *> &placed, const std::vector<LevelScriptStruct> &scripts, LevelFilesStruct &out)
{
	FinderClass finder;
	std::map<std::string, size_t> known;
	std::map<std::string, bool> pages;
	std::set<std::string> textures;
	NeedsClass all (finder, true);
	size_t count = placed.size () + scripts.size ();
	for (int pass = 0; pass < 2; pass ++) {
		for (size_t index = 0; index < count; index ++) {
			NeedsClass own (finder, false);
			NeedsClass &needs = (pass == 0) ? own : all;
			size_t first = needs.Files.size ();
			if (index < placed.size ()) {
				needs.Add_Preset (placed[index]);
			} else {
				const LevelScriptStruct &script = scripts[index - placed.size ()];
				needs.Add_Node_Script (script.Owner, script.Name.c_str (), script.Params.c_str ());
			}
			for (size_t each = first; each < needs.Files.size (); each ++) {
				const FileStruct &file = needs.Files[each];
				if (file.Place.Status == PlaceStruct::MOD && Is_Texture_Name (file.Place.Path) && textures.insert (Lower (file.Place.Path)).second) {
					std::string warning;
					if (!EditorTextures_Check (file.Place.Path, warning)) {
						out.BadTextures.push_back (warning);
					}
				}
				if (file.Place.Status == PlaceStruct::MOD ||
					 (file.Place.Status == PlaceStruct::MISPLACED && Lower (file.Place.Where) == Lower (file.Name)))
				{
					continue;
				}
				std::string name = File_Part (file.Name);
				bool page = Is_Lightmap_Page (file);
				if (page) {
					name = file.NeededBy.substr (0, file.NeededBy.find_last_of ('.')) + "+\\" + name;
				}
				std::string key = Lower (name);
				if (page && pages.count (key) == 0) {
					pages[key] = Lightmap_Page_Exists (finder, name);
				}
				if (page && pages[key]) {
					continue;
				}
				std::map<std::string, size_t>::iterator found = known.find (key);
				if (found == known.end ()) {
					NeededFileStruct entry;
					entry.Name = name;
					entry.Kind = file.Kind;
					entry.NeededBy = file.NeededBy;
					entry.Preset = file.Preset;
					entry.Missing = page || (file.Place.Status == PlaceStruct::MISSING);
					entry.Misplaced = (file.Place.Status == PlaceStruct::MISPLACED);
					entry.Where = file.Place.Where;
					entry.FoundAs = file.Place.Name;
					entry.Direct = (pass == 0);
					found = known.insert (std::make_pair (key, out.Files.size ())).first;
					out.Files.push_back (entry);
				}
				NeededFileStruct &entry = out.Files[found->second];
				if (entry.Direct == (pass == 0) && index < placed.size ()) {
					entry.Users.push_back (placed[index]);
				}
			}
		}
	}
	for (size_t index = 0; index < all.ScriptUses.size (); index ++) {
		out.PresetScripts.push_back (all.ScriptUses[index]);
	}
	out.Broken = all.Broken;
	return ;
}


bool
EditorPresetFiles_Exists (const std::string &name)
{
	FinderClass finder;
	return finder.Find (name, "").Status != PlaceStruct::MISSING;
}


bool
EditorPresetFiles_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = true;
	std::string command = tokens.empty () ? std::string () : Lower (tokens[0]);
	if (command == "preset-files") {
		return List_Files (tokens, result, error);
	} else if (command == "preset-files-check") {
		return Check_Files (tokens, result, error);
	} else if (command == "preset-file-import") {
		return Import_Files (tokens, result, error);
	} else if (command == "preset-package-export") {
		return Export_Package (tokens, result, error);
	} else if (command == "preset-package-import") {
		return Import_Package (tokens, result, error);
	}
	handled = false;
	return false;
}


void
Preset_Remap_Definition_Ids (DefinitionClass *definition, const std::map<int, int> &ids)
{
	std::set<int> unknown;
	Remap (definition, ids, std::map<int, int> (), unknown);
	return ;
}


LoadedDefinitions::~LoadedDefinitions (void)
{
	for (size_t index = 0; index < List.size (); index ++) {
		delete List[index];
	}
}


DefinitionClass *
LoadedDefinitions::Find (uint32 id) const
{
	for (size_t index = 0; index < List.size (); index ++) {
		if (List[index]->Get_ID () == id) {
			return List[index];
		}
	}
	return NULL;
}


void
LoadedDefinitions::Keep (DefinitionClass *definition)
{
	List.erase (std::remove (List.begin (), List.end (), definition), List.end ());
	return ;
}


bool
PresetPackage_Read (const std::string &given, PresetPackageClass &package, std::string &error)
{
	std::string folder = Same (File_Part (given), "package.json") ? Folder_Part (given) : given;
	package.Folder = folder;
	Bytes text;
	AJson &manifest = package.Manifest;
	std::string why;
	if (!Read_Disk (folder + "\\package.json", text)) {
		error = "there is no preset package (package.json) in " + folder;
		return false;
	}
	if (!AJson::Parse (std::string (text.begin (), text.end ()), manifest, why) || manifest.Get_String ("format") != PACKAGE_FORMAT) {
		error = "package.json is not a preset package" + (why.empty () ? std::string () : ": " + why);
		return false;
	}
	if (manifest.Get_Number ("version") != 1) {
		error = "the package was made by a newer editor";
		return false;
	}

	const AJson *list = manifest.Get ("presets");
	std::set<std::string> package_names;
	for (size_t index = 0; list != NULL && list->Is_Array () && index < list->Items.size (); index ++) {
		const AJson &entry = list->Items[index];
		PackagePreset preset;
		preset.Id = (uint32)entry.Get_Number ("id");
		preset.ClassId = (uint32)entry.Get_Number ("class_id");
		preset.Name = From_Utf8 (entry.Get_String ("name"));
		preset.Parent = From_Utf8 (entry.Get_String ("parent"));
		preset.Comments = From_Utf8 (entry.Get_String ("comments"));
		preset.AskedFor = entry.Get_Bool ("asked_for");
		const AJson *extra = entry.Get ("dependencies");
		for (size_t each = 0; extra != NULL && extra->Is_Array () && each < extra->Items.size (); each ++) {
			preset.Dependencies.Add (CString (From_Utf8 (extra->Items[each].String).c_str ()));
		}
		if (preset.Name.empty () || !package_names.insert (Lower (preset.Name)).second) {
			error = "package.json is damaged (a preset without a name, or one listed twice)";
			return false;
		}
		package.Presets.push_back (preset);
	}
	if (package.Presets.empty ()) {
		error = "the package has no presets";
		return false;
	}

	list = manifest.Get ("files");
	for (size_t index = 0; list != NULL && list->Is_Array () && index < list->Items.size (); index ++) {
		std::string target;
		if (!Safe_Mod_Path (From_Utf8 (list->Items[index].Get_String ("path")), target, error)) {
			error += ". Nothing was imported";
			return false;
		}
		if (!Is_Asset_Type (target)) {
			error = "the package holds a file that is not a model, texture, sound or text: " + target + ". Nothing was imported";
			return false;
		}
		package.Files.push_back (target);
	}

	if (!PresetPackage_Load_Definitions (folder + "\\presets.bin", package.Definitions, error)) {
		return false;
	}
	for (size_t index = 0; index < package.Presets.size (); index ++) {
		PackagePreset &preset = package.Presets[index];
		preset.Definition = package.Definitions.Find (preset.Id);
		if (preset.Definition == NULL || preset.Definition->Get_Class_ID () != preset.ClassId || Preset_Is_Physics (preset.Definition)) {
			error = "presets.bin does not hold " + preset.Name + ". Nothing was imported";
			return false;
		}
	}
	return true;
}


bool
PresetPackage_Load_Definitions (const std::string &path, LoadedDefinitions &definitions, std::string &error)
{
	Bytes binary;
	if (!Read_Disk (path, binary)) {
		error = "presets.bin is missing from the package";
		return false;
	}
	if (!Check_Presets_File (binary, error)) {
		return false;
	}
	RawFileClass file (path.c_str ());
	if (!file.Open ()) {
		error = "could not read presets.bin";
		return false;
	}
	PackageDefinitions.List.clear ();
	ChunkLoadClass cload (&file);
	SaveLoadSystemClass::Load (cload);
	file.Close ();
	definitions.List.swap (PackageDefinitions.List);
	PackageDefinitions.List.clear ();
	return true;
}


bool
PresetPackage_Save_Definitions (const std::string &path, const std::vector<DefinitionClass *> &definitions, std::string &error)
{
	RawFileClass file (path.c_str ());
	bool ok = file.Open (FileClass::WRITE) != 0;
	if (ok) {
		PackageDefinitions.List = definitions;
		ChunkSaveClass csave (&file);
		ok = SaveLoadSystemClass::Save (csave, PackageDefinitions);
		file.Close ();
		PackageDefinitions.List.clear ();
	}
	if (!ok) {
		error = "could not write " + path;
	}
	return ok;
}


DefinitionClass *
PresetPackage_Physics (const PresetPackageClass &package, const PackagePreset &preset)
{
	int id = Physics_Id_Of (preset.Definition);
	DefinitionClass *physics = (id != 0) ? package.Definitions.Find ((uint32)id) : NULL;
	return (physics != NULL && Preset_Is_Physics (physics)) ? physics : NULL;
}


DefinitionClass *
Preset_Physics (DefinitionClass *definition)
{
	int id = Physics_Id_Of (definition);
	DefinitionClass *physics = (id != 0) ? DefinitionMgrClass::Find_Definition ((uint32)id, false) : NULL;
	return (physics != NULL && Preset_Is_Physics (physics)) ? physics : NULL;
}


void
PresetPackage_Remap (DefinitionClass *definition, const std::map<int, int> &ids, const std::map<int, int> &strings, std::set<int> &unknown)
{
	Remap (definition, ids, strings, unknown);
	return ;
}


bool
PresetPackage_Safe_Path (const std::string &given, std::string &path, std::string &error)
{
	return Safe_Mod_Path (given, path, error);
}


struct PackageFinderClass::DataStruct
{
	FinderClass	Finder;
};


PackageFinderClass::PackageFinderClass (void) : Data (new DataStruct)	{}
PackageFinderClass::~PackageFinderClass (void)									{ delete Data; }


std::vector<std::string>
PackageFinderClass::In_Mod (const std::string &name)
{
	std::vector<std::string> found = Data->Finder.In_Mod (name);
	std::vector<std::string> result;
	for (size_t index = 0; index < found.size (); index ++) {
		if (Lower (found[index]).compare (0, 12, "editorcache\\") != 0) {
			result.push_back (found[index]);
		}
	}
	return result;
}


bool
PackageFinderClass::In_Game (const std::string &name, const std::string &same_as, bool &same)
{
	std::string archive;
	std::string game_name;
	same = false;
	if (!FinderClass::In_Game (name, archive, game_name) || !Same (game_name, name)) {
		return false;
	}
	Bytes stock;
	Bytes fresh;
	PlaceStruct place;
	place.Status = PlaceStruct::GAME;
	place.Name = game_name;
	same = Data->Finder.Bytes_Of (place, stock) && Read_Disk (same_as, fresh) && stock == fresh;
	return true;
}


bool
PresetPackage_Read_Model (const std::vector<unsigned char> &data, ModelNeedsStruct &needs)
{
	W3dInfo info;
	Read_W3d (data, info);
	if (!info.Ok) {
		return false;
	}
	needs.BumpTextures = info.BumpTextures;
	needs.Files = info.TexturePaths;
	std::set<std::string> with_folder;
	std::set<std::string>::iterator name;
	for (name = info.TexturePaths.begin (); name != info.TexturePaths.end (); ++ name) {
		with_folder.insert (File_Part (*name));
	}
	for (name = info.Textures.begin (); name != info.Textures.end (); ++ name) {
		if (with_folder.count (*name) == 0) {
			needs.Files.insert (*name);
		}
	}
	needs.Files.insert (info.Sounds.begin (), info.Sounds.end ());
	for (name = info.Models.begin (); name != info.Models.end (); ++ name) {
		needs.Files.insert (*name + ".w3d");
	}
	for (name = info.NeedSkeletons.begin (); name != info.NeedSkeletons.end (); ++ name) {
		needs.Files.insert (*name + ".w3d");
	}
	return true;
}


bool
PresetPackage_Check_Model (const std::string &path, std::string &error)
{
	Bytes data;
	W3dInfo info;
	if (Extension (path) != "w3d") {
		return true;
	}
	if (Read_Disk (path, data)) {
		Read_W3d (data, info);
	}
	if (!info.Ok) {
		error = File_Part (path) + " is not a W3D model that can be read (" + info.Error + ")";
	}
	return info.Ok;
}
