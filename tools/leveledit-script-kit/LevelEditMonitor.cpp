// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "LevelEditMonitor.h"
#include "scriptregistrar.h"

namespace
{

struct ExpectStruct
{
	int			ID;
	float		Z;
	std::string	Name;
	bool		Seen;
	bool		Gone;
};

struct StepStruct
{
	std::string	Kind;
	Vector3		Position;
	int			ID;
	int			Type;
	int			Param;
	float		Wait;
};

const char *				PLAN_NAME = "leveledit-monitor.txt";
const char *				LOG_NAME = "leveledit-monitor.log";

std::map<int, Vector3>		Ground;
std::set<int>				NoGround;
ScriptCommands				Hooked;
ScriptCommands *			Engine = NULL;
std::vector<ScriptImpClass *>	Live;
std::vector<ExpectStruct>	Expected;
std::vector<StepStruct>		Steps;
std::set<std::string>		Said;
std::map<int, std::string>	Conversations;
float						RunSeconds = 60;
bool						Immortal = false;
bool						Active = false;
bool						Finished = false;
bool						Checked = false;
bool						CheckedFall = false;
UINT_PTR					Timer = 0;
DWORD						StartTick = 0;
DWORD						StarTick = 0;
DWORD						StepTick = 0;
DWORD						Gone = 0;
float						LastHealth = 0;
Vector3						LastPosition(0, 0, 0);
size_t						StepIndex = 0;
float						StepWait = 0;


void Log(const char *format, ...)
{
	FILE *file = fopen(LOG_NAME, "ab");

	if(file == NULL)
	{
		return;
	}

	if(StarTick != 0)
	{
		fprintf(file, "[%.1f] ", (GetTickCount() - StarTick) / 1000.0);
	}
	else
	{
		fprintf(file, "[load] ");
	}

	va_list args;
	va_start(args, format);
	vfprintf(file, format, args);
	va_end(args);
	fputs("\r\n", file);
	fclose(file);
}


void Log_Once(const char *format, ...)
{
	char text[1024];
	va_list args;
	va_start(args, format);
	_vsnprintf(text, sizeof(text) - 1, format, args);
	va_end(args);
	text[sizeof(text) - 1] = 0;

	if(Said.insert(text).second)
	{
		Log("%s", text);
	}
}


void Finish(const char *why)
{
	if(!Finished)
	{
		Finished = true;
		Log("FINISHED %s", why);
	}
}


const char *Name_Of(int id)
{
	for(size_t index = 0; index < Expected.size(); index++)
	{
		if(Expected[index].ID == id)
		{
			return Expected[index].Name.c_str();
		}
	}

	return "";
}


const char *Describe(GameObject *obj)
{
	static char text[2][256];
	static int slot = 0;
	slot ^= 1;

	if(obj == NULL)
	{
		return "nothing";
	}

	int id = Engine->Get_ID(obj);
	const char *preset = Engine->Get_Preset_Name(obj);
	_snprintf(text[slot], 255, "%d (%s)", id, *Name_Of(id) ? Name_Of(id) : preset ? preset : "?");
	text[slot][255] = 0;
	return text[slot];
}



void Hook_Debug_Message(char *format, ...)
{
	char text[2048];
	va_list args;
	va_start(args, format);
	_vsnprintf(text, sizeof(text) - 1, format, args);
	va_end(args);
	text[sizeof(text) - 1] = 0;
	Engine->Debug_Message("%s", text);

	size_t length = strlen(text);

	while(length > 0 && (text[length - 1] == '\n' || text[length - 1] == '\r'))
	{
		text[--length] = 0;
	}

	if(length > 0)
	{
		Log_Once("script message: %s", text);
	}
}


GameObject *Hook_Find_Object(int id)
{
	GameObject *obj = Engine->Find_Object(id);

	if(obj == NULL && id > 0 && StarTick != 0)
	{
		bool known = false;

		for(size_t index = 0; index < Expected.size(); index++)
		{
			known = known || (Expected[index].ID == id && Expected[index].Seen);
		}

		if(known)
		{
			Log_Once("a script looked for object %d (%s), which is gone", id, Name_Of(id));
		}
		else
		{
			Log_Once("FAULT a script looks for object %d, which was never in the level", id);
		}
	}

	return obj;
}


GameObject *Hook_Create_Object(const char *preset, const Vector3 &position)
{
	GameObject *obj = Engine->Create_Object(preset, position);

	if(obj == NULL)
	{
		Log_Once("FAULT a script could not create preset \"%s\"", preset ? preset : "");
	}
	else
	{
		Log_Once("created %s", preset);
	}

	return obj;
}


GameObject *Hook_Create_Object_At_Bone(GameObject *host, const char *preset, const char *bone)
{
	GameObject *obj = Engine->Create_Object_At_Bone(host, preset, bone);

	if(obj == NULL)
	{
		Log_Once("FAULT a script could not create preset \"%s\" at bone \"%s\"", preset ? preset : "", bone ? bone : "");
	}

	return obj;
}


void Hook_Attach_Script(GameObject *obj, const char *name, const char *params)
{
	if(obj == NULL)
	{
		Log_Once("FAULT script %s was attached to an object that does not exist", name ? name : "");
	}

	Engine->Attach_Script(obj, name, params);
}


int Hook_Create_Conversation(const char *name, int priority, float max_dist, bool interruptable)
{
	int id = Engine->Create_Conversation_Function(name, priority, max_dist, interruptable);

	if(id < 0)
	{
		Log_Once("FAULT there is no conversation \"%s\"", name ? name : "");
	}
	else
	{
		Conversations[id] = name;
	}

	return id;
}


void Hook_Start_Conversation(int id, int action_id)
{
	Log("conversation starts: %s", Conversations.count(id) ? Conversations[id].c_str() : "?");
	Engine->Start_Conversation_Function(id, action_id);
}


void Hook_Add_Objective(int id, int type, int status, int short_id, char *sound, int long_id)
{
	Log("objective %d added (type %d, status %d, text %d)", id, type, status, short_id);
	Engine->Add_Objective_Function(id, type, status, short_id, sound, long_id);
}


void Hook_Set_Objective_Status(int id, int status)
{
	static const char *names[] = { "pending", "accomplished", "failed", "hidden" };
	Log("objective %d is now %s", id, status >= 0 && status < 4 ? names[status] : "?");
	Engine->Set_Objective_Status(id, status);
}


void Hook_Mission_Complete(bool success)
{
	Log("mission complete: %s", success ? "won" : "lost");

	if(StepIndex < Steps.size())
	{
		Log("FAULT the mission ended with %d of the %d test steps still to do", (int)(Steps.size() - StepIndex), (int)Steps.size());
	}

	Finish(success ? "the mission was won" : "the mission was lost");
	Engine->Mission_Complete(success);
}


int Hook_Text_File_Open(const char *name)
{
	int handle = Engine->Text_File_Open(name);

	if(handle == 0)
	{
		Log_Once("FAULT text file \"%s\" is not in the map (cinematic scripts have to be on the include list)", name ? name : "");
	}
	else
	{
		Log("reads %s", name);
	}

	return handle;
}


GameObject *Hook_Trigger_Spawner(int id)
{
	GameObject *obj = Engine->Trigger_Spawner(id);
	Log_Once(obj ? "spawner %d made an object" : "FAULT spawner %d made nothing when a script triggered it", id);
	return obj;
}


int Hook_Create_Sound(const char *name, const Vector3 &position, GameObject *creator)
{
	int id = Engine->Create_Sound(name, position, creator);

	if(id == 0)
	{
		Log_Once("sound \"%s\" did not start", name ? name : "");
	}

	return id;
}


int Hook_Create_2D_Sound(const char *name)
{
	int id = Engine->Create_2D_Sound(name);

	if(id == 0)
	{
		Log_Once("sound \"%s\" did not start", name ? name : "");
	}

	return id;
}



bool Load_Plan(void)
{
	FILE *file = fopen(PLAN_NAME, "rt");

	if(file == NULL)
	{
		return false;
	}

	char line[512];

	while(fgets(line, sizeof(line), file) != NULL)
	{
		line[strcspn(line, "\r\n")] = 0;
		char kind[32] = "";
		int used = 0;

		if(sscanf(line, "%31s %n", kind, &used) < 1)
		{
			continue;
		}

		const char *rest = line + used;
		StepStruct step;
		step.Kind = kind;
		step.Position = Vector3(0, 0, 0);
		step.ID = 0;
		step.Type = 0;
		step.Param = 0;
		step.Wait = 2;

		if(!strcmp(kind, "run"))
		{
			RunSeconds = (float)atof(rest);
		}
		else if(!strcmp(kind, "immortal"))
		{
			Immortal = true;
		}
		else if(!strcmp(kind, "expect"))
		{
			ExpectStruct expect;
			expect.ID = 0;
			expect.Z = 0;
			expect.Seen = false;
			expect.Gone = false;
			int name_at = 0;
			sscanf(rest, "%d %f %n", &expect.ID, &expect.Z, &name_at);
			expect.Name = rest + name_at;
			Expected.push_back(expect);
		}
		else if(!strcmp(kind, "ground"))
		{
			sscanf(rest, "%d %f %f %f", &step.ID, &step.Position.X, &step.Position.Y, &step.Position.Z);
			Ground[step.ID] = step.Position;
		}
		else if(!strcmp(kind, "noground"))
		{
			NoGround.insert(atoi(rest));
		}
		else if(!strcmp(kind, "visit"))
		{
			sscanf(rest, "%f %f %f %f", &step.Position.X, &step.Position.Y, &step.Position.Z, &step.Wait);
			Steps.push_back(step);
		}
		else if(!strcmp(kind, "wait"))
		{
			sscanf(rest, "%f", &step.Wait);
			Steps.push_back(step);
		}
		else if(!strcmp(kind, "custom"))
		{
			sscanf(rest, "%d %d %d %f", &step.ID, &step.Type, &step.Param, &step.Wait);
			Steps.push_back(step);
		}
		else if(!strcmp(kind, "go") || !strcmp(kind, "poke") || !strcmp(kind, "kill"))
		{
			sscanf(rest, "%d %f", &step.ID, &step.Wait);
			Steps.push_back(step);
		}
	}

	fclose(file);
	return true;
}


void Do_Step(const StepStruct &step, GameObject *star)
{
	StepWait = step.Wait;

	if(step.Kind == "wait")
	{
		return;
	}

	if(step.Kind == "visit")
	{
		Log("the player goes to %.1f %.1f %.1f", step.Position.X, step.Position.Y, step.Position.Z);
		Engine->Set_Position(star, step.Position);
		return;
	}

	GameObject *obj = Engine->Find_Object(step.ID);

	if(obj == NULL)
	{
		Log("FAULT step \"%s %d\": that object is not there", step.Kind.c_str(), step.ID);
		return;
	}

	if(step.Kind == "go")
	{
		Vector3 position = Engine->Get_Position(obj);

		if(NoGround.count(step.ID))
		{
			Log("FAULT step \"go %d\": there is no ground at %s (%.1f %.1f %.1f)", step.ID, Describe(obj), position.X, position.Y, position.Z);
			return;
		}

		if(Ground.count(step.ID))
		{
			position = Ground[step.ID];
			position.Z += 0.1f;
		}

		Log("the player goes to object %s at %.1f %.1f %.1f", Describe(obj), position.X, position.Y, position.Z);
		Engine->Set_Position(star, position);
	}
	else if(step.Kind == "poke")
	{
		Log("the player pokes object %s", Describe(obj));
		std::vector<ScriptImpClass *> copy = Live;

		for(size_t index = 0; index < copy.size(); index++)
		{
			if(std::find(Live.begin(), Live.end(), copy[index]) != Live.end() && copy[index]->Owner() == obj)
			{
				copy[index]->Poked(obj, star);
			}
		}
	}
	else if(step.Kind == "kill")
	{
		Log("the player kills object %s", Describe(obj));
		Engine->Apply_Damage_Function(obj, 100000.0f, "Death", star);
	}
	else if(step.Kind == "custom")
	{
		Log("custom event %d (%d) to object %s", step.Type, step.Param, Describe(obj));
		Engine->Send_Custom_Event_Function(star, obj, step.Type, step.Param, 0);
	}
}


void Check_Expected(void)
{
	int missing = 0;

	for(size_t index = 0; index < Expected.size(); index++)
	{
		ExpectStruct &expect = Expected[index];
		GameObject *obj = Engine->Find_Object(expect.ID);
		expect.Seen = expect.Seen || obj != NULL;

		if(obj == NULL && !expect.Seen)
		{
			missing++;
			Log("FAULT object %d (%s) is in the level file but not in the game", expect.ID, expect.Name.c_str());
		}
	}

	Log("%d of %d level objects are in the game, %d scripts run", (int)Expected.size() - missing, (int)Expected.size(), (int)Live.size());
}


void Watch_Expected(bool check_fall)
{
	for(size_t index = 0; index < Expected.size(); index++)
	{
		ExpectStruct &expect = Expected[index];

		if(!expect.Seen || expect.Gone)
		{
			continue;
		}

		GameObject *obj = Engine->Find_Object(expect.ID);

		if(obj == NULL)
		{
			expect.Gone = true;
			Log("object %d (%s) is gone", expect.ID, expect.Name.c_str());
		}
		else if(check_fall)
		{
			float z = Engine->Get_Position(obj).Z;

			if(z < expect.Z - 5)
			{
				Log("FAULT object %d (%s) fell from height %.1f to %.1f", expect.ID, expect.Name.c_str(), expect.Z, z);
			}
		}
	}
}


VOID CALLBACK Tick(HWND, UINT, UINT_PTR, DWORD)
{
	if(Finished || Engine == NULL)
	{
		return;
	}

	GameObject *star = Engine->Get_The_Star();

	DWORD now = GetTickCount();

	if(star == NULL)
	{
		if(StarTick != 0 && Gone == 0)
		{
			Gone = now;
		}

		if(Gone != 0 && now - Gone > 3000)
		{
			Log_Once("FAULT the player is not in the game any more; last seen at %.1f %.1f %.1f with health %.0f", LastPosition.X, LastPosition.Y, LastPosition.Z, LastHealth);

			if((now - StarTick) / 1000.0f >= RunSeconds)
			{
				Finish("the time is up, and the player was gone");
			}
		}

		return;
	}

	Gone = 0;
	LastHealth = Engine->Get_Health(star);
	LastPosition = Engine->Get_Position(star);

	if(StarTick == 0)
	{
		StarTick = now;
		StepTick = now;
		StepWait = 5;
		Vector3 position = Engine->Get_Position(star);
		Log("the player is in the level at %.1f %.1f %.1f", position.X, position.Y, position.Z);
		return;
	}

	float seconds = (now - StarTick) / 1000.0f;

	if(!Checked && seconds >= 2)
	{
		Checked = true;
		Check_Expected();
	}

	if(Checked)
	{
		bool check_fall = !CheckedFall && seconds >= 7;
		CheckedFall = CheckedFall || check_fall;
		Watch_Expected(check_fall);
	}

	if(Immortal)
	{
		Engine->Set_Shield_Type(star, "Blamo");
		Engine->Set_Health(star, Engine->Get_Max_Health(star));
	}

	if(StepIndex < Steps.size() && (now - StepTick) / 1000.0f >= StepWait)
	{
		StepTick = now;
		Do_Step(Steps[StepIndex++], star);
	}
	else if(seconds >= RunSeconds && (StepIndex >= Steps.size()) && (now - StepTick) / 1000.0f >= StepWait)
	{
		Vector3 position = Engine->Get_Position(star);
		Log("the player is at %.1f %.1f %.1f with health %.0f", position.X, position.Y, position.Z, Engine->Get_Health(star));
		Finish("the time is up");
	}
}

}


