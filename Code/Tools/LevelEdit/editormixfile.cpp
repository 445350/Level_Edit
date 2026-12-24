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
 *                     $Archive:: /Commando/Code/Tools/LevelEdit/editormixfile.cpp            $*
 *                                                                                             *
 *                       Author:: Patrick Smith                                                *
 *                                                                                             *
 *                     $Modtime:: 9/12/01 12:38p                                              $*
 *                                                                                             *
 *                    $Revision:: 7                                                           $*
 *                                                                                             *
 *---------------------------------------------------------------------------------------------*
 * Functions:                                                                                  *
 * - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - */

#include "stdafx.h"
#include "editormixfile.h"
#include "rawfile.h"
#include "uiscale.h"
#include "exportreport.h"
#include "utils.h"
#include "mixfile.h"
#include "mixfiledatabase.h"
#include "LevelEdit.h"
#include "RegKeys.h" 
#include	<stdlib.h>
#include <winbase.h>


/////////////////////////////////////////////////////////////////////////
//
//
//
/////////////////////////////////////////////////////////////////////////
class NewMixFileClass : public RawFileClass
{
public:
	NewMixFileClass (const char *path);
	virtual ~NewMixFileClass (void);

	virtual int		Write (void const *buffer, int size);
	bool				Is_Created (void) const			{ return File != INVALID_HANDLE_VALUE; }
	bool				Finish (void);
	bool				Replace (void);

	DWORD				Get_Error (void) const			{ return Error; }
	LPCTSTR			Get_Final_Path (void) const	{ return FinalPath; }
	int				Get_Length (void) const			{ return Length; }

private:
	void				Set_Error (DWORD error);
	void				Close_File (void);

	CString			FinalPath;
	CString			NewPath;
	HANDLE			File;
	DWORD				Error;
	int				Length;
	int				Written;
	int				DiskLimit;
	bool				OnDisk;
};


