// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#include "stdafx.h"
#include <winsock2.h>
#include <map>
#include <set>
#include <deque>
#include <algorithm>
#include <stdio.h>
#include "editorcollab.h"
#include "editorundodata.h"
#include "editorpresetcommands.h"
#include "physstaticsavesystem.h"
#include "editorcollabnet.h"
#include "editorcollabdata.h"
#include "editorcommands.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "editorlevelfile.h"
#include "leveleditview.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "preset.h"
#include "presetmgr.h"
#include "undomgr.h"
#include "groupmgr.h"
#include "utils.h"
#include "wwfile.h"
#include "ramfile.h"
#include "chunkio.h"
#include "saveload.h"
#include "saveloadsubsystem.h"
#include "realcrc.h"
#include "scriptmgr.h"
#include "editscript.h"
#include "filemgr.h"
#include "filelocations.h"
#include "assetpackagemgr.h"
#include "definition.h"
#include "definitionmgr.h"
#include "definitionfactory.h"
#include "definitionfactorymgr.h"
#include "presetslibform.h"
#include "conversationmgr.h"
#include "conversation.h"
#include "conversationremark.h"
#include "stringsmgr.h"
#include "translatedb.h"
#include "translateobj.h"
#include "stringtwiddler.h"
#include "tdbcategory.h"
#include "parameter.h"
#include "phys.h"
#include "editorpresetcommands.h"
#include "heightfieldmgr.h"
#include "editableheightfield.h"
#include "heightfieldundo.h"
#include "conversationpage.h"
#include "backgroundmgr.h"
#include "weathermgr.h"
#include "mapmgr.h"
#include "combat.h"
#include "cameramgr.h"
#include "camera.h"
#include "light.h"
#include "lightambientform.h"
#include "editormeshcommands.h"
#include "editorlibraryshare.h"
#include "updatecore.h"

bool	EditorPresetFiles_Write (const std::string &path, const std::string &data, std::string &error);
void	EditorPresetFiles_Show (const std::vector<std::string> &paths, const std::set<std::string> &replaced, int &rebuilt, bool &restart_needed);
void	EditorPresetFiles_Of (PresetClass *preset, std::vector<std::string> &paths);

#pragma comment (lib, "ws2_32.lib")


class CollabMemoryFileClass : public FileClass
{
public:
	CollabMemoryFileClass (void) : Position (0) {}

	virtual char const *	File_Name (void) const				{ return "collab"; }
	virtual char const *	Set_Name (char const *)				{ return "collab"; }
	virtual int				Create (void)							{ return true; }
	virtual int				Delete (void)							{ return true; }
	virtual bool			Is_Available (int)					{ return true; }
	virtual bool			Is_Open (void) const					{ return true; }
	virtual int				Open (char const *, int)			{ return true; }
	virtual int				Open (int)								{ return true; }
	virtual int				Read (void *, int)					{ return 0; }
	virtual int				Size (void)								{ return (int)Data.size (); }
	virtual void			Close (void)							{}
	virtual void			Error (int, int, char const *)	{}
	virtual void			Bias (int, int)						{}

	virtual int Seek (int pos, int dir)
	{
		if (dir == SEEK_SET) {
			Position = pos;
		} else if (dir == SEEK_END) {
			Position = (int)Data.size () + pos;
		} else {
			Position += pos;
		}
		return Position;
	}

	virtual int Write (void const *buffer, int size)
	{
		if (size <= 0) {
			return 0;
		}
		if (Position + size > (int)Data.size ()) {
			Data.resize (Position + size);
		}
		::memcpy (&Data[Position], buffer, size);
		Position += size;
		return size;
	}

	std::string		Data;
	int				Position;
};


static const uint32		CHUNKID_COLLAB	= 0x434F4C42;
static NODE_LIST			LoadedNodes;
static ConversationClass *	LoadedConversation	= NULL;
static bool					LoadConversation		= false;

struct LoadedPresetStruct
{
	uint32								Info[3];
	std::string							Comments;
	std::vector<std::string>		Files;
	std::vector<DefinitionClass *>	Definitions;
	NODE_LIST							Nodes;
	bool									Ok;
};
static LoadedPresetStruct *	LoadingPreset	= NULL;
static bool							SkipPresetNodes	= false;
static void							Load_Preset (ChunkLoadClass &cload, LoadedPresetStruct &preset);

class CollabLoadClass : public SaveLoadSubSystemClass
{
public:
	virtual uint32			Chunk_ID (void) const			{ return CHUNKID_COLLAB; }
	virtual void			On_Post_Load (void)				{}
protected:
	virtual bool			Contains_Data (void) const		{ return false; }
	virtual bool			Save (ChunkSaveClass &)			{ return true; }
	virtual bool			Load (ChunkLoadClass &cload)
	{
		if (LoadConversation) {
			LoadedConversation = new ConversationClass;
			return LoadedConversation->Load (cload);
		}
		if (LoadingPreset != NULL) {
			Load_Preset (cload, *LoadingPreset);
			return true;
		}
		return NodeMgrClass::Load_Node_List (cload, LoadedNodes);
	}
	virtual const char *	Name (void) const					{ return "CollabLoadClass"; }
};
static CollabLoadClass	_TheCollabLoader;


typedef unsigned __int64	KEY;

enum { THING_OBJECT, THING_SETTING, THING_CONVERSATION, THING_PRESET, THING_FILE, THING_TEXT, THING_CATEGORY, THING_GROUND, THING_END };
enum { SETTING_LIGHTING = 1, SETTING_SCRIPTS, SETTING_VIEW, SETTING_MUSIC, SETTING_INCLUDES, SETTING_SKY, SETTING_WEATHER, SETTING_MAP, SETTING_END };

static const char * const	SETTING_NAMES[SETTING_END] = {
	"", "lighting", "level scripts", "view distance", "music", "included files", "sky", "weather and fog", "radar map" };

static KEY
Make_Key (int kind, uint32 id)
{
	return ((KEY)kind << 32) | id;
}

static int
Kind_Of (KEY key)
{
	return (int)(key >> 32);
}

struct ObjectStruct
{
	ObjectStruct (void) : Version (0), InFlight (0), Dirty (false), Exists (false), Scan (0), Known (false), OnlyHere (false), Place (0, 0, 0) {}

	unsigned		Version;
	unsigned		InFlight;
	bool			Dirty;
	bool			Exists;
	unsigned		Scan;
	std::string	Last;
	bool			Known;
	bool			OnlyHere;
	std::string	Type;
	std::string	Name;
	Vector3		Place;
	std::string	Turn;
	std::string	Before;
	std::string	SentDetail;
	std::string	SentHeader;
	std::string	SentBody;
};

struct FrameStruct
{
	std::string	Header;
	std::string	Body;
};

struct IdBlockStruct
{
	uint32		Next;
	uint32		End;
};

enum { KIND_OBJECT, KIND_STATIC, KIND_LIGHT, KIND_MISC, KIND_COUNT };

static const uint32			SCRATCH_FIRST_ID	= 1900000000;
static const DWORD			SCAN_INTERVAL		= 200;
static const uint32			LOW_WATER			= 300;
static const int				LANES					= 32;

static bool									Joined			= false;
static bool									Live				= false;
static bool									Comparing		= false;
static bool									Applying			= false;
static std::string						Server;
static std::string						SessionId;
static std::string						SessionName;
static std::vector<std::string>		People;
static bool									PeopleKnown		= false;
static std::string						UserName;
static std::string						Token;
static std::string						LastError;
static unsigned							LevelCrc			= 0;
static unsigned							LastSeq			= 0;
static unsigned							NextChange		= 1;
static unsigned							ScanNumber		= 0;
static DWORD								LastScan			= 0;
static int									Lane				= -1;
static int									ServerKinds		= THING_TEXT;
static std::set<uint32>					OwnPresets;
static unsigned							PresetListVersion	= 0;
static KEY									NextPresetLook		= 0;
static bool									PresetsTouched		= false;

struct SharedFileStruct
{
	SharedFileStruct (void) : Size (0), Time (0), Crc (0), NextSize (0), NextTime (0), Gone (0), Ready (false), Seen (false), Own (false), Keep (false) {}

	std::string			Path;
	unsigned				Size;
	unsigned __int64	Time;
	unsigned				Crc;
	unsigned				NextSize;
	unsigned __int64	NextTime;
	int					Gone;
	bool					Ready;
	bool					Seen;
	bool					Own;
	bool					Keep;
};
struct WantedFileStruct
{
	unsigned				Crc;
	unsigned				Size;
	std::string			Hash;
	std::string			Path;
};
static std::map<uint32, SharedFileStruct>		Files;
static std::map<KEY, WantedFileStruct>			WantedFiles;
static std::set<std::string>				AskedFiles;
static std::set<std::string>				ReplacedFiles;
static std::vector<std::string>			ArrivedFiles;
static std::vector<std::string>			ArrivedNotes;
static HANDLE								FileNotice		= INVALID_HANDLE_VALUE;
static bool									FilesUnsettled	= false;
static bool									ShareAllFiles	= false;
static DWORD								LastFileLook	= 0;
static std::string						SessionFolder;
static std::map<uint32, uint32>			Orphans;
static std::set<uint32>					ChangedPresets;
static bool									TempsTouched		= false;
static uint32								NextScratchId	= SCRATCH_FIRST_ID;
static std::map<KEY, ObjectStruct>	Objects;
static std::deque<IdBlockStruct>		Blocks[KIND_COUNT];
static bool									BlockAsked[KIND_COUNT];

static unsigned							SentCount		= 0;
static unsigned							AppliedCount	= 0;
static unsigned							ConflictCount	= 0;
static std::vector<std::string>			ConflictNames;
static unsigned							FailedCount		= 0;
static unsigned							DuplicateCount	= 0;
static unsigned							ConnectCount	= 0;
static double								ScanMs			= 0;
static double								MaxScanMs		= 0;
static DWORD								MaxApplyMs		= 0;
static KEY									MaxApplyId		= 0;

static HANDLE								Thread			= NULL;
static HANDLE								StopEvent		= NULL;
static HANDLE								Sender			= NULL;
static HANDLE								SendEvent		= NULL;
static CRITICAL_SECTION					SendLock;
static DWORD								RetryWait		= 0;
static const unsigned					MAX_FRAME		= 200 * 1024 * 1024;
static HWND									MainWnd			= NULL;
static CRITICAL_SECTION					Lock;
static bool									LockReady		= false;
static SOCKET								Socket			= INVALID_SOCKET;
static std::deque<FrameStruct>		Incoming;
static std::deque<std::string>		Outgoing;
static volatile unsigned				OutgoingBytes	= 0;
static volatile LONG						WantOnline		= 0;


static std::string
Encode (const std::string &text)
{
	std::string result;
	for (size_t index = 0; index < text.size (); index ++) {
		unsigned char letter = (unsigned char)text[index];
		if (letter < 128 && (::isalnum (letter) || letter == '_' || letter == '-' || letter == '.')) {
			result += (char)letter;
		} else {
			char code[8];
			::sprintf (code, "%%%02X", letter);
			result += code;
		}
	}
	return result.empty () ? std::string ("%20") : result;
}


static std::string
Decode (const std::string &text)
{
	std::string result;
	for (size_t index = 0; index < text.size (); index ++) {
		if (text[index] == '%' && index + 2 < text.size ()) {
			unsigned char letter = (unsigned char)::strtoul (text.substr (index + 1, 2).c_str (), NULL, 16);
			result += (letter < 32) ? ' ' : (char)letter;
			index += 2;
		} else {
			result += text[index];
		}
	}
	return result;
}


static bool
Receive (SOCKET socket, char *buffer, int size)
{
	while (size > 0) {
		int count = ::recv (socket, buffer, size, 0);
		if (count <= 0) {
			return false;
		}
		buffer += count;
		size -= count;
	}
	return true;
}


static void
Queue_Frame (const FrameStruct &frame)
{
	::EnterCriticalSection (&Lock);
	Incoming.push_back (frame);
	::LeaveCriticalSection (&Lock);
	::PostMessage (MainWnd, WM_NULL, 0, 0);
	return ;
}


