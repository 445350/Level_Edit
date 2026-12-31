/*
**	Command & Conquer Renegade(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

/***********************************************************************************************
 ***              C O N F I D E N T I A L  ---  W E S T W O O D  S T U D I O S               ***
 ***********************************************************************************************
 *                                                                                             *
 *                 Project Name : LevelEdit                                                    *
 *                                                                                             *
 *                     $Archive:: /Commando/Code/Tools/LevelEdit/Export.cpp                   $*
 *                                                                                             *
 *                       Author:: Patrick Smith                                                *
 *                                                                                             *
 *                     $Modtime:: 6/26/02 2:13p                                               $*
 *                                                                                             *
 *                    $Revision:: 34                                                          $*
 *                                                                                             *
 *---------------------------------------------------------------------------------------------*
 * Functions:                                                                                  *
 * - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - */


#include "stdafx.h"

#include "leveledit.h"
#include "leveleditdoc.h"
#include "export.h"
#include "editorini.h"
#include "utils.h"
#include "resource.h"
#include "nodemgr.h"
#include "vector3.h"
#include "matrix3d.h"
#include "ffactory.h"
#include "filemgr.h"
#include "_assetmgr.h"
#include "editorassetmgr.h"
#include "..\..\commando\lev_file.h"
#include "chunkio.h"
#include "sceneeditor.h"
#include "filelocations.h"
#include "inisections.h"
#include "hlod.h"
#include "w3derr.h"
#include "saveload.h"
#include "physstaticsavesystem.h"
#include "physdynamicsavesystem.h"
#include "combatsaveload.h"
#include "terrainnode.h"
#include "staticphys.h"
#include "savegame.h"
#include "editorsafety.h"
#include "editorlightmap.h"
#include "regkeys.h"
#include "combat.h"
#include "assetdep.h"
#include "presetslibform.h"
#include "pathfind.h"
#include "gameobjmanager.h"
#include "gameobjobserver.h"
#include "networkobjectmgr.h"
#include "scripts.h"
#include "stringsmgr.h"
#include "assetpackagemgr.h"
#include "presetmgr.h"
#include "networkobjectmgr.h"
#include "gameobjobserver.h"
#include "scripts.h"
#include "exportfiles.h"
#include "mixfiledatabase.h"
#include "rawfile.h"


/////////////////////////////////////////////////////////
//	Local constants
/////////////////////////////////////////////////////////
const TCHAR * const STATIC_EXTENSION			= TEXT (".lsd");
const TCHAR * const DYNAMIC_EXTENSION			= TEXT (".ldd");
const TCHAR * const MIX_EXTENSION				= TEXT (".mix");

const TCHAR * const ALWAYS_ROOT_NAME			= TEXT ("always");
const TCHAR * const ALWAYS_DATA_FILENAME		= TEXT ("always.dat");
const TCHAR * const ALWAYS_DB_FILENAME			= TEXT ("always.dbs");


/////////////////////////////////////////////////////////
//
//	Export_Level
//
/////////////////////////////////////////////////////////
bool
ExporterClass::Export_Level (LPCTSTR filename)
{	
	CWaitCursor wait_cursor;
	m_AssetList.Delete_All ();
	Report.Reset (filename);

	//
	//	Get the base destination path
	//
	Path = ::Strip_Filename_From_Path (filename);

	//
	//
	CString db_filename = ::Make_Path (Path, ALWAYS_DB_FILENAME);
	if (!Can_Write (filename) || !Can_Write (db_filename)) {
		Report.Output ();
		return false;
	}

	//
	//	Prepare the level for exporting...
	//
	DynamicVectorClass<NodeClass *> node_list;
	Pre_Level_Export (node_list);

	//
	//	Strip the path and extension from the filename to give
	// us a base for use with other filenames
	//
	FilenameBase = ::Get_Filename_From_Path (filename);
	int extension_index = FilenameBase.ReverseFind ('.');
	if (extension_index != -1) {
		FilenameBase = FilenameBase.Left (extension_index);
	}

	//
	//	Setup the temporary directory
	//	
	if (Make_Temp_Directory ()) {

		//
		//	Export the level files
		//
		FILETIME started = { 0 };
		::GetSystemTimeAsFileTime (&started);
		if (!Export_Level_File ()) {
			Report.Fail ("the level data could not be written to " + std::string ((LPCTSTR)TempDirectory) + ". The disk may be full");
		} else if (Check_Level_Files (started)) {
			std::string old_lightmaps = EditorLightmap_Out_Of_Date ();
			if (!old_lightmaps.empty ()) {
				Report.Add_Note (old_lightmaps);
			}
			Export_Level_Data ();
			Export_Dependency_File ();
			::Export_Find_Files (MixFileCreator, NeededFiles, filename, TempDirectory, Report);
			if (!Report.Has_Failed ()) {
				::Export_Compress_Textures (MixFileCreator, TempDirectory, Report, !EditorMixFileCreator::Are_Textures_Compressed ());
			}

			//
			//
			EditorMixFileCreator always_db_mix_creator;
			ExportReportClass db_report;
			if (	!Report.Has_Failed () &&
					Export_Definition_Databases (false, always_db_mix_creator) &&
					MixFileCreator.Write_Mix_File (filename, Report))
			{
				if (!always_db_mix_creator.Write_Mix_File (db_filename, db_report)) {
					Report.Fail (db_report.Get_Error ());
				} else if (	MixFileCreator.Replace_Mix_File (Report) &&
								!always_db_mix_creator.Replace_Mix_File (db_report))
				{
					Report.Fail (db_report.Get_Error () + ". " + filename +
						" was replaced, so the two do not belong together until you export again");
				}
			}
		}

		//
		//	Cleanup any temp files we needed
		//
		Delete_Temp_Directory ();
	}

	//
	//	Resetore the level after exporting
	//
	Post_Level_Export (node_list);

	//
	//	Cache the directory path we just exported into
	//
	theApp.WriteProfileString (CONFIG_KEY, LAST_EXPORT_DIR_VALUE, Path);
	Report.Output ();
	return !Report.Has_Failed ();
}


