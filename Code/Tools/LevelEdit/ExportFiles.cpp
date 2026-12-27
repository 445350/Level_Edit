// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "exportfiles.h"
#include "_assetmgr.h"
#include "editorassetmgr.h"
#include "editormixfile.h"
#include "editorpresetpackage.h"
#include "exportreport.h"
#include "filemgr.h"
#include "mixfiledatabase.h"
#include "texturecompress.h"
#include "utils.h"
#include "wwparallel.h"
#include <deque>
#include <set>
#include <stdio.h>

namespace
{

typedef std::vector<unsigned char>	Bytes;

std::string
Lower (const std::string &text)
{
	std::string out = text;
	for (size_t index = 0; index < out.size (); index ++) {
		out[index] = (char)::tolower ((unsigned char)out[index]);
	}
	return out;
}

std::string
File_Part (const std::string &path)
{
	size_t slash = path.find_last_of ("\\/");
	return (slash == std::string::npos) ? path : path.substr (slash + 1);
}

std::string
Extension (const std::string &name)
{
	size_t dot = name.find_last_of (".\\/");
	return (dot == std::string::npos || name[dot] != '.') ? std::string () : Lower (name.substr (dot));
}

bool
Is_Texture (const std::string &name)
{
	std::string extension = Extension (name);
	return extension == ".tga" || extension == ".dds";
}

std::string
With_Extension (const std::string &name, const char *extension)
{
	return name.substr (0, name.find_last_of ('.')) + extension;
}

std::vector<std::string>
Names_Of (const std::string &name)
{
	std::vector<std::string> names;
	if (Is_Texture (name)) {
		names.push_back (With_Extension (name, ".dds"));
		names.push_back (With_Extension (name, ".tga"));
	} else {
		names.push_back (name);
	}
	return names;
}

bool
On_Disk (const std::string &path)
{
	DWORD attributes = ::GetFileAttributes (path.c_str ());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool
Read_File (const std::string &path, Bytes &data)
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
Write_File (const std::string &path, const Bytes &data)
{
	FILE *file = ::fopen (path.c_str (), "wb");
	if (file == NULL) {
		return false;
	}
	bool ok = data.empty () || ::fwrite (&data[0], 1, data.size (), file) == data.size ();
	return (::fclose (file) == 0) && ok;
}

std::string
Temp_Path (LPCTSTR folder, const std::string &name)
{
	static int count = 0;
	char number[32];
	::sprintf (number, "file%06d", ++ count);
	return std::string ((LPCTSTR)::Make_Path (folder, number)) + Extension (name);
}

bool
Is_Always_Archive (LPCSTR name)
{
	return ::_strnicmp (name, "always", 6) == 0;
}

int
Archive_Count (void)
{
	MixFileDatabaseClass *database = MixFileDatabaseClass::Get_Instance ();
	return (database != NULL) ? database->Get_Archive_Count () : 0;
}

bool
In_Always (const std::string &name)
{
	MixFileDatabaseClass *database = MixFileDatabaseClass::Get_Instance ();
	for (int index = 0; index < Archive_Count (); index ++) {
		if (Is_Always_Archive (database->Get_Archive_Name (index)) && database->Is_In_Archive (index, name.c_str ())) {
			return true;
		}
	}
	return false;
}


class SearchClass
{
public:
	SearchClass (EditorMixFileCreator &files, LPCTSTR export_path, LPCTSTR temp_folder, ExportReportClass &report)
		:	Files (files), ExportName (File_Part (export_path)), TempFolder (temp_folder), Report (report),
			Pack (EditorMixFileCreator::Is_Packing_From_Maps ())
	{
		return ;
	}

	void		Run (const std::vector<std::string> &also_needed);

private:
	struct NeedStruct
	{
		std::string	Name;
		std::string	NeededBy;
	};

	void		Need (const std::string &name, const std::string &needed_by);
	void		Look (const NeedStruct &need);
	void		Has (const std::string &name, const std::string &path);
	bool		Take_From_Mod (const std::string &name);
	bool		Take_From_Maps (const std::string &name, bool own_file);
	std::string	Which_Map (const std::string &name);
	bool		Is_Part_Name (const std::string &name);
	bool		Is_Missing_In_Game (const std::string &name);

	EditorMixFileCreator &		Files;
	std::string						ExportName;
	LPCTSTR							TempFolder;
	ExportReportClass &			Report;
	bool								Pack;

	std::set<std::string>		Present;
	std::set<std::string>		Asked;
	std::deque<NeedStruct>		Queue;
	PackageFinderClass			Finder;
	std::string						GamePresets;
	std::string						GameMissing;
};


void
SearchClass::Need (const std::string &name, const std::string &needed_by)
{
	if (!Extension (name).empty () && Asked.insert (Lower (name)).second) {
		NeedStruct need = { name, needed_by };
		Queue.push_back (need);
	}
	return ;
}


void
SearchClass::Has (const std::string &name, const std::string &path)
{
	Present.insert (Lower (name));
	Bytes data;
	ModelNeedsStruct needs;
	if (Extension (name) == ".w3d" && Read_File (path, data) && ::PresetPackage_Read_Model (data, needs)) {
		for (std::set<std::string>::iterator entry = needs.Files.begin (); entry != needs.Files.end (); ++ entry) {
			Need (*entry, File_Part (name));
		}
	}
	return ;
}


void
SearchClass::Run (const std::vector<std::string> &also_needed)
{
	std::vector<EditorMixFileEntry *> entries;
	Files.Get_Entries (entries);
	std::vector<std::string> absent;
	size_t index;
	for (index = 0; index < entries.size (); index ++) {
		if (On_Disk (entries[index]->Get_Path ())) {
			Has (entries[index]->Get_Name (), entries[index]->Get_Path ());
		} else {
			absent.push_back (entries[index]->Get_Name ());
		}
	}
	for (index = 0; index < absent.size (); index ++) {
		Need (absent[index], "");
	}
	for (index = 0; index < also_needed.size (); index ++) {
		Need (also_needed[index], "");
	}
	while (!Queue.empty () && !Report.Has_Failed ()) {
		NeedStruct need = Queue.front ();
		Queue.pop_front ();
		Look (need);
	}
	if (!GameMissing.empty ()) {
		Report.Add_Note ("Not in the game either, although its own presets name them: " + GameMissing + ".");
	}
	return ;
}


void
SearchClass::Look (const NeedStruct &need)
{
	std::vector<std::string> names = Names_Of (need.Name);
	size_t index;
	for (index = 0; index < names.size (); index ++) {
		if (Present.count (Lower (names[index])) != 0) {
			return ;
		}
	}
	if (	::Export_Game_Has (need.Name) || Take_From_Mod (need.Name) ||
			(Pack && Take_From_Maps (need.Name, false)))
	{
		return ;
	}

	for (index = 0; index < names.size (); index ++) {
		std::string path = (LPCTSTR)::Make_Path (::Get_File_Mgr ()->Get_Texture_Cache_Path (), names[index].c_str ());
		if (On_Disk (path)) {
			Files.Add_File (path.c_str (), names[index].c_str ());
			Has (names[index], path);
			return ;
		}
	}

	if (Pack && Take_From_Maps (need.Name, true)) {
		return ;
	}

	if (Is_Part_Name (need.Name) && need.NeededBy.empty ()) {
		return ;
	}
	if (Is_Missing_In_Game (need.Name)) {
		GameMissing += (GameMissing.empty () ? "" : ", ") + need.Name;
		return ;
	}

	std::string why = need.NeededBy.empty () ? "" : "needed by " + need.NeededBy;
	std::string map = Pack ? std::string () : Which_Map (need.Name);
	if (!map.empty ()) {
		why += (why.empty () ? "" : "; ") + ("it is in " + map + ", turn on File > Pack Files From Other Maps to include it");
	}
	Report.Add_Missing (need.Name, why);
	return ;
}


bool
SearchClass::Take_From_Mod (const std::string &name)
{
	std::vector<std::string> names = Names_Of (name);
	for (size_t index = 0; index < names.size (); index ++) {
		std::vector<std::string> found = Finder.In_Mod (File_Part (names[index]));
		for (size_t place = 0; place < found.size (); place ++) {

			std::string ending = "\\" + Lower (names[index]);
			std::string whole = "\\" + Lower (found[place]);
			if (whole.size () < ending.size () || whole.compare (whole.size () - ending.size (), ending.size (), ending) != 0) {
				continue;
			}
			std::string path = (LPCTSTR)::Get_File_Mgr ()->Make_Full_Path (found[place].c_str ());
			if (On_Disk (path)) {
				Files.Add_File (path.c_str (), names[index].c_str ());
				Has (names[index], path);
				return true;
			}
		}
	}
	return false;
}


bool
SearchClass::Take_From_Maps (const std::string &name, bool own_file)
{
	MixFileDatabaseClass *database = MixFileDatabaseClass::Get_Instance ();
	std::vector<std::string> names = Names_Of (name);
	for (size_t index = 0; index < names.size (); index ++) {
		for (int archive = 0; archive < Archive_Count (); archive ++) {
			LPCSTR archive_name = database->Get_Archive_Name (archive);
			if (	Is_Always_Archive (archive_name) || (::_stricmp (archive_name, ExportName.c_str ()) == 0) != own_file ||
					!database->Is_In_Archive (archive, names[index].c_str ()))
			{
				continue;
			}
			Bytes data;
			if (!database->Read_From_Archive (archive, names[index].c_str (), data)) {
				Report.Add_Note ("Could not read " + names[index] + " from " + archive_name + ".");
				continue;
			}
			std::string path = Temp_Path (TempFolder, names[index]);
			if (!Write_File (path, data)) {
				Report.Fail ("could not write a temporary copy of " + names[index] + " to " + path + ". The disk may be full");
				return true;
			}
			Files.Add_File (path.c_str (), names[index].c_str ());
			Report.Add_Packed (names[index], archive_name, data.size ());
			Has (names[index], path);
			return true;
		}
	}
	return false;
}


bool
SearchClass::Is_Part_Name (const std::string &name)
{
	if (Extension (name) != ".w3d" || _pThe3DAssetManager == NULL) {
		return false;
	}
	std::string part = Lower (File_Part (With_Extension (name, "")));
	if (part == "unnamed") {
		return true;
	}
	bool on_demand = _pThe3DAssetManager->Get_WW3D_Load_On_Demand ();
	_pThe3DAssetManager->Set_WW3D_Load_On_Demand (false);
	bool found = _pThe3DAssetManager->Render_Obj_Exists (part.c_str ()) ||
		_pThe3DAssetManager->WW3DAssetManager::Get_HTree (part.c_str ()) != NULL;
	_pThe3DAssetManager->Set_WW3D_Load_On_Demand (on_demand);
	return found;
}


bool
SearchClass::Is_Missing_In_Game (const std::string &name)
{
	if (GamePresets.empty ()) {
		GamePresets = " ";
		MixFileDatabaseClass *database = MixFileDatabaseClass::Get_Instance ();
		for (int archive = 0; archive < Archive_Count (); archive ++) {
			Bytes data;
			if (	::_stricmp (database->Get_Archive_Name (archive), "always.dbs") == 0 &&
					database->Read_From_Archive (archive, "objects.ddb", data) && !data.empty ())
			{
				GamePresets.append ((const char *)&data[0], data.size ());
				GamePresets = Lower (GamePresets);
			}
		}
	}
	std::string text = Lower (File_Part (name));
	for (size_t found = GamePresets.find (text); found != std::string::npos; found = GamePresets.find (text, found + 1)) {
		char before = (found > 0) ? GamePresets[found - 1] : ' ';
		if (before == '\\' || before == '/' || before < 32 || before == ' ') {
			return true;
		}
	}
	return false;
}


std::string
SearchClass::Which_Map (const std::string &name)
{
	MixFileDatabaseClass *database = MixFileDatabaseClass::Get_Instance ();
	std::vector<std::string> names = Names_Of (name);
	for (int archive = 0; archive < Archive_Count (); archive ++) {
		for (size_t index = 0; index < names.size (); index ++) {
			if (database->Is_In_Archive (archive, names[index].c_str ())) {
				return database->Get_Archive_Name (archive);
			}
		}
	}
	return std::string ();
}


struct CompressJobStruct
{
	EditorMixFileEntry *	Entry;
	std::string				Path;
	size_t					Before;
	size_t					After;
	bool						Compressed;
	bool						Written;
	std::string				Reason;

	void		Run (void)
	{
		Bytes tga;
		Bytes dds;
		if (!Read_File (Entry->Get_Path (), tga)) {
			Reason = "it could not be read";
			return ;
		}
		Compressed = ::Compress_Texture (tga, dds, Reason);
		Written = Compressed && Write_File (Path, dds);
		Before = tga.size ();
		After = dds.size ();
		return ;
	}
};

}


bool
Export_Game_Has (const std::string &name)
{
	std::vector<std::string> names = Names_Of (name);
	for (size_t index = 0; index < names.size (); index ++) {
		if (In_Always (names[index])) {
			return true;
		}
	}
	return false;
}


void
Export_Find_Files
(
	EditorMixFileCreator &				files,
	const std::vector<std::string> &	also_needed,
	LPCTSTR									export_path,
	LPCTSTR									temp_folder,
	ExportReportClass &					report
)
{
	SearchClass search (files, export_path, temp_folder, report);
	search.Run (also_needed);
	return ;
}


static bool
Is_Lightmap_Page (const std::string &file)
{
	size_t plus = file.find_last_of ('+');
	return plus != std::string::npos && file.size () > plus + 5 && file.find_first_not_of ("0123456789", plus + 1) == file.size () - 4;
}


void
Export_Compress_Textures (EditorMixFileCreator &files, LPCTSTR temp_folder, ExportReportClass &report, bool lightmaps_only)
{
	std::vector<EditorMixFileEntry *> entries;
	files.Get_Entries (entries);

	std::set<std::string> present;
	std::set<std::string> bump_maps;
	size_t index;
	for (index = 0; index < entries.size (); index ++) {
		std::string name = Lower (entries[index]->Get_Name ());
		if (!On_Disk (entries[index]->Get_Path ())) {
			continue;
		}
		present.insert (name);
		Bytes data;
		ModelNeedsStruct needs;
		if (	Extension (name) == ".w3d" && Read_File (entries[index]->Get_Path (), data) &&
				::PresetPackage_Read_Model (data, needs))
		{
			bump_maps.insert (needs.BumpTextures.begin (), needs.BumpTextures.end ());
		}
	}

	std::vector<CompressJobStruct> jobs;
	for (index = 0; index < entries.size (); index ++) {
		std::string name = Lower (entries[index]->Get_Name ());
		std::string file = File_Part (name);
		if (present.count (name) == 0 || Extension (name) != ".tga" || (lightmaps_only && !Is_Lightmap_Page (file))) {
			continue;
		}

		std::string dds_name = With_Extension (name, ".dds");
		if (	file.compare (0, 5, "bump_") == 0 || file.compare (0, 4, "font") == 0 ||
				bump_maps.count (file) != 0 || bump_maps.count (With_Extension (file, ".dds")) != 0 ||
				present.count (dds_name) != 0 || (In_Always (name) && !In_Always (dds_name)))
		{
			continue;
		}
		CompressJobStruct job = { entries[index], Temp_Path (temp_folder, dds_name), 0, 0, false, false, "" };
		jobs.push_back (job);
	}

	WWParallel::For (0, (int)jobs.size (), [&jobs] (int number, int) { jobs[number].Run (); });

	int count = 0;
	double before = 0;
	double after = 0;
	for (index = 0; index < jobs.size (); index ++) {
		CompressJobStruct &job = jobs[index];
		std::string name = job.Entry->Get_Name ();
		if (!job.Compressed) {
			report.Add_Note (name + " was not compressed: " + job.Reason + ".");
			continue;
		}
		if (!job.Written) {
			report.Fail ("could not write the compressed copy of " + name + ". The disk may be full");
			return ;
		}
		job.Entry->Set_Path (job.Path.c_str ());
		job.Entry->Set_Name (With_Extension (name, ".dds").c_str ());
		count ++;
		before += (double)job.Before;
		after += (double)job.After;
	}
	if (count > 0) {
		char text[128];
		::sprintf (text, "Compressed %d %s, from %.0f KB to %.0f KB.", count, (count == 1) ? "texture" : "textures",
			before / 1024.0, after / 1024.0);
		report.Add_Note (text);
	}
	return ;
}
