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
 *                     $Archive:: /Commando/Code/Tools/LevelEdit/ScriptMgr.cpp                $*
 *                                                                                             *
 *                       Author:: Patrick Smith                                                *
 *                                                                                             *
 *                     $Modtime:: 4/27/00 8:53a                                               $*
 *                                                                                             *
 *                    $Revision:: 5                                                           $*
 *                                                                                             *
 *---------------------------------------------------------------------------------------------*
 * Functions:                                                                                  *
 * - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - */


#include "stdafx.h"
#include "scriptmgr.h"
#include "..\..\scripts\ScriptEvents.H"
#include "EditScript.h"
#include "Utils.h"
#include "FileMgr.h"
#include "FileLocations.h"
#include "LevelEdit.h"
#include "assetpackagemgr.h"
#include "..\..\combat\scripts.h"
#include <string>
#include <vector>
#include <unordered_map>


//////////////////////////////////////////////////////////////////////////
//	Static member initialization
//////////////////////////////////////////////////////////////////////////
SCRIPT_LIST ScriptMgrClass::_ScriptList;

static std::unordered_map<std::string, EditScriptClass *>	_ScriptsByName;

extern CString Get_Game_Folder (void);

static CString				_Report;
static bool					_WindowReady = false;

static void
Say (LPCTSTR message)
{
	if (_WindowReady) {
		::Output_Message (message);
	} else {
		_Report += message;
	}
	return ;
}

static std::string
Script_Key (LPCTSTR name)
{
	std::string key = (name != NULL) ? name : "";
	for (size_t index = 0; index < key.size (); index ++) {
		key[index] = (char)::tolower ((unsigned char)key[index]);
	}
	return key;
}

static bool
File_There (const CString &path)
{
	return ::GetFileAttributes (path) != INVALID_FILE_ATTRIBUTES;
}


//////////////////////////////////////////////////////////////////////////
//
//	~ScriptMgrClass
//
//////////////////////////////////////////////////////////////////////////
ScriptMgrClass::~ScriptMgrClass (void)
{
	Shutdown ();
	return ;
}


//////////////////////////////////////////////////////////////////////////
//
//
//
//////////////////////////////////////////////////////////////////////////
extern bool Is_Hidden_Run (void);
extern bool Is_ProcMap_Batch_Mode (void);

static const char *	TRUST_SECTION = "Trusted Mods";
static CString			_AnsweredMod;
static bool				_Answer = false;

static CString
Mod_Key (void)
{
	CString key = ::Get_File_Mgr ()->Get_Base_Path ();
	key.Replace ('/', '\\');
	key.TrimRight ('\\');
	key.MakeLower ();
	return key;
}

static CString
Editor_Folder (void)
{
	TCHAR exe_path[MAX_PATH] = { 0 };
	::GetModuleFileName (NULL, exe_path, MAX_PATH - 1);
	return ::Strip_Filename_From_Path (exe_path);
}

void
ScriptMgrClass::Trust_Mod (void)
{
	_AnsweredMod = Mod_Key ();
	_Answer = true;
	if (!Is_Hidden_Run () || ::GetEnvironmentVariableA ("LEVELEDIT_TEST_TRUST", NULL, 0) > 0) {
		theApp.WriteProfileInt (TRUST_SECTION, _AnsweredMod, 1);
	}
	return ;
}