/////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////
bool
ExporterClass::Can_Write (LPCTSTR path)
{
	std::string problem = ::Export_Target_Problem (path);
	if (!problem.empty ()) {
		Report.Fail (std::string (path) + " cannot be written: " + problem);
	}
	return problem.empty ();
}


/////////////////////////////////////////////////////////
//
//
//
/////////////////////////////////////////////////////////
bool
ExporterClass::Check_Level_Files (const FILETIME &started)
{
	//
	//
	ULARGE_INTEGER earliest;
	earliest.LowPart = started.dwLowDateTime;
	earliest.HighPart = started.dwHighDateTime;
	earliest.QuadPart -= 30000000;

	const TCHAR * const extensions[] = { STATIC_EXTENSION, DYNAMIC_EXTENSION };
	for (int index = 0; index < 2; index ++) {
		CString path = ::Make_Path (TempDirectory, FilenameBase + extensions[index]);
		WIN32_FILE_ATTRIBUTE_DATA info = { 0 };
		bool ok = ::GetFileAttributesEx (path, GetFileExInfoStandard, &info) && info.nFileSizeLow != 0;
		ULARGE_INTEGER written;
		written.LowPart = info.ftLastWriteTime.dwLowDateTime;
		written.HighPart = info.ftLastWriteTime.dwHighDateTime;
		if (!ok || written.QuadPart < earliest.QuadPart) {
			std::string problem = ::Export_Target_Problem (path);
			Report.Fail (std::string ((LPCTSTR)path) + " could not be written: " +
				(problem.empty () ? std::string ("the disk may be full") : problem));
			return false;
		}
	}
	return true;
}


/////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////
bool
ExporterClass::Check_Temp_File (LPCTSTR path)
{
	WIN32_FILE_ATTRIBUTE_DATA info = { 0 };
	if (!::GetFileAttributesEx (path, GetFileExInfoStandard, &info) || info.nFileSizeLow == 0) {
		Report.Fail ("the temporary file " + std::string (path) + " could not be written. The disk may be full");
		return false;
	}
	return true;
}


/////////////////////////////////////////////////////////
//
//	Make_Temp_Directory
//
/////////////////////////////////////////////////////////
bool
ExporterClass::Make_Temp_Directory (void)
{
	//
	//	Get the path of the temp directory
	//
	char temp_dir[MAX_PATH] = { 0 };
	::GetTempPath (sizeof (temp_dir), temp_dir);

	CString temp_path = ::Make_Path (temp_dir, FilenameBase);
	
	//
	//	Try to find a unique temp directory to store our data
	//
	int index = 0;	
	do {		
		TempDirectory.Format ("%s%.2d.DIR", (const char *)temp_path, index++);
	} while (GetFileAttributes (TempDirectory) != 0xFFFFFFFF);

	//
	//	Create the directory
	//
	if (!::CreateDirectory (TempDirectory, NULL)) {
		std::string reason = ::Export_Error_Text (::GetLastError (), TempDirectory);
		Report.Fail ("the temporary folder " + std::string ((LPCTSTR)TempDirectory) + " could not be made: " + reason);
		return false;
	}
	::Set_Current_Directory (TempDirectory);
	::SetCurrentDirectory (TempDirectory);
	return true;
}


/////////////////////////////////////////////////////////
//
//	Delete_Temp_Directory
//
/////////////////////////////////////////////////////////
void
ExporterClass::Delete_Temp_Directory (void)
{
	//
	//	Change the current directory so we can remove the temporary one
	//
	::Set_Current_Directory (Path);
	::SetCurrentDirectory (Path);
	
	//
	//	Remove the temporary directory
	//
	Clean_Directory (TempDirectory);
	::RemoveDirectory (TempDirectory);
	return ;
}


/////////////////////////////////////////////////////////
//
//	Export_Dependency_File
//
/////////////////////////////////////////////////////////
void
ExporterClass::Export_Dependency_File (void)
{
	//
	//	Make a file that contains a list of all the W3D files that
	// were part of this export
	//
	StringClass dep_filename	= FilenameBase + ".dep";
	StringClass dep_path			= ::Make_Path (TempDirectory, dep_filename);
	AssetDependencyManager::Save_Level_Dependencies (dep_path, m_AssetList);
	Check_Temp_File (dep_path);

	//
	//	Add this file to the mix
	//
	MixFileCreator.Add_File (dep_path, ::Get_Filename_From_Path (dep_path));
	return ;
}


