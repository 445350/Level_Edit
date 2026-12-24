// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorfeatures.h"
#include "editorcollab.h"
#include "resource.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "groupmgr.h"
#include "cameramgr.h"
#include "leveleditview.h"
#include "mainfrm.h"
#include "mousemgr.h"
#include "editorcommands.h"
#include "utils.h"
#include "pathfind.h"
#include "camera.h"
#include "boxrobj.h"
#include "rinfo.h"
#include "ww3d.h"
#include "aabox.h"
#include "gitdatabase.h"
#include "EditorLibrary.h"
#include "filemgr.h"
#include "pscene.h"
#include <algorithm>
#include <stdio.h>

extern bool Is_Hidden_Run (void);


std::string
EditorLibrary_Mod_Folder (void)
{
	return std::string ((LPCTSTR)::Get_File_Mgr ()->Get_Base_Path ());
}




struct EditorGroupStruct
{
	CString					Name;
	std::vector<uint32>	IDs;
};

static std::vector<EditorGroupStruct>	Groups;
static CString									GroupsLevelPath;


static CString
Groups_File (LPCTSTR level_path)
{
	CString path = level_path;
	path += ".groups";
	return path;
}


static int
Find_Group (const char *name)
{
	for (size_t index = 0; index < Groups.size (); index ++) {
		if (Groups[index].Name.CompareNoCase (name) == 0) {
			return (int)index;
		}
	}

	return -1;
}


static void
Get_Group_Nodes (const EditorGroupStruct &group, NODE_LIST &nodes)
{
	for (size_t index = 0; index < group.IDs.size (); index ++) {
		NodeClass *node = NodeMgrClass::Find_Node (group.IDs[index]);
		if (node != NULL) {
			nodes.Add_Unique (node);
		}
	}

	return ;
}


static void
Groups_Changed (void)
{
	CLevelEditDoc *doc = ::Get_Current_Document ();
	if (doc != NULL) {
		doc->SetModifiedFlag (TRUE);
	}

	return ;
}


static int
Add_Selection_To_Group (const char *name)
{
	NODE_LIST nodes;
	EditorCommandsClass::Get_Selection (nodes);
	if (nodes.Count () == 0 || name == NULL || name[0] == 0) {
		return 0;
	}

	int index = Find_Group (name);
	if (index < 0) {
		EditorGroupStruct group;
		group.Name = name;
		Groups.push_back (group);
		index = (int)Groups.size () - 1;
	}

	EditorGroupStruct &group = Groups[index];
	int added = 0;
	for (int node_index = 0; node_index < nodes.Count (); node_index ++) {
		uint32 id = nodes[node_index]->Get_ID ();
		if (std::find (group.IDs.begin (), group.IDs.end (), id) == group.IDs.end ()) {
			group.IDs.push_back (id);
			added ++;
		}
	}

	Groups_Changed ();
	return added;
}


static int
Select_Group (const char *name, bool go_to)
{
	int index = Find_Group (name);
	if (index < 0) {
		return -1;
	}

	NODE_LIST nodes;
	Get_Group_Nodes (Groups[index], nodes);
	EditorCommandsClass::Select_Nodes (nodes, go_to);
	return nodes.Count ();
}


static bool
Delete_Group (const char *name)
{
	int index = Find_Group (name);
	if (index < 0) {
		return false;
	}

	Groups.erase (Groups.begin () + index);
	Groups_Changed ();
	return true;
}


static void
Load_Groups (LPCTSTR level_path)
{
	Groups.clear ();
	GroupsLevelPath = (level_path != NULL) ? level_path : "";
	if (GroupsLevelPath.IsEmpty ()) {
		return ;
	}

	FILE *file = ::fopen (Groups_File (GroupsLevelPath), "rt");
	if (file == NULL) {
		return ;
	}

	char line[1024];
	while (::fgets (line, sizeof (line), file) != NULL) {
		CString text = line;
		text.TrimRight ("\r\n \t");
		text.TrimLeft (" \t");
		if (text.IsEmpty () || text[0] == ';') {
			continue;
		}

		if (text[0] == '[' && text[text.GetLength () - 1] == ']') {
			EditorGroupStruct group;
			group.Name = text.Mid (1, text.GetLength () - 2);
			Groups.push_back (group);
		} else if (!Groups.empty ()) {
			uint32 id = (uint32)::strtoul (text, NULL, 10);
			if (id != 0) {
				Groups.back ().IDs.push_back (id);
			}
		}
	}

	::fclose (file);
	return ;
}


static void
Save_Groups (LPCTSTR level_path)
{
	if (level_path == NULL || level_path[0] == 0) {
		return ;
	}

	GroupsLevelPath	= level_path;
	CString filename	= Groups_File (level_path);
	if (Groups.empty ()) {
		::DeleteFile (filename);
		return ;
	}

	FILE *file = ::fopen (filename, "wt");
	if (file == NULL) {
		::Output_Message ("Could not save the object groups to " + filename + "\r\n");
		return ;
	}

	::fprintf (file, "; Level Editor object groups: [group name] then one object id a line\n");
	for (size_t index = 0; index < Groups.size (); index ++) {
		::fprintf (file, "[%s]\n", (LPCTSTR)Groups[index].Name);
		for (size_t id_index = 0; id_index < Groups[index].IDs.size (); id_index ++) {
			::fprintf (file, "%u\n", Groups[index].IDs[id_index]);
		}
	}

	::fclose (file);
	return ;
}