static DWORD WINAPI
Send_Thread (LPVOID)
{
	HANDLE events[2] = { StopEvent, SendEvent };
	while (::WaitForMultipleObjects (2, events, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
		for (;;) {
			::EnterCriticalSection (&SendLock);
			std::string data;
			::EnterCriticalSection (&Lock);
			SOCKET socket = Socket;
			if (socket != INVALID_SOCKET && !Outgoing.empty ()) {
				data.swap (Outgoing.front ());
				Outgoing.pop_front ();
			}
			::LeaveCriticalSection (&Lock);

			size_t done = 0;
			while (done < data.size ()) {
				int count = ::send (socket, data.data () + done, (int)min (data.size () - done, (size_t)65536), 0);
				if (count <= 0) {
					::shutdown (socket, SD_BOTH);
					break;
				}
				done += count;
			}
			::LeaveCriticalSection (&SendLock);

			if (data.empty ()) {
				break;
			}
			::EnterCriticalSection (&Lock);
			OutgoingBytes -= min (OutgoingBytes, (unsigned)data.size ());
			::LeaveCriticalSection (&Lock);
		}
	}
	return 0;
}


static DWORD WINAPI
Network_Thread (LPVOID)
{
	while (::WaitForSingleObject (StopEvent, 200) == WAIT_TIMEOUT) {
		::PostMessage (MainWnd, WM_NULL, 0, 0);
		if (WantOnline == 0) {
			continue;
		}

		bool sign_in = false;
		std::string error;
		SOCKET socket = CollabNet::Connect (Server, sign_in, error);
		if (socket == INVALID_SOCKET) {
			if (sign_in) {
				FrameStruct refused;
				refused.Header = "error " + error;
				Queue_Frame (refused);
				::WaitForSingleObject (StopEvent, 1000);
			} else {
				::WaitForSingleObject (StopEvent, RetryWait);
				RetryWait = min (RetryWait * 2 + 200, (DWORD)10000);
			}
			continue;
		}
		RetryWait = 0;

		BOOL no_delay = TRUE;
		::setsockopt (socket, IPPROTO_TCP, TCP_NODELAY, (const char *)&no_delay, sizeof (no_delay));

		FrameStruct frame;
		frame.Header = "connected";
		::EnterCriticalSection (&Lock);
		Incoming.clear ();
		Outgoing.clear ();
		OutgoingBytes = 0;
		Socket = socket;
		::LeaveCriticalSection (&Lock);
		Queue_Frame (frame);

		for (;;) {

			fd_set set;
			FD_ZERO (&set);
			FD_SET (socket, &set);
			timeval wait = { 0, 200000 };
			int ready = ::select (0, &set, NULL, NULL, &wait);
			if (::WaitForSingleObject (StopEvent, 0) == WAIT_OBJECT_0 || WantOnline == 0 || ready < 0) {
				break;
			}
			if (ready == 0) {
				::PostMessage (MainWnd, WM_NULL, 0, 0);
				continue;
			}

			unsigned length = 0;
			if (!Receive (socket, (char *)&length, 4) || length == 0 || length > MAX_FRAME) {
				break;
			}
			std::string data (length, '\0');
			if (!Receive (socket, &data[0], (int)length)) {
				break;
			}
			size_t end = data.find ('\n');
			frame.Header = data.substr (0, end);
			frame.Body = (end == std::string::npos) ? std::string () : data.substr (end + 1);
			Queue_Frame (frame);
		}

		::EnterCriticalSection (&Lock);
		Socket = INVALID_SOCKET;
		Outgoing.clear ();
		OutgoingBytes = 0;
		::LeaveCriticalSection (&Lock);
		::shutdown (socket, SD_BOTH);
		::EnterCriticalSection (&SendLock);
		::closesocket (socket);
		::LeaveCriticalSection (&SendLock);
		frame.Header = "lost";
		frame.Body.erase ();
		Queue_Frame (frame);
	}
	return 0;
}


static bool
Send_Frame (const std::string &header, const std::string &body)
{
	std::string data (4, '\0');
	data += header + "\n" + body;
	unsigned length = (unsigned)data.size () - 4;
	::memcpy (&data[0], &length, 4);

	::EnterCriticalSection (&Lock);
	bool ok = (Socket != INVALID_SOCKET);
	if (ok) {
		OutgoingBytes += (unsigned)data.size ();
		Outgoing.push_back (std::string ());
		Outgoing.back ().swap (data);
		::SetEvent (SendEvent);
	}
	::LeaveCriticalSection (&Lock);
	return ok;
}


static std::string
Save_Object (NodeClass *node, bool comparing)
{
	CollabMemoryFileClass file;
	ChunkSaveClass csave (&file);
	NODE_LIST list;
	list.Add (node);

	Comparing = comparing;
	if (!comparing) {
		csave.Begin_Chunk (CHUNKID_COLLAB);
	}
	NodeMgrClass::Save_Node_List (csave, list);
	if (!comparing) {
		csave.End_Chunk ();
	}
	Comparing = false;
	return file.Data;
}


static const char *
Note_Object (NodeClass *node, ObjectStruct &object)
{
	if (node == NULL) {
		object.Known = false;
		return "delete";
	}

	std::string name = (node->Get_Name () != NULL) ? node->Get_Name () : "";
	if (name.empty () && node->Get_Preset () != NULL) {
		name = node->Get_Preset ()->Get_Name ();
	}
	Vector3 place = node->Get_Position ();
	Matrix3D tm = node->Get_Transform ();
	char turn[128];
	::sprintf (turn, "%.3f %.3f %.3f %.3f %.3f %.3f", tm[0][0], tm[0][1], tm[0][2], tm[1][0], tm[1][1], tm[1][2]);

	const char *what = "edit";
	if (!object.Known) {
		what = "add";
	} else if ((place - object.Place).Length () > 0.001F) {
		what = "move";
	} else if (object.Turn != turn) {
		what = "turn";
	} else if (object.Name != name) {
		what = "rename";
	}
	object.Known = true;
	object.Type = EditorCommandsClass::Get_Node_Type_Name (node->Get_Type ());
	object.Name = name;
	object.Place = place;
	object.Turn = turn;
	return what;
}


static void
Add_Text (std::string &data, const char *text)
{
	data.append (text != NULL ? text : "");
	data += '\0';
	return ;
}


static std::string
Take_Text (const std::string &data, size_t &position)
{
	size_t end = min (data.find ('\0', position), data.size ());
	std::string text = data.substr (min (position, data.size ()), end - min (position, data.size ()));
	position = end + 1;
	return text;
}


static void
Add_Bytes (std::string &data, const void *bytes, int size)
{
	data.append ((const char *)bytes, size);
	return ;
}


static bool
Take_Bytes (const std::string &data, size_t &position, void *bytes, size_t size)
{
	if (position > data.size () || data.size () - position < size) {
		return false;
	}
	::memcpy (bytes, data.data () + position, size);
	position += size;
	return true;
}


struct LightingStruct
{
	float		Ambient[3];
	float		Sun[3];
	float		Intensity;
	float		Yaw;
	float		Pitch;
	int		SunOn;
};


static bool
Is_Moving_Value (int setting, int id)
{
	int offset = -1;
	if (setting == SETTING_SKY) {
		offset = (id >= 0x18 && id < 0x18 + 8 * 6) ? id - 0x18 : (id >= 0x4A && id < 0x4A + 5 * 6) ? id - 0x4A : -1;
	} else {
		offset = (id >= 0x0A && id < 0x0A + 6 * 6) ? id - 0x0A : (id >= 0x31 && id < 0x31 + 2 * 6) ? id - 0x31 : -1;
	}
	return offset >= 0 && (offset % 6) != 2 && (offset % 6) != 4;
}


static std::string
Settled_Values (int setting, std::string &data)
{
	std::string result;
	RAMFileClass file (&data[0], (int)data.size ());
	file.Open (RAMFileClass::READ);
	ChunkLoadClass cload (&file);
	while (cload.Open_Chunk ()) {
		while (cload.Open_Chunk ()) {
			while (cload.Open_Micro_Chunk ()) {
				int id = cload.Cur_Micro_Chunk_ID ();
				char value[256];
				int size = cload.Read (value, min ((int)cload.Cur_Micro_Chunk_Length (), (int)sizeof (value)));
				if (!Is_Moving_Value (setting, id)) {
					result += (char)id;
					result.append (value, size);
				}
				cload.Close_Micro_Chunk ();
			}
			cload.Close_Chunk ();
		}
		cload.Close_Chunk ();
	}
	return result;
}


static std::string	Save_Preset (PresetClass *preset, bool comparing);
static bool				Apply_Preset (uint32 id, bool exists, std::string &data);


static std::string
Save_Setting (int setting, bool comparing)
{
	SceneEditorClass *scene = ::Get_Scene_Editor ();
	std::string data;

	if (setting == SETTING_LIGHTING) {
		LightingStruct light;
		::memset (&light, 0, sizeof (light));
		Vector3 ambient = scene->Get_Ambient_Light ();
		light.Ambient[0] = ambient.X;
		light.Ambient[1] = ambient.Y;
		light.Ambient[2] = ambient.Z;
		scene->Get_Sun_Light_Orientation (&light.Yaw, &light.Pitch);
		light.SunOn = scene->Is_Sun_Light_Enabled () ? 1 : 0;
		LightClass *sun = scene->Get_Sun_Light ();
		if (sun != NULL) {
			Vector3 color;
			sun->Get_Diffuse (&color);
			light.Sun[0] = color.X;
			light.Sun[1] = color.Y;
			light.Sun[2] = color.Z;
			light.Intensity = sun->Get_Intensity ();
			sun->Release_Ref ();
		}
		Add_Bytes (data, &light, sizeof (light));

	} else if (setting == SETTING_SCRIPTS) {
		Add_Text (data, CombatManager::Get_Start_Script ());
		Add_Text (data, CombatManager::Get_Respawn_Script ());

	} else if (setting == SETTING_VIEW) {
		float planes[2] = { 0, 0 };
		::Get_Camera_Mgr ()->Get_Camera ()->Get_Clip_Planes (planes[0], planes[1]);
		Add_Bytes (data, &planes[1], sizeof (float));

	} else if (setting == SETTING_MUSIC) {
		CString filename = scene->Get_Background_Music_Filename ();
		if (!filename.IsEmpty ()) {
			filename = ::Get_File_Mgr ()->Make_Relative_Path (filename);
		}
		Add_Text (data, filename);

	} else if (setting == SETTING_INCLUDES) {
		STRING_LIST &list = ::Get_File_Mgr ()->Get_Include_File_List ();
		for (int index = 0; index < list.Count (); index ++) {
			Add_Text (data, list[index]);
		}

	} else {
		CollabMemoryFileClass file;
		ChunkSaveClass csave (&file);
		if (setting == SETTING_SKY) {
			SaveLoadSystemClass::Save (csave, _TheBackgroundMgr);
		} else if (setting == SETTING_WEATHER) {
			SaveLoadSystemClass::Save (csave, _TheWeatherMgr);
		} else {
			SaveLoadSystemClass::Save (csave, _TheMapMgrSaveLoadSubsystem);
		}
		data = file.Data;
		if (comparing && setting != SETTING_MAP) {
			data = Settled_Values (setting, data);
		}
	}
	return data;
}


static bool
Apply_Setting (int setting, std::string &data)
{
	SceneEditorClass *scene = ::Get_Scene_Editor ();
	size_t position = 0;

	if (setting == SETTING_LIGHTING) {
		LightingStruct light;
		if (!Take_Bytes (data, position, &light, sizeof (light))) {
			return false;
		}
		scene->Set_Ambient_Light (Vector3 (light.Ambient[0], light.Ambient[1], light.Ambient[2]));
		LightClass *sun = scene->Get_Sun_Light ();
		if (sun != NULL) {
			sun->Set_Diffuse (Vector3 (light.Sun[0], light.Sun[1], light.Sun[2]));
			sun->Set_Intensity (light.Intensity);
			sun->Release_Ref ();
		}
		scene->Set_Sun_Light_Orientation (light.Yaw, light.Pitch);
		scene->Enable_Sun_Light (light.SunOn != 0);
		scene->Update_Lighting ();
		LightAmbientFormClass *form = ::Get_Ambient_Light_Form ();
		if (form != NULL) {
			form->Update_Settings ();

			scene->Set_Ambient_Light (Vector3 (light.Ambient[0], light.Ambient[1], light.Ambient[2]));
			scene->Update_Lighting ();
		}

	} else if (setting == SETTING_SCRIPTS) {
		CombatManager::Set_Start_Script (Take_Text (data, position).c_str ());
		CombatManager::Set_Respawn_Script (Take_Text (data, position).c_str ());

	} else if (setting == SETTING_VIEW) {
		float planes[2] = { 0, 0 };
		::Get_Camera_Mgr ()->Get_Camera ()->Get_Clip_Planes (planes[0], planes[1]);
		if (!Take_Bytes (data, position, &planes[1], sizeof (float)) || !(planes[1] > planes[0])) {
			return false;
		}
		::Get_Camera_Mgr ()->Get_Camera ()->Set_Clip_Planes (planes[0], planes[1]);

	} else if (setting == SETTING_MUSIC) {
		std::string music = Take_Text (data, position);
		if (music.find (':') != std::string::npos || music.find ("..") != std::string::npos || ::Is_Network_Path (music.c_str ())) {
			music.erase (0, music.find_last_of ("\\/:") + 1);
		}
		scene->Set_Background_Music (music.c_str ());

	} else if (setting == SETTING_INCLUDES) {
		STRING_LIST &list = ::Get_File_Mgr ()->Get_Include_File_List ();
		list.Delete_All ();
		while (position < data.size ()) {
			::Get_File_Mgr ()->Add_Include_File (Take_Text (data, position).c_str ());
		}

	} else if (setting < SETTING_END) {
		RAMFileClass file (&data[0], (int)data.size ());
		file.Open (RAMFileClass::READ);
		ChunkLoadClass cload (&file);
		if (!SaveLoadSystemClass::Load (cload)) {
			return false;
		}

		unsigned hours = 0, minutes = 0;
		BackgroundMgrClass::Get_Time_Of_Day (hours, minutes);
		BackgroundMgrClass::Set_Time_Of_Day (hours, minutes);
		WeatherMgrClass::Set_Fog_Enable (WeatherMgrClass::Get_Fog_Enable ());
	} else {
		return false;
	}
	return true;
}


static ConversationClass *
Find_Level_Conversation (uint32 id)
{
	const int category = ConversationMgrClass::CATEGORY_LEVEL;
	for (int index = 0; index < ConversationMgrClass::Get_Conversation_Count (category); index ++) {
		ConversationClass *conversation = ConversationMgrClass::Peek_Conversation (category, index);
		if (conversation != NULL && (uint32)conversation->Get_ID () == id) {
			return conversation;
		}
	}
	return NULL;
}


static std::string
Save_Conversation (ConversationClass *conversation)
{
	CollabMemoryFileClass file;
	ChunkSaveClass csave (&file);
	csave.Begin_Chunk (CHUNKID_COLLAB);
	conversation->Save (csave);
	csave.End_Chunk ();
	return file.Data;
}


static bool
Apply_Conversation (uint32 id, bool exists, std::string &data)
{
	ConversationClass *conversation = Find_Level_Conversation (id);
	bool ok = true;
	if (exists) {
		RAMFileClass file (&data[0], (int)data.size ());
		file.Open (RAMFileClass::READ);
		ChunkLoadClass cload (&file);
		LoadConversation = true;
		SaveLoadSystemClass::Load (cload);
		LoadConversation = false;
		ok = (LoadedConversation != NULL && (uint32)LoadedConversation->Get_ID () == id &&
				LoadedConversation->Get_Category_ID () == ConversationMgrClass::CATEGORY_LEVEL);
		if (ok && conversation != NULL) {
			*conversation = *LoadedConversation;
			conversation->Set_AI_State (LoadedConversation->Get_AI_State ());
			conversation->Set_Is_Innate (LoadedConversation->Is_Innate ());
			conversation->Set_Is_Key (LoadedConversation->Is_Key ());
			conversation->Set_Probability (LoadedConversation->Get_Probability ());
		} else if (ok) {
			ConversationMgrClass::Add_Conversation (LoadedConversation);
			ConversationMgrClass::Reserve_Level_ID (id);
		}
		REF_PTR_RELEASE (LoadedConversation);
	} else if (conversation != NULL) {
		ConversationMgrClass::Remove_Conversation (conversation);
	}
	ConversationPageClass *page = ConversationPageClass::Get_Instance ();
	if (page != NULL && ::IsWindow (page->m_hWnd)) {
		page->Reload_Data ();
	}
	return ok;
}


static std::set<uint32>					SessionFiles;
static void		Look_At (KEY key, bool first);
static void		Refresh_Textures (const std::vector<std::string> &paths);
static const char *	Note_Thing (bool exists, const std::string &type, const std::string &name, ObjectStruct &object);


static const unsigned	MAX_SHARED_FILE	= 100 * 1024 * 1024;

static std::string
Lower_Path (std::string path)
{
	for (size_t index = 0; index < path.size (); index ++) {
		path[index] = (char)::tolower ((unsigned char)path[index]);
	}
	return path;
}


static uint32
File_Number (const std::string &path)
{
	std::string lower = Lower_Path (path);
	uint32 number = CRC_Memory ((const unsigned char *)lower.data (), (unsigned long)lower.size (), 0);
	return (number != 0) ? number : 1;
}


static std::string
Mod_Path (const std::string &path)
{
	return (LPCTSTR)::Get_File_Mgr ()->Make_Full_Path (path.c_str ());
}


static bool
Is_Shared_File (const std::string &path)
{
	static const char * const TYPES[] = { ".w3d", ".tga", ".dds", ".wav", ".mp3", ".ini" };
	static const char * const FOLDERS[] = { "levels\\", "presets\\", "editorcache\\", "scripts\\", "logs\\" };
	std::string lower = Lower_Path (path);
	if (lower.size () < 5 || lower.size () > 200 || lower[0] == '\\' || lower[0] == '.' ||
		lower.find ("..") != std::string::npos || lower.find ("\\.") != std::string::npos) {
		return false;
	}
	for (size_t index = 0; index < lower.size (); index ++) {
		if ((unsigned char)lower[index] < 32 || ::strchr ("/:*?\"<>|", lower[index]) != NULL) {
			return false;
		}
	}
	for (int folder = 0; folder < sizeof (FOLDERS) / sizeof (FOLDERS[0]); folder ++) {
		if (lower.compare (0, ::strlen (FOLDERS[folder]), FOLDERS[folder]) == 0) {
			return false;
		}
	}
	for (int type = 0; type < sizeof (TYPES) / sizeof (TYPES[0]); type ++) {
		if (lower.compare (lower.size () - 4, 4, TYPES[type]) == 0) {
			return true;
		}
	}
	return false;
}


static bool
Read_File (const std::string &full, std::string &data)
{
	HANDLE file = ::CreateFile (full.c_str (), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return false;
	}
	DWORD size = ::GetFileSize (file, NULL);
	DWORD done = 0;
	bool ok = (size <= MAX_SHARED_FILE);
	if (ok) {
		data.resize (size);
		ok = (size == 0) || (::ReadFile (file, &data[0], size, &done, NULL) && done == size);
	}
	::CloseHandle (file);
	return ok;
}


static unsigned
Data_Crc (const std::string &data)
{
	return CRC_Memory ((const unsigned char *)data.data (), (unsigned long)data.size (), 0);
}


static bool
File_Facts (const std::string &full, unsigned &size, unsigned __int64 &time)
{
	WIN32_FILE_ATTRIBUTE_DATA facts;
	if (!::GetFileAttributesEx (full.c_str (), GetFileExInfoStandard, &facts) || (facts.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
		return false;
	}
	size = (facts.nFileSizeHigh != 0) ? 0xFFFFFFFF : facts.nFileSizeLow;
	time = ((unsigned __int64)facts.ftLastWriteTime.dwHighDateTime << 32) | facts.ftLastWriteTime.dwLowDateTime;
	return true;
}


static void
List_Files (const std::string &folder)
{
	WIN32_FIND_DATA found;
	HANDLE find = ::FindFirstFile (Mod_Path (folder + "*").c_str (), &found);
	if (find == INVALID_HANDLE_VALUE) {
		return ;
	}
	do {
		std::string path = folder + found.cFileName;
		if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			if (found.cFileName[0] != '.' && Is_Shared_File (path + "\\a.ini")) {
				List_Files (path + "\\");
			}
		} else if (Is_Shared_File (path) && found.nFileSizeHigh == 0 && found.nFileSizeLow <= MAX_SHARED_FILE) {
			SharedFileStruct &file = Files[File_Number (path)];
			if (file.Path.empty ()) {
				file.Path = path;
			}
			file.Seen = true;
			unsigned size = found.nFileSizeLow;
			unsigned __int64 time = ((unsigned __int64)found.ftLastWriteTime.dwHighDateTime << 32) | found.ftLastWriteTime.dwLowDateTime;
			if (size == file.Size && time == file.Time) {
				file.NextTime = 0;
			} else if (size == file.NextSize && time == file.NextTime) {
				file.Ready = true;
			} else {
				file.NextSize = size;
				file.NextTime = time;
				FilesUnsettled = true;
			}
		}
	} while (::FindNextFile (find, &found));
	::FindClose (find);
	return ;
}


static bool
Check_File (SharedFileStruct &file)
{
	std::string data;
	std::string full = Mod_Path (file.Path);
	unsigned size = 0;
	unsigned __int64 time = 0;
	if (!File_Facts (full, size, time) || !Read_File (full, data)) {
		return false;
	}
	file.Size = size;
	file.Time = time;
	file.NextTime = 0;
	file.Crc = Data_Crc (data);
	return true;
}


static std::string
File_State (const SharedFileStruct &file)
{
	char text[32];
	::sprintf (text, "%u %u", file.Crc, file.Size);
	return text;
}


static void
Watch_Files (bool on)
{
	if (FileNotice != INVALID_HANDLE_VALUE) {
		::FindCloseChangeNotification (FileNotice);
		FileNotice = INVALID_HANDLE_VALUE;
	}
	if (on) {
		FileNotice = ::FindFirstChangeNotification (::Get_File_Mgr ()->Get_Base_Path (), TRUE,
			FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE);
	}
	return ;
}


static void
First_File_Look (void)
{
	Watch_Files (true);
	Files.clear ();
	List_Files ("");
	unsigned own = 0;
	std::map<uint32, SharedFileStruct>::iterator item = Files.begin ();
	while (item != Files.end ()) {
		if (!Check_File (item->second)) {
			Files.erase (item ++);
			continue;
		}
		item->second.Own = !ShareAllFiles && SessionFiles.count (item->first) == 0;
		if (item->second.Own) {
			own ++;
		} else {
			Look_At (Make_Key (THING_FILE, item->first), !ShareAllFiles);
			SessionFiles.insert (item->first);
		}
		++ item;
	}
	if (own > 0) {
		CString message;
		message.Format ("Shared session: %u files of your mod folder are not in the session. They stay as they are, and are shared once you change them or use them here.\r\n", own);
		::Output_Message (message);
	}
	FilesUnsettled = false;
	LastFileLook = ::GetTickCount ();
	return ;
}


static void
Say_Model_In_Use (const std::string &path)
{
	std::string file = Lower_Path (path.substr (path.find_last_of ('\\') + 1));
	if (file.size () < 5 || file.compare (file.size () - 4, 4, ".w3d") != 0) {
		return ;
	}
	std::map<PresetClass *, bool> uses;
	std::string first;
	int count = 0;
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		PresetClass *preset = node->Get_Preset ();
		if (preset == NULL || preset->Get_Definition () == NULL) {
			continue;
		}
		std::map<PresetClass *, bool>::iterator known = uses.find (preset);
		if (known == uses.end ()) {
			DefinitionClass *definition = preset->Get_Definition ();
			bool found = false;
			for (int index = 0; index < definition->Get_Parameter_Count () && !found; index ++) {
				ParameterClass *parameter = definition->Lock_Parameter (index);
				int phys_id = 0;
				if (parameter != NULL && parameter->Get_Type () == ParameterClass::TYPE_MODELDEFINITIONID) {
					phys_id = ((ModelDefParameterClass *)parameter)->Get_Value ();
				}
				definition->Unlock_Parameter (index);
				DefinitionClass *phys_def = (phys_id != 0) ? DefinitionMgrClass::Find_Definition ((uint32)phys_id, false) : NULL;
				if (phys_def != NULL && ::SuperClassID_From_ClassID (phys_def->Get_Class_ID ()) == CLASSID_PHYSICS) {
					std::string model = Lower_Path ((const char *)((PhysDefClass *)phys_def)->Get_Model_Name ());
					model = model.substr (model.find_last_of ('\\') + 1);
					found = (model == file || model + ".w3d" == file);
				}
			}
			known = uses.insert (std::make_pair (preset, found)).first;
		}
		if (known->second) {
			first = (count == 0) ? preset->Get_Name () : first;
			count ++;
		}
	}
	if (count > 0) {
		CString message;
		message.Format ("Shared session: the model file %s was deleted, but %d object%s of this level still use%s it (%s%s). They keep their places, but nobody will see them once the level is opened again. Put the file back in its folder to share it again.\r\n",
			path.c_str (), count, (count == 1) ? "" : "s", (count == 1) ? "s" : "", first.c_str (), (count == 1) ? "" : ", ...");
		::Output_Message (message);
	}
	return ;
}


static void
Scan_Files (bool first)
{
	if (first) {
		First_File_Look ();
		return ;
	}

	if (FileNotice != INVALID_HANDLE_VALUE && ::WaitForSingleObject (FileNotice, 0) == WAIT_OBJECT_0) {
		::FindNextChangeNotification (FileNotice);
		FilesUnsettled = true;
	}
	DWORD wait = (FileNotice == INVALID_HANDLE_VALUE) ? 5000 : 700;
	if ((!FilesUnsettled && FileNotice != INVALID_HANDLE_VALUE) || ::GetTickCount () - LastFileLook < wait) {
		return ;
	}
	LastFileLook = ::GetTickCount ();
	FilesUnsettled = false;
	std::map<uint32, SharedFileStruct>::iterator item;
	for (item = Files.begin (); item != Files.end (); ++ item) {
		item->second.Seen = false;
		item->second.Ready = false;
	}
	List_Files ("");
	item = Files.begin ();
	while (item != Files.end ()) {
		SharedFileStruct &file = item->second;
		KEY key = Make_Key (THING_FILE, item->first);
		if (!file.Seen) {
			file.Gone ++;
			if (file.Gone < 3) {
				FilesUnsettled = true;
			} else {
				std::map<KEY, ObjectStruct>::iterator object = Objects.find (key);
				if (object != Objects.end () && object->second.Exists) {
					object->second.Exists = false;
					object->second.Last.erase ();
					object->second.Dirty = true;
					Say_Model_In_Use (file.Path);
				}
				Files.erase (item ++);
				continue;
			}
		} else {
			file.Gone = 0;
			if (file.Ready) {
				unsigned crc = file.Crc;
				bool known = (file.Time != 0);
				if (!Check_File (file)) {
					FilesUnsettled = true;
				} else {
					if (!known || crc != file.Crc) {
						file.Own = false;
					}
					if (!file.Own) {
						Look_At (key, false);
					}
				}
			}
		}
		++ item;
	}
	return ;
}


static std::string
Keep_File (const std::string &path, bool move)
{
	std::string to;
	for (int number = 1; to.empty () || ::GetFileAttributes (to.c_str ()) != INVALID_FILE_ATTRIBUTES; number ++) {
		char text[48];
		::sprintf (text, "\\Replaced files (%d)\\", number);
		to = SessionFolder + text + path;
	}
	for (size_t slash = SessionFolder.size () + 1; (slash = to.find ('\\', slash)) != std::string::npos; slash ++) {
		::CreateDirectory (to.substr (0, slash).c_str (), NULL);
	}
	std::string from = Mod_Path (path);
	BOOL ok = move ? ::MoveFileEx (from.c_str (), to.c_str (), MOVEFILE_COPY_ALLOWED) : ::CopyFile (from.c_str (), to.c_str (), TRUE);
	return ok ? to : std::string ();
}


static bool
Take_File_Facts (const std::string &body, WantedFileStruct &wanted, std::string &hash)
{
	size_t line = body.find ('\n');
	char text[72] = { 0 };
	if (line == std::string::npos || ::sscanf (body.c_str () + line + 1, "%u %u %64[0-9a-f]", &wanted.Crc, &wanted.Size, text) != 3) {
		return false;
	}
	wanted.Path = body.substr (0, line);
	hash = text;
	return hash.size () == 64 && Is_Shared_File (wanted.Path);
}


static bool
Apply_File (KEY key, bool exists, const std::string &body)
{
	std::map<uint32, SharedFileStruct>::iterator item = Files.find ((uint32)key);
	WantedFiles.erase (key);

	if (!exists) {
		if (item != Files.end () && EditorLibraryShare_Is_Note (item->second.Path)) {
			::DeleteFile (Mod_Path (item->second.Path).c_str ());
			ArrivedNotes.push_back (item->second.Path);
			Files.erase (item);
		} else if (item != Files.end ()) {
			std::string kept = Keep_File (item->second.Path, true);
			if (kept.empty ()) {
				return false;
			}
			::Output_Message (("Shared session: " + item->second.Path + " was deleted; your copy is now " + kept + "\r\n").c_str ());
			Say_Model_In_Use (item->second.Path);
			Files.erase (item);
		}
		return true;
	}

	WantedFileStruct wanted;
	if (!Take_File_Facts (body, wanted, wanted.Hash) || File_Number (wanted.Path) != (uint32)key) {
		return false;
	}
	if (item != Files.end () && item->second.Crc == wanted.Crc && item->second.Size == wanted.Size) {
		item->second.Own = false;
		return true;
	}
	WantedFiles[key] = wanted;
	return true;
}


static void
Ask_For_Files (void)
{
	std::map<KEY, WantedFileStruct>::iterator item;
	for (item = WantedFiles.begin (); Live && item != WantedFiles.end () && AskedFiles.size () < 4; ++ item) {
		if (AskedFiles.insert (item->second.Hash).second) {
			Send_Frame ("want " + item->second.Hash, "");
		}
	}
	return ;
}


static bool
Is_Wanted_File (const std::string &data, const WantedFileStruct &wanted)
{
	return data.size () == wanted.Size && Data_Crc (data) == wanted.Crc &&
		UpdateCore::Sha256_Hex (data.data (), data.size ()) == wanted.Hash;
}