/////////////////////////////////////////////////////////
//
//	Export_Level_File
//
//
/////////////////////////////////////////////////////////
class ExportedFileClass : public SafeSaveFileClass
{
public:
	ExportedFileClass (const char *filename) : SafeSaveFileClass (filename, false) {}

	virtual int		Open (int)						{ return Is_Open (); }
	virtual int		Open (char const *, int)	{ return Is_Open (); }
	virtual void	Close (void)					{ Commit (false); }
};


class ExportFileFactoryClass : public FileFactoryClass
{
public:
	ExportFileFactoryClass (void)
		:	m_OldFactory (_TheWritingFileFactory),
			m_Error (ERROR_SUCCESS)
	{
		_TheWritingFileFactory = this;
	}
	virtual ~ExportFileFactoryClass (void)				{ _TheWritingFileFactory = m_OldFactory; }

	virtual FileClass *	Get_File (char const *filename)	{ return new ExportedFileClass (filename); }
	virtual void			Return_File (FileClass *file)
	{
		DWORD error = ((ExportedFileClass *)file)->Get_Error ();
		if (m_Error == ERROR_SUCCESS) {
			m_Error = error;
		}
		delete file;
	}

	DWORD						Get_Error (void) const				{ return m_Error; }

private:
	FileFactoryClass *	m_OldFactory;
	DWORD						m_Error;
};


bool
ExporterClass::Export_Level_File (void)
{
	//
	//	Create filenames for both the static and dynamic data
	//
	CString ldd_filename = FilenameBase + DYNAMIC_EXTENSION;
	CString lsd_filename = FilenameBase + STATIC_EXTENSION;

	//
	//	Save the LSD and LDD files to a temporary directory
	//
	ExportFileFactoryClass factory;
	SaveGameManager::Set_Map_Filename (lsd_filename);
	SaveGameManager::Save_Level ();
	SaveGameManager::Save_Game (ldd_filename, NULL);

	//
	//	Now add these files to the mix file
	//
	CString lsd_path = Make_Path (TempDirectory, lsd_filename);
	CString ldd_path = Make_Path (TempDirectory, ldd_filename);	
	MixFileCreator.Add_File (lsd_path, lsd_filename);
	MixFileCreator.Add_File (ldd_path, ldd_filename);
	return (factory.Get_Error () == ERROR_SUCCESS);
}


/////////////////////////////////////////////////////////
//
//	Export_Always_Files
//
/////////////////////////////////////////////////////////
bool
ExporterClass::Export_Always_Files (LPCTSTR path)
{
	CWaitCursor wait_cursor;
	m_AssetList.Delete_All ();
	CString mix_filename = Make_Path (path, ALWAYS_DATA_FILENAME);
	Report.Reset (mix_filename);

	//
	//
	if (Can_Write (mix_filename)) {

		//
		//	Get the base destination path
		//
		Path = path;
		FilenameBase = ALWAYS_ROOT_NAME;
		
		//
		//	Setup the temporary directory
		//	
		if (!Make_Temp_Directory ()) {
			Report.Output ();
			return false;
		}

		//
		// Copy all the files used by the framework to the directory
		//
		STRING_LIST &global_list = ::Get_File_Mgr ()->Get_Global_Include_File_List ();		
		Process_Include_Files (global_list);
				
		//
		//	Get the always dependency search list
		//
		STRING_LIST search_list;
		CString always_dep_search_ini = ::Get_File_Mgr ()->Make_Full_Path (ALWAYS_DEP_INI_PATH);
		::Get_File_Mgr ()->Build_Include_List (always_dep_search_ini, search_list);
		
		//
		//	Find all the files in the search list and add them to a list
		//
		STRING_LIST file_list;
		Build_File_List (search_list, file_list);

		//
		//	Now add all the W3D files from the list to another list. *sigh*
		//
		DynamicVectorClass<StringClass> dep_list;
		for (int index = 0; index < file_list.Count (); index ++) {
			CString &filename = file_list[index];
			if (::Is_W3D_Filename (filename)) {
				dep_list.Add ((LPCTSTR)::Get_Filename_From_Path (filename));
			}
		}

		//
		//	Make a file that contains a list of all these W3D files
		//
		AssetDependencyManager::Save_Always_Dependencies (TempDirectory, dep_list);
		CString dep_file_path = Make_Path (TempDirectory, "always.dep");
		MixFileCreator.Add_File (dep_file_path, "always.dep");
		Check_Temp_File (dep_file_path);
		for (size_t name = 0; name < NeededFiles.size (); name ++) {
			Report.Add_Missing (NeededFiles[name], "in the include list");
		}
		if (!Report.Has_Failed ()) {
			::Export_Compress_Textures (MixFileCreator, TempDirectory, Report, !EditorMixFileCreator::Are_Textures_Compressed ());
		}

		//
		//	Now build the mix file...
		//
		if (!Report.Has_Failed ()) {
			MixFileCreator.Generate_Mix_File (mix_filename, Report);
		}

		//
		//	Cleanup any temp files we needed
		//
		Delete_Temp_Directory ();
	}

	Report.Output ();
	return !Report.Has_Failed ();
}


