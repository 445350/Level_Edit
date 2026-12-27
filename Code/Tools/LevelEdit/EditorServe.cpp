// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorfind.h"
#include "editorserve.h"
#include "editorpresetcommands.h"
#include "editorservetools.h"
#include "editorbatch.h"
#include "editorcommands.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "preset.h"
#include "presetmgr.h"
#include "presetsform.h"
#include "undomgr.h"
#include "utils.h"
#include "mousemgr.h"
#include "vischeck.h"
#include "editorstandindevice.h"
#include "definition.h"
#include "definitionmgr.h"
#include "definitionfactory.h"
#include "definitionfactorymgr.h"
#include "parameter.h"
#include "simpleparameter.h"
#include "phys.h"
#include "rendobj.h"
#include "editorsafety.h"
#include "editorwork.h"
#include <stdio.h>
#include <math.h>
#include <deque>
#include <algorithm>


static bool						Serving				= false;
static std::string			PipeName;
static std::string			ServeOut;
static HANDLE					Pipe					= INVALID_HANDLE_VALUE;
static HANDLE					ReaderThread		= NULL;
static HANDLE					StopEvent			= NULL;
static HWND						MainWnd				= NULL;
static CRITICAL_SECTION		QueueLock;
static CRITICAL_SECTION		WriteLock;
static bool						LocksReady			= false;
static std::deque<std::string>	Queue;
static volatile LONG			Connected			= 0;
static volatile LONG			Disconnected		= 0;
static volatile LONG			CurrentId			= -1;
static bool						Closing				= false;


static bool
Get_Argument (const char *name, std::string &value)
{
	for (int index = 1; index < __argc - 1; index ++) {
		if (::lstrcmpi (__argv[index], name) == 0) {
			value = __argv[index + 1];
			return true;
		}
	}
	return false;
}


static void
Wake_Main_Thread (void)
{
	if (MainWnd != NULL) {
		::PostMessage (MainWnd, WM_NULL, 0, 0);
	}
	return ;
}


static void
Send_Line (const std::string &line)
{
	if (Pipe == INVALID_HANDLE_VALUE || Connected == 0 || Disconnected != 0) {
		return ;
	}

	std::string data = line + "\n";
	::EnterCriticalSection (&WriteLock);
	OVERLAPPED overlapped = { 0 };
	overlapped.hEvent = ::CreateEvent (NULL, TRUE, FALSE, NULL);
	DWORD written = 0;
	if (!::WriteFile (Pipe, data.c_str (), (DWORD)data.size (), &written, &overlapped)) {
		if (::GetLastError () == ERROR_IO_PENDING) {
			::GetOverlappedResult (Pipe, &overlapped, &written, TRUE);
		}
	}
	::CloseHandle (overlapped.hEvent);
	::LeaveCriticalSection (&WriteLock);
	return ;
}


static void
Take_Line (const std::string &line)
{
	if (line.compare (0, 8, "!cancel ") == 0) {
		LONG id = ::atol (line.c_str () + 8);
		if (id >= 0 && id == CurrentId) {
			EditorJobsClass::Request_Cancel ();
		}
		return ;
	}

	::EnterCriticalSection (&QueueLock);
	Queue.push_back (line);
	::LeaveCriticalSection (&QueueLock);
	return ;
}


static DWORD WINAPI
Reader_Thread (LPVOID)
{
	OVERLAPPED overlapped = { 0 };
	overlapped.hEvent = ::CreateEvent (NULL, TRUE, FALSE, NULL);
	HANDLE waits[2] = { overlapped.hEvent, StopEvent };
	DWORD count = 0;

	bool ok = true;
	if (!::ConnectNamedPipe (Pipe, &overlapped)) {
		DWORD error = ::GetLastError ();
		if (error == ERROR_IO_PENDING) {
			if (::WaitForMultipleObjects (2, waits, FALSE, INFINITE) != WAIT_OBJECT_0) {
				::CancelIo (Pipe);
				ok = false;
			} else if (!::GetOverlappedResult (Pipe, &overlapped, &count, FALSE)) {
				ok = false;
			}
		} else if (error != ERROR_PIPE_CONNECTED) {
			ok = false;
		}
	}

	if (ok) {
		::InterlockedExchange (&Connected, 1);
		Wake_Main_Thread ();

		std::string pending;
		char buffer[4096];
		for (;;) {
			::ResetEvent (overlapped.hEvent);
			count = 0;
			BOOL read_ok = ::ReadFile (Pipe, buffer, sizeof (buffer), &count, &overlapped);
			if (!read_ok) {
				DWORD error = ::GetLastError ();
				if (error == ERROR_IO_PENDING) {
					if (::WaitForMultipleObjects (2, waits, FALSE, INFINITE) != WAIT_OBJECT_0) {
						::CancelIo (Pipe);
						break;
					}
					if (!::GetOverlappedResult (Pipe, &overlapped, &count, FALSE) && ::GetLastError () != ERROR_MORE_DATA) {
						break;
					}
				} else if (error != ERROR_MORE_DATA) {
					break;
				}
			}
			if (count == 0) {
				continue;
			}

			pending.append (buffer, count);
			size_t end = 0;
			bool any = false;
			while ((end = pending.find ('\n')) != std::string::npos) {
				std::string line = pending.substr (0, end);
				pending.erase (0, end + 1);
				while (!line.empty () && (line[line.size () - 1] == '\r')) {
					line.erase (line.size () - 1);
				}
				if (!line.empty ()) {
					Take_Line (line);
					any = true;
				}
			}
			if (any) {
				Wake_Main_Thread ();
			}
		}
	}

	::InterlockedExchange (&Disconnected, 1);
	EditorJobsClass::Request_Cancel ();
	Wake_Main_Thread ();
	::CloseHandle (overlapped.hEvent);
	return 0;
}