void
Editor_Features_On_Level_Changed (LPCTSTR path)
{
	Load_Groups (path);
	return ;
}


void
Editor_Features_On_Level_Saved (LPCTSTR path)
{
	Save_Groups (path);
	return ;
}


class CreateGroupDialogClass : public CDialog
{
public:
	CreateGroupDialogClass (CWnd *parent) : CDialog (IDD_CREATE_GROUP, parent) {}

	CString Name;

protected:
	virtual BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		HWND combo = ::GetDlgItem (m_hWnd, IDC_GROUP_LIST);
		for (size_t index = 0; index < Groups.size (); index ++) {
			::SendMessage (combo, CB_ADDSTRING, 0, (LPARAM)(LPCTSTR)Groups[index].Name);
		}

		::EnableWindow (::GetDlgItem (m_hWnd, IDOK), TRUE);
		::SetFocus (combo);
		return FALSE;
	}

	virtual void OnOK (void)
	{
		GetDlgItemText (IDC_GROUP_LIST, Name);
		Name.TrimLeft ();
		Name.TrimRight ();
		Name.Remove ('[');
		Name.Remove (']');
		if (Name.IsEmpty ()) {
			::MessageBeep (MB_ICONWARNING);
			return ;
		}

		CDialog::OnOK ();
	}
};


class GroupsDialogClass : public CDialog
{
public:
	GroupsDialogClass (CWnd *parent) : CDialog (IDD_EX_GROUPS, parent) {}

protected:
	CString Selected_Name (void)
	{
		CString name;
		CListBox *list = (CListBox *)GetDlgItem (IDC_EXG_LIST);
		int index = list->GetCurSel ();
		if (index != LB_ERR && index < (int)Groups.size ()) {
			name = Groups[list->GetItemData (index)].Name;
		}

		return name;
	}

	void Fill (const char *select_name = NULL)
	{
		CListBox *list = (CListBox *)GetDlgItem (IDC_EXG_LIST);
		list->ResetContent ();
		for (size_t index = 0; index < Groups.size (); index ++) {
			NODE_LIST nodes;
			Get_Group_Nodes (Groups[index], nodes);

			CString text;
			text.Format ("%s\t%d object%s", (LPCTSTR)Groups[index].Name, nodes.Count (), nodes.Count () == 1 ? "" : "s");
			int item = list->AddString (text);
			list->SetItemData (item, index);
			if (select_name != NULL && Groups[index].Name.CompareNoCase (select_name) == 0) {
				list->SetCurSel (item);
			}
		}

		if (list->GetCurSel () == LB_ERR && list->GetCount () > 0) {
			list->SetCurSel (0);
		}

		Update_Buttons ();
	}

	void Update_Buttons (void)
	{
		bool has_group = !Selected_Name ().IsEmpty ();
		bool has_selection = ::Get_Scene_Editor ()->Get_Selection_Mgr ().Get_Count () > 0;
		GetDlgItem (IDC_EXG_SELECT)->EnableWindow (has_group);
		GetDlgItem (IDC_EXG_DELETE)->EnableWindow (has_group);
		GetDlgItem (IDC_EXG_ADD)->EnableWindow (has_group && has_selection);
	}

	virtual BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		CListBox *list = (CListBox *)GetDlgItem (IDC_EXG_LIST);
		int tab = 150;
		list->SetTabStops (1, &tab);
		Fill ();
		return TRUE;
	}

	virtual BOOL OnCommand (WPARAM wparam, LPARAM lparam)
	{
		int id = LOWORD (wparam);
		int code = HIWORD (wparam);
		CString name = Selected_Name ();

		if (id == IDC_EXG_LIST && code == LBN_SELCHANGE) {
			Update_Buttons ();
		} else if ((id == IDC_EXG_LIST && code == LBN_DBLCLK) || id == IDC_EXG_SELECT) {
			if (!name.IsEmpty ()) {
				Select_Group (name, true);
				EndDialog (IDOK);
			}
			return TRUE;
		} else if (id == IDC_EXG_ADD) {
			if (!name.IsEmpty ()) {
				Add_Selection_To_Group (name);
				Fill (name);
			}
			return TRUE;
		} else if (id == IDC_EXG_DELETE) {
			if (!name.IsEmpty ()) {
				CString message;
				message.Format ("Remove the group \"%s\"?  The objects themselves stay in the level.", (LPCTSTR)name);
				if (::MessageBox (m_hWnd, message, "Groups", MB_ICONQUESTION | MB_YESNO) == IDYES) {
					Delete_Group (name);
					Fill ();
				}
			}
			return TRUE;
		}

		return CDialog::OnCommand (wparam, lparam);
	}
};


static bool		UseVisCamera		= false;
static bool		VisCameraApplied	= false;
static Vector2	SavedViewMin;
static Vector2	SavedViewMax;
static float	SavedZNear			= 0;
static float	SavedZFar			= 0;


static const char *	AUTO_VIEW_SECTION		= "Editor";
static const char *	AUTO_VIEW_KEY			= "AutoViewDistance";
static const float	AUTO_VIEW_MAX_FAR		= 50000.0F;
static const float	AUTO_VIEW_MARGIN		= 25.0F;