/////////////////////////////////////////////////////////
//
//
//
/////////////////////////////////////////////////////////
CString
ExporterClass::Get_Entry_Name (int file_index)
{
	CString file_path = ::Get_File_Mgr ()->Get_File_Name (file_index);
	CString entry_name = ::Get_Filename_From_Path (file_path);
	if (::Get_File_Mgr ()->Is_File_Path_Important (file_index)) {

		//
		//	Pre-pend the subdirectory name to form the entry name
		//
		entry_name = Make_Path (::Get_Subdir_From_Full_Path (file_path), entry_name);
	}
	return entry_name;
}


/////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////
static bool
Can_Take_Along (LPCTSTR path)
{
	char full[MAX_PATH * 2] = { 0 };
	char base[MAX_PATH * 2] = { 0 };
	DWORD length = ::GetFullPathName (path, sizeof (full), full, NULL);
	DWORD base_length = ::GetFullPathName (::Get_File_Mgr ()->Get_Base_Path (), sizeof (base) - 1, base, NULL);
	if (length == 0 || length >= sizeof (full) || base_length == 0 || base_length >= sizeof (base) - 1) {
		return false;
	}
	::Delimit_Path (base);
	if (::strnicmp (full, base, ::lstrlen (base)) == 0) {
		return true;
	}
	static const char * const TYPES[] = { ".w3d", ".tga", ".dds", ".wav", ".mp3" };
	const char *extension = ::strrchr (full, '.');
	for (int type = 0; extension != NULL && type < sizeof (TYPES) / sizeof (TYPES[0]); type ++) {
		if (::lstrcmpi (extension, TYPES[type]) == 0) {
			return true;
		}
	}
	return false;
}


/////////////////////////////////////////////////////////
//
//	Export_Level_Data
//
/////////////////////////////////////////////////////////
bool
ExporterClass::Export_Level_Data (void)
{
	bool retval = true;

	//
	// Loop through all the files used by this level and copy them
	// to the same directory that the level definition was saved in.
	//
	int count = ::Get_File_Mgr ()->Get_File_Count ();
	for (int file_index = 0; file_index < count; file_index ++) {

		//
		// Build the complete paths of both the original file location and the new file location
		//
		CString file_path  = ::Get_File_Mgr ()->Get_File_Name (file_index);
		CString entry_name = Get_Entry_Name (file_index);

		//
		//
		if (!Can_Take_Along (file_path)) {
			Report.Add_Note (std::string ((LPCTSTR)file_path) + " is not in the mod and not a model, picture or sound, so it was left out.");
			continue;
		}

		//
		// Add this file to the mix file with the given name
		//
		MixFileCreator.Add_File (file_path, entry_name);

		//
		//	Add this file to the level-asset list if its a W3D file
		//
		if (::Is_W3D_Filename (entry_name)) {
			m_AssetList.Add ((LPCTSTR)::Get_Filename_From_Path (entry_name));
		}
	}

	//
	//	Add the temp definition database
	//
	CString temp_db_filename  = ::Get_File_Mgr ()->Make_Full_Path (TEMP_DB_PATH);
	CString temp_db_name		  = FilenameBase + ".ddb";
	if (::GetFileAttributes (temp_db_filename) != INVALID_FILE_ATTRIBUTES) {
		MixFileCreator.Add_File (temp_db_filename, temp_db_name);
	}

	//
	// Copy all the files used by the framework to the directory
	//
	STRING_LIST &level_list = ::Get_File_Mgr ()->Get_Include_File_List ();
	Process_Include_Files (level_list);
	return retval;
}


/////////////////////////////////////////////////////////
//
//	Export_Database_Mix
//
/////////////////////////////////////////////////////////
bool
ExporterClass::Export_Database_Mix (LPCTSTR path)
{
	CWaitCursor wait_cursor;
	m_AssetList.Delete_All ();

	Path				= path;
	FilenameBase	= "always.dbs";
	CString filename = ::Make_Path (Path, ALWAYS_DB_FILENAME);
	Report.Reset (filename);

	//
	//	Setup the temporary directory
	//		
	if (Can_Write (filename) && Make_Temp_Directory ()) {

		//
		//	Export the definition databases
		//
		EditorMixFileCreator always_db_mix_creator;
		if (Export_Definition_Databases (true, always_db_mix_creator)) {
			always_db_mix_creator.Generate_Mix_File (filename, Report);
		}

		//
		//	Cleanup any temp files we needed
		//
		Delete_Temp_Directory ();
	}

	Report.Output ();
	return !Report.Has_Failed ();
}