static void
Put_File (KEY key, const WantedFileStruct &wanted, const std::string &data)
{
	std::string error;
	if (!Is_Wanted_File (data, wanted)) {
		error = "it did not arrive whole";
	}

	ObjectStruct &object = Objects[key];
	SharedFileStruct &file = Files[(uint32)key];
	unsigned size = 0;
	unsigned __int64 time = 0;
	bool note = EditorLibraryShare_Is_Note (wanted.Path);
	if (error.empty () && !note && File_Facts (Mod_Path (wanted.Path), size, time) &&
		(file.Path.empty () || file.Own || file.Keep || size != file.Size || time != file.Time))
	{
		std::string kept = Keep_File (wanted.Path, false);
		if (kept.empty ()) {
			error = "your own version could not be kept first";
		} else {
			::Output_Message (("Shared session: your own " + wanted.Path + " was replaced by the session's; yours is kept as " + kept + "\r\n").c_str ());
		}
	}

	bool here = (::GetFileAttributes (Mod_Path (wanted.Path).c_str ()) != INVALID_FILE_ATTRIBUTES);
	if (error.empty () && EditorPresetFiles_Write (wanted.Path, data, error)) {
		if (here && !note) {
			ReplacedFiles.insert (wanted.Path);
		}
		file.Path = wanted.Path;
		file.Own = false;
		file.Keep = false;
		file.Gone = 0;
		file.Crc = wanted.Crc;
		file.Size = wanted.Size;
		file.NextTime = 0;
		File_Facts (Mod_Path (wanted.Path), size, file.Time);
		object.Exists = true;
		object.Dirty = false;
		object.Last = File_State (file);
		Note_Thing (true, "file", wanted.Path, object);
		(note ? ArrivedNotes : ArrivedFiles).push_back (wanted.Path);
		if (!EditorMesh_File ().empty () && Lower_Path (EditorMesh_File ()) == Lower_Path (Mod_Path (wanted.Path))) {
			::Output_Message (("Shared session: somebody else saved a new " + wanted.Path + " while you have it open for mesh editing. Open it again before you go on; saving now would replace theirs.\r\n").c_str ());
		}
	} else {
		if (file.Path.empty ()) {
			Files.erase ((uint32)key);
		}
		FailedCount ++;
		::Output_Message (("Shared session: " + wanted.Path + " could not be updated: " + error + "\r\n").c_str ());
	}
	return ;
}


static void
Take_File (const std::string &hash, const std::string &data)
{
	AskedFiles.erase (hash);
	std::map<KEY, WantedFileStruct>::iterator item = WantedFiles.begin ();
	while (item != WantedFiles.end ()) {
		if (item->second.Hash == hash) {
			Put_File (item->first, item->second, data);
			WantedFiles.erase (item ++);
		} else {
			++ item;
		}
	}
	return ;
}


static void
Finish_Files (void)
{
	if (ArrivedFiles.empty () || (!WantedFiles.empty () && ArrivedFiles.size () < 200)) {
		return ;
	}
	std::vector<std::string> paths;
	paths.swap (ArrivedFiles);
	int rebuilt = 0;
	bool restart_needed = false;
	Applying = true;
	EditorPresetFiles_Show (paths, ReplacedFiles, rebuilt, restart_needed);
	Applying = false;
	Refresh_Textures (paths);
	ReplacedFiles.clear ();
	CString message;
	message.Format ("Shared session: %u %s of the mod updated (%s%s), %d objects rebuilt.\r\n", (unsigned)paths.size (), (paths.size () == 1) ? "file" : "files",
		paths[0].c_str (), (paths.size () > 1) ? ", ..." : "", rebuilt);
	::Output_Message (message);
	if (restart_needed) {
		::Output_Message ("Shared session: a changed skeleton or animation shows after the editor is started again.\r\n");
	}
	return ;
}


static void
Share_Files_Of (PresetClass *preset)
{
	bool any = false;
	std::map<uint32, SharedFileStruct>::iterator item;
	for (item = Files.begin (); item != Files.end () && !any; ++ item) {
		any = item->second.Own;
	}
	if (!any) {
		return ;
	}
	std::vector<std::string> paths;
	EditorPresetFiles_Of (preset, paths);
	for (size_t index = 0; index < paths.size (); index ++) {
		item = Files.find (File_Number (paths[index]));
		if (item != Files.end () && item->second.Own) {
			item->second.Own = false;
			Look_At (Make_Key (THING_FILE, item->first), false);
		}
	}
	return ;
}


static const uint32	FIRST_TEXT			= 1000;
static const size_t	TEXTS_EACH_LOOK	= 1000;

struct TextStruct
{
	TextStruct (void) : Exists (false), Own (false), Crc (0) {}

	bool			Exists;
	bool			Own;
	unsigned		Crc;
	std::string	Name;
};

static std::vector<TextStruct>			Texts;
static std::map<uint32, TextStruct>	Categories;
static std::set<uint32>					SessionTexts;
static std::set<uint32>					SessionCategories;
static unsigned							OwnTexts			= 0;
static size_t								NextTextLook	= 0;
static bool									AllTexts			= false;
static bool									TextsTouched	= false;
static DWORD								TextsSince		= 0;
static bool									TextsKept		= false;
static bool									TextsApplied	= false;


static void
Thing_Changed (KEY key, bool exists, bool known, const char *type, const std::string &name, bool only_here = false)
{
	std::map<KEY, ObjectStruct>::iterator item = Objects.find (key);
	if (item == Objects.end ()) {
		item = Objects.insert (std::make_pair (key, ObjectStruct ())).first;
		item->second.Known = known;
	}
	item->second.OnlyHere |= only_here;
	if (item->second.Type.empty ()) {
		item->second.Type = type;
		item->second.Name = name;
	}
	item->second.Exists = exists;
	item->second.Dirty = true;
	return ;
}


static TextStruct &
Text_Slot (uint32 id)
{
	if (id - FIRST_TEXT >= Texts.size ()) {
		Texts.resize (id - FIRST_TEXT + 1);
	}
	return Texts[id - FIRST_TEXT];
}


static void
Share_Category (uint32 id)
{
	std::map<uint32, TextStruct>::iterator item = Categories.find (id);
	if (item != Categories.end () && item->second.Own) {
		item->second.Own = false;
		Thing_Changed (Make_Key (THING_CATEGORY, id), true, false, "category", item->second.Name, true);
	}
	return ;
}


static void
Share_Text (int id, int depth)
{
	TDBObjClass *text = (OwnTexts > 0 && id >= (int)FIRST_TEXT) ? CollabText::Find (id) : NULL;
	if (text == NULL || !Text_Slot (id).Own) {
		return ;
	}
	Text_Slot (id).Own = false;
	OwnTexts --;
	Thing_Changed (Make_Key (THING_TEXT, id), true, false, "text", CollabText::Name (text), true);
	Share_Category (text->TDBObjClass::Get_Category_ID ());
	StringTwiddlerClass *group = text->As_StringTwiddlerClass ();
	for (int index = 0; group != NULL && depth < 5 && index < group->Get_String_Count (); index ++) {
		Share_Text (((const StringTwiddlerClass *)group)->Get_String (index), depth + 1);
	}
	return ;
}


static void
Share_Texts_Of (KEY key)
{
	if (OwnTexts == 0) {
		return ;
	}
	if (Kind_Of (key) == THING_CONVERSATION) {
		ConversationClass *conversation = Find_Level_Conversation ((uint32)key);
		for (int index = 0; conversation != NULL && index < conversation->Get_Remark_Count (); index ++) {
			ConversationRemarkClass remark;
			if (conversation->Get_Remark_Info (index, remark)) {
				Share_Text (remark.Get_Text_ID (), 0);
			}
		}
		return ;
	}
	PresetClass *preset = PresetMgrClass::Find_Preset ((uint32)key);
	DefinitionClass *definition = (preset != NULL) ? preset->Get_Definition () : NULL;
	for (int index = 0; definition != NULL && index < definition->Get_Parameter_Count (); index ++) {
		ParameterClass *parameter = definition->Lock_Parameter (index);
		if (parameter != NULL && parameter->Get_Type () == ParameterClass::TYPE_STRINGSDB_ID) {
			Share_Text (((StringsDBEntryParameterClass *)parameter)->Get_Value (), 0);
		}
		definition->Unlock_Parameter (index);
	}
	return ;
}


static void
Look_At_Text (uint32 id, bool first)
{
	KEY key = Make_Key (THING_TEXT, id);
	TextStruct &slot = Text_Slot (id);
	TDBObjClass *text = CollabText::Find (id);
	if (text == NULL) {
		if (slot.Exists) {
			slot.Exists = false;
			if (slot.Own) {
				OwnTexts --;
			} else {
				Thing_Changed (key, false, true, "text", slot.Name);
			}
			slot.Own = false;
		}
		return ;
	}

	unsigned crc = Data_Crc (CollabText::Save (text));
	if (slot.Exists && slot.Crc == crc) {
		return ;
	}
	bool known = slot.Exists && !slot.Own;
	bool only_here = slot.Exists && slot.Own;
	std::string old_name = slot.Name;
	OwnTexts -= (slot.Exists && slot.Own) ? 1 : 0;
	slot.Exists = true;
	slot.Crc = crc;
	slot.Name = CollabText::Name (text);
	slot.Own = first && !ShareAllFiles && SessionTexts.count (id) == 0;
	OwnTexts += slot.Own ? 1 : 0;
	if (!first) {
		Thing_Changed (key, true, known, "text", known ? old_name : slot.Name, only_here);
		Share_Category (text->TDBObjClass::Get_Category_ID ());
	}
	return ;
}


static void
Scan_Texts (bool first)
{
	if (first) {
		Texts.clear ();
		Categories.clear ();
		OwnTexts = 0;
		NextTextLook = 0;
	}
	std::set<uint32> seen;
	for (int index = 0; index < TranslateDBClass::Get_Category_Count (); index ++) {
		TDBCategoryClass *category = TranslateDBClass::Get_Category (index);
		uint32 id = category->Get_ID ();
		std::string name = (const char *)category->Get_Name ();
		TextStruct &slot = Categories[id];
		if (!seen.insert (id).second || (slot.Exists && slot.Name == name)) {
			continue;
		}
		bool known = slot.Exists && !slot.Own;
		bool only_here = slot.Exists && slot.Own;
		std::string old_name = slot.Name;
		slot.Exists = true;
		slot.Name = name;
		slot.Own = first && !ShareAllFiles && SessionCategories.count (id) == 0;
		if (!first) {
			Thing_Changed (Make_Key (THING_CATEGORY, id), true, known, "category", known ? old_name : name, only_here);
		}
	}
	for (std::map<uint32, TextStruct>::iterator item = Categories.begin (); item != Categories.end (); ++ item) {
		if (item->second.Exists && seen.count (item->first) == 0) {
			item->second.Exists = false;
			if (!item->second.Own) {
				Thing_Changed (Make_Key (THING_CATEGORY, item->first), false, true, "category", item->second.Name);
			}
			item->second.Own = false;
		}
	}

	size_t count = (size_t)TranslateDBClass::Get_Object_Count ();
	if (count > Texts.size ()) {
		Texts.resize (count);
	}
	bool all = first || AllTexts;
	AllTexts = false;
	for (size_t index = 0; index < Texts.size (); index ++) {
		if (all || (index >= NextTextLook && index < NextTextLook + TEXTS_EACH_LOOK) ||
			Texts[index].Exists != (index < count && TranslateDBClass::Get_Object ((int)index) != NULL))
		{
			Look_At_Text (FIRST_TEXT + (uint32)index, first);
		}
	}
	NextTextLook = (NextTextLook + TEXTS_EACH_LOOK < Texts.size ()) ? NextTextLook + TEXTS_EACH_LOOK : 0;
	return ;
}


static void
Keep_Texts (void)
{
	if (TextsKept || ShareAllFiles) {
		return ;
	}
	TextsKept = true;
	std::string from = Mod_Path (STRINGS_DB_PATH);
	if (::GetFileAttributes (from.c_str ()) == INVALID_FILE_ATTRIBUTES) {
		return ;
	}
	BOOL ok = FALSE;
	std::string to;
	for (int number = 1; !ok && number < 1000; number ++) {
		char text[64];
		::sprintf (text, "\\Your texts before joining (%d).tdb", number);
		to = SessionFolder + text;
		ok = ::CopyFile (from.c_str (), to.c_str (), TRUE);
		if (!ok && ::GetLastError () != ERROR_FILE_EXISTS) {
			break;
		}
	}
	::Output_Message (ok ? ("Shared session: the session changes your text table. A copy of yours is in " + to + "\r\n").c_str () :
		"Shared session: no copy of your text table could be made.\r\n");
	return ;
}


static bool
Apply_Text (KEY key, bool exists, const std::string &body)
{
	Keep_Texts ();
	TextsApplied = true;
	TextsTouched = true;
	TextsSince = ::GetTickCount ();
	uint32 id = (uint32)key;

	if (Kind_Of (key) == THING_CATEGORY) {
		std::map<uint32, TextStruct>::iterator item = Categories.find (id);
		if (item != Categories.end () && item->second.Exists && item->second.Own && exists && item->second.Name != body) {
			::Output_Message (("Shared session: your own text category " + item->second.Name + " is now called " + body + ", as in the session.\r\n").c_str ());
		}

		std::vector<uint32> moved;
		for (size_t index = 0; !exists && index < Texts.size (); index ++) {
			TDBObjClass *text = CollabText::Find (FIRST_TEXT + (uint32)index);
			if (text != NULL && text->TDBObjClass::Get_Category_ID () == id) {
				moved.push_back (FIRST_TEXT + (uint32)index);
			}
		}
		if (!CollabText::Apply_Category (id, exists ? &body : NULL)) {
			return false;
		}
		for (size_t index = 0; index < moved.size (); index ++) {
			Text_Slot (moved[index]).Crc = Data_Crc (CollabText::Save (CollabText::Find (moved[index])));
		}
		TextStruct &slot = Categories[id];
		slot.Exists = exists;
		slot.Own = false;
		slot.Name = exists ? body : std::string ();
		return true;
	}

	unsigned twin = 0;
	if (!CollabText::Apply (id, exists ? &body : NULL, twin)) {
		return false;
	}
	TextStruct &slot = Text_Slot (id);
	TDBObjClass *text = CollabText::Find (id);
	CString message;
	if (slot.Exists && slot.Own) {
		OwnTexts --;
		message.Format ("Shared session: your own text %u, %s, is replaced by one of the session with the same number.\r\n", id, slot.Name.c_str ());
		::Output_Message (message);
	}
	slot.Own = false;
	slot.Exists = (text != NULL);
	if (text != NULL) {
		if (CollabText::Category_Index (text->TDBObjClass::Get_Category_ID ()) < 0) {
			text->TDBObjClass::Set_Category_ID (0);
		}
		slot.Name = CollabText::Name (text);
		slot.Crc = Data_Crc (CollabText::Save (text));
		if (twin != 0 && Joined) {
			message.Format ("Shared session: there are now two texts called %s, numbers %u and %u. Rename or delete one of them.\r\n", slot.Name.c_str (), twin, id);
			::Output_Message (message);
		}
	}
	return true;
}


static void
Write_Texts (bool now)
{
	if (TextsTouched && (now || ::GetTickCount () - TextsSince > 3000)) {
		TextsTouched = false;
		StringsMgrClass::Save_Translation_Database ();
	}
	return ;
}


enum { PART_SIZE = 0, PART_TEXTURE = 1, PART_SQUARE = 16, PART_BITS = 22 };

struct GroundStruct
{
	EditableHeightfieldClass *	Field;
	uint32							Number;
	std::vector<unsigned>		Squares;
	std::string						Textures[CollabGroundClass::TEXTURES];
};
struct RefreshStruct
{
	RefreshStruct (void) : Textures (false) {}
	std::set<int>	Squares;
	bool				Textures;
};
struct HeldGroundStruct
{
	bool				Exists;
	std::string		Body;
};

static std::vector<GroundStruct>										Grounds;
static std::map<EditableHeightfieldClass *, std::set<int> >	TouchedGround;
static std::map<EditableHeightfieldClass *, RefreshStruct>	StaleGround;
static std::map<KEY, HeldGroundStruct>								HeldGround;
static bool																	GroundConflict	= false;
static std::map<uint32, EditableHeightfieldClass *>				DeletedGround;


static KEY
Ground_Key (uint32 number, int part)
{
	return Make_Key (THING_GROUND, (number << PART_BITS) | (uint32)part);
}


static uint32
Ground_Number (KEY key)
{
	return (uint32)key >> PART_BITS;
}


static int
Ground_Part (KEY key)
{
	return (int)((uint32)key & ((1 << PART_BITS) - 1));
}


static std::string
Ground_Name (uint32 number)
{
	char name[32];
	::sprintf (name, "Heightfield %u", number);
	return name;
}


static GroundStruct *
Find_Ground (uint32 number)
{
	for (size_t index = 0; index < Grounds.size (); index ++) {
		if (Grounds[index].Number == number) {
			return &Grounds[index];
		}
	}
	return NULL;
}


static unsigned
Square_Crc (EditableHeightfieldClass *field, int square)
{
	std::string data;
	if (!CollabGroundClass::Save_Square (field, square, data)) {
		return 0;
	}
	unsigned crc = Data_Crc (data);
	return (crc != 0) ? crc : 1;
}


static void
Note_Texture (GroundStruct &ground, int slot)
{
	std::string name;
	ground.Textures[slot].erase ();
	CollabGroundClass::Localize_Texture (ground.Field, slot);
	CollabGroundClass::Save_Texture (ground.Field, slot, ground.Textures[slot], name);
	return ;
}


static void
Note_Ground (GroundStruct &ground)
{
	ground.Squares.resize (CollabGroundClass::Square_Count (ground.Field));
	for (size_t square = 0; square < ground.Squares.size (); square ++) {
		ground.Squares[square] = Square_Crc (ground.Field, (int)square);
	}
	for (int slot = 0; slot < CollabGroundClass::TEXTURES; slot ++) {
		Note_Texture (ground, slot);
	}
	return ;
}


static void
Share_Texture (const std::string &path)
{
	if (path.size () <= 4) {
		return ;
	}
	static const char * const TYPES[] = { ".tga", ".dds" };
	for (int type = 0; type < 2; type ++) {
		std::map<uint32, SharedFileStruct>::iterator item = Files.find (File_Number (path.substr (0, path.size () - 4) + TYPES[type]));
		if (item != Files.end () && item->second.Own) {
			item->second.Own = false;
			Look_At (Make_Key (THING_FILE, item->first), false);
		}
	}
	return ;
}


static uint32
New_Ground_Number (int index, bool first)
{
	uint32 number = index + 1;
	if (!first) {
		if (Lane < 0) {
			return 0;
		}
		number = LANES + Lane;
		while (Find_Ground (number) != NULL || HeldGround.count (Ground_Key (number, PART_TEXTURE)) != 0) {
			number += LANES;
		}
	}
	return (number < (1 << (32 - PART_BITS))) ? number : 0;
}


static bool			Save_Ground (KEY key, std::string &data);


static void
Hold_Ground (const GroundStruct &ground)
{
	HeldGround[Ground_Key (ground.Number, PART_TEXTURE)].Exists = false;
	for (int part = PART_TEXTURE; part < PART_SQUARE + (int)ground.Squares.size (); part ++) {
		std::string data;
		if (Save_Ground (Ground_Key (ground.Number, part), data)) {
			HeldGroundStruct &held = HeldGround[Ground_Key (ground.Number, part)];
			held.Exists = true;
			held.Body.swap (data);
		}
	}
	return ;
}


static void
Scan_Ground (bool first)
{
	std::set<EditableHeightfieldClass *> here;
	for (int index = 0; index < HeightfieldMgrClass::Get_Heightfield_Count (); index ++) {
		here.insert (HeightfieldMgrClass::Get_Heightfield (index));
	}
	for (size_t index = Grounds.size (); index -- > 0; ) {
		if (first || here.count (Grounds[index].Field) == 0) {
			if (!first) {
				if (HeightfieldUndoClass::Is_Kept (Grounds[index].Field)) {
					Hold_Ground (Grounds[index]);
					DeletedGround[Grounds[index].Number] = Grounds[index].Field;
				}
				Thing_Changed (Ground_Key (Grounds[index].Number, PART_SIZE), false, true, "heightfield", Ground_Name (Grounds[index].Number));
			}
			Grounds.erase (Grounds.begin () + index);
		}
	}

	for (int index = 0; index < HeightfieldMgrClass::Get_Heightfield_Count (); index ++) {
		EditableHeightfieldClass *field = HeightfieldMgrClass::Get_Heightfield (index);
		size_t known = 0;
		while (known < Grounds.size () && Grounds[known].Field != field) {
			known ++;
		}
		std::set<int> squares;
		if (known == Grounds.size ()) {
			GroundStruct ground;
			ground.Field = field;
			ground.Number = New_Ground_Number (index, first);
			if (ground.Number == 0) {
				continue;
			}
			Grounds.push_back (ground);
			if (first) {
				Note_Ground (Grounds.back ());
				continue;
			}
			Grounds.back ().Squares.resize (CollabGroundClass::Square_Count (field), 0);
			for (size_t square = 0; square < Grounds.back ().Squares.size (); square ++) {
				squares.insert ((int)square);
			}
			Thing_Changed (Ground_Key (ground.Number, PART_SIZE), true, false, "heightfield", Ground_Name (ground.Number));
		}

		GroundStruct &ground = Grounds[known];
		std::map<EditableHeightfieldClass *, std::set<int> >::iterator touched = TouchedGround.find (field);
		if (touched != TouchedGround.end ()) {
			squares.insert (touched->second.begin (), touched->second.end ());
			TouchedGround.erase (touched);
		}
		for (std::set<int>::iterator square = squares.begin (); square != squares.end (); ++ square) {
			unsigned crc = Square_Crc (field, *square);
			if (crc != ground.Squares[*square]) {
				ground.Squares[*square] = crc;
				Thing_Changed (Ground_Key (ground.Number, PART_SQUARE + *square), crc != 0, true, "heightfield", Ground_Name (ground.Number));
			}
		}
		for (int slot = 0; slot < CollabGroundClass::TEXTURES; slot ++) {
			std::string data, name;
			bool exists = CollabGroundClass::Save_Texture (field, slot, data, name);
			if (data != ground.Textures[slot]) {
				ground.Textures[slot] = data;
				Thing_Changed (Ground_Key (ground.Number, PART_TEXTURE + slot), exists, true, "heightfield", Ground_Name (ground.Number));
				Share_Texture (name);
			}
		}
	}

	for (std::map<EditableHeightfieldClass *, std::set<int> >::iterator item = TouchedGround.begin (); item != TouchedGround.end (); ) {
		if (here.count (item->first) == 0) {
			TouchedGround.erase (item ++);
		} else {
			++ item;
		}
	}
	return ;
}