static const float	AUTO_VIEW_DEPTH_RATIO	= 4000.0F;

static const float	AUTO_VIEW_MAX_NEAR		= 20.0F;

static int		AutoViewDistance	= -1;
static bool		AutoViewApplied	= false;
static float	AutoSavedZNear		= 0;
static float	AutoSavedZFar		= 0;
static bool		AutoFogApplied		= false;
static float	AutoSavedFogStart	= 0;
static float	AutoSavedFogEnd	= 0;


static bool
Is_Auto_View_Distance_On (void)
{
	if (AutoViewDistance < 0) {
		AutoViewDistance = (theApp.GetProfileInt (AUTO_VIEW_SECTION, AUTO_VIEW_KEY, 1) != 0) ? 1 : 0;
	}

	return AutoViewDistance != 0;
}


static void
Set_Auto_View_Distance (bool onoff)
{
	AutoViewDistance = onoff ? 1 : 0;
	theApp.WriteProfileInt (AUTO_VIEW_SECTION, AUTO_VIEW_KEY, AutoViewDistance);
	return ;
}


static bool
Get_Auto_Clip_Planes (CameraClass *camera, float &znear, float &zfar, float *level_distance = NULL)
{
	if (camera == NULL || PhysicsSceneClass::Get_Instance () == NULL ||
		 camera->Get_Projection_Type () != CameraClass::PERSPECTIVE)
	{
		return false;
	}

	Vector3 world_min;
	Vector3 world_max;
	PhysicsSceneClass::Get_Instance ()->Get_Level_Extents (world_min, world_max);
	if (!(world_max.X > world_min.X) || !(world_max.Y > world_min.Y) || !(world_max.Z >= world_min.Z)) {
		return false;
	}

	Vector3 margin (AUTO_VIEW_MARGIN, AUTO_VIEW_MARGIN, AUTO_VIEW_MARGIN);
	world_min -= margin;
	world_max += margin;

	Matrix3D tm		= camera->Get_Transform ();
	Vector3 pos		= tm.Get_Translation ();
	Vector3 forward	= -tm.Get_Z_Vector ();
	forward.Normalize ();

	float deepest = 0;
	for (int corner = 0; corner < 8; corner ++) {
		Vector3 point ((corner & 1) ? world_max.X : world_min.X,
							(corner & 2) ? world_max.Y : world_min.Y,
							(corner & 4) ? world_max.Z : world_min.Z);
		float depth = Vector3::Dot_Product (point - pos, forward);
		deepest = max (deepest, depth);
	}

	float new_far = min (deepest, AUTO_VIEW_MAX_FAR);
	if (new_far <= zfar) {
		return false;
	}

	Vector3 closest;
	closest.X = max (world_min.X, min (pos.X, world_max.X));
	closest.Y = max (world_min.Y, min (pos.Y, world_max.Y));
	closest.Z = max (world_min.Z, min (pos.Z, world_max.Z));
	float box_distance = (closest - pos).Length ();

	Vector2 view_min;
	Vector2 view_max;
	camera->Get_View_Plane (view_min, view_max);
	float tan_x = max (WWMath::Fabs (view_min.X), WWMath::Fabs (view_max.X));
	float tan_y = max (WWMath::Fabs (view_min.Y), WWMath::Fabs (view_max.Y));
	float cos_widest = 1.0F / WWMath::Sqrt (1.0F + (tan_x * tan_x) + (tan_y * tan_y));

	float new_near = max (box_distance * cos_widest * 0.9F, new_far / AUTO_VIEW_DEPTH_RATIO);
	new_near = min (new_near, AUTO_VIEW_MAX_NEAR);
	new_near = max (new_near, znear);

	znear	= new_near;
	zfar	= new_far;
	if (level_distance != NULL) {
		*level_distance = box_distance;
	}

	return true;
}


static void
Apply_Auto_View_Distance (CameraClass *camera)
{
	AutoViewApplied = false;
	if (camera == NULL || !Is_Auto_View_Distance_On () || ::Get_Current_Document () == NULL) {
		return ;
	}

	float znear = 0;
	float zfar = 0;
	camera->Get_Clip_Planes (znear, zfar);
	AutoSavedZNear = znear;
	AutoSavedZFar = zfar;
	float level_distance = 0;
	if (Get_Auto_Clip_Planes (camera, znear, zfar, &level_distance)) {
		camera->Set_Clip_Planes (znear, zfar);
		AutoViewApplied = true;

		SceneClass *scene = ::Get_Scene_Editor ();
		if (scene != NULL && scene->Get_Fog_Enable () && level_distance > 0) {
			scene->Get_Fog_Range (&AutoSavedFogStart, &AutoSavedFogEnd);
			float fog_start	= AutoSavedFogStart + level_distance;
			float fog_end		= max (AutoSavedFogEnd + level_distance, zfar * 1.5F);
			scene->Set_Fog_Range (fog_start, max (fog_end, fog_start + 1.0F));
			AutoFogApplied = true;
		}
	}

	return ;
}


static void
Restore_Auto_View_Distance (CameraClass *camera)
{
	if (AutoViewApplied && camera != NULL) {
		camera->Set_Clip_Planes (AutoSavedZNear, AutoSavedZFar);
	}

	if (AutoFogApplied && ::Get_Scene_Editor () != NULL) {
		::Get_Scene_Editor ()->Set_Fog_Range (AutoSavedFogStart, AutoSavedFogEnd);
	}

	AutoViewApplied = false;
	AutoFogApplied = false;
	return ;
}


