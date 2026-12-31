// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editormixparts.h"
#include "editormiximport.h"
#include "ffactory.h"
#include "wwfile.h"
#include "realcrc.h"
#include "bittype.h"
#include <algorithm>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{

enum
{
	NEAR_DISTANCE			= 5,
	MIN_MODELS				= 4,
	MIN_MODELS_NEAR		= 2,
	MIN_NAME_LENGTH		= 4,
	MAX_LIST_SIZE			= 64 * 1024 * 1024
};

struct PackedFile
{
	std::string		Name;
	std::string		Path;
	uint32			Size;
};

struct Package
{
	std::string						Name;
	std::string						Version;
	std::vector<PackedFile>		Files;
};

std::string
Lower_Case (std::string text)
{
	std::transform (text.begin (), text.end (), text.begin (), ::tolower);
	return text;
}

std::string
Name_Of (const std::string &path)
{
	size_t slash = path.find_last_of ("\\/");
	return (slash == std::string::npos) ? path : path.substr (slash + 1);
}

std::string
Folder_Of (const std::string &path)
{
	size_t slash = path.find_last_of ("\\/");
	return (slash == std::string::npos) ? std::string (".") : path.substr (0, slash);
}

bool
Same_Name (const std::string &left, const std::string &right)
{
	return ::lstrcmpi (left.c_str (), right.c_str ()) == 0;
}

bool
Ends_With (const std::string &text, const char *end)
{
	size_t length = ::strlen (end);
	return text.size () >= length && Same_Name (text.substr (text.size () - length), end);
}