/////////////////////////////////////////////////////////
//
//	Export_Definition_Databases
//
/////////////////////////////////////////////////////////
bool
ExporterClass::Export_Definition_Databases (bool use_temp_strings_library, EditorMixFileCreator &always_db_mix_creator)
{
	//
	//	Save the preset library to the temp directory
	//
	PresetsFormClass *presets_form = ::Get_Presets_Form ();
	if (presets_form != NULL) {
		CString path = ::Make_Path (TempDirectory, "objects.ddb");
		if (!presets_form->Save_Presets (path, 0, false, false)) {
			Report.Fail ("the presets could not be written to " + std::string ((LPCTSTR)path) + ". The disk may be full");
			return false;
		}
		always_db_mix_creator.Add_File (path, ::Get_Filename_From_Path (path));
	}
	
	//
	//	Add the strings table
	//
	if (use_temp_strings_library == false) {
		Add_Database (::Get_File_Mgr ()->Make_Full_Path (STRINGS_DB_PATH), always_db_mix_creator);
	} else {		
		//
		//	Save the strings table to the temporary directory, then
		// add it to the mix file
		//
		CString path = ::Make_Path (TempDirectory, STRINGS_DB_NAME);
		StringsMgrClass::Save_Translation_Database (path);
		if (!Check_Temp_File (path)) {
			return false;
		}
		always_db_mix_creator.Add_File (path, STRINGS_DB_NAME);
	}

	//
	//	Add the global conversation database
	//
	Add_Database (::Get_File_Mgr ()->Make_Full_Path (CONV_DB_PATH), always_db_mix_creator);
	return !Report.Has_Failed ();
}


/////////////////////////////////////////////////////////
//
//
//
/////////////////////////////////////////////////////////
void
ExporterClass::Add_Database (LPCTSTR filename, EditorMixFileCreator &mix_creator)
{
	CString name = ::Get_Filename_From_Path (filename);
	if (::GetFileAttributes (filename) != INVALID_FILE_ATTRIBUTES) {
		mix_creator.Add_File (filename, name);
		return ;
	}

	std::vector<unsigned char> data;
	MixFileDatabaseClass *database = MixFileDatabaseClass::Get_Instance ();
	if (database == NULL || !database->Read_From_Archives (name, data)) {
		Report.Add_Missing ((LPCTSTR)name, "for always.dbs");
		return ;
	}

	CString path = ::Make_Path (TempDirectory, name);
	RawFileClass file (path);
	bool ok = file.Open (FileClass::WRITE) && file.Write (&data[0], (int)data.size ()) == (int)data.size ();
	file.Close ();
	if (!ok) {
		Report.Fail ("the temporary file " + std::string ((LPCTSTR)path) + " could not be written. The disk may be full");
		return ;
	}
	mix_creator.Add_File (path, name);
	Report.Add_Note ("The mod has no " + std::string ((LPCTSTR)name) + ", so always.dbs has the game's.");
	return ;
}


/////////////////////////////////////////////////////////
//
//	Build_File_List
//
/////////////////////////////////////////////////////////
bool
ExporterClass::Build_File_List (const STRING_LIST &search_list, STRING_LIST &file_list)
{
	bool retval = true;

	//
	// Loop through all the files in our include list
	//
	for (int index = 0; index < search_list.Count (); index ++) {
		CString wildcard;
		CString why;
		if (!FileMgrClass::Is_Safe_Include (search_list[index], wildcard, why)) {
			Report.Add_Note ("The include list has " + std::string ((LPCTSTR)search_list[index]) + ", which was left out: " + (LPCTSTR)why + ".");
			continue;
		}
		CString search = ::Get_File_Mgr ()->Make_Full_Path (wildcard);
		
		//
		// Make sure we have all the assets for this always group
		//
		if (DontGetVersionsFromVSS == false) {
			::Get_File_Mgr ()->Get_Subproject (::Strip_Filename_From_Path (wildcard));
		}
		
		//
		//	Add the all the files that match the search mask to this list
		//
		int count = file_list.Count ();
		Find_Files (search, file_list);		

		//
		//
		if (file_list.Count () == count) {
			if (wildcard.FindOneOf ("*?") == -1) {
				NeededFiles.push_back ((LPCTSTR)::Get_Filename_From_Path (wildcard));
			} else {
				Report.Add_Note ("No file matches " + std::string ((LPCTSTR)wildcard) + " in the include list.");
			}
		}
	}

	return retval;
}


