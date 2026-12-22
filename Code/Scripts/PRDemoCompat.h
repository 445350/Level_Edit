// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#ifndef PRDEMO_COMPAT_H
#define PRDEMO_COMPAT_H


struct PRDemoMovementSpeed
{
	int ObjectID;
	float Speed;
};

static PRDemoMovementSpeed PRDemoMovementSpeeds[128] = {};

static void PRDemo_Set_Movement_Speed(GameObject *obj, float speed)
{
	if(obj == NULL)
	{
		return;
	}

	int object_id = Commands->Get_ID(obj);
	int empty_index = -1;

	for(int index = 0; index < 128; ++index)
	{
		if(PRDemoMovementSpeeds[index].ObjectID == object_id)
		{
			PRDemoMovementSpeeds[index].Speed = speed;
			return;
		}

		if(empty_index == -1 && PRDemoMovementSpeeds[index].ObjectID == 0)
		{
			empty_index = index;
		}
	}

	if(empty_index != -1)
	{
		PRDemoMovementSpeeds[empty_index].ObjectID = object_id;
		PRDemoMovementSpeeds[empty_index].Speed = speed;
	}
}

static float PRDemo_Get_Movement_Speed(GameObject *obj)
{
	if(obj != NULL)
	{
		int object_id = Commands->Get_ID(obj);

		for(int index = 0; index < 128; ++index)
		{
			if(PRDemoMovementSpeeds[index].ObjectID == object_id)
			{
				return PRDemoMovementSpeeds[index].Speed;
			}
		}
	}

	return 1.0F;
}

static ActionParamsStruct PRDemo_Goto_Location_Params(
	ScriptClass *script, GameObject *obj, const Vector3 &location, float arrived_distance)
{
	ActionParamsStruct params;
	params.Set_Basic(script, 100.0F, 0);
	params.Set_Movement(location, PRDemo_Get_Movement_Speed(obj), arrived_distance);
	return params;
}

static ActionParamsStruct PRDemo_Goto_Object_Params(
	ScriptClass *script, GameObject *obj, GameObject *target, float arrived_distance, bool follow)
{
	ActionParamsStruct params;
	params.Set_Basic(script, 100.0F, 0);
	params.Set_Movement(target, PRDemo_Get_Movement_Speed(obj), arrived_distance);
	params.MoveFollow = follow;
	return params;
}

static ActionParamsStruct PRDemo_Follow_Waypath_Params(
	ScriptClass *script, GameObject *obj, int waypath_id, int start_id, int end_id, bool splined)
{
	ActionParamsStruct params;
	params.Set_Basic(script, 100.0F, 0);
	params.Set_Movement(Vector3(0, 0, 0), PRDemo_Get_Movement_Speed(obj), 1.0F);
	params.MovePathfind = false;
	params.WaypathID = waypath_id;
	params.WaypointStartID = start_id;
	params.WaypointEndID = end_id;
	params.WaypathSplined = splined;
	return params;
}

static ActionParamsStruct PRDemo_Attack_Object_Params(
	ScriptClass *script, GameObject *target, float error, float range, bool primary_fire)
{
	ActionParamsStruct params;
	params.Set_Basic(script, 100.0F, 0);
	params.Set_Attack(target, range, error, primary_fire);
	return params;
}

static ActionParamsStruct PRDemo_Attack_Location_Params(
	ScriptClass *script, const Vector3 &location, float error, float range, bool primary_fire)
{
	ActionParamsStruct params;
	params.Set_Basic(script, 100.0F, 0);
	params.Set_Attack(location, range, error, primary_fire);
	return params;
}

static void PRDemo_Start_Timer_Impl(
	ScriptClass *script, GameObject *obj, float duration, int timer_id)
{
	Commands->Start_Timer(obj, script, duration, timer_id);
}

static void PRDemo_Start_Timer_Impl(
	ScriptClass *, GameObject *obj, ScriptClass *script, float duration, int timer_id)
{
	Commands->Start_Timer(obj, script, duration, timer_id);
}

static void PRDemo_Action_Movement_Goto_Location_Impl(
	ScriptClass *script, GameObject *obj, const Vector3 &location, float arrived_distance)
{
	Commands->Action_Goto(obj, PRDemo_Goto_Location_Params(script, obj, location, arrived_distance));
}

static void PRDemo_Action_Movement_Goto_Object_Impl(
	ScriptClass *script, GameObject *obj, GameObject *target, float arrived_distance)
{
	Commands->Action_Goto(obj, PRDemo_Goto_Object_Params(script, obj, target, arrived_distance, false));
}

static void PRDemo_Action_Movement_Follow_Object_Impl(
	ScriptClass *script, GameObject *obj, GameObject *target, float arrived_distance)
{
	Commands->Action_Goto(obj, PRDemo_Goto_Object_Params(script, obj, target, arrived_distance, true));
}

static void PRDemo_Action_Movement_Follow_Waypath_Impl(
	ScriptClass *script, GameObject *obj, int waypath_id, int start_id, int end_id, bool splined)
{
	Commands->Action_Goto(
		obj, PRDemo_Follow_Waypath_Params(script, obj, waypath_id, start_id, end_id, splined));
}

static void PRDemo_Action_Movement_Stop_Impl(ScriptClass *, GameObject *obj)
{
	Commands->Action_Reset(obj, 100.0F);
}

static void PRDemo_Action_Attack_Object_Impl(
	ScriptClass *script, GameObject *obj, GameObject *target, float error, float range,
	bool primary_fire = true)
{
	Commands->Action_Attack(obj, PRDemo_Attack_Object_Params(script, target, error, range, primary_fire));
}

static void PRDemo_Action_Attack_Location_Impl(
	ScriptClass *script, GameObject *obj, const Vector3 &location, float error, float range,
	bool primary_fire = true)
{
	Commands->Action_Attack(
		obj, PRDemo_Attack_Location_Params(script, location, error, range, primary_fire));
}

static void PRDemo_Action_Attack_Stop_Impl(ScriptClass *, GameObject *obj)
{
	Commands->Action_Reset(obj, 100.0F);
}

static void PRDemo_Display_Text_Impl(const char *message)
{
	Commands->Debug_Message(const_cast<char *>("%s"), message);
}

#define PRDemo_Start_Timer(...) PRDemo_Start_Timer_Impl(this, __VA_ARGS__)
#define PRDemo_Action_Movement_Goto_Location(...) \
	PRDemo_Action_Movement_Goto_Location_Impl(this, __VA_ARGS__)
#define PRDemo_Action_Movement_Goto_Object(...) \
	PRDemo_Action_Movement_Goto_Object_Impl(this, __VA_ARGS__)
#define PRDemo_Action_Movement_Follow_Object(...) \
	PRDemo_Action_Movement_Follow_Object_Impl(this, __VA_ARGS__)
#define PRDemo_Action_Movement_Follow_Waypath(...) \
	PRDemo_Action_Movement_Follow_Waypath_Impl(this, __VA_ARGS__)
#define PRDemo_Action_Movement_Stop(...) PRDemo_Action_Movement_Stop_Impl(this, __VA_ARGS__)
#define PRDemo_Action_Attack_Object(...) PRDemo_Action_Attack_Object_Impl(this, __VA_ARGS__)
#define PRDemo_Action_Attack_Location(...) PRDemo_Action_Attack_Location_Impl(this, __VA_ARGS__)
#define PRDemo_Action_Attack_Stop(...) PRDemo_Action_Attack_Stop_Impl(this, __VA_ARGS__)
#define PRDemo_Display_Text(...) PRDemo_Display_Text_Impl(__VA_ARGS__)

#endif