static bool
Save_Ground (KEY key, std::string &data)
{
	GroundStruct *ground = Find_Ground (Ground_Number (key));
	if (ground == NULL) {
		return false;
	}
	int part = Ground_Part (key);
	if (part == PART_SIZE) {
		data = CollabGroundClass::Save_Size (ground->Field);
		return true;
	}
	if (part < PART_SQUARE) {
		std::string name;
		return part - PART_TEXTURE < CollabGroundClass::TEXTURES && CollabGroundClass::Save_Texture (ground->Field, part - PART_TEXTURE, data, name);
	}
	return part - PART_SQUARE < (int)ground->Squares.size () && CollabGroundClass::Save_Square (ground->Field, part - PART_SQUARE, data);
}


static bool
Apply_Ground_Part (GroundStruct &ground, int part, const std::string *body)
{
	if (part < PART_SQUARE) {
		int slot = part - PART_TEXTURE;
		if (slot < 0 || slot >= CollabGroundClass::TEXTURES) {
			return false;
		}
		if (body == NULL) {
			CollabGroundClass::Clear_Texture (ground.Field, slot);
		} else if (!CollabGroundClass::Apply_Texture (ground.Field, slot, *body)) {
			return false;
		}
		Note_Texture (ground, slot);
		StaleGround[ground.Field].Textures = true;
		HeightfieldUndoClass::Forget_Material (ground.Field, slot);
		return true;
	}
	int square = part - PART_SQUARE;
	if (square >= (int)ground.Squares.size () || !CollabGroundClass::Apply_Square (ground.Field, square, body)) {
		return false;
	}
	ground.Squares[square] = Square_Crc (ground.Field, square);
	StaleGround[ground.Field].Squares.insert (square);
	HeightfieldUndoClass::Forget_Square (ground.Field, square);
	return true;
}


static bool
Apply_Ground (KEY key, bool exists, const std::string &body)
{
	uint32 number = Ground_Number (key);
	int part = Ground_Part (key);
	GroundStruct *ground = Find_Ground (number);
	if (part != PART_SIZE) {
		if (ground != NULL) {
			return Apply_Ground_Part (*ground, part, exists ? &body : NULL);
		}
		HeldGroundStruct &held = HeldGround[key];
		held.Exists = exists;
		held.Body = body;
		return true;
	}

	if (!exists) {
		if (ground == NULL) {
			return true;
		}

		Hold_Ground (*ground);
		EditableHeightfieldClass *field = ground->Field;
		StaleGround.erase (field);
		TouchedGround.erase (field);
		Grounds.erase (Grounds.begin () + (ground - &Grounds[0]));
		HeightfieldMgrClass::Remove_Heightfield (field);
		return true;
	}

	if (ground != NULL) {
		return CollabGroundClass::Same_Size (ground->Field, body);
	}
	if (DeletedGround.count (number) != 0) {
		HeightfieldUndoClass::Forget_Kept (DeletedGround[number]);
		DeletedGround.erase (number);
	}
	GroundStruct made;
	made.Field = CollabGroundClass::Create (body);
	made.Number = number;
	if (made.Field == NULL) {
		return false;
	}
	Note_Ground (made);
	Grounds.push_back (made);
	bool ok = true;
	std::map<KEY, HeldGroundStruct>::iterator item = HeldGround.lower_bound (Ground_Key (number, 0));
	while (item != HeldGround.end () && Ground_Number (item->first) == number) {
		ok = Apply_Ground_Part (Grounds.back (), Ground_Part (item->first), item->second.Exists ? &item->second.Body : NULL) && ok;
		Objects[item->first].Exists = item->second.Exists;
		HeldGround.erase (item ++);
	}
	return ok;
}


static void
Finish_Ground (void)
{
	Applying = true;
	for (std::map<EditableHeightfieldClass *, RefreshStruct>::iterator item = StaleGround.begin (); item != StaleGround.end (); ++ item) {
		CollabGroundClass::Refresh (item->first, item->second.Squares, item->second.Textures);
	}
	Applying = false;
	StaleGround.clear ();
	GroundConflict = false;
	return ;
}


static void
Refresh_Textures (const std::vector<std::string> &paths)
{
	std::set<std::string> names;
	for (size_t index = 0; index < paths.size (); index ++) {
		names.insert (Lower_Path (paths[index].substr (0, paths[index].size () - 4)));
	}
	Applying = true;
	for (size_t index = 0; index < Grounds.size (); index ++) {
		for (int slot = 0; slot < CollabGroundClass::TEXTURES; slot ++) {
			std::string data, name;
			if (CollabGroundClass::Save_Texture (Grounds[index].Field, slot, data, name) && name.size () > 4 &&
				names.count (Lower_Path (name.substr (0, name.size () - 4))) != 0)
			{
				CollabGroundClass::Apply_Texture (Grounds[index].Field, slot, data);
				CollabGroundClass::Reload_Texture (Grounds[index].Field, slot);
			}
		}
	}
	Applying = false;
	return ;
}


static bool
Save_Thing (KEY key, bool comparing, std::string &data, std::string &type, std::string &name)
{
	uint32 id = (uint32)key;
	if (Kind_Of (key) == THING_SETTING) {
		data = Save_Setting (id, comparing);
		type = "setting";
		name = SETTING_NAMES[id];
		return true;
	}
	if (Kind_Of (key) == THING_CONVERSATION) {
		ConversationClass *conversation = Find_Level_Conversation (id);
		if (conversation != NULL) {
			data = Save_Conversation (conversation);
			type = "conversation";
			name = conversation->Get_Name ();
			return true;
		}
	}
	if (Kind_Of (key) == THING_PRESET) {
		PresetClass *preset = PresetMgrClass::Find_Preset (id);
		if (preset != NULL) {
			data = Save_Preset (preset, comparing);
			type = "preset";
			name = preset->Get_Name ();
			return true;
		}
	}
	if (Kind_Of (key) == THING_TEXT) {
		TDBObjClass *text = CollabText::Find (id);
		if (text != NULL) {
			data = CollabText::Save (text);
			type = "text";
			name = CollabText::Name (text);
			return true;
		}
	}
	if (Kind_Of (key) == THING_CATEGORY) {
		int index = CollabText::Category_Index (id);
		if (index >= 0) {
			data = name = (const char *)TranslateDBClass::Get_Category (index)->Get_Name ();
			type = "category";
			return true;
		}
	}
	if (Kind_Of (key) == THING_GROUND) {
		type = "heightfield";
		name = Ground_Name (Ground_Number (key));
		return Save_Ground (key, data);
	}
	if (Kind_Of (key) == THING_FILE) {
		std::map<uint32, SharedFileStruct>::iterator item = Files.find (id);
		if (item != Files.end ()) {
			type = "file";
			name = item->second.Path;
			if (comparing) {
				data = File_State (item->second);
				return true;
			}
			std::string content;
			if (Read_File (Mod_Path (item->second.Path), content)) {
				item->second.Crc = Data_Crc (content);
				item->second.Size = (unsigned)content.size ();
				Objects[key].Last = File_State (item->second);
				data = item->second.Path + "\n" + Objects[key].Last + "\n" + content;
				return true;
			}
		}
	}
	return false;
}


static const char *
Note_Thing (bool exists, const std::string &type, const std::string &name, ObjectStruct &object)
{
	if (!exists) {
		object.Known = false;
		return "delete";
	}
	const char *what = !object.Known ? (object.OnlyHere ? "share" : "add") : (object.Name != name) ? "rename" : "edit";
	object.Known = true;
	object.OnlyHere = false;
	object.Type = type;
	object.Name = name;
	return what;
}


static bool
Apply_Thing (KEY key, bool exists, std::string &body)
{
	Applying = true;
	bool ok = false;
	if (Kind_Of (key) == THING_SETTING) {
		ok = exists && Apply_Setting ((int)key, body);
		::Get_Scene_Editor ()->Get_Undo_Mgr ().Forget_Setting (UNDO_DATA_SETTING, (uint32)key);
	} else if (Kind_Of (key) == THING_CONVERSATION) {
		ok = Apply_Conversation ((uint32)key, exists, body);
		::Get_Scene_Editor ()->Get_Undo_Mgr ().Forget_Setting (UNDO_DATA_CONVERSATION, (uint32)key);
	} else if (Kind_Of (key) == THING_PRESET) {
		if (OwnPresets.erase ((uint32)key) != 0) {
			CString message;
			message.Format ("Shared session: your own preset %u is replaced by one of the session with the same number.\r\n", (uint32)key);
			::Output_Message (message);
		}
		ok = Apply_Preset ((uint32)key, exists, body);
		Preset_Undo_Forget ((uint32)key);
	} else if (Kind_Of (key) == THING_FILE) {
		ok = Apply_File (key, exists, body);
	} else if (Kind_Of (key) == THING_TEXT || Kind_Of (key) == THING_CATEGORY) {
		ok = Apply_Text (key, exists, body);
	} else if (Kind_Of (key) == THING_GROUND) {
		ok = Apply_Ground (key, exists, body);
	}
	Applying = false;
	::Set_Modified ();
	if (ok) {
		AppliedCount ++;
	} else {
		FailedCount ++;
	}

	ObjectStruct &object = Objects[key];
	std::string type, name;
	object.Last.erase ();
	object.Before.erase ();
	object.Exists = Save_Thing (key, true, object.Last, type, name);
	if (Kind_Of (key) >= THING_TEXT) {
		object.Last.erase ();
	}
	Note_Thing (object.Exists, type, name, object);
	object.Dirty = false;
	return ok;
}


static void
Look_At (KEY key, bool first)
{
	std::string now, type, name;
	if (!Save_Thing (key, true, now, type, name)) {
		return ;
	}
	ObjectStruct &object = Objects[key];
	object.Scan = ScanNumber;
	if (!object.Exists || now != object.Last) {
		if (Kind_Of (key) == THING_PRESET && object.Exists && !first && !object.Dirty) {
			object.Before = object.Last;
		}
		object.Exists = true;
		object.Last.swap (now);
		if (first) {
			Note_Thing (true, type, name, object);
		}
		object.Dirty = object.Dirty || !first;
	}
	return ;
}


static void
Scan_Things (bool first)
{
	for (int setting = 1; setting < SETTING_END; setting ++) {
		Look_At (Make_Key (THING_SETTING, setting), first);
	}

	const int category = ConversationMgrClass::CATEGORY_LEVEL;
	for (int index = 0; index < ConversationMgrClass::Get_Conversation_Count (category); index ++) {
		ConversationClass *conversation = ConversationMgrClass::Peek_Conversation (category, index);
		if (conversation == NULL) {
			continue;
		}
		uint32 id = (uint32)conversation->Get_ID ();
		ConversationMgrClass::Reserve_Level_ID (id);
		std::map<KEY, ObjectStruct>::iterator known = Objects.find (Make_Key (THING_CONVERSATION, id));
		if (!first && Lane >= 0 && (known == Objects.end () || !known->second.Exists) && (int)(id % LANES) != Lane) {

			do {
				id ++;
			} while ((int)(id % LANES) != Lane || Find_Level_Conversation (id) != NULL);
			conversation->Set_ID (id);
			ConversationMgrClass::Reserve_Level_ID (id);
		}
		Look_At (Make_Key (THING_CONVERSATION, id), first);
	}
	return ;
}


enum { CHUNKID_PRESET_INFO = 1, CHUNKID_PRESET_TEXT, CHUNKID_PRESET_DEFINITION, CHUNKID_PRESET_CLASS, CHUNKID_PRESET_VALUES, CHUNKID_PRESET_NODES };


static std::string
Save_Preset (PresetClass *preset, bool comparing)
{
	CollabMemoryFileClass file;
	ChunkSaveClass csave (&file);
	csave.Begin_Chunk (CHUNKID_COLLAB);

	uint32 info[3];
	info[0] = preset->Get_ID ();
	info[1] = (preset->Get_Parent () != NULL) ? preset->Get_Parent ()->Get_ID () : 0;
	info[2] = preset->Get_IsTemporary () ? 1 : 0;
	csave.Begin_Chunk (CHUNKID_PRESET_INFO);
	csave.Write (info, sizeof (info));
	csave.End_Chunk ();

	std::string text;
	Add_Text (text, preset->Get_Comments ());
	STRING_LIST files;
	preset->Get_Manual_Dependencies (files);
	for (int index = 0; index < files.Count (); index ++) {
		Add_Text (text, files[index]);
	}
	csave.Begin_Chunk (CHUNKID_PRESET_TEXT);
	csave.Write (text.data (), (uint32)text.size ());
	csave.End_Chunk ();

	DEFINITION_LIST definitions;
	preset->Collect_Definitions (definitions);
	for (int index = 0; index < definitions.Count (); index ++) {
		if (definitions[index] == NULL) {
			continue;
		}
		csave.Begin_Chunk (CHUNKID_PRESET_DEFINITION);
		uint32 class_id = definitions[index]->Get_Class_ID ();
		csave.Begin_Chunk (CHUNKID_PRESET_CLASS);
		csave.Write (&class_id, sizeof (class_id));
		csave.End_Chunk ();
		csave.Begin_Chunk (CHUNKID_PRESET_VALUES);
		definitions[index]->Save (csave);
		csave.End_Chunk ();
		csave.End_Chunk ();
	}

	if (preset->Get_Node_List ().Count () > 0) {
		Comparing = comparing;
		csave.Begin_Chunk (CHUNKID_PRESET_NODES);
		NodeMgrClass::Save_Node_List (csave, preset->Get_Node_List ());
		csave.End_Chunk ();
		Comparing = false;
	}

	csave.End_Chunk ();
	return file.Data;
}


static void
Load_Preset (ChunkLoadClass &cload, LoadedPresetStruct &preset)
{
	bool have_info = false;
	while (cload.Open_Chunk ()) {
		if (cload.Cur_Chunk_ID () == CHUNKID_PRESET_INFO) {
			have_info = (cload.Read (preset.Info, sizeof (preset.Info)) == sizeof (preset.Info));

		} else if (cload.Cur_Chunk_ID () == CHUNKID_PRESET_TEXT) {
			std::string text (cload.Cur_Chunk_Length (), '\0');
			if (!text.empty ()) {
				cload.Read (&text[0], (uint32)text.size ());
			}
			size_t position = 0;
			preset.Comments = Take_Text (text, position);
			while (position < text.size ()) {
				preset.Files.push_back (Take_Text (text, position));
			}

		} else if (cload.Cur_Chunk_ID () == CHUNKID_PRESET_DEFINITION) {
			DefinitionClass *definition = NULL;
			while (cload.Open_Chunk ()) {
				if (cload.Cur_Chunk_ID () == CHUNKID_PRESET_CLASS) {
					uint32 class_id = 0;
					cload.Read (&class_id, sizeof (class_id));
					DefinitionFactoryClass *factory = DefinitionFactoryMgrClass::Find_Factory (class_id);
					definition = (factory != NULL) ? factory->Create () : NULL;
				} else if (cload.Cur_Chunk_ID () == CHUNKID_PRESET_VALUES && definition != NULL) {
					definition->Load (cload);
					preset.Definitions.push_back (definition);
				}
				cload.Close_Chunk ();
			}
			preset.Ok = preset.Ok && (definition != NULL);

		} else if (cload.Cur_Chunk_ID () == CHUNKID_PRESET_NODES && !SkipPresetNodes) {
			NodeMgrClass::Load_Node_List (cload, preset.Nodes);
		}
		cload.Close_Chunk ();
	}
	preset.Ok = preset.Ok && have_info;
	return ;
}


static std::string
Number_Text (int number)
{
	char text[16];
	::sprintf (text, "%d", number);
	return text;
}


static std::string
Parameter_Words (ParameterClass *parameter)
{
	std::string text;
	int id = 0;
	ParameterClass::Type type = parameter->Get_Type ();
	if (type == ParameterClass::TYPE_ENUM) {
		EnumParameterClass *list = (EnumParameterClass *)parameter;
		for (int index = 0; index < list->Get_Count (); index ++) {
			if (list->Get_Entry_Value (index) == list->Get_Selected_Value ()) {
				return list->Get_Entry_Name (index);
			}
		}
	} else if (type == ParameterClass::TYPE_STRINGSDB_ID) {
		id = ((StringsDBEntryParameterClass *)parameter)->Get_Value ();
		TDBObjClass *entry = CollabText::Find (id);
		return (id == 0) ? std::string ("none") : (entry != NULL) ? CollabText::Name (entry) : "text " + Number_Text (id);
	} else if (type == ParameterClass::TYPE_SCRIPT) {
		ScriptParameterClass *script = (ScriptParameterClass *)parameter;
		return std::string (script->Get_Script_Name ()) + " (" + script->Get_Params () + ")";
	} else if (type == ParameterClass::TYPE_SCRIPTLIST) {
		ScriptListParameterClass *list = (ScriptListParameterClass *)parameter;
		for (int index = 0; index < list->Get_Name_List ().Count (); index ++) {
			text += (index > 0) ? ", " : "";
			text += (const char *)list->Get_Name_List ()[index];
			if (index < list->Get_Param_List ().Count ()) {
				text += std::string (" (") + (const char *)list->Get_Param_List ()[index] + ")";
			}
		}
		return text;
	} else if (type == ParameterClass::TYPE_FILENAMELIST) {
		DynamicVectorClass<StringClass> &list = ((FilenameListParameterClass *)parameter)->Get_List ();
		for (int index = 0; index < list.Count (); index ++) {
			text += (index > 0) ? ", " : "";
			text += (const char *)list[index];
		}
		return text;
	} else if (type == ParameterClass::TYPE_DEFINITIONIDLIST) {
		DynamicVectorClass<int> &list = ((DefIDListParameterClass *)parameter)->Get_List ();
		for (int index = 0; index < list.Count (); index ++) {
			DefinitionClass *definition = DefinitionMgrClass::Find_Definition (list[index], false);
			text += (index > 0) ? ", " : "";
			text += (definition != NULL) ? std::string (definition->Get_Name ()) : Number_Text (list[index]);
		}
		return text;
	} else if (Preset_Get_Definition_Id (parameter, id)) {
		DefinitionClass *definition = (id != 0) ? DefinitionMgrClass::Find_Definition (id, false) : NULL;
		return (id == 0) ? std::string ("none") : (definition != NULL) ? std::string (definition->Get_Name ()) : "number " + Number_Text (id);
	}
	Preset_Parameter_To_Text (parameter, text);
	return text;
}


static void
Load_Preset_Settings (std::string &data, LoadedPresetStruct &loaded)
{
	loaded.Ok = true;
	RAMFileClass file (&data[0], (int)data.size ());
	file.Open (RAMFileClass::READ);
	ChunkLoadClass cload (&file);
	LoadingPreset = &loaded;
	SkipPresetNodes = true;
	SaveLoadSystemClass::Load (cload);
	SkipPresetNodes = false;
	LoadingPreset = NULL;
	return ;
}


static std::string
Preset_Differences (std::string &before, std::string &after)
{
	std::string lines;
	LoadedPresetStruct loaded[2];
	Load_Preset_Settings (before, loaded[0]);
	Load_Preset_Settings (after, loaded[1]);
	std::set<std::string> names;
	size_t count = min (loaded[0].Definitions.size (), loaded[1].Definitions.size ());
	for (size_t which = 0; which < count && loaded[0].Ok && loaded[1].Ok; which ++) {
		DefinitionClass *old = loaded[0].Definitions[which];
		DefinitionClass *now = loaded[1].Definitions[which];
		if (old->Get_Class_ID () != now->Get_Class_ID () || old->Get_Parameter_Count () != now->Get_Parameter_Count ()) {
			continue;
		}
		for (int index = 0; index < now->Get_Parameter_Count () && names.size () < 300; index ++) {

			std::string part[3];
			ParameterClass *parameter = old->Lock_Parameter (index);
			part[1] = Parameter_Words (parameter);
			old->Unlock_Parameter (index);
			parameter = now->Lock_Parameter (index);
			part[0] = std::string ((which > 0) ? "Physics: " : "") + parameter->Get_Name ();
			part[2] = Parameter_Words (parameter);
			ParameterClass::Type type = parameter->Get_Type ();
			now->Unlock_Parameter (index);
			if (part[1] == part[2] || type == ParameterClass::TYPE_SEPARATOR || type == ParameterClass::TYPE_MODELDEFINITIONID) {
				continue;
			}
			if (!names.insert (part[0]).second) {
				part[0] += " (" + Number_Text (index) + ")";
				names.insert (part[0]);
			}
			for (int column = 0; column < 3; column ++) {
				part[column].resize (min (part[column].size (), (size_t)200));
				for (size_t letter = 0; letter < part[column].size (); letter ++) {
					if ((unsigned char)part[column][letter] < 32) {
						part[column][letter] = ' ';
					}
				}
				lines += part[column] + ((column < 2) ? "\t" : "\n");
			}
		}
	}
	for (int side = 0; side < 2; side ++) {
		for (size_t index = 0; index < loaded[side].Definitions.size (); index ++) {
			delete loaded[side].Definitions[index];
		}
	}
	return lines;
}