bool
EditorServeClass::Parse_Command_Line (void)
{
	std::string name;
	if (!Get_Argument ("-serve", name) || name.empty ()) {
		return false;
	}
	for (size_t index = 0; index < name.size (); index ++) {
		char ch = name[index];
		if (!::isalnum ((BYTE)ch) && ch != '-' && ch != '_' && ch != '.') {
			return false;
		}
	}

	PipeName = "\\\\.\\pipe\\renegade-leveledit-" + name;
	if (!Get_Argument ("-serve-out", ServeOut)) {
		char temp[MAX_PATH] = { 0 };
		::GetTempPath (MAX_PATH, temp);
		ServeOut = std::string (temp) + "renegade-leveledit-" + name;
	}
	::CreateDirectory (ServeOut.c_str (), NULL);
	Serving = true;
	return true;
}


bool
EditorServeClass::Is_Serving (void)
{
	return Serving;
}


void
EditorServeClass::Start (void)
{
	if (!Serving || Pipe != INVALID_HANDLE_VALUE) {
		return ;
	}

	if (!LocksReady) {
		::InitializeCriticalSection (&QueueLock);
		::InitializeCriticalSection (&WriteLock);
		LocksReady = true;
	}

	std::string events = ServeOut + "\\events.jsonl";
	::DeleteFile (events.c_str ());
	EditorJobsClass::Set_Events_File (events.c_str (), (ServeOut + "\\cancel").c_str ());
	EditorJobsClass::Clear_Cancel ();

	MainWnd = (::AfxGetMainWnd () != NULL) ? ::AfxGetMainWnd ()->m_hWnd : NULL;
	Pipe = ::CreateNamedPipe (PipeName.c_str (),
		PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
		PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
		1, 65536, 65536, 0, NULL);
	if (Pipe == INVALID_HANDLE_VALUE) {
		CString message;
		message.Format ("Could not create the MCP pipe %s (error %lu).\r\n", PipeName.c_str (), ::GetLastError ());
		::Output_Message (message);
		Serving = false;
		if (::AfxGetMainWnd () != NULL) {
			::AfxGetMainWnd ()->PostMessage (WM_CLOSE);
		}
		return ;
	}

	StopEvent = ::CreateEvent (NULL, TRUE, FALSE, NULL);
	DWORD thread_id = 0;
	ReaderThread = ::CreateThread (NULL, 0, Reader_Thread, NULL, 0, &thread_id);

	CString message;
	message.Format ("Serving editor commands on %s.\r\n", PipeName.c_str ());
	::Output_Message (message);
	return ;
}


void
EditorServeClass::Shutdown (void)
{
	if (Pipe == INVALID_HANDLE_VALUE) {
		return ;
	}

	::SetEvent (StopEvent);
	if (ReaderThread != NULL) {
		::WaitForSingleObject (ReaderThread, 5000);
		::CloseHandle (ReaderThread);
		ReaderThread = NULL;
	}
	::DisconnectNamedPipe (Pipe);
	::CloseHandle (Pipe);
	Pipe = INVALID_HANDLE_VALUE;
	::CloseHandle (StopEvent);
	StopEvent = NULL;
	return ;
}


void
EditorServeClass::Forward_Event (const std::string &json_object)
{
	if (Serving && CurrentId >= 0) {
		Send_Line (json_object);
	}
	return ;
}


static EditorServeClass::CloseType	CloseType = EditorServeClass::CLOSE_ASK;

EditorServeClass::CloseType
EditorServeClass::Take_Close_Type (void)
{
	CloseType type = ::CloseType;
	::CloseType = CLOSE_ASK;
	return type;
}


static void
Close_Editor (EditorServeClass::CloseType type)
{
	if (Closing) {
		return ;
	}
	Closing = true;
	CloseType = type;
	::Set_Modified (false);
	if (::AfxGetMainWnd () != NULL) {
		::AfxGetMainWnd ()->PostMessage (WM_CLOSE);
	}
	return ;
}


void
EditorServeClass::On_Idle (void)
{
	if (!Serving || Pipe == INVALID_HANDLE_VALUE || Closing) {
		return ;
	}

	for (;;) {
		std::string line;
		::EnterCriticalSection (&QueueLock);
		bool have_line = !Queue.empty ();
		if (have_line) {
			line = Queue.front ();
			Queue.pop_front ();
		}
		::LeaveCriticalSection (&QueueLock);

		if (!have_line) {
			break;
		}

		size_t space = line.find (' ');
		std::string id_text = line.substr (0, space);
		std::string command = (space == std::string::npos) ? "" : line.substr (space + 1);
		long id = ::atol (id_text.c_str ());

		EditorJobsClass::Clear_Cancel ();
		::InterlockedExchange (&CurrentId, id);

		CString started;
		started.Format ("[mcp %ld] > %s\r\n", id, command.c_str ());
		::Output_Message (started);

		DWORD start = ::GetTickCount ();
		std::string result;
		std::string error;
		EditorToolRunClass quiet;
		bool ok = EditorBatchClass::Run_Command (command.c_str (), result, error);
		DWORD elapsed = ::GetTickCount () - start;
		if (!ok && error.empty ()) {
			error = "the command failed";
		}
		if (ok && EditorJobsClass::Cancel_Requested ()) {
			ok = false;
			error = "cancelled";
		}

		::InterlockedExchange (&CurrentId, -1);

		JsonWriterClass json;
		json.Begin_Object ();
		json.Integer ("id", (int)id);
		json.Bool ("ok", ok);
		json.Unsigned ("ms", elapsed);
		if (ok) {
			json.Raw ("result", result.empty () ? "null" : result.c_str ());
		} else {
			json.String ("error", error.c_str ());
		}
		const std::vector<std::string> &notes = EditorToolRunClass::Get_Notes ();
		if (!notes.empty ()) {
			json.Begin_Array ("notes");
			for (size_t index = 0; index < notes.size (); index ++) {
				json.String (NULL, notes[index].c_str ());
			}
			json.End_Array ();
		}
		json.End_Object ();
		Send_Line (json.Get_Text ());

		CString message;
		message.Format ("[mcp %ld] %s: %s (%lu ms)\r\n", id, command.c_str (), ok ? "ok" : error.c_str (), elapsed);
		::Output_Message (message);

		if (ok && (::lstrcmpi (command.c_str (), "quit") == 0 || ::lstrcmpi (command.c_str (), "quit discard") == 0)) {
			Close_Editor ((command.size () > 4) ? EditorServeClass::CLOSE_DROP : EditorServeClass::CLOSE_SAVE);
			return ;
		}
	}

	if (Disconnected != 0) {
		::Output_Message ("The MCP client went away; closing the editor.\r\n");
		Close_Editor (EditorServeClass::CLOSE_SAVE);
	}
	return ;
}