void
Editor_Features_Pre_Render (CameraClass *camera)
{
	VisCameraApplied = false;
	if (!UseVisCamera || camera == NULL || ::Get_Scene_Editor () == NULL) {

		Apply_Auto_View_Distance (camera);
		return ;
	}

	double hfov = 0;
	double vfov = 0;
	float znear = 0;
	float zfar = 0;
	::Get_Scene_Editor ()->Get_Vis_Camera_FOV (hfov, vfov);
	::Get_Scene_Editor ()->Get_Vis_Camera_Clip_Planes (znear, zfar);
	if (hfov <= 0 || vfov <= 0 || zfar <= znear) {
		Apply_Auto_View_Distance (camera);
		return ;
	}

	camera->Get_View_Plane (SavedViewMin, SavedViewMax);
	camera->Get_Clip_Planes (SavedZNear, SavedZFar);
	camera->Set_View_Plane ((float)hfov, (float)vfov);
	camera->Set_Clip_Planes (znear, zfar);
	VisCameraApplied = true;
	return ;
}


void
Editor_Features_Post_Render (CameraClass *camera)
{
	if (VisCameraApplied && camera != NULL) {
		camera->Set_View_Plane (SavedViewMin, SavedViewMax);
		camera->Set_Clip_Planes (SavedZNear, SavedZFar);
	}

	Restore_Auto_View_Distance (camera);
	VisCameraApplied = false;
	return ;
}


static bool							ShowRawSectors		= false;
static std::vector<AABoxClass>	RawSectors;
static std::vector<AABoxClass>	SectorBoxes;
static bool							SectorsShown		= false;

static const float	OVERLAY_RANGE		= 150.0F;
static const int		OVERLAY_MAX_BOXES	= 20000;


void
Editor_Features_Set_Raw_Sectors (const std::vector<AABoxClass> &boxes)
{
	RawSectors = boxes;
	SectorBoxes.clear ();
	SectorsShown = false;
	return ;
}


static void
Collect_Sector_Boxes (void)
{
	SectorBoxes.clear ();
	DynamicVectorClass<PathfindSectorClass *> list;
	PathfindClass::Get_Instance ()->Get_Sector_List (list);
	SectorBoxes.reserve (list.Count ());
	for (int index = 0; index < list.Count (); index ++) {
		if (list[index] != NULL) {
			SectorBoxes.push_back (list[index]->Get_Bounding_Box ());
		}
	}

	return ;
}


static void
Render_Boxes
(
	CameraClass &							camera,
	RenderInfoClass &						rinfo,
	AABoxRenderObjClass *				model,
	const std::vector<AABoxClass> &	boxes,
	bool										random_colours,
	const Vector3 &						colour,
	float										range = OVERLAY_RANGE
)
{
	Vector3 eye = camera.Get_Position ();
	float range2 = range * range;
	std::vector<std::pair<float, int> > near_boxes;
	for (size_t index = 0; index < boxes.size (); index ++) {
		Vector3 delta = boxes[index].Center - eye;
		float dist2 = delta.Length2 ();
		if (dist2 <= range2 && !camera.Cull_Box (boxes[index])) {
			near_boxes.push_back (std::pair<float, int> (dist2, (int)index));
		}
	}

	if ((int)near_boxes.size () > OVERLAY_MAX_BOXES) {
		std::nth_element (near_boxes.begin (), near_boxes.begin () + OVERLAY_MAX_BOXES, near_boxes.end ());
		near_boxes.resize (OVERLAY_MAX_BOXES);
	}

	for (size_t index = 0; index < near_boxes.size (); index ++) {
		int box_index = near_boxes[index].second;
		const AABoxClass &box = boxes[box_index];
		if (random_colours) {

			unsigned int hash = (unsigned int)box_index * 2654435761u;
			float green	= 0.5F + float ((hash >> 8) & 127) / 256.0F;
			float blue	= 0.5F + float ((hash >> 16) & 127) / 256.0F;
			model->Set_Color (Vector3 (0, green, blue));
		} else {
			model->Set_Color (colour);
		}

		model->Set_Local_Center_Extent (Vector3 (0, 0, 0), box.Extent);
		model->Set_Transform (Matrix3D (box.Center));
		model->Render (rinfo);
	}

	return ;
}


static void
Render_Author_Boxes (CameraClass &camera)
{
	RenderInfoClass rinfo (camera);
	AABoxRenderObjClass *model = new AABoxRenderObjClass;
	model->Set_Opacity (0.4F);
	int old_mask = WW3D::Get_Collision_Box_Display_Mask ();
	WW3D::Set_Collision_Box_Display_Mask (old_mask | 0x01);
	WW3D::Flush (rinfo);

	Vector3 color;
	const std::vector<AABoxClass> *boxes = NULL;
	for (int index = 0; (boxes = EditorCollabClass::Author_Boxes (index, color)) != NULL; index ++) {
		Render_Boxes (camera, rinfo, model, *boxes, false, color, 1000.0F);
	}

	WW3D::Flush (rinfo);
	WW3D::Set_Collision_Box_Display_Mask (old_mask);
	REF_PTR_RELEASE (model);
	return ;
}