static bool
Apply_Preset (uint32 id, bool exists, std::string &data)
{
	PresetClass *preset = PresetMgrClass::Find_Preset (id);
	PresetsTouched = true;
	PresetMgrClass::Set_Presets_Dirty ();

	if (!exists) {
		if (preset != NULL) {
			TempsTouched = TempsTouched || preset->Get_IsTemporary ();
			preset->Set_Parent (NULL);
			PresetMgrClass::Remove_Preset (preset);
			DefinitionMgrClass::Unregister_Definition (preset->Get_Definition ());
		}
		return true;
	}

	LoadedPresetStruct loaded;
	loaded.Ok = true;
	RAMFileClass file (&data[0], (int)data.size ());
	file.Open (RAMFileClass::READ);
	ChunkLoadClass cload (&file);
	LoadingPreset = &loaded;
	SaveLoadSystemClass::Load (cload);
	LoadingPreset = NULL;
	if (!loaded.Ok || loaded.Definitions.empty () || loaded.Info[0] != id || loaded.Definitions[0]->Get_ID () != id) {
		return false;
	}

	for (size_t index = 0; index < loaded.Definitions.size (); index ++) {
		DefinitionClass *old = DefinitionMgrClass::Find_Definition (loaded.Definitions[index]->Get_ID (), false);
		if (old != NULL) {
			DefinitionMgrClass::Unregister_Definition (old);
		}
		DefinitionMgrClass::Register_Definition (loaded.Definitions[index]);
	}

	bool is_new = (preset == NULL);
	if (is_new) {
		preset = new PresetClass;
	}
	preset->Set_Parent (NULL);
	preset->Set_Definition (loaded.Definitions[0]);
	preset->Set_Comments (loaded.Comments.c_str ());
	preset->Set_IsTemporary (loaded.Info[2] != 0);
	STRING_LIST files;
	for (size_t index = 0; index < loaded.Files.size (); index ++) {
		files.Add (loaded.Files[index].c_str ());
	}
	preset->Set_Manual_Dependencies (files);
	if (is_new) {
		PresetMgrClass::Add_Preset (preset);
	}
	PresetClass *parent = (loaded.Info[1] != 0 && loaded.Info[1] != id) ? PresetMgrClass::Find_Preset (loaded.Info[1]) : NULL;
	Orphans.erase (id);
	if (parent != NULL) {
		preset->Set_Parent (parent);
		parent->Add_Child_Preset (id);
	} else if (loaded.Info[1] != 0) {
		Orphans[id] = loaded.Info[1];
	}

	for (std::map<uint32, uint32>::iterator orphan = Orphans.begin (); orphan != Orphans.end (); ) {
		PresetClass *child = (orphan->second == id) ? PresetMgrClass::Find_Preset (orphan->first) : NULL;
		if (child != NULL) {
			child->Set_Parent (preset);
			preset->Add_Child_Preset (orphan->first);
			Objects[Make_Key (THING_PRESET, orphan->first)].Last = Save_Preset (child, true);
		}
		if (orphan->second == id) {
			orphan = Orphans.erase (orphan);
		} else {
			++ orphan;
		}
	}

	preset->Free_Node_List ();
	for (int index = 0; index < loaded.Nodes.Count (); index ++) {
		preset->Get_Node_List ().Add (loaded.Nodes[index]);
	}
	if (preset->Get_IsTemporary ()) {
		TempsTouched = true;
	} else {
		PresetMgrClass::Add_Dirty_Preset (id);
	}

	std::vector<NodeClass *> nodes;
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		if (node->Get_Preset () == preset) {
			nodes.push_back (node);
		}
	}
	if (!nodes.empty ()) {
		NodeMgrClass::Reload_Nodes (preset);
		for (size_t index = 0; index < nodes.size (); index ++) {
			std::map<KEY, ObjectStruct>::iterator found = Objects.find (nodes[index]->Get_ID ());
			if (found != Objects.end () && found->second.Exists) {
				found->second.Last = Save_Object (nodes[index], true);
			}
		}
	}
	return true;
}


static void
Finish_Presets (void)
{
	PresetsFormClass *form = ::Get_Presets_Form ();
	if (form != NULL && PresetsTouched) {
		form->Refresh_Presets ();
	}
	if (form != NULL && TempsTouched) {
		form->Save_Temp_Presets ();
	}
	PresetsTouched = false;
	TempsTouched = false;
	return ;
}


static void
Share_Preset (uint32 id)
{
	for (int depth = 0; depth < 100 && OwnPresets.erase (id) != 0; depth ++) {
		PresetClass *preset = PresetMgrClass::Find_Preset (id);
		if (preset == NULL) {
			break;
		}
		Look_At (Make_Key (THING_PRESET, id), false);
		Share_Files_Of (preset);
		Share_Texts_Of (Make_Key (THING_PRESET, id));
		id = (preset->Get_Parent () != NULL) ? preset->Get_Parent ()->Get_ID () : 0;
	}
	return ;
}


static void
Scan_Presets (bool first)
{
	std::map<KEY, ObjectStruct>::iterator item;
	if (first || PresetMgrClass::Get_List_Version () != PresetListVersion) {
		PresetListVersion = PresetMgrClass::Get_List_Version ();
		for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
			uint32 id = preset->Get_ID ();
			if (OwnPresets.count (id) != 0) {
				continue;
			}
			item = Objects.find (Make_Key (THING_PRESET, id));
			if (first || item == Objects.end () || !item->second.Exists) {
				Look_At (Make_Key (THING_PRESET, id), first);
			}
		}
		for (item = Objects.lower_bound (Make_Key (THING_PRESET, 0)); item != Objects.end () && Kind_Of (item->first) == THING_PRESET; ++ item) {
			ObjectStruct &object = item->second;
			if (object.Exists && PresetMgrClass::Find_Preset ((uint32)item->first) == NULL) {
				object.Exists = false;
				object.Dirty = true;
			}
		}
	}
	if (first) {
		return ;
	}

	std::set<uint32> changed;
	changed.swap (ChangedPresets);
	for (item = Objects.lower_bound (Make_Key (THING_PRESET, TEMP_DEF_ID_START)); item != Objects.end () && Kind_Of (item->first) == THING_PRESET; ++ item) {
		changed.insert ((uint32)item->first);
	}
	for (std::set<uint32>::iterator id = changed.begin (); id != changed.end (); ++ id) {
		item = Objects.find (Make_Key (THING_PRESET, *id));
		if (item != Objects.end () && item->second.Exists) {
			Look_At (item->first, false);
		}
	}

	item = Objects.lower_bound (max (NextPresetLook, Make_Key (THING_PRESET, 0)));
	for (int count = 0; count < 150; count ++, ++ item) {
		if (item == Objects.end () || Kind_Of (item->first) != THING_PRESET) {
			NextPresetLook = 0;
			break;
		}
		NextPresetLook = item->first + 1;
		if (item->second.Exists) {
			Look_At (item->first, false);
		}
	}
	return ;
}


static void
Add_Entry (std::string &all, KEY key, uint32 preset_id, const std::string &data)
{
	unsigned entry[5];
	entry[0] = (unsigned)key;
	entry[1] = (unsigned)(key >> 32);
	entry[2] = preset_id;
	entry[3] = Data_Crc (data);
	entry[4] = (unsigned)data.size ();
	Add_Bytes (all, entry, sizeof (entry));
	all += data;
	return ;
}


static void
Add_Everything (std::string &all)
{
	for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
		Add_Entry (all, Make_Key (THING_PRESET, preset->Get_ID ()), 0, Save_Preset (preset, true));
	}
	std::set<uint32> seen;
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		if (node->Needs_Save () && !node->Is_Proxied () && node->Get_ID () < SCRATCH_FIRST_ID && seen.insert (node->Get_ID ()).second) {
			Add_Entry (all, node->Get_ID (), node->Get_Preset_ID (), Save_Object (node, false));
		}
	}
	for (int setting = 1; setting < SETTING_END; setting ++) {
		Add_Entry (all, Make_Key (THING_SETTING, setting), 0, Save_Setting (setting, false));
	}
	for (int index = 0; index < ConversationMgrClass::Get_Conversation_Count (); index ++) {
		ConversationClass *conversation = ConversationMgrClass::Peek_Conversation (index);
		if (conversation != NULL && Find_Level_Conversation (conversation->Get_ID ()) == conversation) {
			Add_Entry (all, Make_Key (THING_CONVERSATION, conversation->Get_ID ()), 0, Save_Conversation (conversation));
		}
	}
	if (ServerKinds < THING_END) {
		return ;
	}

	Add_Entry (all, Make_Key (THING_GROUND, 0), 0, "1");
	for (int index = 0; index < TranslateDBClass::Get_Category_Count (); index ++) {
		TDBCategoryClass *category = TranslateDBClass::Get_Category (index);
		Add_Entry (all, Make_Key (THING_CATEGORY, category->Get_ID ()), 0, (const char *)category->Get_Name ());
	}
	for (int index = 0; index < TranslateDBClass::Get_Object_Count (); index ++) {
		TDBObjClass *text = TranslateDBClass::Get_Object (index);
		if (text != NULL) {
			Add_Entry (all, Make_Key (THING_TEXT, FIRST_TEXT + index), 0, CollabText::Save (text));
		}
	}
	for (int index = 0; index < HeightfieldMgrClass::Get_Heightfield_Count (); index ++) {
		EditableHeightfieldClass *field = HeightfieldMgrClass::Get_Heightfield (index);
		std::string data, name;
		Add_Entry (all, Ground_Key (index + 1, PART_SIZE), 0, CollabGroundClass::Save_Size (field));
		for (int slot = 0; slot < CollabGroundClass::TEXTURES; slot ++) {
			if (CollabGroundClass::Save_Texture (field, slot, data, name)) {
				Add_Entry (all, Ground_Key (index + 1, PART_TEXTURE + slot), 0, data);
			}
		}
		for (int square = 0; square < CollabGroundClass::Square_Count (field); square ++) {
			if (CollabGroundClass::Save_Square (field, square, data)) {
				Add_Entry (all, Ground_Key (index + 1, PART_SQUARE + square), 0, data);
			}
		}
	}
	return ;
}


static void
Send_Change (KEY id, const ObjectStruct &object)
{
	if (!object.SentDetail.empty ()) {
		char header[64];
		::sprintf (header, "detail %I64u %u", id, object.InFlight);
		Send_Frame (header, object.SentDetail);
	}
	Send_Frame (object.SentHeader, object.SentBody);
	return ;
}


static void
Send_Object (KEY id, ObjectStruct &object)
{
	char header[128];
	object.InFlight = NextChange ++;
	object.Dirty = false;
	object.SentBody.erase ();
	object.SentDetail.erase ();

	const char *what = NULL;
	if (Kind_Of (id) != THING_OBJECT) {
		std::string type, name;
		bool exists = object.Exists && Save_Thing (id, false, object.SentBody, type, name);
		if (exists) {
			::sprintf (header, "put %I64u %u %u 0", id, object.Version, object.InFlight);
			if (Kind_Of (id) == THING_PRESET && !object.Before.empty ()) {
				object.SentDetail = Preset_Differences (object.Before, object.SentBody);
			}
		} else {
			::sprintf (header, "del %I64u %u %u", id, object.Version, object.InFlight);
			if (Kind_Of (id) == THING_PRESET) {
				object.SentBody.swap (object.Last);
			}
		}
		object.Before.erase ();
		what = Note_Thing (exists, type, name, object);
		if (Kind_Of (id) == THING_FILE && ShareAllFiles && exists && object.Version == 0 && SessionFiles.erase ((uint32)id) != 0) {
			what = "start";
		}
		GroundStruct *ground = (Kind_Of (id) == THING_GROUND) ? Find_Ground (Ground_Number (id)) : NULL;
		if (ground != NULL) {
			int square = Ground_Part (id) - PART_SQUARE;
			object.Place = CollabGroundClass::Square_Center (ground->Field, (square >= 0) ? square : (int)ground->Squares.size () / 2);
			if (Ground_Part (id) != PART_SIZE) {
				what = "edit";
			}
		}
	} else {
		NodeClass *node = object.Exists ? NodeMgrClass::Find_Node ((uint32)id) : NULL;
		if (node != NULL) {
			object.SentBody = Save_Object (node, false);
			::sprintf (header, "put %I64u %u %u %u", id, object.Version, object.InFlight, node->Get_Preset_ID ());
		} else {
			::sprintf (header, "del %I64u %u %u", id, object.Version, object.InFlight);
		}
		what = Note_Object (node, object);
	}
	char place[128];
	::sprintf (place, " %.2f %.2f %.2f", object.Place.X, object.Place.Y, object.Place.Z);
	object.SentHeader = std::string (header) + " " + what + " " + Encode (object.Type) + " " + Encode (object.Name.substr (0, 70)) + place;
	SentCount ++;
	Send_Change (id, object);
	return ;
}


static void
Scan_Level (bool first)
{
	LARGE_INTEGER frequency, start, stop;
	::QueryPerformanceFrequency (&frequency);
	::QueryPerformanceCounter (&start);

	ScanNumber ++;
	DuplicateCount = 0;
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		if (!node->Needs_Save () || node->Is_Proxied () || node->Get_ID () >= SCRATCH_FIRST_ID) {
			continue;
		}

		ObjectStruct &object = Objects[node->Get_ID ()];
		if (object.Scan == ScanNumber) {
			DuplicateCount ++;
			continue;
		}
		object.Scan = ScanNumber;

		std::string now = Save_Object (node, true);
		if (!object.Exists || now != object.Last) {
			object.Exists = true;
			object.Last.swap (now);
			if (first) {
				Note_Object (node, object);
			}
			object.Dirty = object.Dirty || !first;
		}
	}

	Scan_Things (first);
	Scan_Presets (first);
	if (ServerKinds >= THING_END) {
		Scan_Texts (first);
	}
	Scan_Files (first);
	if (ServerKinds >= THING_END) {
		Scan_Ground (first);
	}

	std::map<KEY, ObjectStruct>::iterator item;
	for (item = Objects.begin (); item != Objects.end () && Kind_Of (item->first) < THING_PRESET; ++ item) {
		ObjectStruct &object = item->second;
		if (object.Exists && object.Scan != ScanNumber) {
			object.Exists = false;
			object.Last.erase ();
			object.Dirty = true;
		}
	}

	::QueryPerformanceCounter (&stop);
	ScanMs = (double)(stop.QuadPart - start.QuadPart) * 1000.0 / (double)frequency.QuadPart;
	if (!first && ScanMs > MaxScanMs) {
		MaxScanMs = ScanMs;
	}
	LastScan = ::GetTickCount ();
	return ;
}


static void
Send_Preset (uint32 id, int depth)
{
	std::map<KEY, ObjectStruct>::iterator item = Objects.find (Make_Key (THING_PRESET, id));
	if (item == Objects.end () || !item->second.Dirty || item->second.InFlight != 0 || depth > 100) {
		return ;
	}
	PresetClass *preset = PresetMgrClass::Find_Preset (id);
	if (preset != NULL && preset->Get_Parent () != NULL) {
		Share_Preset (preset->Get_Parent ()->Get_ID ());
		Send_Preset (preset->Get_Parent ()->Get_ID (), depth + 1);
	}
	Send_Object (item->first, item->second);
	return ;
}


static unsigned
Send_Kind (int kind, bool existing)
{
	unsigned waiting = 0;
	std::map<KEY, ObjectStruct>::iterator item;
	for (item = Objects.lower_bound (Make_Key (kind, 0)); item != Objects.end () && Kind_Of (item->first) == kind; ++ item) {
		if (item->second.Dirty && item->second.InFlight == 0 && item->second.Exists == existing) {
			Send_Object (item->first, item->second);
		}
		waiting += item->second.Dirty ? 1 : 0;
	}
	return waiting;
}


static void
Send_Changes (void)
{
	if (!Live) {
		return ;
	}

	std::map<KEY, ObjectStruct>::iterator item;
	std::map<KEY, ObjectStruct>::iterator presets = Objects.lower_bound (Make_Key (THING_PRESET, 0));
	if (!OwnPresets.empty ()) {
		for (item = Objects.begin (); item != presets && Kind_Of (item->first) == THING_OBJECT; ++ item) {
			NodeClass *node = (item->second.Dirty && item->second.Exists) ? NodeMgrClass::Find_Node ((uint32)item->first) : NULL;
			if (node != NULL) {
				Share_Preset (node->Get_Preset_ID ());
			}
		}
	}
	std::map<KEY, ObjectStruct>::iterator files = Objects.lower_bound (Make_Key (THING_FILE, 0));

	if (OwnTexts > 0) {
		for (item = Objects.lower_bound (Make_Key (THING_CONVERSATION, 0)); item != files; ++ item) {
			if (item->second.Dirty && item->second.Exists) {
				Share_Texts_Of (item->first);
			}
		}
	}
	Send_Kind (THING_CATEGORY, true);
	Send_Kind (THING_TEXT, true);
	Send_Kind (THING_GROUND, true);
	Send_Kind (THING_GROUND, false);
	for (item = presets; item != files; ++ item) {
		if (item->second.Exists) {
			Send_Preset ((uint32)item->first, 0);
		}
	}
	bool objects_waiting = false;
	for (item = Objects.begin (); item != Objects.end () && Kind_Of (item->first) < THING_PRESET; ++ item) {
		if (item->second.Dirty && item->second.InFlight == 0) {
			Send_Object (item->first, item->second);
		}
		objects_waiting = objects_waiting || item->second.Dirty;
	}
	for (; item != files && !objects_waiting; ++ item) {
		if (item->second.Dirty && item->second.InFlight == 0 && !item->second.Exists) {
			Send_Object (item->first, item->second);
		}
	}
	if (Send_Kind (THING_TEXT, false) == 0) {
		Send_Kind (THING_CATEGORY, false);
	}

	int on_the_way = 0;
	std::map<KEY, ObjectStruct>::iterator files_end = Objects.lower_bound (Make_Key (THING_FILE + 1, 0));
	for (item = files; item != files_end; ++ item) {
		on_the_way += (item->second.InFlight != 0) ? 1 : 0;
	}
	for (item = files; item != files_end && on_the_way < 3; ++ item) {
		if (item->second.Dirty && item->second.InFlight == 0) {
			std::string probe;
			std::map<uint32, SharedFileStruct>::iterator file = Files.find ((uint32)item->first);
			if (item->second.Exists && (file == Files.end () || !Read_File (Mod_Path (file->second.Path), probe))) {
				continue;
			}
			Send_Object (item->first, item->second);
			on_the_way ++;
		}
	}
	return ;
}


struct NodeValuesStruct
{
	NodeValuesStruct (void) : Found (false), Locked (false), Restricted (false), Transform (1) {}
	bool			Found;
	bool			Locked;
	bool			Restricted;
	Matrix3D		Transform;
	StringClass	Name;
	StringClass	Comments;
};

static void
Read_Terrain_Values (ChunkLoadClass &cload, int depth, NodeValuesStruct &values)
{
	static const uint32 PATH[] = { CHUNKID_COLLAB, 0x0005000A, 0x00100101, 0x10251131 };
	while (cload.Open_Chunk ()) {
		uint32 id = cload.Cur_Chunk_ID ();
		if (depth < 4) {
			if (id == PATH[depth]) {
				Read_Terrain_Values (cload, depth + 1, values);
			}
		} else if (id == 0x101) {
			Chunk_Load_WWString (cload, values.Comments);
		} else if (id == 0x100) {
			while (cload.Open_Micro_Chunk ()) {
				switch (cload.Cur_Micro_Chunk_ID ()) {
					case 1:
						Chunk_Load_WWString (cload, values.Name);
						break;
					case 2:
						cload.Read (&values.Locked, sizeof (values.Locked));
						break;
					case 5:
						cload.Read (&values.Restricted, sizeof (values.Restricted));
						break;
					case 7:
						values.Found = (cload.Read (&values.Transform, sizeof (values.Transform)) == sizeof (values.Transform));
						break;
				}
				cload.Close_Micro_Chunk ();
			}
		}
		cload.Close_Chunk ();
	}
	return ;
}


static bool
Update_Terrain (NodeClass *node, uint32 preset_id, std::string &body)
{
	if (node == NULL || node->Get_Type () != NODE_TYPE_TERRAIN || node->Get_Preset_ID () != preset_id) {
		return false;
	}
	NodeValuesStruct values;
	RAMFileClass file (&body[0], (int)body.size ());
	file.Open (RAMFileClass::READ);
	ChunkLoadClass cload (&file);
	Read_Terrain_Values (cload, 0, values);
	if (!values.Found) {
		return false;
	}

	::Get_Scene_Editor ()->Get_Undo_Mgr ().Forget_Node (node);
	node->Set_Name (values.Name);
	node->Set_Comments (values.Comments);
	node->Lock (values.Locked);
	node->Restrict_Rotation (values.Restricted);
	if (!(node->Get_Transform () == values.Transform)) {
		node->Set_Transform (values.Transform);
	}
	return true;
}


struct HeldStruct
{
	uint32		PresetId;
	std::string	Body;
	DWORD			Since;
	bool			Told;
};
static std::map<uint32, HeldStruct>	Held;
static bool		Apply_Object (KEY key, bool exists, uint32 preset_id, std::string &body);


static void
Apply_Held (uint32 preset_id)
{
	std::vector<uint32> ids;
	for (std::map<uint32, HeldStruct>::iterator item = Held.begin (); item != Held.end (); ++ item) {
		if (item->second.PresetId == preset_id) {
			ids.push_back (item->first);
		}
	}
	for (size_t index = 0; index < ids.size (); index ++) {
		std::string body;
		body.swap (Held[ids[index]].Body);
		Apply_Object (ids[index], true, preset_id, body);
	}
	return ;
}


static void
Say_Held (void)
{
	for (std::map<uint32, HeldStruct>::iterator item = Held.begin (); item != Held.end (); ++ item) {
		if (!item->second.Told && ::GetTickCount () - item->second.Since > 10000) {
			item->second.Told = true;
			FailedCount ++;
			CString message;
			message.Format ("Shared session: object %u is not shown, its preset %u is not here.\r\n", item->first, item->second.PresetId);
			::Output_Message (message);
		}
	}
	return ;
}