bool
On_Disk (const std::string &path)
{
	DWORD attributes = ::GetFileAttributes (path.c_str ());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool
Read_All (const std::string &path, std::string &data)
{
	FILE *file = ::fopen (path.c_str (), "rb");
	if (file == NULL) {
		return false;
	}
	::fseek (file, 0, SEEK_END);
	long size = ::ftell (file);
	::fseek (file, 0, SEEK_SET);
	bool ok = (size >= 0 && size <= MAX_LIST_SIZE);
	data.assign (ok ? size : 0, '\0');
	ok = ok && (data.empty () || ::fread (&data[0], 1, data.size (), file) == data.size ());
	::fclose (file);
	return ok;
}

struct BlockReader
{
	BlockReader (const std::string &data, size_t begin, size_t end) : Data (data), At (begin), End (end), Begin (0), Size (0) {}

	bool
	Next (void)
	{
		if (End - At < 8) {
			return false;
		}
		Kind = Data.substr (At, 4);
		uint32 size = 0;
		::memcpy (&size, &Data[At + 4], 4);
		size &= 0x7FFFFFFF;
		if (size > End - At - 8) {
			return false;
		}
		Begin = At + 8;
		Size = size;
		At = Begin + Size;
		return true;
	}

	const std::string &	Data;
	size_t					At;
	size_t					End;
	std::string				Kind;
	size_t					Begin;
	size_t					Size;
};

bool
Read_Text (const std::string &data, size_t &at, size_t end, std::string &text)
{
	uint16 length = 0;
	if (end - at < 2) {
		return false;
	}
	::memcpy (&length, &data[at], 2);
	at += 2;
	if (length > end - at) {
		return false;
	}
	text = data.substr (at, length);
	at += length;
	return true;
}

bool
Read_Package (const std::string &data, size_t begin, size_t end, const std::string &root, Package &package)
{
	BlockReader block (data, begin, end);
	while (block.Next ()) {
		size_t at = block.Begin;
		size_t stop = block.Begin + block.Size;
		if (block.Kind == "ATAD") {
			if (!Read_Text (data, at, stop, package.Name) || !Read_Text (data, at, stop, package.Version)) {
				return false;
			}
		} else if (block.Kind == "ELIF") {
			PackedFile file;
			uint32 crc = 0;
			if (block.Size < 10) {
				return false;
			}
			::memcpy (&crc, &data[at], 4);
			::memcpy (&file.Size, &data[at + 4], 4);
			at += 8;
			if (!Read_Text (data, at, stop, file.Name)) {
				return false;
			}

			if (	file.Name.empty () || file.Name.size () > 200 || file.Name.find_first_of ("\\/:*?\"<>|") != std::string::npos ||
					file.Name.find ('\0') != std::string::npos)
			{
				continue;
			}
			char id[16];
			::sprintf (id, "%08X.", crc);
			file.Path = root + "\\files\\" + id + file.Name;
			package.Files.push_back (file);
		}
	}
	return !package.Files.empty ();
}

void
Read_Packages (const std::string &root, std::vector<Package> &packages)
{
	std::string data;
	if (Read_All (root + "\\packages.dat", data)) {
		BlockReader block (data, 0, data.size ());
		while (block.Next ()) {
			Package package;
			if (block.Kind == "GKCP" && Read_Package (data, block.Begin, block.Begin + block.Size, root, package)) {
				packages.push_back (package);
			}
		}
	}
	return ;
}

std::string
Download_Folder_Of (const std::string &path)
{
	std::string folder = Folder_Of (path);
	std::string name = Name_Of (folder);
	std::string root = Folder_Of (folder);
	return ((Same_Name (name, "files") || Same_Name (name, "packages")) && On_Disk (root + "\\packages.dat")) ? root : std::string ();
}

std::string
Game_Download_Folder (void)
{
	char path[MAX_PATH] = { 0 };
	DWORD length = ::GetEnvironmentVariable ("APPDATA", path, sizeof (path));
	if (length == 0 || length >= sizeof (path)) {
		return "";
	}
	std::string root = std::string (path) + "\\Renegade\\Client\\ttfs";
	return On_Disk (root + "\\packages.dat") ? root : std::string ();
}

bool
Has_File (const Package &package, const char *extension)
{
	for (const PackedFile &file : package.Files) {
		if (Ends_With (file.Name, extension)) {
			return true;
		}
	}
	return false;
}

bool
Find_Loose_Map (const std::string &path, Package &best)
{
	bool is_list = Ends_With (path, ".tpi");
	if (!is_list && !Ends_With (path, ".lsd") && !Ends_With (path, ".ldd") && !Ends_With (path, ".ddb") && !Ends_With (path, ".dep")) {
		return false;
	}
	std::string root = Download_Folder_Of (path);
	if (root.empty ()) {
		return false;
	}
	std::vector<Package> packages;
	if (is_list) {
		std::string data;
		Package package;
		if (Read_All (path, data) && Read_Package (data, 0, data.size (), root, package)) {
			packages.push_back (package);
		}
	} else {
		Read_Packages (root, packages);
	}
	size_t best_missing = 0;
	bool found = false;
	for (const Package &package : packages) {
		bool in_it = is_list;
		size_t missing = 0;
		for (const PackedFile &file : package.Files) {
			in_it = in_it || Same_Name (Name_Of (file.Path), Name_Of (path));
		}
		if (!in_it || !Has_File (package, ".ldd") || !Has_File (package, ".lsd")) {
			continue;
		}
		for (const PackedFile &file : package.Files) {
			missing += On_Disk (file.Path) ? 0 : 1;
		}
		if (!found || missing <= best_missing) {
			best = package;
			best_missing = missing;
			found = true;
		}
	}
	return found;
}

}