void
Editor_Features_Render (CameraClass *camera)
{
	if (camera != NULL && EditorCollabClass::Is_Coloring ()) {
		Render_Author_Boxes (*camera);
	}
	if (camera == NULL || PathfindClass::Get_Instance () == NULL) {
		return ;
	}

	bool show_sectors = false;
#ifndef WWDEBUG
	show_sectors = PathfindClass::Get_Instance ()->Are_Sectors_Displayed ();
#endif
	if (show_sectors && !SectorsShown) {
		Collect_Sector_Boxes ();
	}
	SectorsShown = show_sectors;

	bool show_raw = ShowRawSectors && !RawSectors.empty ();
	if (!show_sectors && !show_raw) {
		return ;
	}

	RenderInfoClass rinfo (*camera);
	AABoxRenderObjClass *model = new AABoxRenderObjClass;
	model->Set_Opacity (0.25F);

	int old_mask = WW3D::Get_Collision_Box_Display_Mask ();
	WW3D::Set_Collision_Box_Display_Mask (old_mask | 0x01);
	WW3D::Flush (rinfo);

	if (show_sectors) {
		Render_Boxes (*camera, rinfo, model, SectorBoxes, true, Vector3 (0, 0, 0));
	}

	if (show_raw) {
		model->Set_Opacity (0.12F);
		Render_Boxes (*camera, rinfo, model, RawSectors, false, Vector3 (1.0F, 0.55F, 0.1F));
	}

	WW3D::Flush (rinfo);
	WW3D::Set_Collision_Box_Display_Mask (old_mask);
	REF_PTR_RELEASE (model);
	return ;
}


static bool
Has_Level (void)
{
	return ::Get_Current_Document () != NULL && ::Get_Scene_Editor () != NULL;
}


static void
Set_Camera_Mouse_Mode (MouseMgrClass::MOUSE_MODE mode)
{
	MouseMgrClass *mouse_mgr = ::Get_Mouse_Mgr ();
	if (mouse_mgr != NULL) {
		mouse_mgr->Set_Mouse_Mode (mode);
	}

	return ;
}


void
Editor_Features_On_Command (UINT id)
{
	CWnd *main_wnd = ::AfxGetMainWnd ();

	switch (id)
	{
		case IDM_EX_AUTO_LEVEL:
			if (::Get_Camera_Mgr () != NULL) {
				::Get_Camera_Mgr ()->Level_Camera ();
				::Refresh_Main_View ();
			}
			break;

		case IDM_EX_CREATE_GROUP:
		{
			CreateGroupDialogClass dialog (main_wnd);
			if (dialog.DoModal () == IDOK) {
				int added = Add_Selection_To_Group (dialog.Name);
				CString message;
				message.Format ("Added %d object%s to group \"%s\".\r\n", added, added == 1 ? "" : "s", (LPCTSTR)dialog.Name);
				::Output_Message (message);
			}
			break;
		}

		case IDM_EX_GROUPS:
		{
			GroupsDialogClass dialog (main_wnd);
			dialog.DoModal ();
			break;
		}

		case IDM_EX_VIS_CAMERA:
			UseVisCamera = !UseVisCamera;
			::Refresh_Main_View ();
			break;

		case IDM_EX_AUTO_VIEW_DISTANCE:
			Set_Auto_View_Distance (!Is_Auto_View_Distance_On ());
			::Refresh_Main_View ();
			break;

		case IDM_EX_RAW_SECTORS:
			ShowRawSectors = !ShowRawSectors;
			::Refresh_Main_View ();
			break;

		case IDM_EX_CAMERA_FLY:
			Set_Camera_Mouse_Mode (MouseMgrClass::MODE_CAMERA_FLY);
			break;

		case IDM_EX_LIBRARY:
			EditorLibrary_Show_Settings ();
			break;

		case IDM_EX_GIT_TEST:
		case IDM_EX_GIT_PULL:
		case IDM_EX_GIT_PUSH:
		{
			const char *operation = (id == IDM_EX_GIT_TEST) ? "test" : (id == IDM_EX_GIT_PULL) ? "pull" : "push";
			if (id == IDM_EX_GIT_PUSH &&
				 ::MessageBox (main_wnd->m_hWnd, "Push the mod package's committed changes to its Git remote?",
									"Git Push", MB_ICONQUESTION | MB_YESNO) != IDYES)
			{
				break;
			}

			CWaitCursor wait_cursor;
			std::string report;
			bool ok = GitDatabaseClass::Remote_Command (operation, report);
			if (ok && id == IDM_EX_GIT_PULL) {
				report += "\n\nFiles the editor already has open are not reloaded: reopen the level to see pulled changes.";
			}
			::Output_Message ((report + "\r\n").c_str ());
			::MessageBox (main_wnd->m_hWnd, report.c_str (), "Git", MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONEXCLAMATION));
			break;
		}

		case IDM_EX_BATCH_EXPORT:

			if (::Get_Current_Document () == NULL || ::Get_Current_Document ()->SaveModified ()) {
				::Get_Current_Document ()->SetModifiedFlag (FALSE);
				main_wnd->SendMessage (WM_COMMAND, MAKEWPARAM (IDM_BATCH_EXPORT, 0), 0);
			}
			break;
	}

	return ;
}