static const char *
Parameter_Type_Name (ParameterClass::Type type)
{
	switch (type) {
		case ParameterClass::TYPE_INT:						return "int";
		case ParameterClass::TYPE_FLOAT:						return "float";
		case ParameterClass::TYPE_STRING:					return "string";
		case ParameterClass::TYPE_VECTOR3:					return "vector3";
		case ParameterClass::TYPE_MATRIX3D:					return "matrix3d";
		case ParameterClass::TYPE_BOOL:						return "bool";
		case ParameterClass::TYPE_TRANSITION:				return "transition";
		case ParameterClass::TYPE_MODELDEFINITIONID:		return "model_definition";
		case ParameterClass::TYPE_FILENAME:					return "filename";
		case ParameterClass::TYPE_ENUM:						return "enum";
		case ParameterClass::TYPE_GAMEOBJDEFINITIONID:	return "game_object_definition";
		case ParameterClass::TYPE_SCRIPT:					return "script";
		case ParameterClass::TYPE_SOUND_FILENAME:			return "sound_filename";
		case ParameterClass::TYPE_ANGLE:						return "angle_deg";
		case ParameterClass::TYPE_WEAPONOBJDEFINITIONID:	return "weapon_definition";
		case ParameterClass::TYPE_AMMOOBJDEFINITIONID:	return "ammo_definition";
		case ParameterClass::TYPE_SOUNDDEFINITIONID:		return "sound_definition";
		case ParameterClass::TYPE_COLOR:						return "color";
		case ParameterClass::TYPE_PHYSDEFINITIONID:		return "phys_definition";
		case ParameterClass::TYPE_EXPLOSIONDEFINITIONID:	return "explosion_definition";
		case ParameterClass::TYPE_DEFINITIONIDLIST:		return "definition_list";
		case ParameterClass::TYPE_ZONE:						return "zone";
		case ParameterClass::TYPE_FILENAMELIST:			return "filename_list";
		case ParameterClass::TYPE_SEPARATOR:				return "separator";
		case ParameterClass::TYPE_GENERICDEFINITIONID:	return "definition";
		case ParameterClass::TYPE_SCRIPTLIST:				return "script_list";
		case ParameterClass::TYPE_VECTOR2:					return "vector2";
		case ParameterClass::TYPE_RECT:						return "rect";
		case ParameterClass::TYPE_STRINGSDB_ID:			return "string_id";
	}
	return "unknown";
}


static bool
Get_Definition_Id (ParameterClass *parameter, int &id)
{
	switch (parameter->Get_Type ()) {
		case ParameterClass::TYPE_MODELDEFINITIONID:
			id = ((ModelDefParameterClass *)parameter)->Get_Value ();
			return true;
		case ParameterClass::TYPE_PHYSDEFINITIONID:
			id = ((PhysDefParameterClass *)parameter)->Get_Value ();
			return true;
	}
	DefParameterClass *def_parameter = parameter->As_DefParameterClass ();
	if (def_parameter != NULL) {
		id = def_parameter->Get_Value ();
		return true;
	}
	return false;
}


static bool
Set_Definition_Id (ParameterClass *parameter, int id)
{
	switch (parameter->Get_Type ()) {
		case ParameterClass::TYPE_MODELDEFINITIONID:
			((ModelDefParameterClass *)parameter)->Set_Value (id);
			return true;
		case ParameterClass::TYPE_PHYSDEFINITIONID:
			((PhysDefParameterClass *)parameter)->Set_Value (id);
			return true;
	}
	DefParameterClass *def_parameter = parameter->As_DefParameterClass ();
	if (def_parameter != NULL) {
		def_parameter->Set_Value (id);
		return true;
	}
	return false;
}


static std::string
Format_Float (float value)
{
	char text[64];
	::sprintf (text, "%.6g", value);
	return text;
}


static bool
Parameter_To_Text (ParameterClass *parameter, std::string &text)
{
	int id = 0;
	switch (parameter->Get_Type ()) {
		case ParameterClass::TYPE_INT:
			{
				char buffer[32];
				::sprintf (buffer, "%d", ((IntParameterClass *)parameter)->Get_Value ());
				text = buffer;
			}
			return true;
		case ParameterClass::TYPE_STRINGSDB_ID:
			{
				char buffer[32];
				::sprintf (buffer, "%d", ((StringsDBEntryParameterClass *)parameter)->Get_Value ());
				text = buffer;
			}
			return true;
		case ParameterClass::TYPE_FLOAT:
			text = Format_Float (((FloatParameterClass *)parameter)->Get_Value ());
			return true;
		case ParameterClass::TYPE_ANGLE:
			text = Format_Float (RAD_TO_DEGF (((AngleParameterClass *)parameter)->Get_Value ()));
			return true;
		case ParameterClass::TYPE_BOOL:
			text = ((BoolParameterClass *)parameter)->Get_Value () ? "true" : "false";
			return true;
		case ParameterClass::TYPE_STRING:
		case ParameterClass::TYPE_FILENAME:
		case ParameterClass::TYPE_SOUND_FILENAME:
			{
				const char *value = ((StringParameterClass *)parameter)->Get_String ();
				text = (value != NULL) ? value : "";
			}
			return true;
		case ParameterClass::TYPE_VECTOR3:
		case ParameterClass::TYPE_COLOR:
			{
				const Vector3 &value = ((Vector3ParameterClass *)parameter)->Get_Value ();
				text = Format_Float (value.X) + " " + Format_Float (value.Y) + " " + Format_Float (value.Z);
			}
			return true;
		case ParameterClass::TYPE_ENUM:
			{
				char buffer[32];
				::sprintf (buffer, "%d", ((EnumParameterClass *)parameter)->Get_Selected_Value ());
				text = buffer;
			}
			return true;
	}
	if (Get_Definition_Id (parameter, id)) {
		char buffer[32];
		::sprintf (buffer, "%d", id);
		text = buffer;
		return true;
	}
	return false;
}