void Monitor_Script_Created(const char *name, ScriptImpClass *script)
{
	if(script != NULL)
	{
		Live.push_back(script);
	}
	else if(Active && name != NULL && *name)
	{
		Log_Once("FAULT the level uses script %s, which is not in the script DLL", name ? name : "");
	}
}


void Monitor_Script_Destroyed(ScriptClass *script)
{
	Live.erase(std::remove(Live.begin(), Live.end(), static_cast<ScriptImpClass *>(script)), Live.end());
}


void Monitor_Commands(void)
{
	if(Engine != NULL || Commands == NULL || !Load_Plan())
	{
		return;
	}

	Active = true;
	Engine = Commands;
	Hooked = *Engine;
	Hooked.Debug_Message = Hook_Debug_Message;
	Hooked.Find_Object = Hook_Find_Object;
	Hooked.Create_Object = Hook_Create_Object;
	Hooked.Create_Object_At_Bone = Hook_Create_Object_At_Bone;
	Hooked.Attach_Script = Hook_Attach_Script;
	Hooked.Create_Conversation_Function = Hook_Create_Conversation;
	Hooked.Start_Conversation_Function = Hook_Start_Conversation;
	Hooked.Add_Objective_Function = Hook_Add_Objective;
	Hooked.Set_Objective_Status = Hook_Set_Objective_Status;
	Hooked.Mission_Complete = Hook_Mission_Complete;
	Hooked.Text_File_Open = Hook_Text_File_Open;
	Hooked.Trigger_Spawner = Hook_Trigger_Spawner;
	Hooked.Create_Sound = Hook_Create_Sound;
	Hooked.Create_2D_Sound = Hook_Create_2D_Sound;
	Commands = &Hooked;
	Log("the script DLL is loaded with %d scripts", ScriptRegistrar::Count());
	Timer = SetTimer(NULL, 0, 250, Tick);
}


void Monitor_Unload(void)
{
	if(Timer != 0)
	{
		KillTimer(NULL, Timer);
		Timer = 0;
	}
}
