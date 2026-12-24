// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "EditorPathTest.h"
#include "EditorWindow.h"
#include "utils.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "objectnode.h"
#include "vehicle.h"
#include "soldier.h"
#include "smartgameobj.h"
#include "pathfind.h"
#include "pathfindsector.h"
#include "path.h"
#include "pathobject.h"
#include "pathsolve.h"
#include "pathmgr.h"
#include "pathdebugplotter.h"


static PhysicalGameObj *
Get_Game_Obj (NodeClass *node)
{
	return (node->Get_Type () == NODE_TYPE_OBJECT) ? ((ObjectNodeClass *)node)->Peek_Game_Obj () : NULL;
}


static bool
Find_Objects (const char *test, const char *start_name, const char *end_name, const char *start_kind, NodeClass **start, NodeClass **end, CString &text)
{
	(*start) = NodeMgrClass::Find_Node (start_name);
	(*end) = NodeMgrClass::Find_Node (end_name);
	if ((*start) != NULL && (*end) != NULL) {
		return true;
	}

	CString missing;
	if ((*start) == NULL && (*end) == NULL) {
		missing.Format ("%s or %s", start_name, end_name);
	} else {
		missing = ((*start) == NULL) ? start_name : end_name;
	}
	text.Format ("%s goes from the object named %s to the object named %s. This level has no %s.\r\n\r\n"
		"Place %s where the path should start and any object where it should end. Then double-click each one and type its name in the Name box.",
		test, start_name, end_name, (LPCTSTR)missing, start_kind);
	return false;
}


static bool
Is_On_Ground (NodeClass *node, float fudge)
{
	Vector3 position = node->Get_Transform ().Get_Translation ();
	PathfindSectorClass *sector = PathfindClass::Get_Instance ()->Find_Sector (position, fudge);
	if (sector == NULL) {
		return false;
	}

	const AABoxClass &box = sector->Get_Bounding_Box ();
	Vector3 offset = position - box.Center;
	return WWMath::Fabs (offset.X) <= box.Extent.X + fudge && WWMath::Fabs (offset.Y) <= box.Extent.Y + fudge &&
		WWMath::Fabs (offset.Z) <= box.Extent.Z + fudge;
}


static bool
Solve (NodeClass *start, NodeClass *end, float fudge, float &length, CString &reason)
{
	if (!PathfindClass::Get_Instance ()->Does_Pathfind_Data_Exist ()) {
		reason = "This level has no pathfind data. Choose Pathfinding > Generate Sectors first.";
		return false;
	}

	PathObjectClass path_obj;
	if (start->Peek_Physics_Obj () != NULL) {
		path_obj.Initialize (*(start->Peek_Physics_Obj ()));
	}
	path_obj.Set_Max_Speed (10);

	float turn_radius = 0;
	PhysicalGameObj *game_obj = Get_Game_Obj (start);
	if (game_obj != NULL) {
		VehicleGameObj *vehicle = game_obj->As_VehicleGameObj ();
		if (vehicle != NULL) {
			turn_radius = vehicle->Get_Turn_Radius ();
		}
		path_obj.Set_Flag (PathObjectClass::IS_VEHICLE, vehicle != NULL);
		if (game_obj->As_SoldierGameObj () != NULL) {
			path_obj.Set_Key_Ring (game_obj->As_SoldierGameObj ()->Get_Key_Ring ());
		}
	}
	path_obj.Set_Turn_Radius (turn_radius);

	for (NodeClass *node = NodeMgrClass::Get_First (NODE_TYPE_WAYPATH); node != NULL; node = NodeMgrClass::Get_Next (node, NODE_TYPE_WAYPATH)) {
		node->Pre_Export ();
	}
	PathfindClass::Get_Instance ()->Generate_Waypath_Sectors_And_Portals ();

	PathSolveClass *path = PathMgrClass::Request_Path_Object ();
	path->Set_Path_Object (path_obj);
	path->Reset (start->Get_Transform ().Get_Translation (), end->Get_Transform ().Get_Translation (), fudge);
	path->Process_Initial_Sector ();
	while (path->Timestep () == PathSolveClass::THINKING) ;
	path->Unlink_Pathfind_Hooks ();

	const char *place = "%s is not on ground that the pathfind data covers. Move it onto walkable ground, or choose Pathfinding > Generate Sectors if the level has changed.";
	bool solved = false;
	switch (path->Get_State ())
	{
		case PathSolveClass::SOLVED_PATH:
		{
			PathClass *solved_path = new PathClass;
			solved_path->Set_Path_Object (path_obj);
			solved_path->Initialize (*path);
			length = solved_path->Get_Remaining_Path_Length ();
			solved_path->Display_Path (true);
			REF_PTR_RELEASE (solved_path);
			solved = true;
		}
		break;

		case PathSolveClass::ERROR_INVALID_START_POS:
			reason.Format (place, start->Get_Name ());
			break;

		case PathSolveClass::ERROR_INVALID_DEST_POS:
			reason.Format (place, end->Get_Name ());
			break;

		default:
			if (!Is_On_Ground (start, fudge) || !Is_On_Ground (end, fudge)) {
				reason.Format (place, Is_On_Ground (start, fudge) ? end->Get_Name () : start->Get_Name ());
				break;
			}
			reason.Format ("%s and %s are both on walkable ground, but the pathfind data has no connection between them that %s fits through.",
				start->Get_Name (), end->Get_Name (), start->Get_Name ());
			break;
	}

	PathMgrClass::Return_Path_Object (path);
	for (NodeClass *waypath = NodeMgrClass::Get_First (NODE_TYPE_WAYPATH); waypath != NULL; waypath = NodeMgrClass::Get_Next (waypath, NODE_TYPE_WAYPATH)) {
		waypath->Post_Export ();
	}
	return solved;
}