static bool
Parse_Int (const std::string &text, int &value)
{
	char *end = NULL;
	value = (int)::strtol (text.c_str (), &end, 10);
	return !text.empty () && end != NULL && *end == 0;
}


static bool
Parse_Number (const std::string &text, float &value)
{
	char *end = NULL;
	value = (float)::strtod (text.c_str (), &end);
	return !text.empty () && end != NULL && *end == 0 && _finite (value);
}


bool
Text_To_Parameter (ParameterClass *parameter, const std::string &text, std::string &error)
{
	int int_value = 0;
	float float_value = 0;

	switch (parameter->Get_Type ()) {
		case ParameterClass::TYPE_INT:
			if (!Parse_Int (text, int_value)) {
				error = "the value must be a whole number";
				return false;
			}
			((IntParameterClass *)parameter)->Set_Value (int_value);
			return true;

		case ParameterClass::TYPE_STRINGSDB_ID:
			if (!Parse_Int (text, int_value)) {
				error = "the value must be a string ID (a whole number)";
				return false;
			}
			((StringsDBEntryParameterClass *)parameter)->Set_Value (int_value);
			return true;

		case ParameterClass::TYPE_FLOAT:
		case ParameterClass::TYPE_ANGLE:
			if (!Parse_Number (text, float_value)) {
				error = "the value must be a number";
				return false;
			}
			if (parameter->Get_Type () == ParameterClass::TYPE_ANGLE) {
				((AngleParameterClass *)parameter)->Set_Value (DEG_TO_RADF (float_value));
			} else {
				((FloatParameterClass *)parameter)->Set_Value (float_value);
			}
			return true;

		case ParameterClass::TYPE_BOOL:
			if (::lstrcmpi (text.c_str (), "true") == 0 || text == "1") {
				((BoolParameterClass *)parameter)->Set_Value (true);
			} else if (::lstrcmpi (text.c_str (), "false") == 0 || text == "0") {
				((BoolParameterClass *)parameter)->Set_Value (false);
			} else {
				error = "the value must be true or false";
				return false;
			}
			return true;

		case ParameterClass::TYPE_STRING:
		case ParameterClass::TYPE_FILENAME:
		case ParameterClass::TYPE_SOUND_FILENAME:
			((StringParameterClass *)parameter)->Set_String (text.c_str ());
			return true;

		case ParameterClass::TYPE_VECTOR3:
		case ParameterClass::TYPE_COLOR:
			{
				Vector3 value;
				char extra = 0;
				if (::sscanf (text.c_str (), "%f %f %f %c", &value.X, &value.Y, &value.Z, &extra) != 3) {
					error = "the value must be three numbers: x y z";
					return false;
				}
				((Vector3ParameterClass *)parameter)->Set_Value (value);
			}
			return true;

		case ParameterClass::TYPE_ENUM:
			{
				EnumParameterClass *enum_parameter = (EnumParameterClass *)parameter;
				for (int index = 0; index < enum_parameter->Get_Count (); index ++) {
					bool by_value = Parse_Int (text, int_value) && int_value == enum_parameter->Get_Entry_Value (index);
					if (by_value || ::lstrcmpi (text.c_str (), enum_parameter->Get_Entry_Name (index)) == 0) {
						enum_parameter->Set_Selected_Value (enum_parameter->Get_Entry_Value (index));
						return true;
					}
				}
				error = "the value is not one of the choices (see preset)";
			}
			return false;
	}

	int id = 0;
	if (Get_Definition_Id (parameter, id)) {
		if (!Parse_Int (text, int_value)) {
			DefinitionClass *definition = DefinitionMgrClass::Find_Named_Definition (text.c_str (), false);
			if (definition == NULL) {
				error = "no definition named " + text;
				return false;
			}
			int_value = (int)definition->Get_ID ();
		} else if (int_value != 0 && DefinitionMgrClass::Find_Definition ((uint32)int_value, false) == NULL) {
			error = "no definition with ID " + text;
			return false;
		}
		Set_Definition_Id (parameter, int_value);
		return true;
	}

	error = std::string ("parameters of type ") + Parameter_Type_Name (parameter->Get_Type ()) + " cannot be set yet";
	return false;
}