static bool
Is_Mod_Trusted (const CString &dll_name)
{
	CString key = Mod_Key ();
	if (_AnsweredMod == key) {
		return _Answer;
	}
	int kept = theApp.GetProfileInt (TRUST_SECTION, key, -1);
	bool trusted = (kept == 1);
	if (!trusted) {
		char test[8] = { 0 };
		::GetEnvironmentVariableA ("LEVELEDIT_TEST_TRUST", test, sizeof (test));
		if ((Is_Unattended_Run () || Is_Hidden_Run () || Is_ProcMap_Batch_Mode ()) && ::strcmp (test, "ask") != 0) {
			trusted = (kept != 0);
		} else {
			CString question;
			question.Format ("The mod \"%s\" has scripts of its own:\n%s\n\n"
				"Scripts are a program that runs on your PC, inside Level Edit. Load them only if you trust whoever made this mod.\n\n"
				"Load this mod's scripts?\n\n"
				"Yes: they are loaded, and you will not be asked about this mod again.\n"
				"No: the mod opens without them. Its script names and settings are kept, but its own scripts are not in the script list.",
				(LPCTSTR)AssetPackageMgrClass::Get_Current_Package (), (LPCTSTR)dll_name);
			trusted = (::MessageBox (NULL, question, "Level Edit", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2 | MB_TASKMODAL | MB_SETFOREGROUND) == IDYES);
			theApp.WriteProfileInt (TRUST_SECTION, key, trusted ? 1 : 0);
		}
	}
	_AnsweredMod = key;
	_Answer = trusted;
	if (!trusted) {
		Say ("The mod's own scripts were not loaded, because you chose not to trust them. Level Edit asks again the next time it starts.\r\n");
	}
	return trusted;
}

CString
ScriptMgrClass::Get_Scripts_Folder (void)
{
	CString folder = ::Get_File_Mgr ()->Make_Full_Path (SCRIPTS_PATH);
	CString dll_name = ::Make_Path (folder, "SCRIPTS2.DLL");
	if (::GetFileAttributes (dll_name) == INVALID_FILE_ATTRIBUTES) {
		dll_name = ::Make_Path (folder, "SCRIPTS.DLL");
	}
	if (::GetFileAttributes (dll_name) == INVALID_FILE_ATTRIBUTES || Is_Mod_Trusted (dll_name)) {
		return folder;
	}
	return Editor_Folder ();
}


//////////////////////////////////////////////////////////////////////////
//
//
//
//////////////////////////////////////////////////////////////////////////
class ScriptStandInClass : public ScriptClass
{
public:
	ScriptStandInClass (LPCTSTR name) : m_Name (name), m_Owner (NULL)	{ }

	const char *	Get_Name (void)									{ return m_Name.c_str (); }
	void				Attach (GameObject *obj)						{ m_Owner = obj; }
	void				Detach (GameObject *)							{ m_Owner = NULL; ScriptManager::Request_Destroy_Script (this); }
	GameObject *	Owner (void)										{ return m_Owner; }
	GameObject **	Get_Owner_Ptr (void)								{ return &m_Owner; }

	void Set_Parameters_String (const char *params)
	{
		if (params != NULL && params[0] != 0) {
			m_Params = params;
			if (m_Params[m_Params.size () - 1] == '\n') {
				m_Params.erase (m_Params.size () - 1);
			}
		}
	}

	void Get_Parameters_String (char *buffer, unsigned int size)
	{
		if (size == 0) {
			return ;
		}
		std::string params = m_Params;
		size_t room = (size == 256) ? 254 : size - 1;
		if (params.size () > room) {
			size_t comma = params.rfind (',', room);
			params.erase ((comma != std::string::npos) ? comma : 0);
		}
		::memcpy (buffer, params.c_str (), params.size () + 1);
	}

	void	Created (GameObject *)													{ }
	void	Destroyed (GameObject *)												{ }
	void	Killed (GameObject *, GameObject *)									{ }
	void	Damaged (GameObject *, GameObject *, float)						{ }
	void	Custom (GameObject *, int, int, GameObject *)					{ }
	void	Sound_Heard (GameObject *, const CombatSound &)					{ }
	void	Enemy_Seen (GameObject *, GameObject *)							{ }
	void	Action_Complete (GameObject *, int, ActionCompleteReason)	{ }
	void	Timer_Expired (GameObject *, int)									{ }
	void	Animation_Complete (GameObject *, const char *)					{ }
	void	Poked (GameObject *, GameObject *)									{ }
	void	Entered (GameObject *, GameObject *)								{ }
	void	Exited (GameObject *, GameObject *)									{ }
	void	Save (ScriptSaver &)														{ }
	void	Load (ScriptLoader &)														{ }

private:
	std::string		m_Name;
	std::string		m_Params;
	GameObject *	m_Owner;
};