/////////////////////////////////////////////////////////
//
//	Find_Files
//
/////////////////////////////////////////////////////////
void
ExporterClass::Find_Files (const char *search_mask, STRING_LIST &file_list)
{
	//
	//	Get the directory where we'll be copying the files from
	//
	CString directory = ::Strip_Filename_From_Path (search_mask);
	CString mask		= ::Get_Filename_From_Path (search_mask);

	//
	// Find all files that match this wildcard
	//
	WIN32_FIND_DATA find_info = { 0 };
	BOOL keep_going = TRUE;
	for (HANDLE hfile_find = ::FindFirstFile (search_mask, &find_info);
		  (hfile_find != INVALID_HANDLE_VALUE) && keep_going;
		  keep_going = ::FindNextFile (hfile_find, &find_info))
	{			
		//
		//	Don't do this if its a directory
		//
		if (!(find_info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {

			//
			//	Add this file to the list
			//
			CString full_path = Make_Path (directory, ::Get_Filename_From_Path (find_info.cFileName));
			file_list.Add (full_path);

		}
	}

	if (hfile_find != INVALID_HANDLE_VALUE) {
		::FindClose (hfile_find);
	}

	CString full_search_mask = Make_Path (directory, "*.*");

	//
	// Now recurse into any sub-directories
	//
	keep_going = TRUE;
	for (hfile_find = ::FindFirstFile (full_search_mask, &find_info);
		  (hfile_find != INVALID_HANDLE_VALUE) && keep_going;
		  keep_going = ::FindNextFile (hfile_find, &find_info))
	{			
		//
		//	Don't do this if its a directory
		//
		if ((find_info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (find_info.cFileName[0] != '.')) {

			//
			//	Build a search mask for this sub-directory
			//
			CString full_path	= Make_Path (directory, ::Get_Filename_From_Path (find_info.cFileName));
			full_path			= Make_Path (full_path, mask);

			//
			//	Recurse into this sub-directory
			//
			Find_Files (full_path, file_list);
		}
	}

	if (hfile_find != INVALID_HANDLE_VALUE) {
		::FindClose (hfile_find);
	}


	return ;
}


/////////////////////////////////////////////////////////
//
//	Process_Include_Files
//
/////////////////////////////////////////////////////////
void
ExporterClass::Process_Include_Files (const STRING_LIST &search_list)
{
	STRING_LIST file_list;
	Build_File_List (search_list, file_list);
	Export_Include_Files (file_list);
	return ;
}


/////////////////////////////////////////////////////////
//
//	Export_Include_Files
//
/////////////////////////////////////////////////////////
bool
ExporterClass::Export_Include_Files (const STRING_LIST &file_list)
{	
	//
	//	Add all the files from the list
	//
	for (int index = 0; index < file_list.Count (); index ++) {
		const CString &full_path = file_list[index];

		//
		//
		CString name = ::Get_Filename_From_Path (full_path);
		CString folder = ::Get_Subdir_From_Full_Path (full_path);
		if (folder.GetLength () > 1 && folder[folder.GetLength () - 1] == '+') {
			name = folder + "\\" + name;
		}

		//
		// Add this file to the mix file
		//
		MixFileCreator.Add_File (full_path, name);

		//
		//	Add this file to the level-asset list if its a W3D file
		//
		if (::Is_W3D_Filename (full_path)) {
			m_AssetList.Add ((LPCTSTR)::Get_Filename_From_Path (full_path));
		}
	}

	return true;
}


////////////////////////////////////////////////////////////////////////////
//
//  Delete_File
//
////////////////////////////////////////////////////////////////////////////
bool
ExporterClass::Delete_File (LPCTSTR filename)
{
	bool retval = false;

	ASSERT (filename != NULL);
	if (filename != NULL) {

		//
		// Strip the readonly bit off if necessary
		//
		DWORD attributes = ::GetFileAttributes (filename);
		if ((attributes != 0xFFFFFFFF) &&
			 ((attributes & FILE_ATTRIBUTE_READONLY) == FILE_ATTRIBUTE_READONLY))
		{
			::SetFileAttributes (filename, attributes & (~FILE_ATTRIBUTE_READONLY));
		}

		//
		// Perform the delete operation!
		//
		if ((attributes != 0xFFFFFFFF) &&
			 ((attributes & FILE_ATTRIBUTE_DIRECTORY) == FILE_ATTRIBUTE_DIRECTORY))
		{
			retval = (::RemoveDirectory (filename) == TRUE);
		} else {
			retval = (::DeleteFile (filename) == TRUE);
		}
	}

	return retval;
}


//////////////////////////////////////////////////////////////////////////////////
//
//	Clean_Directory
//
//////////////////////////////////////////////////////////////////////////////////
bool
ExporterClass::Clean_Directory (LPCTSTR local_dir)
{
	bool retval = true;

	//
	// Build a search mask from the directory
	//
	CString search_mask = CString (local_dir) + "\\*.*";	
	
	//
	// Loop through all the files in this directory and add them	
	// to our list
	//
	DynamicVectorClass<CString> file_list;
	BOOL keep_going = TRUE;
	WIN32_FIND_DATA find_info = { 0 };
	for (HANDLE hfind = ::FindFirstFile (search_mask, &find_info);
		  (hfind != INVALID_HANDLE_VALUE) && keep_going;
		  keep_going = ::FindNextFile (hfind, &find_info))
	{
		
		//
		// If this file isn't a directory, add it to the list
		//
		if (!(find_info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
			CString filename = find_info.cFileName;
			file_list.Add (filename);
		} else if (find_info.cFileName[0] != '.') {
			
			//
			//	Recurse into this subdirectory
			//
			CString full_path = local_dir;
			::Delimit_Path (full_path);
			full_path += find_info.cFileName;
			Clean_Directory (full_path);
			
			//
			//	Add this directory to the list so it will get
			// deleted with the files...
			//
			CString filename = find_info.cFileName;
			file_list.Add (filename);
		}
	}

	//
	// Close the search handle
	//
	if (hfind != NULL) {
		::FindClose (hfind);
	}
	
	//
	//	Now loop through all the files and delete them
	//
	for (int index = 0; index < file_list.Count (); index ++) {
		CString &filename = file_list[index];
		CString full_path = ::Make_Path (local_dir, filename);
		Delete_File (full_path);
	}

	return retval;
}


//////////////////////////////////////////////////////////////////////////////////
//
//	Pre_Level_Export
//
//////////////////////////////////////////////////////////////////////////////////
void
ExporterClass::Pre_Level_Export (DynamicVectorClass<NodeClass *> &node_list)
{
	//
	//
	NetworkObjectMgrClass::Delete_Pending ();
	GameObjObserverManager::Delete_Pending ();
	ScriptManager::Destroy_Pending ();

	//
	//	Force static anim phys to be displayed
	//
	::Get_Scene_Editor ()->Display_Static_Anim_Phys (true);
	::Get_Scene_Editor ()->Display_Editor_Objects (true);

	//
	// Make sure the scenes are repartitioned
	// (gth) can't re-partition the object culling systems or
	// we'll lose hierarchical vis
	//
	::Get_Scene_Editor ()->Re_Partition_Static_Lights ();
	::Get_Scene_Editor ()->Re_Partition_Audio_System ();
	::Get_Scene_Editor ()->Set_Selection (NULL);
	::Get_Scene_Editor ()->Display_Vis_Points (false);	
	
	//
	//	Make sure the buildings are in a good state
	//
	GameObjManager::Update_Building_Collection_Spheres ();
	GameObjManager::Init_Buildings ();	

	//
	//	Let the nodes know we are about to start exporting them.
	// This way they can remove any 'editor-only' artifacts from
	// the system.
	//	
	NodeMgrClass::Build_Full_Node_List (node_list);
	for (int index = 0; index < node_list.Count (); index ++) {
		node_list[index]->Pre_Export ();
	}	

	//
	//	Force the pathfind system to use any available waypath data
	// in its evaluation
	//
	PathfindClass::Get_Instance ()->Generate_Waypath_Sectors_And_Portals ();
	return ;
}


//////////////////////////////////////////////////////////////////////////////////
//
//	Post_Level_Export
//
//////////////////////////////////////////////////////////////////////////////////
void
ExporterClass::Post_Level_Export (DynamicVectorClass<NodeClass *> &node_list)
{
	//
	//	Let the nodes know we're done exporting
	//
	for (int index = 0; index < node_list.Count (); index ++) {
		NodeClass *node = node_list[index];
		node->Post_Export ();
	}

	return ;
}


/////////////////////////////////////////////////////////
//
//	Export_Package
//
/////////////////////////////////////////////////////////
bool
ExporterClass::Export_Package (LPCTSTR full_path)
{	
	CWaitCursor wait_cursor;
	Report.Reset (full_path);
	if (!Can_Write (full_path)) {
		Report.Output ();
		return false;
	}

	//
	//	Save the preset changes to disk as necessary
	//
	if (PresetMgrClass::Are_Presets_Dirty ()) {
		PresetMgrClass::Check_In_Presets ();
		if (PresetMgrClass::Are_Presets_Dirty ()) {
			Report.Fail ("the preset changes could not be saved, so the package would have old presets");
			Report.Output ();
			return false;
		}
	}

	//
	//	Get the base destination path
	//
	Path = ::Strip_Filename_From_Path (full_path);	

	//
	//	Strip the path and extension from the filename to give
	// us a base for use with other filenames
	//
	FilenameBase = ::Get_Filename_From_Path (full_path);
	int extension_index = FilenameBase.ReverseFind ('.');
	if (extension_index != -1) {
		FilenameBase = FilenameBase.Left (extension_index);
	}

	//
	//	Add all the files from our asset tree to this package
	//
	PackagePath = full_path;
	Add_Files_To_Mod_Package (AssetPackageMgrClass::Get_Current_Package_Path ());

	//
	//
	int count = ::Get_File_Mgr ()->Get_File_Count ();
	for (int index = 0; index < count; index ++) {
		NeededFiles.push_back ((LPCTSTR)Get_Entry_Name (index));
	}

	//
	//	Create the mix file...
	//
	if (Make_Temp_Directory ()) {
		::Export_Find_Files (MixFileCreator, NeededFiles, full_path, TempDirectory, Report);
		if (!Report.Has_Failed ()) {
			::Export_Compress_Textures (MixFileCreator, TempDirectory, Report, !EditorMixFileCreator::Are_Textures_Compressed ());
		}
		if (!Report.Has_Failed ()) {
			MixFileCreator.Generate_Mix_File (full_path, Report);
		}
		Delete_Temp_Directory ();
	}

	//
	//	Cache the directory path we just exported into
	//
	theApp.WriteProfileString (CONFIG_KEY, LAST_EXPORT_DIR_VALUE, Path);
	Report.Output ();
	return !Report.Has_Failed ();
}


/////////////////////////////////////////////////////////
//
//
//
/////////////////////////////////////////////////////////
static bool
Is_Work_File (LPCTSTR filename)
{
	static const char * const endings[] = { ".lvl", ".bak", ".saving", ".new", ".orig", ".tmp", ".import.txt" };
	int length = ::strlen (filename);
	for (int index = 0; index < sizeof (endings) / sizeof (endings[0]); index ++) {
		int ending = ::strlen (endings[index]);
		if (length >= ending && ::_stricmp (filename + length - ending, endings[index]) == 0) {
			return true;
		}
	}
	return false;
}


/////////////////////////////////////////////////////////
//
//	Add_Files_To_Mod_Package
//
/////////////////////////////////////////////////////////
void
ExporterClass::Add_Files_To_Mod_Package (LPCTSTR full_path)
{
	//
	//	Build a search path for all the files in this directory
	//
	CString search_path = ::Make_Path (full_path, "*.*");

	//
	//	Search for all the files in this directory
	//
	WIN32_FIND_DATA find_info	= { 0 };
	BOOL keep_going				= TRUE;
	HANDLE file_find				= NULL;
	for (file_find = ::FindFirstFile (search_path, &find_info);
		 (file_find != INVALID_HANDLE_VALUE) && keep_going;
		  keep_going = ::FindNextFile (file_find, &find_info))
	{
		if (find_info.cFileName[0] != '.') {
			
			if ((find_info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == FILE_ATTRIBUTE_DIRECTORY) {
				
				//
				//	Recurse into this sub-directory
				//
				//
				CString subdir_path = ::Make_Path (full_path, find_info.cFileName);
				if (	subdir_path.CompareNoCase (::Get_File_Mgr ()->Get_Texture_Cache_Path ()) != 0 &&
						subdir_path.CompareNoCase (::Get_File_Mgr ()->Make_Full_Path ("Levels\\Shared")) != 0)
				{
					Add_Files_To_Mod_Package (subdir_path);
				}

			} else {
				
				//
				//
				CString file_path = ::Make_Path (full_path, find_info.cFileName);
				if (!Is_Work_File (find_info.cFileName) && file_path.CompareNoCase (PackagePath) != 0) {
					
					//
					//	Simply add this file to the mix
					//
					MixFileCreator.Add_File (file_path, find_info.cFileName);
				}
			}
		}
	}

	//
	//	Close the search handle
	//
	if (file_find != INVALID_HANDLE_VALUE) {			  
		::FindClose (file_find); 
	}
	
	return ;	
}


/////////////////////////////////////////////////////////
//
//	Export_Level_Only
//
/////////////////////////////////////////////////////////
bool
ExporterClass::Export_Level_Only (LPCTSTR path)
{	
	CWaitCursor wait_cursor;
	m_AssetList.Delete_All ();
	Report.Reset (path);

	//
	//
	CString target = path;
	if (target.ReverseFind ('.') > target.ReverseFind ('\\')) {
		target = target.Left (target.ReverseFind ('.'));
	}
	if (!Can_Write (target + STATIC_EXTENSION) || !Can_Write (target + DYNAMIC_EXTENSION) || !Can_Write (target + ".ddb")) {
		Report.Output ();
		return false;
	}

	//
	//	Prepare the level for exporting...
	//
	DynamicVectorClass<NodeClass *> node_list;
	Pre_Level_Export (node_list);

	//
	//	Get the base destination path
	//
	Path				= ::Strip_Filename_From_Path (path);	
	TempDirectory	= Path;
	::Set_Current_Directory (TempDirectory);
	::SetCurrentDirectory (TempDirectory);

	//
	//	Strip the path and extension from the filename to give
	// us a base for use with other filenames
	//
	FilenameBase = ::Get_Filename_From_Path (path);
	int extension_index = FilenameBase.ReverseFind ('.');
	if (extension_index != -1) {
		FilenameBase = FilenameBase.Left (extension_index);
	}	

	//
	//	Export the level in game format
	//
	FILETIME started = { 0 };
	::GetSystemTimeAsFileTime (&started);
	if (!Export_Level_File ()) {
		Report.Fail (std::string ((LPCTSTR)FilenameBase) + ".lsd and .ldd (the level for the game) could not be written to " +
			(LPCTSTR)Path + ". The disk may be full. Older ones there may not belong together until you save again");
	}

	//
	//	Add the temp definition database
	//
	if (!Report.Has_Failed () && Check_Level_Files (started)) {
		CString temp_db_source  = ::Get_File_Mgr ()->Make_Full_Path (TEMP_DB_PATH);
		CString temp_db_dest		= ::Make_Path(Path,FilenameBase + ".ddb");
		int files = 2;
		if (::GetFileAttributes (temp_db_source) != INVALID_FILE_ATTRIBUTES) {
			files = 3;
			if (!::CopyFile(temp_db_source,temp_db_dest,false)) {
				std::string reason = ::Export_Error_Text (::GetLastError (), temp_db_dest);
				Report.Fail (std::string ((LPCTSTR)temp_db_dest) + " could not be written: " + reason);
			}
		}

		double bytes = 0;
		const TCHAR * const extensions[] = { STATIC_EXTENSION, DYNAMIC_EXTENSION, ".ddb" };
		for (int index = 0; index < files; index ++) {
			WIN32_FILE_ATTRIBUTE_DATA info = { 0 };
			::GetFileAttributesEx (::Make_Path (Path, FilenameBase + extensions[index]), GetFileExInfoStandard, &info);
			bytes += info.nFileSizeLow;
		}
		Report.Set_File (::Make_Path (Path, FilenameBase + STATIC_EXTENSION));
		Report.Set_Written (files, bytes);
	}

	//
	//	Resetore the level after exporting
	//
	Post_Level_Export (node_list);

	//
	//	Cache the directory path we just exported into
	//
	theApp.WriteProfileString (CONFIG_KEY, LAST_EXPORT_DIR_VALUE, Path);
	Report.Output ();
	return !Report.Has_Failed ();
}