void
Parameter_Json (JsonWriterClass &json, int index, ParameterClass *parameter)
{
	json.Begin_Object ();
	json.Integer ("index", index);
	json.String ("name", parameter->Get_Name ());
	json.String ("type", Parameter_Type_Name (parameter->Get_Type ()));

	std::string text;
	int id_value = 0;
	bool editable = Parameter_To_Text (parameter, text);
	json.Bool ("editable", editable);

	switch (parameter->Get_Type ()) {
		case ParameterClass::TYPE_INT:
		case ParameterClass::TYPE_STRINGSDB_ID:
			json.Integer ("value", ::atoi (text.c_str ()));
			break;
		case ParameterClass::TYPE_FLOAT:
		case ParameterClass::TYPE_ANGLE:
			json.Number ("value", ::atof (text.c_str ()));
			break;
		case ParameterClass::TYPE_BOOL:
			json.Bool ("value", text == "true");
			break;
		case ParameterClass::TYPE_VECTOR3:
		case ParameterClass::TYPE_COLOR:
			json.Vector ("value", ((Vector3ParameterClass *)parameter)->Get_Value ());
			break;
		case ParameterClass::TYPE_ENUM:
			{
				EnumParameterClass *enum_parameter = (EnumParameterClass *)parameter;
				json.Integer ("value", enum_parameter->Get_Selected_Value ());
				json.Begin_Array ("choices");
				for (int entry = 0; entry < enum_parameter->Get_Count (); entry ++) {
					json.Begin_Object ();
					json.String ("name", enum_parameter->Get_Entry_Name (entry));
					json.Integer ("value", enum_parameter->Get_Entry_Value (entry));
					json.End_Object ();
				}
				json.End_Array ();
			}
			break;
		case ParameterClass::TYPE_SCRIPT:
			json.String ("script", ((ScriptParameterClass *)parameter)->Get_Script_Name ());
			json.String ("params", ((ScriptParameterClass *)parameter)->Get_Params ());
			break;
		case ParameterClass::TYPE_SCRIPTLIST:
			{
				ScriptListParameterClass *list = (ScriptListParameterClass *)parameter;
				DynamicVectorClass<StringClass> &names = list->Get_Name_List ();
				DynamicVectorClass<StringClass> &params = list->Get_Param_List ();
				json.Begin_Array ("scripts");
				for (int entry = 0; entry < names.Count (); entry ++) {
					json.Begin_Object ();
					json.String ("name", names[entry]);
					json.String ("params", (entry < params.Count ()) ? (const char *)params[entry] : "");
					json.End_Object ();
				}
				json.End_Array ();
			}
			break;
		default:
			if (editable && Get_Definition_Id (parameter, id_value)) {
				json.Integer ("value", id_value);
				DefinitionClass *definition = (id_value != 0) ? DefinitionMgrClass::Find_Definition ((uint32)id_value, false) : NULL;
				if (definition != NULL) {
					json.String ("definition", definition->Get_Name ());
				}
			}
			break;
	}
	if (parameter->Get_Type () == ParameterClass::TYPE_STRING || parameter->Get_Type () == ParameterClass::TYPE_FILENAME ||
		 parameter->Get_Type () == ParameterClass::TYPE_SOUND_FILENAME)
	{
		json.String ("value", text.c_str ());
	}
	json.End_Object ();
	return ;
}


static const char *
Class_Name (uint32 class_id)
{
	DefinitionFactoryClass *factory = DefinitionFactoryMgrClass::Find_Factory (class_id);
	return (factory != NULL) ? factory->Get_Name () : "";
}


static void
Preset_Summary_Json (JsonWriterClass &json, PresetClass *preset)
{
	json.Begin_Object ();
	json.Unsigned ("id", preset->Get_ID ());
	json.String ("name", preset->Get_Name ());
	json.Unsigned ("class_id", preset->Get_Class_ID ());
	json.String ("class", Class_Name (preset->Get_Class_ID ()));
	if (preset->Get_Parent () != NULL) {
		json.String ("parent", preset->Get_Parent ()->Get_Name ());
	}
	json.Bool ("temporary", preset->Get_IsTemporary ());
	json.End_Object ();
	return ;
}


ParameterClass *
Find_Parameter (DefinitionClass *definition, const std::string &name_or_index, int &found_index)
{
	int count = definition->Get_Parameter_Count ();
	int wanted = -1;
	if (Parse_Int (name_or_index, wanted)) {
		if (wanted < 0 || wanted >= count) {
			return NULL;
		}
		found_index = wanted;
		return definition->Lock_Parameter (wanted);
	}

	int match = -1;
	int matches = 0;
	for (int index = 0; index < count; index ++) {
		ParameterClass *parameter = definition->Lock_Parameter (index);
		if (parameter != NULL && parameter->Get_Name () != NULL && ::lstrcmpi (parameter->Get_Name (), name_or_index.c_str ()) == 0) {
			if (matches ++ == 0) {
				match = index;
			}
		}
		definition->Unlock_Parameter (index);
	}
	if (matches != 1) {
		found_index = (matches > 1) ? -2 : -1;
		return NULL;
	}
	found_index = match;
	return definition->Lock_Parameter (match);
}


bool
Preset_Get_Definition_Id (ParameterClass *parameter, int &id)
{
	return Get_Definition_Id (parameter, id);
}

bool
Preset_Set_Definition_Id (ParameterClass *parameter, int id)
{
	return Set_Definition_Id (parameter, id);
}

bool
Preset_Parameter_To_Text (ParameterClass *parameter, std::string &text)
{
	return Parameter_To_Text (parameter, text);
}

bool
Preset_Text_To_Parameter (ParameterClass *parameter, const std::string &text, std::string &error)
{
	return Text_To_Parameter (parameter, text, error);
}

void
Preset_Parameter_Json (JsonWriterClass &json, int index, ParameterClass *parameter)
{
	Parameter_Json (json, index, parameter);
	return ;
}

const char *
Preset_Parameter_Type_Name (ParameterClass *parameter)
{
	return Parameter_Type_Name (parameter->Get_Type ());
}

const char *
Preset_Class_Name (uint32 class_id)
{
	return Class_Name (class_id);
}


static CString
Time_Left (DWORD start, float fraction)
{
	CString text;
	DWORD spent = ::GetTickCount () - start;
	if (spent > 3000 && fraction > 0.01F) {
		int seconds = (int)(spent * (1.0F - fraction) / fraction / 1000.0F);
		if (seconds >= 90) {
			text.Format (", about %d minutes left", (seconds + 30) / 60);
		} else {
			text.Format (", about %d seconds left", ((seconds + 9) / 10) * 10);
		}
	}
	return text;
}