static bool
Apply_Object (KEY key, bool exists, uint32 preset_id, std::string &body)
{
	if (Kind_Of (key) != THING_OBJECT) {
		bool ok = Apply_Thing (key, exists, body);
		if (ok && exists && Kind_Of (key) == THING_PRESET) {
			Apply_Held ((uint32)key);
		}
		return ok;
	}
	uint32 id = (uint32)key;
	SceneEditorClass *scene = ::Get_Scene_Editor ();
	Held.erase (id);
	if (exists && preset_id != 0 && PresetMgrClass::Find_Preset (preset_id) == NULL) {
		HeldStruct &held = Held[id];
		held.PresetId = preset_id;
		held.Body = body;
		held.Since = ::GetTickCount ();
		held.Told = false;
		return true;
	}

	DWORD start_time = ::GetTickCount ();
	Applying = true;
	CLevelEditView::Allow_Repaint (false);

	SelectionMgrClass &selection = scene->Get_Selection_Mgr ();
	bool selected = false;
	NodeClass *old_node = NodeMgrClass::Find_Node (id);
	bool is_new = (old_node == NULL);
	bool updated = exists && Update_Terrain (old_node, preset_id, body);
	if (old_node != NULL && !updated) {
		old_node->Add_Ref ();
		selected = selection.Is_Item_In_Group (old_node);
		if (selected) {
			selection.Remove_Node (old_node);
		}

		scene->Get_Undo_Mgr ().Forget_Node (old_node);
		scene->Delete_Node (old_node, false);
		old_node->Release_Ref ();
	}

	bool ok = true;
	if (exists && !updated) {
		LoadedNodes.Delete_All ();
		RAMFileClass file (&body[0], (int)body.size ());
		file.Open (RAMFileClass::READ);
		ChunkLoadClass cload (&file);
		SaveLoadSystemClass::Load (cload);

		ok = (LoadedNodes.Count () == 1);
		for (int index = 0; index < LoadedNodes.Count (); index ++) {
			NodeClass *node = LoadedNodes[index];
			scene->Add_Node (node);
			if (is_new && node->Get_Preset () != NULL) {
				node->Get_Preset ()->Create_Linked_Nodes (node);
			}
			if (selected) {
				selection.Add_Node (node);
			}
			node->Release_Ref ();
		}
		LoadedNodes.Delete_All ();
	}

	CLevelEditView::Allow_Repaint (true);
	Applying = false;
	::Set_Modified ();
	if (::GetTickCount () - start_time > MaxApplyMs) {
		MaxApplyMs = ::GetTickCount () - start_time;
		MaxApplyId = id;
	}

	if (ok) {
		AppliedCount ++;
	} else {
		FailedCount ++;
	}

	ObjectStruct &object = Objects[id];
	NodeClass *node = NodeMgrClass::Find_Node (id);
	object.Exists = (node != NULL);
	object.Last = (node != NULL) ? Save_Object (node, true) : std::string ();
	Note_Object (node, object);
	object.Dirty = false;
	return ok;
}


static std::vector<std::string>
Split (const std::string &line)
{
	std::vector<std::string> words;
	size_t start = 0;
	while (start < line.size ()) {
		size_t end = line.find (' ', start);
		if (end == std::string::npos) {
			end = line.size ();
		}
		words.push_back (line.substr (start, end - start));
		start = end + 1;
	}
	return words;
}


static unsigned
Number (const std::vector<std::string> &words, size_t index)
{
	return (index < words.size ()) ? (unsigned)::strtoul (words[index].c_str (), NULL, 10) : 0;
}


struct AuthorColorStruct
{
	const char *	Name;
	float				Red, Green, Blue;
};
static const AuthorColorStruct	AUTHOR_COLORS[] = {
	{ "red", 1.0F, 0.15F, 0.1F }, { "blue", 0.15F, 0.35F, 1.0F }, { "yellow", 1.0F, 0.9F, 0.1F }, { "green", 0.1F, 0.85F, 0.2F },
	{ "purple", 0.65F, 0.2F, 0.95F }, { "orange", 1.0F, 0.5F, 0.05F }, { "cyan", 0.1F, 0.9F, 0.95F }, { "white", 1.0F, 1.0F, 1.0F } };
static const int			AUTHOR_COLOR_COUNT	= sizeof (AUTHOR_COLORS) / sizeof (AUTHOR_COLORS[0]);
static const DWORD		COLORS_INTERVAL		= 1500;

static bool									Coloring			= false;
static bool									ColorsKnown		= false;
static bool									ColorsAsked		= false;
static DWORD								ColorsAskedAt	= 0;
static unsigned							ColorsSeq		= 0;
static std::vector<std::string>		Authors;
static std::map<uint32, int>			LastAuthor;
static std::vector<AABoxClass>		AuthorBoxes[AUTHOR_COLOR_COUNT];
static DWORD								AuthorBoxesAt	= 0;


static void
Set_Coloring (bool on)
{
	Coloring = on;
	ColorsKnown = ColorsAsked = false;
	ColorsSeq = 0;
	Authors.clear ();
	LastAuthor.clear ();
	AuthorBoxesAt = 0;
	for (int color = 0; color < AUTHOR_COLOR_COUNT; color ++) {
		AuthorBoxes[color].clear ();
	}
	return ;
}


static std::string
Author_Colors (void)
{
	std::string text;
	for (size_t index = 0; index < Authors.size (); index ++) {
		text += (index > 0 ? ", " : "") + Authors[index] + " is " + AUTHOR_COLORS[index % AUTHOR_COLOR_COUNT].Name;
	}
	return text;
}


static void
Take_Last_Changes (unsigned seq, const std::string &lines)
{
	if (!Coloring) {
		return ;
	}
	size_t people = Authors.size ();
	for (size_t start = 0; start < lines.size (); ) {
		size_t end = min (lines.find ('\n', start), lines.size ());
		std::string line = lines.substr (start, end - start);
		size_t name = line.rfind ('\t');
		if (name != std::string::npos) {
			std::string who = line.substr (name + 1);
			size_t index = std::find (Authors.begin (), Authors.end (), who) - Authors.begin ();
			if (index == Authors.size ()) {
				Authors.push_back (who);
			}
			LastAuthor[(uint32)::strtoul (line.c_str (), NULL, 10)] = (int)index;
		}
		start = end + 1;
	}
	if (Authors.size () != people) {
		::Output_Message (("Shared session, last changes: " + Author_Colors () + ".\r\n").c_str ());
	} else if (!ColorsKnown && people == 0) {
		::Output_Message ("Shared session: nobody changed an object in this session yet.\r\n");
	}
	ColorsSeq = seq;
	ColorsAsked = false;
	ColorsKnown = true;
	AuthorBoxesAt = 0;
	return ;
}


static void
Ask_Last_Changes (void)
{
	if (!Coloring || !Live) {
		return ;
	}
	DWORD waited = ::GetTickCount () - ColorsAskedAt;
	if (ColorsAsked) {
		if (!ColorsKnown && waited > 15000) {
			Set_Coloring (false);
			::Output_Message ("Shared session: the server of this session cannot say yet who changed an object last.\r\n");
		}
	} else if (!ColorsKnown || (LastSeq > ColorsSeq && waited > COLORS_INTERVAL)) {
		char header[32];
		::sprintf (header, "last %u", ColorsSeq);
		ColorsAsked = Send_Frame (header, "");
		ColorsAskedAt = ::GetTickCount ();
	}
	return ;
}


static void
Make_Author_Boxes (void)
{
	AuthorBoxesAt = max (::GetTickCount (), (DWORD)1);
	for (int color = 0; color < AUTHOR_COLOR_COUNT; color ++) {
		AuthorBoxes[color].clear ();
	}
	for (std::map<uint32, int>::iterator item = LastAuthor.begin (); item != LastAuthor.end (); ++ item) {
		NodeClass *node = NodeMgrClass::Find_Node (item->first);
		if (node == NULL) {
			continue;
		}

		AABoxClass box (node->Get_Position (), Vector3 (0.5F, 0.5F, 0.5F));
		PhysClass *physics = node->Peek_Physics_Obj ();
		if (physics != NULL) {
			const AABoxClass &whole = physics->Get_Cull_Box ();
			if (whole.Extent.Length () > 40.0F) {
				box = AABoxClass (whole.Center, Vector3 (2.0F, 2.0F, 2.0F));
			} else if (whole.Extent.Length () > 0.2F) {
				box = AABoxClass (whole.Center, whole.Extent + Vector3 (0.05F, 0.05F, 0.05F));
			}
		}
		AuthorBoxes[item->second % AUTHOR_COLOR_COUNT].push_back (box);
	}
	return ;
}


bool
EditorCollabClass::Is_Coloring (void)
{
	return Joined && Coloring;
}


void
EditorCollabClass::Color_By_Author (bool on)
{
	Set_Coloring (Joined && on);
	::Refresh_Main_View ();
	return ;
}


std::string
EditorCollabClass::Color_Text (void)
{
	return Author_Colors ();
}


const std::vector<AABoxClass> *
EditorCollabClass::Author_Boxes (int index, Vector3 &color)
{
	if (!Joined || !Coloring || index >= AUTHOR_COLOR_COUNT) {
		return NULL;
	}
	if (index == 0 && (AuthorBoxesAt == 0 || ::GetTickCount () - AuthorBoxesAt > 500)) {
		Make_Author_Boxes ();
	}
	color.Set (AUTHOR_COLORS[index].Red, AUTHOR_COLORS[index].Green, AUTHOR_COLORS[index].Blue);
	return &AuthorBoxes[index];
}


static void
Say_Who_Moved (std::vector<std::string> from, const std::vector<std::string> &other, const char *what)
{
	for (size_t index = 0; index < other.size (); index ++) {
		std::vector<std::string>::iterator found = std::find (from.begin (), from.end (), other[index]);
		if (found != from.end ()) {
			from.erase (found);
		}
	}
	for (size_t index = 0; index < from.size (); index ++) {
		::Output_Message (("Shared session: " + from[index] + " " + what + ".\r\n").c_str ());
	}
	return ;
}


static void
Say_Conflict (KEY id)
{
	ConflictCount ++;
	CString message;
	if (Kind_Of (id) == THING_GROUND) {
		if (!GroundConflict) {
			GroundConflict = true;
			::Output_Message (("Shared session: somebody else changed the same place of " + Ground_Name (Ground_Number (id)) + " first; your change there was replaced by theirs.\r\n").c_str ());
		}
		return ;
	}
	if (Kind_Of (id) == THING_OBJECT) {
		message.Format ("Shared session: somebody else changed object %u first; your change to it was replaced by theirs.\r\n", (uint32)id);
	} else {
		const ObjectStruct &object = Objects[id];
		ConflictNames.push_back (object.Name);
		if (Kind_Of (id) == THING_FILE && EditorLibraryShare_Is_Note (object.Name)) {
			return ;
		}
		message.Format ("Shared session: somebody else changed the %s '%s' first; your change to it was replaced by theirs.\r\n", object.Type.c_str (), object.Name.c_str ());
	}
	::Output_Message (message);
	return ;
}


static void
Handle_Frame (FrameStruct &frame)
{
	std::vector<std::string> words = Split (frame.Header);
	if (words.empty ()) {
		return ;
	}
	const std::string &verb = words[0];

	if (verb == "connected") {
		char header[512];
		::sprintf (header, "hello %s %s %s %u %u %u %u %u %u %d %d", SessionId.c_str (), Token.c_str (), Encode (UserName).c_str (), LevelCrc, LastSeq,
			NodeMgrClass::Find_Max_Used_ID (NODE_TYPE_OBJECT), NodeMgrClass::Find_Max_Used_ID (NODE_TYPE_TERRAIN),
			NodeMgrClass::Find_Max_Used_ID (NODE_TYPE_LIGHT), NodeMgrClass::Find_Max_Used_ID (NODE_TYPE_VIS_POINT), Lane, THING_END);
		Send_Frame (header, "");
		ConnectCount ++;
		for (int kind = 0; kind < KIND_COUNT; kind ++) {
			BlockAsked[kind] = false;
		}
		return ;
	}

	if (verb == "lost") {
		Live = false;
		return ;
	}

	if (verb == "error") {
		LastError = frame.Header.substr (6);
		::Output_Message (("Shared session: " + LastError + "\r\n").c_str ());
		WantOnline = 0;
		return ;
	}

	if (verb == "people") {
		std::vector<std::string> now;
		for (size_t index = 1; index < words.size (); index ++) {
			now.push_back (Decode (words[index]));
		}
		if (PeopleKnown) {
			Say_Who_Moved (People, now, "left");
			Say_Who_Moved (now, People, "joined");
		}
		People = now;
		PeopleKnown = true;
		return ;
	}

	if (verb == "ids") {
		unsigned kind = Number (words, 1);
		if (kind < KIND_COUNT) {
			IdBlockStruct block;
			block.Next = Number (words, 2);
			block.End = block.Next + Number (words, 3);
			Blocks[kind].push_back (block);
			BlockAsked[kind] = false;
		}
		return ;
	}

	if (verb == "lane") {
		Lane = (int)Number (words, 1);
		TranslateDBClass::Set_New_ID_Lane (Lane, LANES);
		return ;
	}

	if (verb == "file") {
		Take_File ((words.size () > 1) ? words[1] : std::string (), frame.Body);
		return ;
	}

	if (verb == "last") {
		Take_Last_Changes (Number (words, 1), frame.Body);
		return ;
	}

	if (verb == "live") {
		AskedFiles.clear ();
		LastSeq = max (LastSeq, Number (words, 1));
		Live = true;
		ColorsAsked = false;

		std::map<KEY, ObjectStruct>::iterator item;
		for (item = Objects.begin (); item != Objects.end (); ++ item) {
			if (item->second.InFlight != 0) {
				Send_Change (item->first, item->second);
			}
		}
		return ;
	}

	KEY id = (words.size () > 1) ? ::_strtoui64 (words[1].c_str (), NULL, 10) : 0;
	unsigned version = Number (words, 2);
	ObjectStruct &object = Objects[id];

	if (verb == "ack") {
		if (object.InFlight == Number (words, 3)) {
			object.InFlight = 0;
			object.Version = version;
			object.SentBody.erase ();
		}
		LastSeq = max (LastSeq, version);
	} else if (verb == "reject" || verb == "rejectdel") {
		if (object.InFlight == Number (words, 3)) {
			object.InFlight = 0;
			object.SentBody.erase ();
			object.Version = version;
			if (Kind_Of (id) == THING_FILE && Files.count ((uint32)id) != 0) {
				Files[(uint32)id].Keep = true;
			}
			Apply_Object (id, verb == "reject", Number (words, 4), frame.Body);
			Say_Conflict (id);
		}
	} else if ((verb == "put" || verb == "del") && words.size () >= 5) {

		if (Live) {
			LastSeq = max (LastSeq, version);
		}
		if (object.InFlight != 0) {
			if (words[3] == Token && Number (words, 4) == object.InFlight) {
				object.InFlight = 0;
				object.Version = version;
				object.SentBody.erase ();
			}
			return ;
		}
		if (words[3] == Token) {
			object.Version = max (object.Version, version);
			return ;
		}
		if (version <= object.Version) {
			return ;
		}
		if (Kind_Of (id) == THING_PRESET && object.Exists) {
			Look_At (id, false);
		}
		if (Kind_Of (id) == THING_TEXT && (uint32)id >= FIRST_TEXT && (uint32)id - FIRST_TEXT < Texts.size ()) {
			Look_At_Text ((uint32)id, false);
		}
		bool conflict = object.Dirty;
		object.Version = version;
		if (conflict && Kind_Of (id) == THING_FILE && Files.count ((uint32)id) != 0) {
			Files[(uint32)id].Keep = true;
		}
		Apply_Object (id, verb == "put", Number (words, 5), frame.Body);
		if (conflict) {
			Say_Conflict (id);
		}
	}
	return ;
}


static void
Handle_Incoming (void)
{
	bool any = false;
	for (int count = 0; count < 500; count ++) {
		FrameStruct frame;
		::EnterCriticalSection (&Lock);
		bool have_frame = !Incoming.empty ();
		if (have_frame) {
			frame = Incoming.front ();
			Incoming.pop_front ();
		}
		::LeaveCriticalSection (&Lock);
		if (!have_frame) {
			break;
		}
		Handle_Frame (frame);
		any = true;
	}
	Ask_For_Files ();
	if (any) {
		Finish_Presets ();
		Finish_Files ();
		Finish_Ground ();
		::Refresh_Main_View ();
	}
	if (!ArrivedNotes.empty ()) {
		std::vector<std::string> notes;
		notes.swap (ArrivedNotes);
		EditorLibraryShare_Take (notes);
	}
	return ;
}


static unsigned
Count_Waiting (void)
{
	unsigned waiting = (unsigned)(WantedFiles.size () + ArrivedFiles.size ());
	for (std::map<KEY, ObjectStruct>::iterator item = Objects.begin (); item != Objects.end (); ++ item) {
		waiting += (item->second.Dirty || item->second.InFlight != 0) ? 1 : 0;
	}
	return waiting;
}


static void
Leave (void)
{
	if (!Joined) {
		return ;
	}
	for (DWORD start = ::GetTickCount (); Live && OutgoingBytes > 0 && ::GetTickCount () - start < 5000; ) {
		::Sleep (20);
	}
	TextsTouched = TextsTouched || TextsApplied;
	Write_Texts (true);
	TextsApplied = false;
	TranslateDBClass::Set_New_ID_Lane (0, 0);
	Joined = false;
	Live = false;
	Set_Coloring (false);
	WantOnline = 0;
	::SetEvent (StopEvent);
	::EnterCriticalSection (&Lock);
	if (Socket != INVALID_SOCKET) {
		::shutdown (Socket, SD_BOTH);
	}
	::LeaveCriticalSection (&Lock);
	::WaitForSingleObject (Sender, INFINITE);
	while (::WaitForSingleObject (Thread, 100) == WAIT_TIMEOUT) {
		CollabNet::Cancel ();
	}
	::CloseHandle (Sender);
	::CloseHandle (Thread);
	::CloseHandle (StopEvent);
	::CloseHandle (SendEvent);
	Sender = NULL;
	Thread = NULL;
	StopEvent = NULL;
	SendEvent = NULL;
	Outgoing.clear ();
	Incoming.clear ();
	Objects.clear ();
	Texts.clear ();
	Categories.clear ();
	Grounds.clear ();
	TouchedGround.clear ();
	StaleGround.clear ();
	HeldGround.clear ();
	DeletedGround.clear ();
	Watch_Files (false);
	EditorLibraryShare_Clean ();
	People.clear ();
	PeopleKnown = false;
	for (int kind = 0; kind < KIND_COUNT; kind ++) {
		Blocks[kind].clear ();
	}
	NodeMgrClass::Reset_New_ID ();
	return ;
}


static bool
Ask_Server (const std::string &server, const std::string &header, const std::string &body, const char *expect,
	std::vector<FrameStruct> &answer, std::string &error)
{
	bool sign_in = false;
	SOCKET socket = CollabNet::Connect (server, sign_in, error);
	if (socket == INVALID_SOCKET) {
		return false;
	}

	DWORD timeout = 120000;
	::setsockopt (socket, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout, sizeof (timeout));
	::setsockopt (socket, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof (timeout));

	std::string data (4, '\0');
	data += header + "\n" + body;
	unsigned length = (unsigned)data.size () - 4;
	::memcpy (&data[0], &length, 4);
	size_t done = 0;
	while (done < data.size ()) {
		int count = ::send (socket, data.data () + done, (int)min (data.size () - done, (size_t)65536), 0);
		if (count <= 0) {
			break;
		}
		done += count;
	}

	while (Receive (socket, (char *)&length, 4) && length > 0 && length <= MAX_FRAME) {
		std::string text (length, '\0');
		if (!Receive (socket, &text[0], (int)length)) {
			break;
		}
		size_t end = text.find ('\n');
		FrameStruct frame;
		frame.Header = text.substr (0, end);
		frame.Body = (end == std::string::npos) ? std::string () : text.substr (end + 1);
		answer.push_back (frame);
	}
	::closesocket (socket);

	if (answer.empty ()) {
		error = "the session server at " + server + " did not answer";
		return false;
	}
	std::vector<std::string> words = Split (answer[0].Header);
	if (!words.empty () && words[0] == "error") {
		error = answer[0].Header.substr (min (answer[0].Header.size (), (size_t)6));
		return false;
	}
	if (words.empty () || words[0] != expect) {
		error = "the session server at " + server + " gave an answer this editor does not know";
		return false;
	}
	return true;
}


static bool
Can_Enter (const std::string &user, std::string &error)
{
	if (Joined) {
		error = "leave the session you are in first";
		return false;
	}
	if (user.empty () || user.size () > 40) {
		error = "fill in your name (40 letters at most)";
		return false;
	}

	if (ScriptMgrClass::Get_Count () == 0) {
		error = "this mod package has no Scripts\\scripts2.dll or scripts.dll; script settings would be lost";
		return false;
	}
	return true;
}


static std::string
Safe_File_Name (const std::string &text)
{
	std::string result;
	for (size_t index = 0; index < text.size () && index < 80; index ++) {
		unsigned char letter = (unsigned char)text[index];
		result += (letter < 32 || ::strchr ("\\/:*?\"<>|", letter) != NULL) ? '_' : (char)letter;
	}
	while (!result.empty () && (result[result.size () - 1] == '.' || result[result.size () - 1] == ' ')) {
		result.erase (result.size () - 1);
	}
	return result.empty () ? std::string ("session") : result;
}