EditorMixPartsClass::EditorMixPartsClass (const std::string &map_path)
{
	std::string map_name = Name_Of (map_path);
	std::string root = Download_Folder_Of (map_path);
	bool downloaded = !root.empty ();

	if (!downloaded) {
		std::string folder = Folder_Of (map_path);
		WIN32_FIND_DATA found;
		HANDLE search = ::FindFirstFile ((folder + "\\*.mix").c_str (), &found);
		for (BOOL more = (search != INVALID_HANDLE_VALUE); more; more = ::FindNextFile (search, &found)) {
			std::string name = found.cFileName;
			if (!Same_Name (name, map_name) && Lower_Case (name).compare (0, 6, "always") != 0) {
				Add (folder + "\\" + name, Lower_Case (name), name + ", beside the map", 0);
			}
		}
		if (search != INVALID_HANDLE_VALUE) {
			::FindClose (search);
		}
		root = Game_Download_Folder ();
	}
	if (root.empty ()) {
		return ;
	}

	std::vector<Package> packages;
	Read_Packages (root, packages);

	WIN32_FILE_ATTRIBUTE_DATA info = { 0 };
	::GetFileAttributesEx (map_path.c_str (), GetFileExInfoStandard, &info);
	std::vector<int> places;
	for (size_t index = 0; index < packages.size (); index ++) {
		for (const PackedFile &file : packages[index].Files) {
			bool same = downloaded ? Same_Name (Name_Of (file.Path), map_name) :
				(Same_Name (file.Name, map_name) && file.Size == info.nFileSizeLow);
			if (same) {
				places.push_back ((int)index);
				break;
			}
		}
	}
	for (size_t index = 0; index < packages.size (); index ++) {
		int distance = INT_MAX;
		for (int place : places) {
			distance = std::min (distance, ::abs (place - (int)index));
		}
		for (const PackedFile &file : packages[index].Files) {
			if (Ends_With (file.Name, ".mix") && !Same_Name (file.Path, map_path)) {
				Add (file.Path, Lower_Case (file.Name), packages[index].Name + " " + packages[index].Version + " of the game's downloads", distance);
			}
		}
	}
	return ;
}


void
EditorMixPartsClass::Add (const std::string &path, const std::string &name, const std::string &label, int distance)
{
	for (CandidateStruct &other : Candidates) {
		if (Same_Name (other.Path, path)) {
			other.Distance = std::min (other.Distance, distance);
			return ;
		}
	}

	if (name.compare (0, 4, "c&c_") == 0) {
		return ;
	}
	std::vector<std::string> files;
	if (!EditorMixImport_List (path, files)) {
		return ;
	}
	CandidateStruct candidate;
	for (const std::string &file : files) {
		if (Ends_With (file, ".ldd")) {
			return ;
		}
		if (Ends_With (file, ".w3d")) {
			std::string model = Lower_Case (Name_Of (file));
			model.resize (model.size () - 4);
			if (model.size () >= MIN_NAME_LENGTH) {
				candidate.Models.push_back (model);
			}
		}
	}
	if (candidate.Models.empty ()) {
		return ;
	}
	std::sort (candidate.Models.begin (), candidate.Models.end ());
	candidate.Models.erase (std::unique (candidate.Models.begin (), candidate.Models.end ()), candidate.Models.end ());
	candidate.Path = path;
	candidate.Name = name;
	candidate.Label = label;
	candidate.Distance = distance;
	candidate.Order = (int)Candidates.size ();
	Candidates.push_back (candidate);
	return ;
}


bool
EditorMixPartsClass::Is_Available (const std::string &model)
{
	if (Available.count (model) != 0) {
		return true;
	}
	if (Unavailable.count (model) != 0) {
		return false;
	}
	FileClass *file = _TheFileFactory->Get_File ((model + ".w3d").c_str ());
	bool available = (file != NULL && file->Is_Available ());

	if (available && file->File_Name () != NULL && Lower_Case (file->File_Name ()).find ("\\imported\\") != std::string::npos) {
		available = false;
	}
	if (file != NULL) {
		_TheFileFactory->Return_File (file);
	}
	(available ? Available : Unavailable).insert (model);
	return available;
}


bool
EditorMixPartsClass::Find_Next (const std::set<std::string> &needed, const std::set<std::string> &have, std::string &path, std::string &label)
{
	const CandidateStruct *best = NULL;
	int best_models = 0;
	for (const CandidateStruct &candidate : Candidates) {
		int models = 0;
		for (const std::string &model : candidate.Models) {
			if (needed.count (model) != 0 && have.count (model + ".w3d") == 0 && !Is_Available (model)) {
				models ++;
			}
		}
		if (models < ((candidate.Distance <= NEAR_DISTANCE) ? MIN_MODELS_NEAR : MIN_MODELS)) {
			continue;
		}
		if (	best == NULL || models > best_models ||
				(models == best_models && (candidate.Distance < best->Distance ||
					(candidate.Distance == best->Distance && candidate.Order > best->Order))))
		{
			best = &candidate;
			best_models = models;
		}
	}
	if (best == NULL) {
		return false;
	}
	path = best->Path;
	label = best->Label;

	std::string name = best->Name;
	Candidates.erase (std::remove_if (Candidates.begin (), Candidates.end (),
		[&name] (const CandidateStruct &candidate) { return candidate.Name == name; }), Candidates.end ());
	return true;
}