NewMixFileClass::NewMixFileClass (const char *path)
	:	FinalPath (path),
		NewPath (CString (path) + ".saving"),
		Error (ERROR_SUCCESS),
		Length (0),
		Written (0),
		DiskLimit (INT_MAX),
		OnDisk (false)
{
	//
	//
	char limit[32] = { 0 };
	if (Is_Hidden_Run () && ::GetEnvironmentVariableA ("LEVELEDIT_TEST_SAVE_FAIL", limit, sizeof (limit)) != 0) {
		DiskLimit = ::atoi (limit);
	}

	File = ::CreateFile (NewPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (File == INVALID_HANDLE_VALUE) {
		Set_Error (::GetLastError ());
	} else {
		Attach (File, WRITE);
		OnDisk = true;
	}
	return ;
}


NewMixFileClass::~NewMixFileClass (void)
{
	Close_File ();
	if (OnDisk) {
		::DeleteFile (NewPath);
	}
	return ;
}


void
NewMixFileClass::Set_Error (DWORD error)
{
	if (Error == ERROR_SUCCESS) {
		Error = (error != ERROR_SUCCESS) ? error : ERROR_WRITE_FAULT;
	}
	return ;
}


void
NewMixFileClass::Close_File (void)
{
	if (File != INVALID_HANDLE_VALUE) {
		Detach ();
		if (!::CloseHandle (File)) {
			Set_Error (::GetLastError ());
		}
		File = INVALID_HANDLE_VALUE;
	}
	return ;
}


int
NewMixFileClass::Write (void const *buffer, int size)
{
	DWORD written = 0;
	if (File == INVALID_HANDLE_VALUE) {
		return 0;
	}
	if (size > DiskLimit - Written) {
		Set_Error (ERROR_DISK_FULL);
	} else if (!::WriteFile (File, buffer, size, &written, NULL) || (int)written != size) {
		Set_Error (::GetLastError ());
	}
	Written += written;
	return written;
}


bool
NewMixFileClass::Finish (void)
{
	if (File == INVALID_HANDLE_VALUE) {
		return false;
	}
	Length = (int)::GetFileSize (File, NULL);
	if (Error == ERROR_SUCCESS && !::FlushFileBuffers (File)) {
		Set_Error (::GetLastError ());
	}
	Close_File ();
	return Error == ERROR_SUCCESS;
}


bool
NewMixFileClass::Replace (void)
{
	if (Error != ERROR_SUCCESS) {
		return false;
	}
	if (!::MoveFileEx (NewPath, FinalPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		Set_Error (::GetLastError ());
		return false;
	}
	OnDisk = false;
	return true;
}


/////////////////////////////////////////////////////////////////////////
//
//	EditorMixFileCreator
//
/////////////////////////////////////////////////////////////////////////
EditorMixFileCreator::EditorMixFileCreator()	:
	NewFile (NULL)
{
	return ;
}


EditorMixFileCreator::~EditorMixFileCreator (void)
{
	delete NewFile;
	Flush ();
	return ;
}


/////////////////////////////////////////////////////////////////////////
//
//	Add_File
//
/////////////////////////////////////////////////////////////////////////
void
EditorMixFileCreator::Add_File (const char *full_path, const char *name)
{
	StringClass lower_name = name;
	::strlwr (lower_name.Peek_Buffer ());

	//
	//	Is this file already in the system?
	//
	EditorMixFileEntry *stored_path = FilenameHash.Get (lower_name);
	if (stored_path != NULL) {
		
		//
		//	Don't store the new file unless its newer then the one already
		// in the hash
		//
		if (	::Quick_Compare_Files (stored_path->Get_Path (), full_path) > 0 ||
				(::GetFileAttributes (stored_path->Get_Path ()) == INVALID_FILE_ATTRIBUTES &&
				 ::GetFileAttributes (full_path) != INVALID_FILE_ATTRIBUTES))
		{
			
			//
			//	Remap this entry to the new path
			//
			stored_path->Set_Path (full_path);
		}

	} else {
		
		//
		//	Allocate a new entry...
		//
		stored_path = new EditorMixFileEntry;
		stored_path->Set_Name (lower_name);
		stored_path->Set_Path (full_path);

		//
		//	Now add this entry to the hash
		//
		FilenameHash.Insert (lower_name, stored_path);
	}

	return ;
}


/////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////
void
EditorMixFileCreator::Get_Entries (std::vector<EditorMixFileEntry *> &list)
{
	HashTemplateIterator<StringClass, EditorMixFileEntry *> iterator (FilenameHash);	
	for (iterator.First (); iterator.Is_Done () == false; iterator.Next ()) {
		list.push_back (iterator.Peek_Value ());
	}

	return ;
}


/////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////
bool
EditorMixFileCreator::Write_Mix_File (const char *full_path, ExportReportClass &report)
{
	std::string path = full_path;
	delete NewFile;
	NewFile = NULL;

	std::string problem = ::Export_Target_Problem (full_path);
	if (!problem.empty ()) {
		report.Fail (path + " cannot be written: " + problem);
		return false;
	}

	//
	//
	std::vector<EditorMixFileEntry *> entries;
	std::vector<EditorMixFileEntry *> list;
	Get_Entries (list);
	double total = 0;
	for (size_t index = 0; index < list.size (); index ++) {
		WIN32_FILE_ATTRIBUTE_DATA info = { 0 };
		if (!::GetFileAttributesEx (list[index]->Get_Path (), GetFileExInfoStandard, &info)) {
			continue;
		}
		if (::strlen (list[index]->Get_Name ()) > 250) {
			report.Fail (std::string ("the file name ") + list[index]->Get_Name () + " is too long for a .mix");
			return false;
		}
		entries.push_back (list[index]);
		total += (double)info.nFileSizeHigh * 4294967296.0 + info.nFileSizeLow + 300;
	}
	if (total > 2147000000.0) {
		report.Fail (path + " would be larger than 2 GB, which the game cannot read");
		return false;
	}

	NewFile = new NewMixFileClass (full_path);
	bool ok = NewFile->Is_Created ();
	if (ok) {
		MixFileCreator	mix_file (NewFile);

		//
		//
		for (size_t index = 0; index < entries.size () && ok; index ++) {
			ok = mix_file.Add_File (entries[index]->Get_Path (), entries[index]->Get_Name ());
			if (!ok && NewFile->Get_Error () == ERROR_SUCCESS) {
				report.Fail (std::string ("could not read ") + entries[index]->Get_Path () + ". It may be in use by another program");
			}
		}
		ok = mix_file.Finish () && ok;
	}
	ok = NewFile->Finish () && ok;

	if (!ok) {
		report.Fail (path + " could not be written: " + ::Export_Error_Text (NewFile->Get_Error (), full_path));
		delete NewFile;
		NewFile = NULL;
		return false;
	}

	report.Set_Written ((int)entries.size (), NewFile->Get_Length ());
	return true;
}


/////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////
bool
EditorMixFileCreator::Replace_Mix_File (ExportReportClass &report)
{
	if (NewFile == NULL) {
		return false;
	}

	//
	//
	CString path = NewFile->Get_Final_Path ();
	MixFileDatabaseClass *database = MixFileDatabaseClass::Get_Instance ();
	int archive = (database != NULL) ? database->Hold_Archive (path) : -1;

	bool ok = NewFile->Replace ();
	if (!ok) {
		std::string problem = ::Export_Target_Problem (path);
		report.Fail (std::string ((LPCTSTR)path) + " could not be replaced: " +
			(problem.empty () ? ::Export_Error_Text (NewFile->Get_Error (), path) : problem));
	} else if (archive != -1) {
		database->Reload_Archive (archive);
	}

	delete NewFile;
	NewFile = NULL;
	return ok;
}


/////////////////////////////////////////////////////////////////////////
//
//	Generate_Mix_File
//
/////////////////////////////////////////////////////////////////////////
bool
EditorMixFileCreator::Generate_Mix_File (const char *full_path, ExportReportClass &report)
{
	return Write_Mix_File (full_path, report) && Replace_Mix_File (report);
}


/////////////////////////////////////////////////////////////////////////
//
//	Flush
//
/////////////////////////////////////////////////////////////////////////
void
EditorMixFileCreator::Flush (void)
{
	//
	//	Loop over all the entries in hash table
	//
	HashTemplateIterator<StringClass, EditorMixFileEntry *> iterator (FilenameHash);	
	for (iterator.First (); iterator.Is_Done () == false; iterator.Next ()) {
		
		//
		//	Free this entry
		//
		EditorMixFileEntry *entry = iterator.Peek_Value ();
		delete entry;
	}

	FilenameHash.Remove_All ();
	return ;
}


/////////////////////////////////////////////////////////////////////////
//
//	Set_Texture_Compression
//
/////////////////////////////////////////////////////////////////////////
void EditorMixFileCreator::Set_Texture_Compression (bool onoff)
{
	// Update the registry.
	theApp.WriteProfileInt (CONFIG_KEY, TEXTURE_COMPRESSION_VALUE, onoff);
}


/////////////////////////////////////////////////////////////////////////
//
//	Are_Textures_Compressed
//
/////////////////////////////////////////////////////////////////////////
bool EditorMixFileCreator::Are_Textures_Compressed()
{
	// Read from the registry.
	return (theApp.GetProfileInt (CONFIG_KEY, TEXTURE_COMPRESSION_VALUE, 0) == 1);
}


/////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////
void
EditorMixFileCreator::Set_Pack_From_Maps (bool onoff)
{
	theApp.WriteProfileInt (CONFIG_KEY, PACK_FROM_MAPS_VALUE, onoff);
	return ;
}


/////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////
bool
EditorMixFileCreator::Is_Packing_From_Maps (void)
{
	return theApp.GetProfileInt (CONFIG_KEY, PACK_FROM_MAPS_VALUE, 1) == 1;
}