static bool
Join (const std::string &server, const std::string &session_id, const std::string &session_name, const std::string &name, std::string &error)
{
	Server = server;
	SessionId = session_id;
	SessionName = session_name;

	CString path = ::Get_Current_Document ()->GetPathName ();
	FILE *file = path.IsEmpty () ? NULL : ::fopen (path, "rb");
	if (file == NULL) {
		error = "open the level that everybody starts from first";
		return false;
	}
	LevelCrc = 0;
	static char buffer[65536];
	size_t count = 0;
	while ((count = ::fread (buffer, 1, sizeof (buffer), file)) > 0) {
		LevelCrc = CRC_Memory ((const unsigned char *)buffer, (unsigned long)count, LevelCrc);
	}
	::fclose (file);

	for (int index = 0; index < ScriptMgrClass::Get_Count (); index ++) {
		EditScriptClass *script = ScriptMgrClass::Get_Script (index);
		LevelCrc = CRC_String (script->Get_Name (), LevelCrc);
		LevelCrc = CRC_String (script->Get_Param_Desc (), LevelCrc);
	}

	if (!LockReady) {
		::InitializeCriticalSection (&Lock);
		::InitializeCriticalSection (&SendLock);
		LockReady = true;
	}

	GUID guid;
	::CoCreateGuid (&guid);
	char token[40];
	::sprintf (token, "%08lx%04x%04x", guid.Data1, guid.Data2, guid.Data3);
	Token = token;
	UserName = name;
	LastError.erase ();
	LastSeq = 0;
	Lane = -1;
	NextChange = 1;
	NextPresetLook = 0;
	ChangedPresets.clear ();
	Orphans.clear ();
	Held.clear ();
	WantedFiles.clear ();
	AskedFiles.clear ();
	ArrivedFiles.clear ();
	ArrivedNotes.clear ();
	ConflictNames.clear ();
	ReplacedFiles.clear ();
	TouchedGround.clear ();
	StaleGround.clear ();
	HeldGround.clear ();
	DeletedGround.clear ();
	SessionFolder = Mod_Path (std::string (LEVELS_ASSET_DIR) + "\\Shared");
	::CreateDirectory (SessionFolder.c_str (), NULL);
	SessionFolder += "\\" + Safe_File_Name (SessionName);
	::CreateDirectory (SessionFolder.c_str (), NULL);
	PresetsTouched = TempsTouched = false;
	SentCount = AppliedCount = ConflictCount = FailedCount = ConnectCount = 0;
	MaxScanMs = 0;
	MaxApplyMs = 0;
	Objects.clear ();
	Incoming.clear ();
	Scan_Level (true);

	MainWnd = ::AfxGetMainWnd ()->m_hWnd;
	StopEvent = ::CreateEvent (NULL, TRUE, FALSE, NULL);
	SendEvent = ::CreateEvent (NULL, FALSE, FALSE, NULL);
	Outgoing.clear ();
	OutgoingBytes = 0;
	RetryWait = 0;
	WantOnline = 1;
	Live = false;
	Joined = true;
	DWORD thread_id = 0;
	Thread = ::CreateThread (NULL, 0, Network_Thread, NULL, 0, &thread_id);
	Sender = ::CreateThread (NULL, 0, Send_Thread, NULL, 0, &thread_id);
	return true;
}


bool
EditorCollabClass::List_Sessions (const std::string &server, std::vector<CollabSessionStruct> &list, std::string &error)
{
	list.clear ();
	std::vector<FrameStruct> answer;
	if (!Ask_Server (server, "list", "", "sessions", answer, error)) {
		return false;
	}
	ServerKinds = max ((int)Number (Split (answer[0].Header), 1), (int)THING_TEXT);
	for (size_t index = 1; index < answer.size (); index ++) {
		std::vector<std::string> words = Split (answer[index].Header);
		if (words.size () < 7 || words[0] != "session") {
			continue;
		}
		CollabSessionStruct session;
		session.Id				= words[1];
		session.Name			= Decode (words[2]);
		session.Package		= Decode (words[3]);
		session.Level			= Decode (words[4]);
		session.PeopleCount	= (int)Number (words, 5);
		session.Changes		= (int)Number (words, 6);
		for (size_t person = 7; person < words.size (); person ++) {
			session.People += (session.People.empty () ? "" : ", ") + Decode (words[person]);
		}
		list.push_back (session);
	}
	return true;
}


bool
EditorCollabClass::Start_Session (const std::string &server, const std::string &user, const std::string &name, std::string &error)
{
	std::string name_here = user;
	if (CollabNet::Is_Website (server)) {
		name_here = CollabNet::Account_Name (server);
		if (name_here.empty ()) {
			error = "sign in first: Session, Join a Session, Sign In";
			return false;
		}
	}
	if (!Can_Enter (name_here, error)) {
		return false;
	}
	if (name.empty () || name.size () > 60) {
		error = "fill in a session name (60 letters at most)";
		return false;
	}
	CLevelEditDoc *doc = ::Get_Current_Document ();
	CString path = doc->GetPathName ();
	if (path.IsEmpty () || doc->IsModified ()) {
		error = "save the level first; the others start from the saved file";
		return false;
	}
	std::vector<CollabSessionStruct> sessions;
	if (!List_Sessions (server, sessions, error)) {
		return false;
	}

	FILE *file = ::fopen (path, "rb");
	if (file == NULL) {
		error = "could not read " + std::string (path);
		return false;
	}
	std::string body;
	static char buffer[65536];
	size_t count = 0;
	while ((count = ::fread (buffer, 1, sizeof (buffer), file)) > 0) {
		body.append (buffer, count);
	}
	::fclose (file);

	char size[16];
	::sprintf (size, " %u", (unsigned)body.size ());
	Add_Everything (body);

	std::vector<FrameStruct> answer;
	std::string header = "start " + Encode (name) + " " + Encode (AssetPackageMgrClass::Get_Current_Package ()) + " " +
		Encode ((LPCTSTR)::Get_Filename_From_Path (path)) + size;
	if (!Ask_Server (server, header, body, "started", answer, error)) {
		return false;
	}
	std::string id = answer[0].Header.substr (min (answer[0].Header.size (), (size_t)8));
	OwnPresets.clear ();
	TextsTouched = false;
	ShareAllFiles = true;
	SessionFiles.clear ();
	EditorLibraryShare_Start ();
	return Join (server, id, name, name_here, error);
}


static bool
Take_Session_Presets (const std::string &server, const std::string &session_id, const std::string &folder, std::string &error)
{
	std::vector<FrameStruct> answer;
	if (!Ask_Server (server, "presets " + session_id, "", "presets", answer, error)) {
		return false;
	}
	std::map<uint32, unsigned> wanted;
	std::set<uint32> shared;
	size_t position = 0;
	unsigned entry[3];
	while (Take_Bytes (answer[0].Body, position, entry, 2 * sizeof (unsigned))) {
		wanted[entry[0]] = entry[1];
		shared.insert (entry[0]);
	}

	OwnPresets.clear ();
	for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
		std::map<uint32, unsigned>::iterator item = wanted.find (preset->Get_ID ());
		if (shared.count (preset->Get_ID ()) == 0) {
			OwnPresets.insert (preset->Get_ID ());
		}
		if (item == wanted.end ()) {
			continue;
		}
		std::string data = Save_Preset (preset, true);
		if (CRC_Memory ((const unsigned char *)data.data (), (unsigned long)data.size (), 0) == item->second) {
			wanted.erase (item);
		}
	}
	if (wanted.empty ()) {
		return true;
	}

	std::string numbers;
	for (std::map<uint32, unsigned>::iterator item = wanted.begin (); item != wanted.end (); ++ item) {
		Add_Bytes (numbers, &item->first, sizeof (uint32));
	}
	answer.clear ();
	if (!Ask_Server (server, "preset-data " + session_id, numbers, "preset-data", answer, error)) {
		return false;
	}

	bool changed = false;
	for (std::map<uint32, unsigned>::iterator item = wanted.begin (); item != wanted.end (); ++ item) {
		changed = changed || PresetMgrClass::Find_Preset (item->first) != NULL;
	}
	PresetsFormClass *form = ::Get_Presets_Form ();
	if (changed && form != NULL) {
		std::string copy;
		for (int number = 1; number == 1 || ::GetFileAttributes (copy.c_str ()) != INVALID_FILE_ATTRIBUTES; number ++) {
			char text[64];
			::sprintf (text, "\\Your presets before joining (%d).ddb", number);
			copy = folder + text;
		}
		std::string temporary = copy.substr (0, copy.size () - 4) + " temporary.ddb";
		if (!form->Save_Presets (copy.c_str (), 0, false, false) || !form->Save_Presets (temporary.c_str (), 0, false, true)) {
			error = "could not keep a copy of your presets in " + copy;
			return false;
		}
		::Output_Message (("Shared session: some of your presets differ from the session's. A copy of yours is in " + copy + "\r\n").c_str ());
	}

	::Get_Current_Document ()->OnNewDocument ();

	std::deque<std::pair<uint32, std::string> > presets;
	position = 0;
	while (Take_Bytes (answer[0].Body, position, entry, sizeof (entry)) && entry[2] <= answer[0].Body.size () - position) {
		presets.push_back (std::make_pair ((uint32)entry[0], answer[0].Body.substr (position, entry[2])));
		position += entry[2];
	}
	std::set<uint32> left;
	for (size_t index = 0; index < presets.size (); index ++) {
		left.insert (presets[index].first);
	}
	size_t skipped = 0;
	unsigned bad = 0;
	while (!presets.empty ()) {
		uint32 parent = 0;
		const std::string &data = presets.front ().second;
		if (data.size () >= 24) {
			::memcpy (&parent, data.data () + 20, 4);
		}
		if (left.count (parent) != 0 && skipped < presets.size ()) {
			presets.push_back (presets.front ());
			skipped ++;
		} else {
			bad += Apply_Preset (presets.front ().first, true, presets.front ().second) ? 0 : 1;
			left.erase (presets.front ().first);
			skipped = 0;
		}
		presets.pop_front ();
	}
	Finish_Presets ();
	CString message;
	message.Format ("Shared session: took %u presets from the session.\r\n", (unsigned)wanted.size ());
	::Output_Message (message);
	if (bad > 0) {
		message.Format ("Shared session: %u presets of the session could not be loaded.\r\n", bad);
		::Output_Message (message);
	}
	return true;
}


static bool
Take_Session_Texts (const std::string &server, const std::string &session_id, std::string &error)
{
	SessionTexts.clear ();
	SessionCategories.clear ();
	Texts.clear ();
	Categories.clear ();
	OwnTexts = 0;
	TextsKept = false;
	TextsTouched = false;
	ShareAllFiles = false;
	if (ServerKinds < THING_END) {
		return true;
	}
	unsigned taken = 0;
	unsigned bad = 0;
	for (int kind = THING_CATEGORY; kind >= THING_TEXT; kind --) {
		char question[32];
		::sprintf (question, " %d", kind);
		std::vector<FrameStruct> answer;
		if (!Ask_Server (server, "things " + session_id + question, "", "things", answer, error)) {
			return false;
		}
		std::string numbers;
		size_t position = 0;
		unsigned entry[3];
		while (Take_Bytes (answer[0].Body, position, entry, 2 * sizeof (unsigned))) {
			((kind == THING_TEXT) ? SessionTexts : SessionCategories).insert (entry[0]);
			std::string data, type, name;
			if (!Save_Thing (Make_Key (kind, entry[0]), true, data, type, name) || Data_Crc (data) != entry[1]) {
				Add_Bytes (numbers, &entry[0], sizeof (unsigned));
			}
		}
		if (numbers.empty ()) {
			continue;
		}
		answer.clear ();
		if (!Ask_Server (server, "thing-data " + session_id + question, numbers, "thing-data", answer, error)) {
			return false;
		}
		position = 0;
		while (Take_Bytes (answer[0].Body, position, entry, sizeof (entry)) && entry[2] <= answer[0].Body.size () - position) {
			bad += Apply_Text (Make_Key (kind, entry[0]), true, answer[0].Body.substr (position, entry[2])) ? 0 : 1;
			position += entry[2];
			taken ++;
		}
	}
	Write_Texts (true);
	CString message;
	if (taken > 0) {
		message.Format ("Shared session: took %u texts and text categories from the session.\r\n", taken);
		::Output_Message (message);
	}
	if (bad > 0) {
		message.Format ("Shared session: %u texts of the session could not be loaded.\r\n", bad);
		::Output_Message (message);
	}
	return true;
}


static bool
Take_Session_Files (const std::string &server, const std::string &session_id, std::string &error)
{
	std::vector<FrameStruct> answer;
	if (!Ask_Server (server, "files " + session_id, "", "files", answer, error)) {
		return false;
	}
	SessionFiles.clear ();
	std::vector<std::string> arrived;
	std::string list = answer[0].Body;
	std::set<std::string> replaced;
	unsigned kept_count = 0;
	for (size_t start = 0; start < list.size (); ) {
		size_t end = min (list.find ('\n', start), list.size ());
		std::string line = list.substr (start, end - start);
		start = end + 1;

		size_t name = 0;
		for (int word = 0; word < 3 && name != std::string::npos; word ++) {
			name = line.find (' ', name);
			name += (name != std::string::npos) ? 1 : 0;
		}
		WantedFileStruct wanted;
		if (name == std::string::npos || !Take_File_Facts (line.substr (name) + "\n" + line.substr (0, name - 1), wanted, wanted.Hash)) {
			error = "the session has a file this editor does not accept: " + line;
			return false;
		}
		SessionFiles.insert (File_Number (wanted.Path));

		std::string full = Mod_Path (wanted.Path);
		std::string data;
		bool here = (::GetFileAttributes (full.c_str ()) != INVALID_FILE_ATTRIBUTES);
		if (here && Read_File (full, data) && Is_Wanted_File (data, wanted)) {
			continue;
		}
		answer.clear ();
		if (!Ask_Server (server, "file-data " + session_id + " " + wanted.Hash, "", "file-data", answer, error)) {
			return false;
		}
		if (!Is_Wanted_File (answer[0].Body, wanted)) {
			error = wanted.Path + " did not arrive whole";
			return false;
		}
		if (here) {
			if (Keep_File (wanted.Path, false).empty ()) {
				error = "could not keep your own version of " + wanted.Path;
				return false;
			}
			kept_count ++;
			replaced.insert (wanted.Path);
		}
		if (!EditorPresetFiles_Write (wanted.Path, answer[0].Body, error)) {
			return false;
		}
		arrived.push_back (wanted.Path);
	}
	if (arrived.empty ()) {
		return true;
	}

	::Get_Current_Document ()->OnNewDocument ();
	CString message;
	message.Format ("Shared session: took %u files of the mod from the session.\r\n", (unsigned)arrived.size ());
	::Output_Message (message);
	if (kept_count > 0) {
		message.Format ("Shared session: %u of them replaced a different file of yours. Yours are kept in %s\r\n", kept_count, SessionFolder.c_str ());
		::Output_Message (message);
	}
	int rebuilt = 0;
	bool restart_needed = false;
	EditorPresetFiles_Show (arrived, replaced, rebuilt, restart_needed);
	if (restart_needed) {
		::Output_Message ("Shared session: a changed skeleton or animation shows after the editor is started again.\r\n");
	}
	return true;
}


bool
EditorCollabClass::Join_Session (const std::string &server, const std::string &user, const CollabSessionStruct &session, std::string &error)
{
	std::string name_here = user;
	if (CollabNet::Is_Website (server)) {
		name_here = CollabNet::Account_Name (server);
		if (name_here.empty ()) {
			error = "sign in first: Session, Join a Session, Sign In";
			return false;
		}
	}
	if (!Can_Enter (name_here, error)) {
		return false;
	}
	const char *package = AssetPackageMgrClass::Get_Current_Package ();
	if (::lstrcmpi (session.Package.c_str (), package) != 0) {
		error = "this session uses the mod package " + session.Package + ", and you have " + package + " open. Open that package first";
		return false;
	}

	std::vector<FrameStruct> answer;
	if (!Ask_Server (server, "fetch " + session.Id, "", "level", answer, error)) {
		return false;
	}

	std::string folder = (LPCTSTR)::Get_File_Mgr ()->Make_Full_Path (LEVELS_ASSET_DIR);
	::CreateDirectory (folder.c_str (), NULL);
	folder += "\\Shared";
	::CreateDirectory (folder.c_str (), NULL);
	folder += "\\" + Safe_File_Name (session.Name);
	::CreateDirectory (folder.c_str (), NULL);
	std::string base = Safe_File_Name (session.Level);
	if (base.size () > 4 && ::lstrcmpi (base.c_str () + base.size () - 4, ".lvl") == 0) {
		base.erase (base.size () - 4);
	}
	std::string path = folder + "\\" + base + ".lvl";
	for (int number = 2; ::GetFileAttributes (path.c_str ()) != INVALID_FILE_ATTRIBUTES; number ++) {
		char text[16];
		::sprintf (text, " (%d)", number);
		path = folder + "\\" + base + text + ".lvl";
	}
	const std::string &body = answer[0].Body;
	FILE *file = ::fopen (path.c_str (), "wb");
	bool ok = (file != NULL) && ::fwrite (body.data (), 1, body.size (), file) == body.size ();
	if (file != NULL) {
		ok = (::fclose (file) == 0) && ok;
	}
	if (!ok) {
		error = "could not write " + path;
		return false;
	}

	CLevelEditDoc *doc = ::Get_Current_Document ();
	SessionFolder = folder;
	EditorLibraryShare_Clean ();
	if (!Take_Session_Files (server, session.Id, error) || !Take_Session_Texts (server, session.Id, error) || !Take_Session_Presets (server, session.Id, folder, error)) {
		return false;
	}
	if (!doc->OnOpenDocument (path.c_str ())) {
		error = EditorLevelFileClass::Get_Last_Error ();
		return false;
	}
	doc->SetPathName (path.c_str (), FALSE);
	EditorLevelFileClass::Show_Title ();
	::Output_Message (("Shared session: your copy of the level is " + path + "\r\n").c_str ());
	ShareAllFiles = false;
	if (!Join (server, session.Id, session.Name, name_here, error)) {
		return false;
	}
	EditorLibraryShare_Joined ();
	return true;
}


void
EditorCollabClass::Leave_Session (void)
{
	if (Joined) {
		Leave ();
		::Output_Message ("Shared session: you left. The level stays open; save it to keep your copy.\r\n");
	}
	return ;
}


std::string
EditorCollabClass::Status_Text (void)
{
	if (!Joined) {
		return "Not in a session";
	}
	if (!LastError.empty ()) {
		return SessionName + ": " + LastError;
	}
	if (!Live) {
		return SessionName + ": no connection, trying again";
	}
	std::string text = SessionName + ": ";
	for (size_t index = 0; index < People.size (); index ++) {
		text += (index > 0 ? ", " : "") + People[index];
	}
	return text;
}


bool
EditorCollabClass::Is_Joined (void)
{
	return Joined;
}


bool
EditorCollabClass::Is_Connected (void)
{
	return Joined && Live;
}


bool
EditorCollabClass::Shares_Texts (void)
{
	return Joined && ServerKinds >= THING_END;
}


std::string
EditorCollabClass::Get_Session_Name (void)
{
	return SessionName;
}


std::string
EditorCollabClass::Get_User_Name (void)
{
	return UserName;
}


std::vector<std::string>
EditorCollabClass::Get_People (void)
{
	return People;
}


bool
EditorCollabClass::Catch_Up (unsigned milliseconds)
{
	DWORD start = ::GetTickCount ();
	DWORD connected = start;
	int quiet = 0;
	while (Joined && LastError.empty ()) {
		Write_Texts (false);
		Scan_Level (false);
		Send_Changes ();
		Handle_Incoming ();
		Send_Changes ();
		::EnterCriticalSection (&Lock);
		bool have_incoming = !Incoming.empty ();
		::LeaveCriticalSection (&Lock);
		quiet = (Live && !have_incoming && !FilesUnsettled && Count_Waiting () == 0) ? quiet + 1 : 0;
		if (quiet == 2) {
			return true;
		}
		connected = Live ? ::GetTickCount () : connected;
		if (::GetTickCount () - start >= milliseconds || ::GetTickCount () - connected > 5000) {
			break;
		}
		::Sleep (40);
	}
	return false;
}


void
EditorCollabClass::Share_File (const std::string &path)
{
	if (!Joined || !Is_Shared_File (path)) {
		return ;
	}
	uint32 number = File_Number (path);
	std::map<uint32, SharedFileStruct>::iterator item = Files.find (number);
	if (::GetFileAttributes (Mod_Path (path).c_str ()) != INVALID_FILE_ATTRIBUTES) {
		SharedFileStruct &file = Files[number];
		if (file.Path.empty ()) {
			file.Path = path;
		}
		if (Check_File (file)) {
			file.Own = false;
			file.Gone = 0;
			Look_At (Make_Key (THING_FILE, number), false);
		} else {
			FilesUnsettled = true;
		}
	} else if (item != Files.end ()) {
		std::map<KEY, ObjectStruct>::iterator object = Objects.find (Make_Key (THING_FILE, number));
		if (object != Objects.end () && object->second.Exists) {
			object->second.Exists = false;
			object->second.Last.erase ();
			object->second.Dirty = true;
		}
		Files.erase (item);
	}
	return ;
}


void
EditorCollabClass::Share_Things (const std::vector<uint32> &presets, const std::vector<std::string> &files, const std::vector<uint32> &texts)
{
	if (!Joined) {
		return ;
	}
	AllTexts = true;
	Scan_Level (false);
	for (size_t index = 0; index < files.size (); index ++) {
		Share_File (files[index]);
	}
	for (size_t index = 0; index < texts.size (); index ++) {
		Share_Text ((int)texts[index], 0);
	}
	for (size_t index = 0; index < presets.size (); index ++) {
		Share_Preset (presets[index]);
		ChangedPresets.insert (presets[index]);
	}
	return ;
}


void
EditorCollabClass::Take_Conflicts (std::vector<std::string> &names)
{
	names.clear ();
	names.swap (ConflictNames);
	return ;
}


bool
EditorCollabClass::May_Take_Preset_ID (uint32 id)
{
	return !Joined || Lane < 0 || (int)(id % LANES) == Lane;
}