static int
Next_Step_Size (int size, DWORD ms)
{
	if (ms < 125) {
		size *= 2;
	} else if (ms > 375) {
		size /= 2;
	}
	return (size < 16) ? 16 : ((size > 1024) ? 1024 : size);
}


static bool
Run_Vis_Check (float spacing, bool fix, int rows, std::string &result, std::string &error)
{
	std::vector<VisCheckPoseStruct> poses;
	int sector_count = 0;
	EditorJobsClass::Progress ("placing bots", -1.0F);
	int spots = Vis_Check_Build_Poses (spacing, 0.5F, poses, sector_count);
	if (poses.empty ()) {
		error = "the level has no pathfind data (run pathfind first)";
		return false;
	}

	int bits_before = Vis_Check_Total_Bits ();
	DWORD start = ::GetTickCount ();
	VisCheckRunClass run;
	run.Init (poses, 0);
	EditorWorkClass work ("VIS check");
	int step_size = 32;
	bool wanted = true;
	while (!run.Is_Done () && wanted && !EditorJobsClass::Cancel_Requested ()) {
		DWORD step_start = ::GetTickCount ();
		run.Step (step_size);
		step_size = Next_Step_Size (step_size, ::GetTickCount () - step_start);
		float fraction = (float)run.Get_Done () / (float)run.Get_Total ();
		EditorJobsClass::Progress ("vis check", fraction);
		CString text;
		text.Format ("Checked %d of %d camera positions, %d of them miss something%s.", run.Get_Done (), run.Get_Total (), run.BadPoses, (LPCTSTR)Time_Left (start, fraction));
		wanted = work.Step (text, fraction);
	}
	DWORD check_ms = ::GetTickCount () - start;
	bool cancelled = !run.Is_Done ();

	JsonWriterClass json;
	json.Begin_Object ();
	json.Number ("spacing", spacing);
	json.Integer ("pathfind_sectors", sector_count);
	json.Integer ("bot_spots", spots);
	json.Integer ("cameras", run.Get_Total ());
	json.Integer ("checked", run.Get_Done ());
	json.Bool ("cancelled", cancelled);
	json.Unsigned ("check_ms", check_ms);
	json.Integer ("bad_cameras", run.BadPoses);
	json.Integer ("bad_cameras_objects", run.BadObjectPoses);
	json.Integer ("bad_cameras_cells", run.BadCellPoses);
	json.Integer ("outside_vis_sectors", run.NoSector);
	json.Integer ("vis_bits", bits_before);

	json.Begin_Array ("outside_examples");
	int outside_shown = 0;
	for (int index = 0; index < run.Get_Done () && outside_shown < rows; index ++) {
		if (run.Results[index].Sector == -1) {
			json.Begin_Object ();
			json.Vector ("bot", run.Poses[index].Feet);
			json.String ("camera_kind", Vis_Check_Kind_Name (run.Poses[index].Kind));
			json.Vector ("camera", run.Results[index].Camera);
			json.End_Object ();
			outside_shown ++;
		}
	}
	json.End_Array ();

	std::vector<int> worst;
	for (int index = 0; index < run.Get_Done (); index ++) {
		if (run.Results[index].Is_Bad ()) {
			worst.push_back (index);
		}
	}
	std::sort (worst.begin (), worst.end (), [&run] (int a, int b) {
		const VisCheckResultStruct &ra = run.Results[a];
		const VisCheckResultStruct &rb = run.Results[b];
		if (ra.MissingObjects != rb.MissingObjects) {
			return ra.MissingObjects > rb.MissingObjects;
		}
		return ra.MissingCells > rb.MissingCells;
	});

	json.Begin_Array ("worst");
	std::vector<Vector3> shown_feet;
	for (size_t index = 0; index < worst.size () && (int)shown_feet.size () < rows; index ++) {
		const VisCheckPoseStruct &pose = run.Poses[worst[index]];
		bool seen = false;
		for (size_t other = 0; other < shown_feet.size () && !seen; other ++) {
			seen = ((shown_feet[other] - pose.Feet).Length2 () < 0.01F);
		}
		if (seen) {
			continue;
		}
		shown_feet.push_back (pose.Feet);

		const VisCheckResultStruct &res = run.Results[worst[index]];
		json.Begin_Object ();
		json.Vector ("bot", pose.Feet);
		json.String ("camera_kind", Vis_Check_Kind_Name (pose.Kind));
		json.Vector ("camera", res.Camera);
		json.Integer ("vis_sector", res.Sector);
		json.Integer ("missing_objects", res.MissingObjects);
		json.Integer ("missing_cells", res.MissingCells);
		json.Begin_Array ("examples");
		for (size_t bit = 0; bit < res.ObjectIds.size () && bit < 4; bit ++) {
			PhysClass *object = run.Ids.Find_Object (res.ObjectIds[bit]);
			RenderObjClass *model = (object != NULL) ? object->Peek_Model () : NULL;
			json.Begin_Object ();
			json.String ("model", (model != NULL) ? model->Get_Name () : "?");
			if (object != NULL) {
				json.Vector ("center", object->Get_Cull_Box ().Center);
			}
			json.End_Object ();
		}
		json.End_Array ();
		json.End_Object ();
	}
	json.End_Array ();

	if (fix && !cancelled && run.BadPoses > 0) {
		DWORD fix_start = ::GetTickCount ();
		VisCheckFixClass fixer;
		fixer.Init (run);
		int total = fixer.Get_Remaining ();
		bool done = false;
		while (!done && wanted && !EditorJobsClass::Cancel_Requested ()) {
			DWORD step_start = ::GetTickCount ();
			done = fixer.Step (step_size);
			step_size = Next_Step_Size (step_size, ::GetTickCount () - step_start);
			float fraction = (total > 0) ? (float)(total - fixer.Get_Remaining ()) / (float)total : 1.0F;
			EditorJobsClass::Progress ("vis fix", fraction);
			CString text;
			text.Format ("Adding VIS samples: %d of %d camera positions left%s.", fixer.Get_Remaining (), total, (LPCTSTR)Time_Left (fix_start, fraction));
			wanted = work.Step (text, fraction);
		}
		if (!fixer.Added.empty ()) {
			::Set_Modified (true);
		}
		int saved = ::Vis_Check_Append_Fix_Points (fixer.Added);

		json.Begin_Object ("fix");
		json.Bool ("finished", done);
		json.Integer ("samples_added", (int)fixer.Added.size ());
		json.Integer ("rejected", fixer.Rejected);
		json.Integer ("rounds", fixer.Get_Rounds ());
		json.Integer ("failing_left", fixer.Get_Remaining ());
		json.Integer ("vis_bits_after", Vis_Check_Total_Bits ());
		json.Unsigned ("fix_ms", ::GetTickCount () - fix_start);
		json.String ("fix_points_file", (saved > 0) ? (LPCTSTR)Vis_Check_Fix_File () : "");
		json.End_Object ();
	}

	json.End_Object ();
	result = json.Get_Text ();
	return true;
}