static ScriptClass *
Create_Stand_In (const char *name)
{
	EditScriptClass *script = ScriptMgrClass::Find_Script (name);
	return (script != NULL) ? new ScriptStandInClass (script->Get_Name ()) : NULL;
}

static void
Destroy_Stand_In (ScriptClass *script)
{
	delete script;
}


void
ScriptMgrClass::Wait_With_Scripts (void)
{
	ScriptManager::Set_Editor_Functions (Create_Stand_In, Destroy_Stand_In);
	return ;
}


void
ScriptMgrClass::Show_Report (void)
{
	_WindowReady = true;
	if (!_Report.IsEmpty ()) {
		::Output_Message (_Report);
		_Report = "";
	}
	return ;
}


static bool
Read_File (const CString &path, std::string &data)
{
	HANDLE file = ::CreateFile (path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return false;
	}
	DWORD size = ::GetFileSize (file, NULL);
	DWORD read = 0;
	bool ok = (size != INVALID_FILE_SIZE && size < 64 * 1024 * 1024);
	if (ok) {
		data.resize (size);
		ok = (size == 0) || (::ReadFile (file, &data[0], size, &read, NULL) && read == size);
	}
	::CloseHandle (file);
	return ok;
}


static bool
Is_Tt_Scripts (const CString &path)
{
	std::string data;
	if (!File_There (path) || !Read_File (path, data)) {
		return false;
	}
	for (size_t index = 0; index < data.size (); index ++) {
		data[index] = (char)::tolower ((unsigned char)data[index]);
	}
	return data.find ("scripts2.dll") != std::string::npos && data.find ("shared.dll") != std::string::npos;
}


bool
ScriptMgrClass::Load_Tt_Scripts (const CString &tt, const CString &second, const CString &more)
{
	CString reader = ::Make_Path (Editor_Folder (), "ScriptReader.exe");
	if (!File_There (reader)) {
		Say ("TT's scripts need ScriptReader.exe beside the editor, and it is not there.\r\n");
		return false;
	}

	TCHAR temp[MAX_PATH] = { 0 };
	::GetTempPath (MAX_PATH, temp);
	CString folder;
	folder.Format ("%sLevelEditScripts-%lu", temp, ::GetCurrentProcessId ());
	::CreateDirectory (folder, NULL);
	CString answer = ::Make_Path (folder, "scripts.txt");
	CString copy = ::Make_Path (folder, "scripts2.dll");
	CString second_name = second;
	if (::lstrcmpi (::Get_Filename_From_Path (second), "scripts2.dll") != 0) {
		::CopyFile (second, copy, FALSE);
		second_name = copy;
	}

	CString command = "\"" + reader + "\" \"" + tt + "\" \"" + second_name + "\" \"" + more + "\" \"" + answer + "\"";
	STARTUPINFO startup = { sizeof (startup) };
	PROCESS_INFORMATION process = { 0 };
	std::string text;
	std::string problem = "the reader did not start";
	if (::CreateProcess (reader, command.GetBuffer (0), NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &startup, &process)) {
		if (::WaitForSingleObject (process.hProcess, 30000) != WAIT_OBJECT_0) {
			::TerminateProcess (process.hProcess, 1);
			::WaitForSingleObject (process.hProcess, 5000);
			problem = "it did not answer";
		} else {
			problem = "it stopped while it started";
			if (Read_File (answer, text) && text.compare (0, 6, "ERROR ") == 0) {
				problem = text.substr (6);
				if (problem.compare (0, 4, "126 ") == 0) {
					problem += " (a DLL it needs is missing: TT's shared.dll and MemoryManager.dll, or the Visual C++ 2012 files that TT installs)";
				}
			}
		}
		::CloseHandle (process.hThread);
		::CloseHandle (process.hProcess);
	}
	command.ReleaseBuffer ();
	::DeleteFile (answer);
	::DeleteFile (copy);
	::RemoveDirectory (folder);

	std::vector<std::string> parts;
	if (text.compare (0, 3, "OK ") == 0) {
		for (size_t start = 0; start < text.size (); ) {
			size_t end = text.find ('\0', start);
			end = (end == std::string::npos) ? text.size () : end;
			parts.push_back (text.substr (start, end - start));
			start = end + 1;
		}
	}
	if (parts.empty () || parts.size () != 1 + 2 * (size_t)::atoi (parts[0].c_str () + 3) || parts.size () == 1) {
		Say (CString ("TT's scripts could not be read from ") + tt + ": " + problem.c_str () + "\r\n");
		return false;
	}
	for (size_t index = 1; index < parts.size (); index += 2) {
		Add_Script (parts[index].c_str (), parts[index + 1].c_str ());
	}
	CString message;
	message.Format ("%d scripts loaded: TT's from %s, the others from %s\r\n", _ScriptList.Count (), (LPCTSTR)tt, (LPCTSTR)second);
	Say (message);
	return true;
}