void
EditorCollabClass::Preset_Changed (uint32 id)
{
	if (Joined) {
		ChangedPresets.insert (id);
	}
	return ;
}


bool
EditorCollabClass::Get_Preset_Data (uint32 id, std::string &data)
{
	PresetClass *preset = PresetMgrClass::Find_Preset (id);
	data = (preset != NULL) ? Save_Preset (preset, false) : std::string ();
	return preset != NULL;
}


bool
EditorCollabClass::Set_Preset_Data (uint32 id, bool exists, std::string &data)
{
	if (exists && data.empty ()) {
		return false;
	}

	Preset_Undo_Forget (id, true);
	return Apply_Preset (id, exists, data);
}


void
EditorCollabClass::Preset_Data_Done (void)
{
	Finish_Presets ();
	return ;
}


uint32
EditorCollabClass::Take_Preset_ID (uint32 id)
{
	if (Joined && Lane >= 0) {

		static std::set<uint32> _Given;
		while ((int)(id % LANES) != Lane || _Given.count (id) != 0 || DefinitionMgrClass::Find_Definition (id, false) != NULL) {
			id ++;
		}
		_Given.insert (id);
	}
	return id;
}


bool
EditorCollabClass::Is_Comparing (void)
{
	return Comparing;
}


void
EditorCollabClass::Ground_Changed (EditableHeightfieldClass *field, int min_x, int min_y, int max_x, int max_y)
{
	if (Joined && !Applying) {
		CollabGroundClass::Squares_At (field, min_x, min_y, max_x, max_y, TouchedGround[field]);
	}
	return ;
}


void
EditorCollabClass::Texts_Saved (void)
{
	AllTexts = true;
	TextsTouched = false;
	return ;
}


void
EditorCollabClass::On_Level_Closing (void)
{
	Leave ();
	return ;
}


void
EditorCollabClass::Shutdown (void)
{
	Leave ();
	return ;
}


void
EditorCollabClass::On_Idle (void)
{
	if (!Joined || ::GetCapture () != NULL) {
		return ;
	}

	::EnterCriticalSection (&Lock);
	bool have_incoming = !Incoming.empty ();
	::LeaveCriticalSection (&Lock);

	if (have_incoming || ::GetTickCount () - LastScan >= SCAN_INTERVAL) {
		Say_Held ();
		Write_Texts (false);
		Scan_Level (false);
		Send_Changes ();
	}
	if (have_incoming) {
		Handle_Incoming ();
		Send_Changes ();
	}
	Ask_Last_Changes ();
	return ;
}



static bool
Finish_Sending (std::string &error)
{
	for (DWORD start = ::GetTickCount (); ::GetTickCount () - start < 20000; ::Sleep (20)) {
		Handle_Incoming ();
		Scan_Level (false);
		Send_Changes ();
		bool waiting = !Live;
		for (std::map<KEY, ObjectStruct>::iterator item = Objects.begin (); item != Objects.end () && !waiting; ++ item) {
			waiting = item->second.InFlight != 0 || item->second.Dirty;
		}
		if (!waiting) {
			return true;
		}
	}
	error = Live ? "your last changes are still on their way to the server; try again in a moment" : "there is no connection to the session now";
	return false;
}


bool
EditorCollabClass::Ask_History (const std::string &verb, const std::string &rest, HistoryRows &rows, std::string &error)
{
	rows.clear ();
	if (!Joined) {
		error = "not in a shared session";
		return false;
	}
	bool changes = (verb == "commit" || verb == "back" || verb == "revert");
	if (changes && !Finish_Sending (error)) {
		return false;
	}
	std::string header = verb + " " + SessionId + (changes ? " " + Encode (UserName) : std::string ()) + (rest.empty () ? "" : " ") + rest;
	std::vector<FrameStruct> answer;
	if (!Ask_Server (Server, header, "", verb.c_str (), answer, error)) {
		if (error.find ("did not answer") != std::string::npos) {
			error += ", or it does not know revisions yet";
		}
		return false;
	}
	const std::string &body = answer[0].Body;
	for (size_t start = 0; start < body.size (); ) {
		size_t end = min (body.find ('\n', start), body.size ());
		rows.push_back (std::vector<std::string> ());
		for (size_t part = start; part <= end; ) {
			size_t stop = min (body.find ('\t', part), end);
			rows.back ().push_back (body.substr (part, stop - part));
			part = stop + 1;
		}
		rows.back ().resize (max (rows.back ().size (), (size_t)7));
		start = end + 1;
	}
	return true;
}


std::string
EditorCollabClass::Word (const std::string &text)
{
	return Encode (text);
}


std::string
EditorCollabClass::Object_Number (int kind, unsigned id)
{
	char number[32];
	::sprintf (number, "%I64u", (kind == THING_GROUND) ? Ground_Key (id, PART_SIZE) : Make_Key (kind, id));
	return number;
}


std::string
EditorCollabClass::Time_Text (const std::string &seconds)
{
	time_t when = (time_t)::_strtoi64 (seconds.c_str (), NULL, 10);
	struct tm *local = (when > 0) ? ::localtime (&when) : NULL;
	char text[64] = { 0 };
	if (local != NULL) {
		::strftime (text, sizeof (text), "%d %b %Y %H:%M", local);
	}
	return text;
}


std::string
EditorCollabClass::History_Text (const HistoryRows &rows)
{
	std::string text;
	for (size_t index = 0; index < rows.size (); index ++) {
		const std::vector<std::string> &row = rows[index];
		if (row[0] == "C") {
			text += (text.empty () ? "" : "\r\n") + Time_Text (row[2]) + "   " + row[3] + " " + row[4] +
				((row[5] == "0") ? std::string ("   (not in a revision yet)") : "   (revision " + row[5] + ")") + "\r\n";
		} else if (row[0] == "T") {
			text += (text.empty () ? "" : "\r\n") + row[2] + " " + row[1] + (row[3].empty () ? std::string () : " by " + row[3]) + "\r\n";
		} else if (row[0] == "V") {
			if (row[1] == "Other settings") {
				text += "        Other settings are different; their values are not known\r\n";
			} else {
				text += "        " + row[1] + ": " + (row[2].empty () ? std::string ("empty") : row[2]) + "  ->  " + (row[3].empty () ? std::string ("empty") : row[3]) + "\r\n";
			}
		} else if (row[0] == "M") {
			text += row[1] + "\r\n";
		}
	}
	return text;
}


std::vector<std::pair<uint32, std::string> >
EditorCollabClass::Ground_List (void)
{
	std::vector<std::pair<uint32, std::string> > list;
	for (size_t index = 0; Joined && index < Grounds.size (); index ++) {
		list.push_back (std::pair<uint32, std::string> (Grounds[index].Number, Ground_Name (Grounds[index].Number)));
	}
	return list;
}


bool
EditorCollabClass::Take_Node_ID (NODE_TYPE type, uint32 &id)
{
	if (!Joined) {
		return false;
	}

	if (Applying) {
		id = NextScratchId ++;
		return true;
	}

	int kind = KIND_OBJECT;
	switch (type) {
		case NODE_TYPE_TERRAIN:
		case NODE_TYPE_TERRAIN_SECTION:
		case NODE_TYPE_TILE:
		case NODE_TYPE_BUILDING:
			kind = KIND_STATIC;
			break;
		case NODE_TYPE_LIGHT:
			kind = KIND_LIGHT;
			break;
		case NODE_TYPE_UNKNOWN:
		case NODE_TYPE_VIS:
		case NODE_TYPE_VIS_POINT:
		case NODE_TYPE_PATHFIND_START:
			kind = KIND_MISC;
			break;
		default:
			break;
	}

	std::deque<IdBlockStruct> &blocks = Blocks[kind];
	uint32 left = 0;
	for (size_t index = 0; index < blocks.size (); index ++) {
		left += blocks[index].End - blocks[index].Next;
	}
	if (left < LOW_WATER && !BlockAsked[kind]) {
		char header[32];
		::sprintf (header, "ids %d", kind);
		BlockAsked[kind] = Send_Frame (header, "");
	}

	while (!blocks.empty ()) {
		if (blocks.front ().Next >= blocks.front ().End) {
			blocks.pop_front ();
			continue;
		}
		id = blocks.front ().Next ++;
		if (NodeMgrClass::Find_Node (id) == NULL) {
			return true;
		}
	}

	::Output_Message ("Shared session: no object numbers left; this object is not shared.\r\n");
	id = NextScratchId ++;
	return true;
}


bool
EditorCollabClass::Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = true;
	const std::string &command = tokens[0];

	if (command == "collab-blame" || command == "collab-log" || command == "collab-diff" || command == "collab-commit" ||
		command == "collab-back" || command == "collab-revert")
	{
		size_t least = (command == "collab-log") ? 1 : (command == "collab-diff") ? 3 : 2;
		if (tokens.size () < least) {
			error = "usage: collab-blame <object | preset:id | heightfield:number>, collab-log, collab-diff <revision> <revision | now>, "
				"collab-commit <message>, collab-back <revision>, collab-revert <revision> [anyway]";
			return false;
		}
		std::string rest;
		if (command == "collab-blame") {
			size_t colon = tokens[1].find (':');
			std::string kind = (colon != std::string::npos) ? tokens[1].substr (0, colon) : "";
			unsigned id = (unsigned)::strtoul (tokens[1].c_str () + (kind.empty () ? 0 : colon + 1), NULL, 10);
			rest = Object_Number ((kind == "preset") ? THING_PRESET : (kind == "heightfield") ? THING_GROUND : THING_OBJECT, id);
		} else if (command == "collab-commit") {
			rest = Encode (tokens[1]);
		} else if (command != "collab-log") {
			for (size_t index = 1; index < least; index ++) {
				bool now = (command == "collab-diff" && tokens[index] == "now");
				if (!now && (tokens[index].empty () || tokens[index].find_first_not_of ("0123456789") != std::string::npos)) {
					error = "a revision is a number: " + tokens[index];
					return false;
				}
				rest += ((index > 1) ? " " : "") + (now ? std::string ("-1") : tokens[index]);
			}
			if (command == "collab-revert") {
				rest += (tokens.size () > 2 && tokens[2] == "anyway") ? " 1" : " 0";
			}
		}
		HistoryRows rows;
		if (!Ask_History (command.substr (7), rest, rows, error)) {
			return false;
		}
		JsonWriterClass json;
		json.Begin_Object ();
		if (command == "collab-log") {
			json.Begin_Array ("revisions");
			for (size_t index = 0; index < rows.size (); index ++) {
				if (rows[index][0] == "R") {
					json.Begin_Object ();
					json.Integer ("number", ::atoi (rows[index][1].c_str ()));
					json.String ("time", Time_Text (rows[index][2]).c_str ());
					json.String ("who", rows[index][3].c_str ());
					json.String ("message", rows[index][4].c_str ());
					json.Integer ("changes", ::atoi (rows[index][5].c_str ()));
					json.String ("people", rows[index][6].c_str ());
					json.End_Object ();
				}
			}
			json.End_Array ();
			json.Integer ("not_in_a_revision", (rows.empty () || rows[0][0] != "U") ? 0 : ::atoi (rows[0][1].c_str ()));
		} else {
			json.String ("text", History_Text (rows).c_str ());
		}
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "collab-colors") {
		if (!Joined || tokens.size () < 2) {
			error = Joined ? "usage: collab-colors on | off | show" : "not in a shared session";
			return false;
		}
		if (tokens[1] != "show") {
			Color_By_Author (tokens[1] == "on");
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Bool ("on", Is_Coloring ());
		json.Bool ("known", ColorsKnown);
		json.Unsigned ("objects", (unsigned)LastAuthor.size ());
		json.String ("colors", Author_Colors ().c_str ());
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "collab-window") {
		if (tokens.size () < 2 || !Open_Unseen (tokens[1])) {
			error = "only for a hidden editor: collab-window start | join | revisions | blame (with an object selected)";
			return false;
		}
		return true;
	}

	if (command == "collab-strings") {
		if (tokens.size () < 2 || !StringsMgrClass::Edit_Database_Unseen (tokens[1] == "ok")) {
			error = "only for a hidden editor: collab-strings ok | cancel";
			return false;
		}
		return true;
	}

	if (command == "collab-sessions") {
		if (tokens.size () < 2) {
			error = "usage: collab-sessions <server[:port]>";
			return false;
		}
		std::vector<CollabSessionStruct> list;
		if (!List_Sessions (tokens[1], list, error)) {
			return false;
		}
		JsonWriterClass json;
		json.Begin_Array ();
		for (size_t index = 0; index < list.size (); index ++) {
			json.Begin_Object ();
			json.String ("name", list[index].Name.c_str ());
			json.String ("package", list[index].Package.c_str ());
			json.String ("level", list[index].Level.c_str ());
			json.String ("people", list[index].People.c_str ());
			json.Unsigned ("changes", list[index].Changes);
			json.End_Object ();
		}
		json.End_Array ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "collab-start" || command == "collab-join") {
		if (tokens.size () < 4) {
			error = "usage: " + command + " <server[:port]> <your name> <session name>";
			return false;
		}
		if (command == "collab-start") {
			return Start_Session (tokens[1], tokens[2], tokens[3], error);
		}
		if (::Get_Current_Document ()->IsModified ()) {
			error = "the open level has changes; save it first";
			return false;
		}
		std::vector<CollabSessionStruct> list;
		if (!List_Sessions (tokens[1], list, error)) {
			return false;
		}
		for (size_t index = 0; index < list.size (); index ++) {
			if (::lstrcmpi (list[index].Name.c_str (), tokens[3].c_str ()) == 0) {
				return Join_Session (tokens[1], tokens[2], list[index], error);
			}
		}
		error = "there is no session called " + tokens[3];
		return false;
	}

	if (command == "collab-sign-in" || command == "collab-sign-in-wait" || command == "collab-sign-out") {
		static std::string _secret;
		if (tokens.size () != 2) {
			error = "usage: " + command + " <server>";
			return false;
		}
		if (command == "collab-sign-out") {
			CollabNet::Sign_Out (tokens[1]);
			return true;
		}
		JsonWriterClass json;
		json.Begin_Object ();
		if (command == "collab-sign-in") {
			std::string code;
			std::string url;
			if (!CollabNet::Sign_In_Start (tokens[1], code, url, _secret, error)) {
				return false;
			}
			json.String ("code", code.c_str ());
			json.String ("url", url.c_str ());
		} else {
			bool done = false;
			if (!CollabNet::Sign_In_Wait (tokens[1], _secret, done, error)) {
				return false;
			}
			json.Bool ("done", done);
			json.String ("name", CollabNet::Account_Name (tokens[1]).c_str ());
		}
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "collab-leave") {
		Leave_Session ();
		return true;
	}

	if (command == "collab-offline" || command == "collab-online") {
		if (!Joined) {
			error = "not in a shared session";
			return false;
		}
		WantOnline = (command == "collab-online") ? 1 : 0;
		return true;
	}

	if (command == "collab-presets") {
		JsonWriterClass json;
		json.Begin_Object ();
		for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
			if (OwnPresets.count (preset->Get_ID ()) == 0) {
				std::string data = Save_Preset (preset, true);
				char id[16];
				::sprintf (id, "%u", preset->Get_ID ());
				json.Unsigned (id, CRC_Memory ((const unsigned char *)data.data (), (unsigned long)data.size (), 0));
			}
		}
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "collab-texts" || command == "collab-ground") {
		JsonWriterClass json;
		json.Begin_Object ();
		char id[32];
		for (size_t index = 0; command == "collab-texts" && index < Texts.size (); index ++) {
			TDBObjClass *text = CollabText::Find (FIRST_TEXT + (uint32)index);
			if (text != NULL && !Texts[index].Own) {
				::sprintf (id, "%u", FIRST_TEXT + (uint32)index);
				json.Unsigned (id, Data_Crc (CollabText::Save (text)));
			}
		}
		for (std::map<uint32, TextStruct>::iterator item = Categories.begin (); command == "collab-texts" && item != Categories.end (); ++ item) {
			if (item->second.Exists && !item->second.Own) {
				::sprintf (id, "category %u", item->first);
				json.String (id, item->second.Name.c_str ());
			}
		}
		for (size_t index = 0; command == "collab-ground" && index < Grounds.size (); index ++) {
			GroundStruct &ground = Grounds[index];
			::sprintf (id, "%u size", ground.Number);
			json.Unsigned (id, Data_Crc (CollabGroundClass::Save_Size (ground.Field)));
			for (int slot = 0; slot < CollabGroundClass::TEXTURES; slot ++) {
				std::string data, name;
				if (CollabGroundClass::Save_Texture (ground.Field, slot, data, name)) {
					::sprintf (id, "%u texture %d", ground.Number, slot);
					json.Unsigned (id, Data_Crc (data));
				}
			}
			for (size_t square = 0; square < ground.Squares.size (); square ++) {
				unsigned crc = Square_Crc (ground.Field, (int)square);
				if (crc != 0) {
					::sprintf (id, "%u %u", ground.Number, (unsigned)square);
					json.Unsigned (id, crc);
				}
			}
		}
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	if (command == "collab-status") {
		unsigned waiting = 0;
		unsigned existing = 0;
		std::map<KEY, ObjectStruct>::iterator item;
		for (item = Objects.begin (); item != Objects.end (); ++ item) {
			waiting += (item->second.Dirty || item->second.InFlight != 0) ? 1 : 0;
			existing += item->second.Exists ? 1 : 0;
		}
		JsonWriterClass json;
		json.Begin_Object ();
		json.Bool ("joined", Joined);
		json.Bool ("live", Live);
		json.Unsigned ("seq", LastSeq);
		json.Unsigned ("objects", existing);
		json.Unsigned ("own_presets", (unsigned)OwnPresets.size ());
		json.Unsigned ("waiting", waiting + (unsigned)(WantedFiles.size () + ArrivedFiles.size ()));
		json.Unsigned ("own_texts", OwnTexts);
		json.Bool ("texts_shared", Joined && ServerKinds >= THING_END);
		json.Unsigned ("files", (unsigned)Files.size ());
		json.Unsigned ("outgoing", OutgoingBytes);
		json.Bool ("files_watched", FileNotice != INVALID_HANDLE_VALUE);
		json.Unsigned ("sent", SentCount);
		json.Unsigned ("applied", AppliedCount);
		json.Unsigned ("conflicts", ConflictCount);
		json.Unsigned ("failed", FailedCount);
		json.Unsigned ("duplicates", DuplicateCount);
		json.Unsigned ("connects", ConnectCount);
		json.Unsigned ("scan_us", (unsigned)(ScanMs * 1000));
		json.Unsigned ("max_scan_us", (unsigned)(MaxScanMs * 1000));
		json.Unsigned ("max_apply_ms", MaxApplyMs);
		json.Unsigned ("max_apply_id", (unsigned)MaxApplyId);
		json.String ("status", Status_Text ().c_str ());
		json.String ("error", LastError.c_str ());
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}

	handled = false;
	return false;
}


int
EditorUndoData_Setting_Count (void)
{
	return SETTING_END - 1;
}


void
EditorUndoData_Conversations (std::vector<uint32> &ids)
{
	const int category = ConversationMgrClass::CATEGORY_LEVEL;
	for (int index = 0; index < ConversationMgrClass::Get_Conversation_Count (category); index ++) {
		ConversationClass *conversation = ConversationMgrClass::Peek_Conversation (category, index);
		if (conversation != NULL) {
			ids.push_back (conversation->Get_ID ());
		}
	}
	return ;
}


std::string
EditorUndoData_Save (int kind, uint32 id, bool comparing)
{
	if (kind == UNDO_DATA_SETTING) {
		return Save_Setting ((int)id, comparing);
	}
	ConversationClass *conversation = Find_Level_Conversation (id);
	return (conversation != NULL) ? Save_Conversation (conversation) : std::string ();
}


bool
EditorUndoData_Load (int kind, uint32 id, bool exists, const std::string &data)
{
	std::string copy = data;
	if (kind == UNDO_DATA_SETTING) {
		return exists && Apply_Setting ((int)id, copy);
	}
	return Apply_Conversation (id, exists, copy);
}


std::string
EditorUndoData_Save_Preset (PresetClass *preset)
{
	return Save_Preset (preset, false);
}


bool
EditorUndoData_Load_Preset (uint32 id, const std::string &data, std::string &error)
{
	std::string copy = data;
	if (!Apply_Preset (id, true, copy)) {
		error = "its old settings could not be read";
		return false;
	}
	EditorCollabClass::Preset_Changed (id);
	return true;
}


void
EditorUndoData_Presets_Loaded (void)
{
	Finish_Presets ();
	return ;
}


std::string
EditorUndoData_Save_Definition (DefinitionClass *definition)
{
	CollabMemoryFileClass file;
	ChunkSaveClass csave (&file);
	definition->Save (csave);
	return file.Data;
}


bool
EditorUndoData_Load_Definition (DefinitionClass *definition, const std::string &data)
{
	std::string copy = data;
	if (copy.empty ()) {
		return false;
	}
	RAMFileClass file (&copy[0], (int)copy.size ());
	file.Open (RAMFileClass::READ);
	ChunkLoadClass cload (&file);
	return definition->Load (cload);
}


std::string
EditorUndoData_Save_Static (void)
{
	CollabMemoryFileClass file;
	ChunkSaveClass csave (&file);
	SaveLoadSystemClass::Save (csave, _PhysStaticDataSaveSystem);
	return file.Data;
}


bool
EditorUndoData_Load_Static (const std::string &data)
{
	std::string copy = data;
	RAMFileClass file (&copy[0], (int)copy.size ());
	file.Open (RAMFileClass::READ);
	ChunkLoadClass cload (&file);
	bool ok = SaveLoadSystemClass::Load (cload);
	::Get_Scene_Editor ()->Validate_Vis ();
	return ok;
}