static bool
Need_Level (std::string &error)
{
	if (::Get_Current_Document () == NULL || ::Get_Scene_Editor () == NULL) {
		error = "no level is open";
		return false;
	}
	return true;
}


bool
EditorServeClass::Run_Extra_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = true;
	if (tokens.empty ()) {
		handled = false;
		return false;
	}

	std::string command = tokens[0];
	for (size_t index = 0; index < command.size (); index ++) {
		command[index] = (char)::tolower (command[index]);
	}
	size_t argc = tokens.size () - 1;

	bool preset_ok = EditorPreset_Run_Command (tokens, result, error, handled);
	if (handled) {
		return preset_ok;
	}
	handled = true;

	if (command == "status") {
		CLevelEditDoc *doc = ::Get_Current_Document ();
		JsonWriterClass json;
		json.Begin_Object ();
		json.Unsigned ("pid", ::GetCurrentProcessId ());
		json.Bool ("serving", Serving);
		json.Bool ("view_3d", !EditorStandInDeviceClass::Is_Waiting ());
		json.String ("level", (doc != NULL) ? (LPCTSTR)doc->GetPathName () : "");
		json.Bool ("modified", (doc != NULL) && (doc->IsModified () != FALSE));
		if (::Get_Scene_Editor () != NULL) {
			UndoMgrClass &undo_mgr = ::Get_Scene_Editor ()->Get_Undo_Mgr ();
			json.Integer ("undo_steps", undo_mgr.Get_Possible_Undo_Count ());
			json.Integer ("redo_steps", undo_mgr.Get_Possible_Redo_Count ());
		}
		json.Integer ("preset_undo_steps", Preset_Undo_Count ());
		json.Integer ("preset_redo_steps", Preset_Redo_Count ());
		json.Bool ("presets_changed", PresetMgrClass::Are_Presets_Dirty ());
		if (::Get_Mouse_Mgr () != NULL) {
			json.Integer ("mouse_mode", (int)::Get_Mouse_Mgr ()->Get_Mouse_Mode ());
		}
		if (::Get_Camera_Mgr () != NULL && ::Get_Camera_Mgr ()->Get_Camera () != NULL) {
			Matrix3D camera_tm = ::Get_Camera_Mgr ()->Get_Camera ()->Get_Transform ();
			json.Vector ("camera_position", camera_tm.Get_Translation ());
			json.Vector ("camera_direction", -camera_tm.Get_Z_Vector ());
			json.Vector ("camera_up", camera_tm.Get_Y_Vector ());
		}
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "quit") {
		if (!Serving) {
			error = "quit only works over the MCP pipe";
			return false;
		}

		bool discard = (argc >= 1 && tokens[1] == "discard");
		if (argc > (discard ? 1 : 0)) {
			error = "usage: quit [discard]";
			return false;
		}
		bool dirty = PresetMgrClass::Are_Presets_Dirty ();
		if (dirty && !discard && !PresetMgrClass::Check_In_Presets (true)) {
			error = "could not save the changed presets, so the editor stays open (the output window says why); \"quit discard\" closes it without them";
			return false;
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Bool ("presets_saved", dirty && !discard);
		json.Bool ("preset_changes_dropped", dirty && discard);
		json.Bool ("level_changes_dropped", ::Get_Current_Document () != NULL && ::Get_Current_Document ()->IsModified () != FALSE);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "presets") {
		std::string filter = (argc >= 1) ? tokens[1] : "";
		int where = EditorFindClass::NAMES;
		if (!Editor_Find_Take_Where (tokens, argc, where, error)) {
			return false;
		}
		filter = (argc >= 1) ? filter : "";
		int limit = (argc >= 2) ? ::atoi (tokens[2].c_str ()) : 200;
		EditorFindClass finder (filter.c_str (), where);
		std::vector<std::pair<uint32, std::string> > reasons;
		for (size_t index = 0; index < filter.size (); index ++) {
			filter[index] = (char)::tolower (filter[index]);
		}

		int matched = 0;
		JsonWriterClass json;
		json.Begin_Object ();
		json.Begin_Array ("presets");
		for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
			std::string reason;
			bool by_text = (where != EditorFindClass::NAMES && finder.Matches (preset, reason));
			if (!by_text && where != EditorFindClass::NAMES && where != EditorFindClass::EVERYTHING) {
				continue;
			}
			if (!by_text && !filter.empty ()) {
				std::string name = (preset->Get_Name () != NULL) ? preset->Get_Name () : "";
				std::string class_name = Class_Name (preset->Get_Class_ID ());
				for (size_t index = 0; index < name.size (); index ++) {
					name[index] = (char)::tolower (name[index]);
				}
				for (size_t index = 0; index < class_name.size (); index ++) {
					class_name[index] = (char)::tolower (class_name[index]);
				}
				if (name.find (filter) == std::string::npos && class_name.find (filter) == std::string::npos) {
					continue;
				}
			}
			if (limit <= 0 || matched < limit) {
				Preset_Summary_Json (json, preset);
				if (!reason.empty ()) {
					reasons.push_back (std::make_pair (preset->Get_ID (), reason));
				}
			}
			matched ++;
		}
		json.End_Array ();
		Editor_Find_Reasons_Json (json, reasons);
		json.Integer ("matched", matched);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "preset") {
		if (argc < 1) {
			error = "usage: preset <name or ID>";
			return false;
		}
		PresetClass *preset = EditorCommandsClass::Find_Preset (tokens[1].c_str ());
		if (preset == NULL || preset->Get_Definition () == NULL) {
			error = "no preset with name or ID " + tokens[1];
			return false;
		}

		int instances = 0;
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			if (node->Get_Preset () == preset) {
				instances ++;
			}
		}

		DefinitionClass *definition = preset->Get_Definition ();
		JsonWriterClass json;
		json.Begin_Object ();
		json.Unsigned ("id", preset->Get_ID ());
		json.String ("name", preset->Get_Name ());
		json.Unsigned ("class_id", preset->Get_Class_ID ());
		json.String ("class", Class_Name (preset->Get_Class_ID ()));
		if (preset->Get_Parent () != NULL) {
			json.String ("parent", preset->Get_Parent ()->Get_Name ());
		}
		json.Bool ("temporary", preset->Get_IsTemporary ());
		json.String ("comments", (preset->Get_Comments () != NULL) ? preset->Get_Comments () : "");
		json.Integer ("instances_in_level", instances);
		json.Begin_Array ("children");
		for (int index = 0; index < preset->Get_Child_Preset_Count () && index < 200; index ++) {
			PresetClass *child = preset->Get_Child_Preset (index);
			if (child != NULL) {
				json.String (NULL, child->Get_Name ());
			}
		}
		json.End_Array ();
		json.Begin_Array ("parameters");
		int count = definition->Get_Parameter_Count ();
		for (int index = 0; index < count; index ++) {
			ParameterClass *parameter = definition->Lock_Parameter (index);
			if (parameter != NULL && parameter->Get_Type () != ParameterClass::TYPE_SEPARATOR) {
				Parameter_Json (json, index, parameter);
			}
			definition->Unlock_Parameter (index);
		}
		json.End_Array ();
		Preset_Physics_Json (json, preset);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "save-presets") {
		PresetsFormClass *form = ::Get_Presets_Form ();
		if (form == NULL) {
			error = "the presets window is not available";
			return false;
		}
		if (!PresetMgrClass::Check_In_Presets (true)) {
			error = "could not save the presets; they are still marked as changed (the output window says why)";
			return false;
		}
		result = "true";
		return true;
	}

	if (command == "missing-models") {
		std::string filter = (argc >= 1) ? tokens[1] : "";
		for (size_t index = 0; index < filter.size (); index ++) {
			filter[index] = (char)::tolower (filter[index]);
		}
		int total = 0;
		for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
			total ++;
		}

		int checked = 0;
		int done = 0;
		JsonWriterClass json;
		json.Begin_Object ();
		json.Begin_Array ("missing");
		for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL && !EditorJobsClass::Cancel_Requested ();
			  preset = PresetMgrClass::Get_Next (preset))
		{
			if ((++ done % 200) == 0) {
				EditorJobsClass::Progress ("checking preset models", (float)done / (float)total);
			}
			if (!filter.empty ()) {
				std::string name = (preset->Get_Name () != NULL) ? preset->Get_Name () : "";
				for (size_t index = 0; index < name.size (); index ++) {
					name[index] = (char)::tolower (name[index]);
				}
				if (name.find (filter) == std::string::npos) {
					continue;
				}
			}
			CString model;
			checked ++;
			if (preset->Get_Definition () != NULL && ::Find_Missing_Model (preset->Get_Definition (), model)) {
				json.Begin_Object ();
				json.Unsigned ("id", preset->Get_ID ());
				json.String ("name", preset->Get_Name ());
				json.String ("class", Class_Name (preset->Get_Class_ID ()));
				json.String ("model", model);
				json.End_Object ();
			}
		}
		json.End_Array ();
		json.Integer ("checked", checked);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "bounds") {
		if (!Need_Level (error)) {
			return false;
		}
		Vector3 min (0, 0, 0);
		Vector3 max (0, 0, 0);
		::Get_Scene_Editor ()->Get_Level_Extents (min, max);
		Vector3 center = (min + max) * 0.5F;
		Vector3 size = max - min;
		float span = (size.X > size.Y) ? size.X : size.Y;

		Vector3 camera (center.X, center.Y - span * 0.1F, max.Z + span * 0.9F + 20.0F);

		JsonWriterClass json;
		json.Begin_Object ();
		json.Vector ("min", min);
		json.Vector ("max", max);
		json.Vector ("center", center);
		json.Vector ("size", size);
		json.Vector ("overview_camera", camera);
		json.Vector ("overview_target", center);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "vis-check") {
		float spacing = 4.0F;
		bool fix = false;
		int rows = 20;
		if (!Need_Level (error)) {
			return false;
		}
		for (size_t index = 1; index < tokens.size (); index ++) {
			float number = 0;
			if (::lstrcmpi (tokens[index].c_str (), "fix") == 0) {
				fix = true;
			} else if (index == 1 && Parse_Number (tokens[index], number) && number >= 0.5F) {
				spacing = number;
			} else if (index > 1 && Parse_Int (tokens[index], rows) && rows >= 0) {
			} else {
				error = "usage: vis-check [spacing in metres, default 4] [fix] [rows, default 20]";
				return false;
			}
		}
		return Run_Vis_Check (spacing, fix, rows, result, error);
	}

	return EditorServeTools_Run_Command (tokens, result, error, handled);
}