void
Editor_Test_Pathfind (void)
{
	const char *TITLE = "Test Pathfind";
	PathDebugPlotterClass::Get_Instance ()->Reset ();

	NodeClass *start = NULL;
	NodeClass *end = NULL;
	CString text;
	if (!Find_Objects (TITLE, "PathStart", "PathEnd", "a soldier, a vehicle or another object", &start, &end, text)) {

		CString unused;
		if (!Find_Objects (TITLE, "GotoStart", "GotoEnd", "", &start, &end, unused)) {
			EditorWindow_Notify (TITLE, text, true);
			return ;
		}
	}

	float length = 0;
	CString reason;
	CWaitCursor wait_cursor;
	bool solved = Solve (start, end, 3.0F, length, reason);
	wait_cursor.Restore ();
	if (!solved) {
		text.Format ("No path was found from %s to %s.\r\n\r\n%s", start->Get_Name (), end->Get_Name (), (LPCTSTR)reason);
		EditorWindow_Notify (TITLE, text, true);
		return ;
	}

	text.Format ("%s: found a path of %.1f m from %s to %s. It is drawn in the 3D view.\r\n", TITLE, length, start->Get_Name (), end->Get_Name ());
	::Output_Message (text);
	::Refresh_Main_View ();
	return ;
}


void
Editor_Test_Goto (void)
{
	const char *TITLE = "Test Goto";
	PathDebugPlotterClass::Get_Instance ()->Reset ();

	NodeClass *start = NULL;
	NodeClass *end = NULL;
	CString text;
	if (!Find_Objects (TITLE, "GotoStart", "GotoEnd", "a soldier or a vehicle", &start, &end, text)) {
		EditorWindow_Notify (TITLE, text, true);
		return ;
	}

	PhysicalGameObj *game_obj = Get_Game_Obj (start);
	if (game_obj == NULL || game_obj->As_SmartGameObj () == NULL) {
		text.Format ("%s is not a soldier or a vehicle, so it cannot move by itself. Give that name to a soldier or a vehicle.", start->Get_Name ());
		EditorWindow_Notify (TITLE, text, true);
		return ;
	}

	float length = 0;
	CString reason;
	CWaitCursor wait_cursor;
	bool solved = Solve (start, end, 2.0F, length, reason);
	if (solved) {
		::Get_Scene_Editor ()->DoObjectGoto (start, end);
	}
	wait_cursor.Restore ();
	if (!solved) {
		text.Format ("%s cannot go to %s: no path was found.\r\n\r\n%s", start->Get_Name (), end->Get_Name (), (LPCTSTR)reason);
		EditorWindow_Notify (TITLE, text, true);
		return ;
	}

	text.Format ("%s: %s is on its way to %s, %.1f m.\r\n", TITLE, start->Get_Name (), end->Get_Name (), length);
	::Output_Message (text);
	return ;
}