void
Editor_Features_Update_Vis_Camera (CCmdUI *cmd_ui)
{
	cmd_ui->Enable (Has_Level ());
	cmd_ui->SetCheck (UseVisCamera ? 1 : 0);
	return ;
}


bool
Editor_Features_On_Update_Command (CCmdUI *cmd_ui)
{
	switch (cmd_ui->m_nID)
	{
		case IDM_EX_AUTO_LEVEL:
			cmd_ui->Enable (Has_Level ());
			return true;

		case IDM_EX_CREATE_GROUP:
			cmd_ui->Enable (Has_Level () && ::Get_Scene_Editor ()->Get_Selection_Mgr ().Get_Count () > 0);
			return true;

		case IDM_EX_GROUPS:
			cmd_ui->Enable (Has_Level ());
			return true;

		case IDM_EX_VIS_CAMERA:
			Editor_Features_Update_Vis_Camera (cmd_ui);
			return true;

		case IDM_EX_AUTO_VIEW_DISTANCE:
			cmd_ui->Enable (TRUE);
			cmd_ui->SetCheck (Is_Auto_View_Distance_On () ? 1 : 0);
			return true;

		case IDM_EX_RAW_SECTORS:
			cmd_ui->Enable (!RawSectors.empty ());
			cmd_ui->SetCheck ((ShowRawSectors && !RawSectors.empty ()) ? 1 : 0);
			return true;

		case IDM_EX_CAMERA_FLY:
			cmd_ui->Enable (Has_Level ());
			cmd_ui->SetCheck ((::Get_Mouse_Mgr () != NULL && ::Get_Mouse_Mgr ()->Get_Mouse_Mode () == MouseMgrClass::MODE_CAMERA_FLY) ? 1 : 0);
			return true;

		case IDM_EX_BATCH_EXPORT:
		case IDM_EX_LIBRARY:
		case IDM_EX_GIT_TEST:
		case IDM_EX_GIT_PULL:
		case IDM_EX_GIT_PUSH:
			cmd_ui->Enable (TRUE);
			return true;
	}

	return false;
}


static std::string
Json_String (const char *text)
{
	std::string out = "\"";
	for (const char *pos = text; *pos != 0; pos ++) {
		unsigned char ch = (unsigned char)*pos;
		if (ch == '"' || ch == '\\') {
			out += '\\';
			out += (char)ch;
		} else if (ch < 0x20) {
			char buffer[8];
			::sprintf (buffer, "\\u%04x", ch);
			out += buffer;
		} else {
			out += (char)ch;
		}
	}

	out += "\"";
	return out;
}


static bool
Parse_On_Off (const std::vector<std::string> &tokens, bool current)
{
	if (tokens.size () < 2) {
		return !current;
	}

	return (::lstrcmpi (tokens[1].c_str (), "on") == 0 || tokens[1] == "1" || ::lstrcmpi (tokens[1].c_str (), "true") == 0);
}