void
ScriptMgrClass::Add_Script (LPCTSTR name, LPCTSTR params)
{
	std::string key = Script_Key (name);
	if (key.empty () || _ScriptsByName.count (key) != 0) {
		return ;
	}
	EditScriptClass *script = new EditScriptClass;
	script->Set_Name (name);
	script->Set_Param_Desc (params);
	_ScriptList.Add (script);
	_ScriptsByName[key] = script;
	return ;
}


//////////////////////////////////////////////////////////////////////////
//
//	Initialize
//
//////////////////////////////////////////////////////////////////////////
void
ScriptMgrClass::Initialize (void)
{
	CString scripts_path	= Get_Scripts_Folder ();
	//CString search_path	= ::Make_Path (scripts_path, "*.dll");

	CString filename;
	ScriptManager::Set_Editor_Functions (NULL, NULL);

	//
	//
	CString own2 = ::Make_Path (scripts_path, "SCRIPTS2.DLL");
	CString own = ::Make_Path (scripts_path, "SCRIPTS.DLL");
	CString beside = ::Make_Path (Editor_Folder (), "scripts.dll");
	CString game = Get_Game_Folder ();
	bool own_tt = Is_Tt_Scripts (own);
	bool beside_tt = Is_Tt_Scripts (beside);
	CString tt;
	if (own_tt) {
		tt = own;
	} else if (File_There (own2) || !File_There (own) || own.CompareNoCase (beside) == 0) {
		if (beside_tt) {
			tt = beside;
		} else if (!game.IsEmpty () && Is_Tt_Scripts (::Make_Path (game, "scripts.dll"))) {
			tt = ::Make_Path (game, "scripts.dll");
		}
	}
	if (!tt.IsEmpty ()) {
		CString second = own2;
		if (!File_There (second)) {
			second = ::Make_Path (::Strip_Filename_From_Path (tt), "scripts2.dll");
		}
		if (!File_There (second) && !game.IsEmpty ()) {
			second = ::Make_Path (game, "scripts2.dll");
		}
		if (!File_There (second) && !beside_tt) {
			second = beside;
		}
		if (!File_There (second)) {
			Say (CString ("TT's ") + tt + " needs scripts2.dll with Westwood's scripts beside it.\r\n");
		} else if (Load_Tt_Scripts (tt, second, game)) {
			ScriptManager::Set_Editor_Functions (Create_Stand_In, Destroy_Stand_In);
			return ;
		}
	}

// Denzil 4/3/00 - Use scripts.dll for all builds
#if(0)

	#ifdef WWDEBUG
	#ifndef NDEBUG
		filename = "SCRIPTSD.DLL";
	#else
		filename = "SCRIPTSP.DLL";
	#endif
	#else
		filename = "SCRIPTS.DLL";
	#endif

#else // Denzil
		filename = "SCRIPTS.DLL";
#endif // Denzil


	//
	// Find all files that match this wildcard
	//
	/*WIN32_FIND_DATA find_info = { 0 };
	BOOL keep_going = TRUE;
	for (HANDLE file_find = ::FindFirstFile (search_path, &find_info);
		  (file_find != INVALID_HANDLE_VALUE) && keep_going;
		  keep_going = ::FindNextFile (file_find, &find_info))
	{*/

		//
		// Build a path to the DLL
		//
		//CString dll_name = ::Make_Path (scripts_path, Get_Filename_From_Path (find_info.cFileName));
		CString dll_name = ::Make_Path (scripts_path, "SCRIPTS2.DLL");
		if (::GetFileAttributes (dll_name) == 0xFFFFFFFF) {
			dll_name = ::Make_Path (scripts_path, filename);
		}
		if (::GetFileAttributes (dll_name) == 0xFFFFFFFF) {
			TCHAR exe_path[MAX_PATH] = { 0 };
			::GetModuleFileName (NULL, exe_path, MAX_PATH);
			dll_name = ::Make_Path (::Strip_Filename_From_Path (exe_path), filename);
		}
		if (Is_Tt_Scripts (dll_name)) {
			ScriptManager::Set_Editor_Functions (Create_Stand_In, Destroy_Stand_In);
			dll_name = beside_tt ? ::Make_Path (Editor_Folder (), "scripts2.dll") : beside;
		}
		if (::GetFileAttributes (dll_name) != 0xFFFFFFFF) {
			HMODULE module_handle = ::LoadLibrary (dll_name);
			if (module_handle != NULL) {
				
				// Lookup the function pointer we need to call to determine
				// a filename list
				LPFN_GET_SCRIPT_COUNT pfn_get_script_count		= (LPFN_GET_SCRIPT_COUNT)::GetProcAddress (module_handle, LPSTR_GET_SCRIPT_COUNT);
				LPFN_GET_SCRIPT_NAME pfn_get_script_name			= (LPFN_GET_SCRIPT_NAME)::GetProcAddress (module_handle, LPSTR_GET_SCRIPT_NAME);
				LPFN_GET_SCRIPT_PARAM_DESCRIPTION pfn_get_param_desc	= (LPFN_GET_SCRIPT_PARAM_DESCRIPTION)::GetProcAddress (module_handle, LPSTR_GET_SCRIPT_PARAM_DESCRIPTION);
				ASSERT (pfn_get_script_count != NULL);
				ASSERT (pfn_get_script_name != NULL);
				ASSERT (pfn_get_param_desc != NULL);
				if ((pfn_get_script_count != NULL) &&
					 (pfn_get_script_name != NULL) &&
					 (pfn_get_param_desc != NULL))
				{
					int count = (*pfn_get_script_count) ();
					
					//
					// Loop through all the scripts in the list and add their names
					// to our list
					//
					for (int index = 0; index < count; index ++) {
						EditScriptClass *script = new EditScriptClass;
						
						//
						// Pass the script name, and the script params onto our object
						//
						script->Set_Name ((*pfn_get_script_name) (index));
						script->Set_Param_Desc ((*pfn_get_param_desc) (index));

						// Add this script to the list
						_ScriptList.Add (script);
						_ScriptsByName.insert (std::make_pair (Script_Key (script->Get_Name ()), script));
					}
				}

				// Unload the DLL from memory
				::FreeLibrary (module_handle);
				module_handle = NULL;
			}
		}
	/*}

	if (file_find != INVALID_HANDLE_VALUE) {
		::FindClose (file_find);
	}*/
	
	return ;
}


//////////////////////////////////////////////////////////////////////////
//
//	Shutdown
//
//////////////////////////////////////////////////////////////////////////
void
ScriptMgrClass::Shutdown (void)
{
	for (int index = 0; index < _ScriptList.Count (); index++) {
		EditScriptClass *script = _ScriptList[index];
		SAFE_DELETE (script);
	}

	_ScriptList.Delete_All ();
	_ScriptsByName.clear ();
	return ;
}


//////////////////////////////////////////////////////////////////////////
//
//	Find_Script
//
//////////////////////////////////////////////////////////////////////////
EditScriptClass *
ScriptMgrClass::Find_Script (LPCTSTR name)
{
	std::unordered_map<std::string, EditScriptClass *>::iterator found = _ScriptsByName.find (Script_Key (name));
	return (found != _ScriptsByName.end ()) ? found->second : NULL;
}