bool
EditorMixParts_Is_Loose_Map (const std::string &path)
{
	Package package;
	return Find_Loose_Map (path, package);
}


bool
EditorMixParts_Pack (const std::string &path, std::string &mix_path, std::vector<std::string> &missing, std::string &error)
{
	Package package;
	if (!Find_Loose_Map (path, package)) {
		error = "this file is not a part of a map in the game's download folder: " + path;
		return false;
	}

	struct EntryStruct
	{
		uint32			Crc;
		uint32			Offset;
		uint32			Size;
		std::string		Name;
	};
	std::vector<EntryStruct> entries;
	char folder[MAX_PATH] = { 0 };
	char name[MAX_PATH] = { 0 };
	if (::GetTempPath (sizeof (folder), folder) == 0 || ::GetTempFileName (folder, "map", 0, name) == 0) {
		error = "could not make a temporary file";
		return false;
	}
	mix_path = name;
	FILE *output = ::fopen (name, "wb");
	uint32 header[4] = { 0, 0, 0, 0 };
	bool ok = (output != NULL) && ::fwrite (header, sizeof (header), 1, output) == 1;
	std::vector<char> buffer (1024 * 1024);
	unsigned __int64 offset = sizeof (header);
	const char padding[8] = { 0 };
	for (const PackedFile &file : package.Files) {
		if (!ok) {
			break;
		}
		if (!On_Disk (file.Path)) {
			missing.push_back (file.Name);
			continue;
		}
		FILE *input = ::fopen (file.Path.c_str (), "rb");
		if (input == NULL) {
			error = "could not open " + file.Path;
			ok = false;
			break;
		}
		unsigned __int64 size = 0;
		for (size_t count = 0; ok && (count = ::fread (&buffer[0], 1, buffer.size (), input)) > 0; ) {
			ok = (::fwrite (&buffer[0], 1, count, output) == count);
			size += count;
			ok = ok && (offset + size < 0x7F000000);
		}
		ok = ok && (::ferror (input) == 0);
		::fclose (input);
		EntryStruct entry = { (uint32)CRC_Stringi (file.Name.c_str ()), (uint32)offset, (uint32)size, file.Name };
		entries.push_back (entry);
		offset += size;
		size_t extra = (size_t)((8 - offset % 8) % 8);
		ok = ok && ::fwrite (padding, 1, extra, output) == extra;
		offset += extra;
	}
	std::stable_sort (entries.begin (), entries.end (), [] (const EntryStruct &left, const EntryStruct &right) { return left.Crc < right.Crc; });
	uint32 count = (uint32)entries.size ();
	ok = ok && ::fwrite (&count, 4, 1, output) == 1;
	for (const EntryStruct &entry : entries) {
		uint32 record[3] = { entry.Crc, entry.Offset, entry.Size };
		ok = ok && ::fwrite (record, sizeof (record), 1, output) == 1;
	}
	ok = ok && ::fwrite (&count, 4, 1, output) == 1;
	for (const EntryStruct &entry : entries) {
		uint8 length = (uint8)(entry.Name.size () + 1);
		ok = ok && ::fwrite (&length, 1, 1, output) == 1 && ::fwrite (entry.Name.c_str (), 1, length, output) == length;
	}
	::memcpy (header, "MIX1", 4);
	header[1] = (uint32)offset;
	header[2] = (uint32)offset + 4 + count * 12;
	ok = ok && ::fseek (output, 0, SEEK_SET) == 0 && ::fwrite (header, sizeof (header), 1, output) == 1;
	if (output != NULL) {
		ok = (::fclose (output) == 0) && ok;
	}
	if (!ok) {
		::DeleteFile (name);
		if (error.empty ()) {
			error = "could not put the map's files together in " + mix_path;
		}
	}
	return ok;
}