bool
Editor_Features_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = false;
	if (tokens.empty ()) {
		return true;
	}

	std::string command = tokens[0];
	for (size_t index = 0; index < command.size (); index ++) {
		command[index] = (char)::tolower (command[index]);
	}

	std::string name;
	for (size_t index = 1; index < tokens.size (); index ++) {
		if (index > 1) {
			name += " ";
		}
		name += tokens[index];
	}

	char buffer[256];

	if (command == "group-create") {
		handled = true;
		if (name.empty ()) {
			error = "usage: group-create <name> (adds the selected objects)";
			return false;
		}
		int added = Add_Selection_To_Group (name.c_str ());
		::sprintf (buffer, "%d", added);
		result = buffer;
		return true;
	}

	if (command == "group-select") {
		handled = true;
		int count = Select_Group (name.c_str (), false);
		if (count < 0) {
			error = "no group named " + name;
			return false;
		}
		::sprintf (buffer, "%d", count);
		result = buffer;
		return true;
	}

	if (command == "group-delete") {
		handled = true;
		if (!Delete_Group (name.c_str ())) {
			error = "no group named " + name;
			return false;
		}
		result = "true";
		return true;
	}

	if (command == "groups") {
		handled = true;
		result = "[";
		for (size_t index = 0; index < Groups.size (); index ++) {
			NODE_LIST nodes;
			Get_Group_Nodes (Groups[index], nodes);
			if (index > 0) {
				result += ",";
			}
			result += "{\"name\":" + Json_String (Groups[index].Name) + ",\"ids\":[";
			for (size_t id_index = 0; id_index < Groups[index].IDs.size (); id_index ++) {
				::sprintf (buffer, "%s%u", id_index > 0 ? "," : "", Groups[index].IDs[id_index]);
				result += buffer;
			}
			::sprintf (buffer, "],\"in_level\":%d}", nodes.Count ());
			result += buffer;
		}
		result += "]";
		return true;
	}

	if (command == "raw-sectors") {
		handled = true;
		ShowRawSectors = Parse_On_Off (tokens, ShowRawSectors);
		::sprintf (buffer, "{\"shown\":%s,\"boxes\":%d}", ShowRawSectors ? "true" : "false", (int)RawSectors.size ());
		result = buffer;
		::Refresh_Main_View ();
		return true;
	}

	if (command == "show-sectors") {
		handled = true;
		bool onoff = Parse_On_Off (tokens, PathfindClass::Get_Instance ()->Are_Sectors_Displayed ());
		PathfindClass::Get_Instance ()->Display_Sectors (onoff);
		DynamicVectorClass<PathfindSectorClass *> list;
		PathfindClass::Get_Instance ()->Get_Sector_List (list);
		::sprintf (buffer, "{\"shown\":%s,\"sectors\":%d}", onoff ? "true" : "false", list.Count ());
		result = buffer;
		::Refresh_Main_View ();
		return true;
	}

	if (command == "vis-camera") {
		handled = true;
		UseVisCamera = Parse_On_Off (tokens, UseVisCamera);
		result = UseVisCamera ? "true" : "false";
		::Refresh_Main_View ();
		return true;
	}

	if (command == "auto-view-distance") {
		handled = true;
		bool onoff = Parse_On_Off (tokens, Is_Auto_View_Distance_On ());
		if (onoff != Is_Auto_View_Distance_On ()) {
			Set_Auto_View_Distance (onoff);
		}

		float znear = 0;
		float zfar = 0;
		float auto_near = 0;
		float auto_far = 0;
		if (Has_Level ()) {
			::Get_Camera_Mgr ()->Get_Camera ()->Get_Clip_Planes (znear, zfar);
			auto_near = znear;
			auto_far = zfar;
			if (onoff) {
				Get_Auto_Clip_Planes (::Get_Camera_Mgr ()->Get_Camera (), auto_near, auto_far);
			}
		}

		::sprintf (buffer, "{\"on\":%s,\"near\":%.3f,\"far\":%.1f,\"view_near\":%.3f,\"view_far\":%.1f}",
			onoff ? "true" : "false", znear, zfar, auto_near, auto_far);
		result = buffer;
		::Refresh_Main_View ();
		return true;
	}

	if (command == "window-picture") {
		handled = true;
		CMainFrame *frame = (CMainFrame *)::AfxGetMainWnd ();
		if (tokens.size () < 2 || !::Is_Hidden_Run () || frame == NULL) {
			error = "usage, in a hidden run: window-picture <file.bmp> [tab 0-5]";
			return false;
		}

		if (tokens.size () > 2) {
			CWnd *tab = frame->Get_Main_Dialog_Bar ().GetDlgItem (IDC_LIBRARY_TAB);
			NMHDR notify = { tab->m_hWnd, IDC_LIBRARY_TAB, (UINT)TCN_SELCHANGE };
			tab->SendMessage (TCM_SETCURSEL, ::atoi (tokens[2].c_str ()));
			frame->Get_Main_Dialog_Bar ().SendMessage (WM_NOTIFY, IDC_LIBRARY_TAB, (LPARAM)&notify);
		}

		CRect rect;
		frame->GetWindowRect (&rect);
		BITMAPINFOHEADER info = { sizeof (info), rect.Width (), rect.Height (), 1, 24, BI_RGB };
		info.biSizeImage = ((info.biWidth * 3 + 3) & ~3) * info.biHeight;
		void *bits = NULL;
		HDC dc = ::CreateCompatibleDC (NULL);
		HBITMAP bitmap = ::CreateDIBSection (dc, (BITMAPINFO *)&info, DIB_RGB_COLORS, &bits, NULL, 0);
		HGDIOBJ old = ::SelectObject (dc, bitmap);
		frame->SendMessage (WM_PRINT, (WPARAM)dc, PRF_CHILDREN | PRF_CLIENT | PRF_NONCLIENT | PRF_ERASEBKGND);
		::GdiFlush ();

		BITMAPFILEHEADER header = { 0x4D42, 0, 0, 0, sizeof (header) + sizeof (info) };
		header.bfSize = header.bfOffBits + info.biSizeImage;
		FILE *file = ::fopen (tokens[1].c_str (), "wb");
		bool written = (file != NULL && bits != NULL);
		if (written) {
			::fwrite (&header, sizeof (header), 1, file);
			::fwrite (&info, sizeof (info), 1, file);
			::fwrite (bits, info.biSizeImage, 1, file);
		}
		if (file != NULL) {
			::fclose (file);
		}
		::SelectObject (dc, old);
		::DeleteObject (bitmap);
		::DeleteDC (dc);
		if (!written) {
			error = "could not write " + tokens[1];
			return false;
		}
		result = Json_String (tokens[1].c_str ());
		return true;
	}

	if (command == "panel-width") {
		handled = true;
		CMainFrame *frame = (CMainFrame *)::AfxGetMainWnd ();
		CLevelEditView *view = ::Get_Main_View ();
		if (frame == NULL || view == NULL) {
			error = "no window";
			return false;
		}

		int drag_device = 0;
		int drag_view = 0;
		double step_ms = 0;
		double slowest_ms = 0;
		MainDialogBarClass &panel = frame->Get_Main_Dialog_Bar ();
		if (tokens.size () > 1 && (tokens[1] == "drag" || tokens[1] == "double-click")) {
			if (!::Is_Hidden_Run () || (tokens[1] == "drag" && tokens.size () < 4)) {
				error = "usage, in a hidden run: panel-width drag <from x> <to x> [steps] [escape|lost], or panel-width double-click";
				return false;
			}
			if (tokens[1] == "drag") {
				int from = ::atoi (tokens[2].c_str ());
				int to = ::atoi (tokens[3].c_str ());
				panel.SendMessage (WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM (from, 200));

				CRect start;
				panel.GetWindowRect (&start);
				int steps = max ((tokens.size () > 4) ? ::atoi (tokens[4].c_str ()) : 2, 1);
				double slowest = 0;
				double total = 0;
				int x = from;
				for (int step = 1; step <= steps; step ++) {
					CRect now;
					panel.GetWindowRect (&now);
					x = start.left + from + (to - from) * step / steps - now.left;
					LARGE_INTEGER frequency, begin, end;
					::QueryPerformanceFrequency (&frequency);
					::QueryPerformanceCounter (&begin);
					panel.SendMessage (WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM (x, 200));
					::QueryPerformanceCounter (&end);
					double ms = (end.QuadPart - begin.QuadPart) * 1000.0 / frequency.QuadPart;
					slowest = max (slowest, ms);
					total += ms;
				}

				int bits = 0;
				int height = 0;
				bool windowed = false;
				WW3D::Get_Device_Resolution (drag_device, height, bits, windowed);
				CRect view_rect, now;
				view->GetClientRect (&view_rect);
				drag_view = view_rect.Width ();
				step_ms = total / steps;
				slowest_ms = slowest;
				panel.GetWindowRect (&now);

				std::string ending = (tokens.size () > 5) ? tokens[5] : "";
				if (ending == "escape") {
					MSG key = { frame->m_hWnd, WM_KEYDOWN, VK_ESCAPE, 0 };
					::AfxPreTranslateMessage (&key);
				} else if (ending == "lost") {
					::ReleaseCapture ();
				}
				panel.SendMessage (WM_LBUTTONUP, 0, MAKELPARAM (start.left + to - now.left, 200));
			} else {
				panel.SendMessage (WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM (2, 200));
			}
		} else if (tokens.size () > 1) {
			int width = ::atoi (tokens[1].c_str ());
			if (width <= 0) {
				error = "usage: panel-width [pixels]";
				return false;
			}
			panel.Set_Panel_Width (width);
		}

		CRect frame_rect, panel_rect, view_rect, tab_rect;
		frame->GetClientRect (&frame_rect);
		frame->ClientToScreen (&frame_rect);
		panel.GetWindowRect (&panel_rect);
		view->GetWindowRect (&view_rect);
		panel.GetDlgItem (IDC_LIBRARY_TAB)->GetWindowRect (&tab_rect);
		CRect client_rect;
		view->GetClientRect (&client_rect);
		int device_width = 0;
		int device_height = 0;
		int device_bits = 0;
		bool is_windowed = false;
		WW3D::Get_Device_Resolution (device_width, device_height, device_bits, is_windowed);
		char text[512];
		::sprintf (text, "{\"panel\":%d,\"default\":%d,\"view\":%d,\"gap\":%d,\"tabs\":%d,\"window\":%d,"
			"\"view_client\":%d,\"device\":%d,\"drag_view_client\":%d,\"drag_device\":%d,\"step_ms\":%.1f,\"slowest_step_ms\":%.1f}",
			panel_rect.Width (), panel.Get_Default_Panel_Width (), view_rect.Width (), panel_rect.left - view_rect.right,
			tab_rect.Width (), frame_rect.Width (), client_rect.Width (), device_width, drag_view, drag_device, step_ms, slowest_ms);
		result = text;
		return true;
	}

	if (command == "auto-level") {
		handled = true;
		if (!Has_Level ()) {
			error = "no level";
			return false;
		}

		::Get_Camera_Mgr ()->Level_Camera ();
		for (int frame = 0; frame < 200; frame ++) {
			::Get_Camera_Mgr ()->On_Frame ();
		}

		Matrix3D tm = ::Get_Camera_Mgr ()->Get_Camera ()->Get_Transform ();
		Vector3 x_axis = tm.Get_X_Vector ();
		::sprintf (buffer, "{\"x_axis_z\":%.4f}", x_axis.Z);
		result = buffer;
		::Refresh_Main_View ();
		return true;
	}

	if (command == "git-test" || command == "git-pull" || command == "git-push") {
		handled = true;
		std::string report;
		bool ok = GitDatabaseClass::Remote_Command (command.c_str () + 4, report);
		if (!ok) {
			error = report;
			return false;
		}
		result = Json_String (report.c_str ());
		return true;
	}

	if (command == "camera-mode") {
		handled = true;
		if (tokens.size () < 2) {
			error = "usage: camera-mode default|fly|orbit";
			return false;
		}

		if (::lstrcmpi (tokens[1].c_str (), "fly") == 0) {
			Set_Camera_Mouse_Mode (MouseMgrClass::MODE_CAMERA_FLY);
		} else if (::lstrcmpi (tokens[1].c_str (), "orbit") == 0) {
			Set_Camera_Mouse_Mode (MouseMgrClass::MODE_CAMERA_ORBIT);
		} else if (::lstrcmpi (tokens[1].c_str (), "default") == 0) {
			Set_Camera_Mouse_Mode (MouseMgrClass::MODE_CAMERA_DEFAULT);
		} else {
			error = "unknown camera mode " + tokens[1];
			return false;
		}

		result = Json_String (tokens[1].c_str ());
		return true;
	}

	return true;
}
