// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "uiscale.h"
#include "textureloader.h"
#include "editormeshcommands.h"
#include "editorextensions.h"
#include "editorlevelcheck.h"
#include "editorlightmap.h"
#include "editorfind.h"
#include "editorsafety.h"
#include "editorrecovery.h"
#include "EditorUpdate.h"
#include "editorcommands.h"
#include "editorbatch.h"
#include "editorserve.h"
#include "editorcollab.h"
#include "editorfeatures.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "leveleditview.h"
#include "resource.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "nodetypes.h"
#include "preset.h"
#include "presetmgr.h"
#include "presetsform.h"
#include "undomgr.h"
#include "mover.h"
#include "groupmgr.h"
#include "gitdatabase.h"
#include "utils.h"
#include "castres.h"
#include "collisiongroups.h"
#include "phys.h"
#include "pathfind.h"
#include "dx8wrapper.h"
#include "editorstandindevice.h"
#include <shellapi.h>
#include <math.h>
#include <map>
#include <set>
#include <algorithm>
#include <objbase.h>
#include <gdiplus.h>

#pragma comment (lib, "gdiplus.lib")


static const char *EDITOR_SECTION = "Editor";


static bool
Has_Switch (const char *name)
{
	for (int index = 1; index < __argc; index ++) {
		if (::lstrcmpi (__argv[index], name) == 0) {
			return true;
		}
	}
	return false;
}

static bool		GridSnapOn		= false;
static float	GridSize			= 1.0F;
static bool		AngleSnapOn		= false;
static float	AngleStepDeg	= 15.0F;
static bool		SettingsLoaded	= false;


static float
Read_Float_Setting (const char *name, float default_value)
{
	CString text = theApp.GetProfileString (EDITOR_SECTION, name, "");
	if (text.IsEmpty ()) {
		return default_value;
	}
	return (float)::atof (text);
}


static void
Write_Float_Setting (const char *name, float value)
{
	CString text;
	text.Format ("%g", value);
	theApp.WriteProfileString (EDITOR_SECTION, name, text);
	return ;
}


static void
Load_Settings (void)
{
	GridSnapOn		= theApp.GetProfileInt (EDITOR_SECTION, "GridSnap", 0) != 0;
	AngleSnapOn		= theApp.GetProfileInt (EDITOR_SECTION, "AngleSnap", 0) != 0;
	GridSize			= Read_Float_Setting ("GridSize", 1.0F);
	AngleStepDeg	= Read_Float_Setting ("AngleStep", 15.0F);
	if (GridSize <= 0.0F || GridSize > 1000.0F) {
		GridSize = 1.0F;
	}
	if (AngleStepDeg <= 0.0F || AngleStepDeg > 180.0F) {
		AngleStepDeg = 15.0F;
	}

	int undo_levels = theApp.GetProfileInt (EDITOR_SECTION, "UndoLevels", UNDO_LEVELS_DEFAULT);
	if (Has_Switch ("-legacy-undo")) {
		undo_levels = UNDO_LEVELS;
	}
	UndoMgrClass::Set_Max_Levels (undo_levels);
	SettingsLoaded = true;
	return ;
}


static bool
Read_Dpi_Setting (void)
{
	CString key_name;
	key_name.Format ("Software\\Westwood Studios\\%s\\%s", ::AfxGetAppName (), EDITOR_SECTION);

	DWORD value = 1;
	DWORD size = sizeof (value);
	if (::RegGetValue (HKEY_CURRENT_USER, key_name, "DpiAware", RRF_RT_REG_DWORD, NULL, &value, &size) != ERROR_SUCCESS) {
		value = 1;
	}
	return value != 0;
}


float
Editor_Grid_Snap_Size (void)
{
	return GridSnapOn ? GridSize : 0.0F;
}


float
Editor_Angle_Snap_Radians (void)
{
	return AngleSnapOn ? DEG_TO_RADF (AngleStepDeg) : 0.0F;
}


class EditorSettingsDialogClass : public CDialog
{
public:
	EditorSettingsDialogClass (CWnd *parent) : CDialog (IDD_EDITOR_SETTINGS, parent) {}

protected:
	virtual BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		SetDlgItemInt (IDC_SET_AUTOSAVE, EditorSafetyClass::Get_Autosave_Minutes (), FALSE);
		CheckDlgButton (IDC_SET_BACKUPS, EditorSafetyClass::Get_Keep_Backups () ? BST_CHECKED : BST_UNCHECKED);
		SetDlgItemInt (IDC_SET_UNDO, UndoMgrClass::Get_Max_Levels (), FALSE);
		CString text;
		text.Format ("%g", GridSize);
		SetDlgItemText (IDC_SET_GRID, text);
		text.Format ("%g", AngleStepDeg);
		SetDlgItemText (IDC_SET_ANGLE, text);
		CheckDlgButton (IDC_SET_DPI, Read_Dpi_Setting () ? BST_CHECKED : BST_UNCHECKED);
		CheckDlgButton (IDC_SET_GIT, GitDatabaseClass::Get_Setting ("GitAssets", false) ? BST_CHECKED : BST_UNCHECKED);
		CheckDlgButton (IDC_SET_GIT_COMMIT, GitDatabaseClass::Get_Setting ("GitCommit", true) ? BST_CHECKED : BST_UNCHECKED);
		CheckDlgButton (IDC_SET_GIT_LOCKS, GitDatabaseClass::Get_Setting ("GitLocks", false) ? BST_CHECKED : BST_UNCHECKED);
		GitDatabaseClass::Settings_Init (this);
		return TRUE;
	}

	virtual BOOL OnCommand (WPARAM wparam, LPARAM lparam)
	{
		if (HIWORD (wparam) == BN_CLICKED && GitDatabaseClass::Settings_Command (this, LOWORD (wparam))) {
			return TRUE;
		}
		return CDialog::OnCommand (wparam, lparam);
	}

	virtual void OnOK (void)
	{
		CString grid_text;
		CString angle_text;
		GetDlgItemText (IDC_SET_GRID, grid_text);
		GetDlgItemText (IDC_SET_ANGLE, angle_text);
		float grid = (float)::atof (grid_text);
		float angle = (float)::atof (angle_text);
		if (grid <= 0.0F || grid > 1000.0F) {
			MessageBox ("The grid size must be more than 0 and at most 1000 metres.", "Editor Settings", MB_OK | MB_ICONEXCLAMATION);
			return ;
		}
		if (angle <= 0.0F || angle > 180.0F) {
			MessageBox ("The rotation step must be more than 0 and at most 180 degrees.", "Editor Settings", MB_OK | MB_ICONEXCLAMATION);
			return ;
		}

		int undo_levels = (int)GetDlgItemInt (IDC_SET_UNDO, NULL, FALSE);
		if (undo_levels < 1) {
			undo_levels = 1;
		}

		EditorSafetyClass::Set_Autosave_Minutes ((int)GetDlgItemInt (IDC_SET_AUTOSAVE, NULL, FALSE));
		EditorSafetyClass::Set_Keep_Backups (IsDlgButtonChecked (IDC_SET_BACKUPS) == BST_CHECKED);
		theApp.WriteProfileInt (EDITOR_SECTION, "UndoLevels", undo_levels);
		UndoMgrClass::Set_Max_Levels (undo_levels);
		GridSize = grid;
		AngleStepDeg = angle;
		Write_Float_Setting ("GridSize", grid);
		Write_Float_Setting ("AngleStep", angle);
		theApp.WriteProfileInt (EDITOR_SECTION, "DpiAware", IsDlgButtonChecked (IDC_SET_DPI) == BST_CHECKED ? 1 : 0);
		GitDatabaseClass::Set_Setting ("GitAssets", IsDlgButtonChecked (IDC_SET_GIT) == BST_CHECKED);
		GitDatabaseClass::Set_Setting ("GitCommit", IsDlgButtonChecked (IDC_SET_GIT_COMMIT) == BST_CHECKED);
		GitDatabaseClass::Set_Setting ("GitLocks", IsDlgButtonChecked (IDC_SET_GIT_LOCKS) == BST_CHECKED);
		GitDatabaseClass::Settings_Save (this);
		CDialog::OnOK ();
		return ;
	}
};


class EditorFindDialogClass : public CDialog
{
public:
	EditorFindDialogClass (void) : CDialog () {}

	static void Show (void)
	{
		if (Instance == NULL) {
			Instance = new EditorFindDialogClass;
			if (!Instance->Create (IDD_EDITOR_FIND, ::AfxGetMainWnd ())) {
				delete Instance;
				Instance = NULL;
				return ;
			}
		}
		Instance->ShowWindow (SW_SHOW);
		Instance->SetForegroundWindow ();
		Instance->GetDlgItem (IDC_FIND_TEXT)->SetFocus ();
		((CEdit *)Instance->GetDlgItem (IDC_FIND_TEXT))->SetSel (0, -1);
		Instance->Refresh ();
		return ;
	}

	static void Close (void)
	{
		if (Instance != NULL) {
			Instance->DestroyWindow ();
		}
	}

protected:
	enum { MAX_RESULTS = 5000, REFRESH_TIMER = 1 };

	virtual BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		CheckRadioButton (IDC_FIND_PRESETS, IDC_FIND_OBJECTS, IDC_FIND_OBJECTS);
		CComboBox *where = (CComboBox *)GetDlgItem (IDC_FIND_WHERE);
		for (int index = 0; index < EditorFindClass::WHERE_COUNT; index ++) {
			where->AddString (EditorFindClass::Get_Title (index));
		}
		where->SetCurSel (EditorFindClass::NAMES);
		return TRUE;
	}

	virtual void OnCancel (void)		{ DestroyWindow (); }
	virtual void OnOK (void)			{ Go_To (); }
	virtual void PostNcDestroy (void)	{ Instance = NULL; delete this; }

	virtual BOOL OnCommand (WPARAM wparam, LPARAM lparam)
	{
		int id = LOWORD (wparam);
		int code = HIWORD (wparam);
		if (id == IDC_FIND_TEXT && code == EN_CHANGE) {
			SetTimer (REFRESH_TIMER, 200, NULL);
			return TRUE;
		}
		if ((id == IDC_FIND_PRESETS || id == IDC_FIND_OBJECTS) && code == BN_CLICKED) {
			Refresh ();
			return TRUE;
		}
		if (id == IDC_FIND_WHERE && code == CBN_SELCHANGE) {
			Refresh ();
			return TRUE;
		}
		if (id == IDC_FIND_RESULTS && code == LBN_DBLCLK) {
			Go_To ();
			return TRUE;
		}
		if (id == IDC_FIND_GOTO && code == BN_CLICKED) {
			Go_To ();
			return TRUE;
		}
		if (id == IDC_FIND_INSTANCES && code == BN_CLICKED) {
			Select_Instances ();
			return TRUE;
		}
		return CDialog::OnCommand (wparam, lparam);
	}

	virtual LRESULT WindowProc (UINT message, WPARAM wparam, LPARAM lparam)
	{
		if (message == WM_TIMER && wparam == REFRESH_TIMER) {
			KillTimer (REFRESH_TIMER);
			Refresh ();
			return 0;
		}
		return CDialog::WindowProc (message, wparam, lparam);
	}

	bool Searching_Presets (void) { return IsDlgButtonChecked (IDC_FIND_PRESETS) == BST_CHECKED; }

	void Refresh (void)
	{
		CListBox *list = (CListBox *)GetDlgItem (IDC_FIND_RESULTS);
		CString needle;
		GetDlgItemText (IDC_FIND_TEXT, needle);
		needle.TrimLeft ();
		needle.TrimRight ();
		needle.MakeLower ();
		EditorFindClass finder (needle, max (0, ((CComboBox *)GetDlgItem (IDC_FIND_WHERE))->GetCurSel ()));
		std::string why;
		CString longest;
		CWaitCursor wait;

		list->SetRedraw (FALSE);
		list->ResetContent ();
		int total = 0;
		if (Searching_Presets ()) {
			for (PresetClass *preset = PresetMgrClass::Get_First (); preset != NULL; preset = PresetMgrClass::Get_Next (preset)) {
				if (finder.Matches (preset, why)) {
					total ++;
					if (list->GetCount () < MAX_RESULTS) {
						CString line;
						line.Format ("%s   (%u)", preset->Get_Name (), preset->Get_ID ());
						if (!why.empty ()) {
							line += CString ("   ") + why.c_str ();
						}
						int index = list->AddString (line);
						longest = (line.GetLength () > longest.GetLength ()) ? line : longest;
						list->SetItemData (index, preset->Get_ID ());
					}
				}
			}
		} else {
			for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
				PresetClass *preset = node->Get_Preset ();
				const char *preset_name = (preset != NULL) ? preset->Get_Name () : "";
				if (finder.Matches (node, why)) {
					total ++;
					if (list->GetCount () < MAX_RESULTS) {
						CString line;
						line.Format ("%s   [%s]   (%u)", node->Get_Name (), preset_name, node->Get_ID ());
						if (!why.empty ()) {
							line += CString ("   ") + why.c_str ();
						}
						int index = list->AddString (line);
						longest = (line.GetLength () > longest.GetLength ()) ? line : longest;
						list->SetItemData (index, node->Get_ID ());
					}
				}
			}
		}
		CClientDC dc (list);
		CFont *old_font = dc.SelectObject (list->GetFont ());
		list->SetHorizontalExtent (dc.GetTextExtent (longest).cx + 12);
		dc.SelectObject (old_font);
		list->SetRedraw (TRUE);
		list->Invalidate ();

		CString count;
		if (total > list->GetCount ()) {
			count.Format ("%d found (first %d shown)", total, list->GetCount ());
		} else {
			count.Format ("%d found", total);
		}
		SetDlgItemText (IDC_FIND_COUNT, count);
		GetDlgItem (IDC_FIND_INSTANCES)->EnableWindow (::Get_Current_Document () != NULL);
		return ;
	}

	void Get_Selected_Ids (std::vector<uint32> &ids)
	{
		CListBox *list = (CListBox *)GetDlgItem (IDC_FIND_RESULTS);
		int count = list->GetSelCount ();
		if (count <= 0) {
			if (list->GetCount () == 1) {
				ids.push_back ((uint32)list->GetItemData (0));
			}
			return ;
		}
		std::vector<int> indices (count);
		list->GetSelItems (count, &indices[0]);
		for (int index = 0; index < count; index ++) {
			ids.push_back ((uint32)list->GetItemData (indices[index]));
		}
		return ;
	}

	void Go_To (void)
	{
		std::vector<uint32> ids;
		Get_Selected_Ids (ids);
		if (ids.empty ()) {
			return ;
		}

		if (Searching_Presets ()) {
			PresetsFormClass *form = ::Get_Presets_Form ();
			if (form != NULL) {
				form->Select_Preset (ids[0]);
			}
		} else {
			NODE_LIST nodes;
			for (size_t index = 0; index < ids.size (); index ++) {
				NodeClass *node = NodeMgrClass::Find_Node (ids[index]);
				if (node != NULL) {
					nodes.Add_Unique (node);
				}
			}
			EditorCommandsClass::Select_Nodes (nodes, true);
		}
		return ;
	}

	void Select_Instances (void)
	{
		std::vector<uint32> ids;
		Get_Selected_Ids (ids);
		NODE_LIST nodes;
		for (size_t index = 0; index < ids.size (); index ++) {
			if (Searching_Presets ()) {
				PresetClass *preset = PresetMgrClass::Find_Preset (ids[index]);
				for (NodeClass *node = NodeMgrClass::Get_First (preset); preset != NULL && node != NULL; node = NodeMgrClass::Get_Next (node, preset)) {
					nodes.Add_Unique (node);
				}
			} else {
				NodeClass *node = NodeMgrClass::Find_Node (ids[index]);
				if (node != NULL) {
					nodes.Add_Unique (node);
				}
			}
		}
		EditorCommandsClass::Select_Nodes (nodes, false);
		CString count;
		count.Format ("%d selected", nodes.Count ());
		SetDlgItemText (IDC_FIND_COUNT, count);
		return ;
	}

	static EditorFindDialogClass *Instance;
};

EditorFindDialogClass *EditorFindDialogClass::Instance = NULL;


const char *
LevelCheckerClass::Severity_Name (int severity)
{
	switch (severity)
	{
		case LevelProblemStruct::ERROR_LEVEL:		return "error";
		case LevelProblemStruct::WARNING_LEVEL:	return "warning";
	}
	return "info";
}


static void
Add_Problem (std::vector<LevelProblemStruct> &problems, int severity, NodeClass *node, const char *check, const char *message)
{
	LevelProblemStruct problem;
	problem.severity	= severity;
	problem.node_id	= (node != NULL) ? node->Get_ID () : 0;
	problem.node_name	= (node != NULL && node->Get_Name () != NULL) ? node->Get_Name () : "";
	problem.check		= check;
	problem.message	= message;
	problems.push_back (problem);
	return ;
}


static bool
Is_Finite_Transform (const Matrix3D &tm)
{
	for (int row = 0; row < 3; row ++) {
		for (int column = 0; column < 4; column ++) {
			if (!_finite (tm[row][column])) {
				return false;
			}
		}
	}
	return true;
}


void
LevelCheckerClass::Run (std::vector<LevelProblemStruct> &problems)
{
	problems.clear ();
	if (::Get_Scene_Editor () == NULL) {
		return ;
	}

	std::map<uint32, int>				id_counts;
	std::map<std::string, int>			name_counts;
	std::map<std::string, NodeClass *>	position_keys;
	int counts[NODE_TYPE_COUNT] = { 0 };
	int hidden = 0;

	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		int type = node->Get_Type ();
		if (type >= 0 && type < NODE_TYPE_COUNT) {
			counts[type] ++;
		}
		id_counts[node->Get_ID ()] ++;
		if (node->Get_Name () != NULL && node->Get_Name ()[0] != 0) {
			name_counts[node->Get_Name ()] ++;
		}
		if (node->Is_Hidden ()) {
			hidden ++;
		}

		if (node->Get_Preset () == NULL && type != NODE_TYPE_WAYPOINT) {
			CString message;
			message.Format ("Its preset (ID %u) does not exist in this mod package; the object cannot be exported correctly.", node->Get_Preset_ID ());
			Add_Problem (problems, LevelProblemStruct::ERROR_LEVEL, node, "missing_preset", message);
		}

		Matrix3D tm = node->Get_Transform ();
		Vector3 pos = tm.Get_Translation ();
		if (!Is_Finite_Transform (tm)) {
			Add_Problem (problems, LevelProblemStruct::ERROR_LEVEL, node, "bad_transform", "Its position or rotation is not a valid number.");
			continue;
		}
		if (::fabs (pos.X) > 5000.0F || ::fabs (pos.Y) > 5000.0F || ::fabs (pos.Z) > 2000.0F) {
			CString message;
			message.Format ("It is very far from the centre of the level (%.0f, %.0f, %.0f).", pos.X, pos.Y, pos.Z);
			Add_Problem (problems, LevelProblemStruct::WARNING_LEVEL, node, "far_away", message);
		}

		if (node->Get_Preset () != NULL && type != NODE_TYPE_WAYPOINT && type != NODE_TYPE_WAYPATH && node->Get_Parent_Node () == NULL) {
			CString key;
			key.Format ("%u|%.2f|%.2f|%.2f|%.2f|%.2f|%.2f", node->Get_Preset_ID (), pos.X, pos.Y, pos.Z, tm[0][0], tm[0][1], tm[1][0]);
			std::map<std::string, NodeClass *>::iterator found = position_keys.find ((LPCTSTR)key);
			if (found == position_keys.end ()) {
				position_keys[(LPCTSTR)key] = node;
			} else {
				CString message;
				message.Format ("It is an exact copy of object %u (%s) in the same place.", found->second->Get_ID (), found->second->Get_Name ());
				Add_Problem (problems, LevelProblemStruct::WARNING_LEVEL, node, "duplicate_object", message);
			}
		}

		if (type == NODE_TYPE_OBJECT && node->Peek_Physics_Obj () != NULL && node->Peek_Physics_Obj ()->As_MoveablePhysClass () != NULL) {
			PhysClass *phys_obj = node->Peek_Physics_Obj ();
			phys_obj->Inc_Ignore_Counter ();
			CastResultStruct result;
			PhysClass *hit = MoverClass::Cast_Ray (result, pos + Vector3 (0, 0, 0.25F), pos - Vector3 (0, 0, 1000.0F), GAME_COLLISION_GROUP);
			phys_obj->Dec_Ignore_Counter ();
			if (hit == NULL) {
				Add_Problem (problems, LevelProblemStruct::WARNING_LEVEL, node, "nothing_below", "No ground was found below this object, so it may fall when the level starts.");
			}
		}
	}

	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		if (id_counts[node->Get_ID ()] > 1) {
			CString message;
			message.Format ("Its ID %u is used by %d objects; scripts and saved games find only one of them.", node->Get_ID (), id_counts[node->Get_ID ()]);
			Add_Problem (problems, LevelProblemStruct::ERROR_LEVEL, node, "duplicate_id", message);
		}
		if (node->Get_Name () != NULL && node->Get_Name ()[0] != 0 && node->Get_Type () != NODE_TYPE_WAYPOINT &&
			 name_counts[node->Get_Name ()] > 1)
		{
			CString message;
			message.Format ("Its name is used by %d objects; finding it by name picks only one.", name_counts[node->Get_Name ()]);
			Add_Problem (problems, LevelProblemStruct::INFO_LEVEL, node, "duplicate_name", message);
		}
	}

	if (counts[NODE_TYPE_PATHFIND_START] == 0) {
		Add_Problem (problems, LevelProblemStruct::WARNING_LEVEL, NULL, "no_pathfind_start",
			"The level has no pathfind start point, so pathfind data cannot be generated for the AI.");
	}

	DynamicVectorClass<PathfindSectorClass *> sectors;
	PathfindClass::Get_Instance ()->Get_Sector_List (sectors);
	if (sectors.Count () == 0) {
		Add_Problem (problems, LevelProblemStruct::INFO_LEVEL, NULL, "no_pathfind", ("The level has no pathfind data, so computer-controlled characters and vehicles cannot find their way. Make it with " +
			Editor_Menu_Path (IDM_GENERATE_OBSTACLE_VOLUMES, "Pathfinding > Generate Sectors") + ".").c_str ());
	}

	if (counts[NODE_TYPE_TERRAIN] == 0 && counts[NODE_TYPE_TILE] == 0) {
		Add_Problem (problems, LevelProblemStruct::ERROR_LEVEL, NULL, "no_terrain", "The level has no terrain or tiles.");
	}

	if (hidden > 0) {
		CString message;
		if (hidden == 1) {
			message = "1 object is hidden in the editor; it is still part of the level.";
		} else {
			message.Format ("%d objects are hidden in the editor; they are still part of the level.", hidden);
		}
		Add_Problem (problems, LevelProblemStruct::INFO_LEVEL, NULL, "hidden_objects", message);
	}

	Editor_Level_Check_For_Game (problems);

	std::stable_sort (problems.begin (), problems.end (), [] (const LevelProblemStruct &a, const LevelProblemStruct &b) {
		return a.severity < b.severity;
	});
	return ;
}


std::string
LevelCheckerClass::To_Json (const std::vector<LevelProblemStruct> &problems)
{
	JsonWriterClass json;
	json.Begin_Array ();
	for (size_t index = 0; index < problems.size (); index ++) {
		const LevelProblemStruct &problem = problems[index];
		json.Begin_Object ();
		json.String ("severity", Severity_Name (problem.severity));
		json.String ("check", problem.check.c_str ());
		json.Unsigned ("id", problem.node_id);
		json.String ("name", problem.node_name.c_str ());
		json.String ("message", problem.message.c_str ());
		json.End_Object ();
	}
	json.End_Array ();
	return json.Get_Text ();
}


std::string
LevelCheckerClass::To_Text (const std::vector<LevelProblemStruct> &problems)
{
	std::string text;
	for (size_t index = 0; index < problems.size (); index ++) {
		const LevelProblemStruct &problem = problems[index];
		CString line;
		if (problem.node_id != 0) {
			line.Format ("%s\t%u\t%s\t%s\r\n", Severity_Name (problem.severity), problem.node_id, problem.node_name.c_str (), problem.message.c_str ());
		} else {
			line.Format ("%s\t\t(level)\t%s\r\n", Severity_Name (problem.severity), problem.message.c_str ());
		}
		text += (LPCTSTR)line;
	}
	return text;
}


class CheckLevelDialogClass : public CDialog
{
public:
	CheckLevelDialogClass (void) : CDialog () {}

	static void Show (void)
	{
		if (Instance == NULL) {
			Instance = new CheckLevelDialogClass;
			if (!Instance->Create (IDD_CHECK_LEVEL, ::AfxGetMainWnd ())) {
				delete Instance;
				Instance = NULL;
				return ;
			}
		}
		Instance->ShowWindow (SW_SHOW);
		Instance->SetForegroundWindow ();
		Instance->Run_Check ();
		return ;
	}

	static void Close (void)
	{
		if (Instance != NULL) {
			Instance->DestroyWindow ();
		}
	}

protected:
	virtual BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		CListCtrl *list = (CListCtrl *)GetDlgItem (IDC_CHECK_LIST);
		list->SetExtendedStyle (list->GetExtendedStyle () | LVS_EX_FULLROWSELECT);
		list->InsertColumn (0, "Severity", LVCFMT_LEFT, Ui_Scale (60));
		list->InsertColumn (1, "ID", LVCFMT_RIGHT, Ui_Scale (60));
		list->InsertColumn (2, "Object", LVCFMT_LEFT, Ui_Scale (160));
		list->InsertColumn (3, "Problem", LVCFMT_LEFT, Ui_Scale (480));

		CRect rect;
		GetClientRect (&rect);
		m_LastSize = rect.Size ();
		return TRUE;
	}

	virtual void OnCancel (void)		{ DestroyWindow (); }
	virtual void OnOK (void)			{ Go_To (); }
	virtual void PostNcDestroy (void)	{ Instance = NULL; delete this; }

	virtual BOOL OnCommand (WPARAM wparam, LPARAM lparam)
	{
		int id = LOWORD (wparam);
		if (HIWORD (wparam) == BN_CLICKED) {
			if (id == IDC_CHECK_GOTO)	{ Go_To (); return TRUE; }
			if (id == IDC_CHECK_RERUN)	{ Run_Check (); return TRUE; }
			if (id == IDC_CHECK_SAVE)	{ Save_Report (); return TRUE; }
		}
		return CDialog::OnCommand (wparam, lparam);
	}

	virtual BOOL OnNotify (WPARAM wparam, LPARAM lparam, LRESULT *result)
	{
		NMHDR *header = (NMHDR *)lparam;
		if (header->idFrom == IDC_CHECK_LIST && header->code == NM_DBLCLK) {
			Go_To ();
			return TRUE;
		}
		return CDialog::OnNotify (wparam, lparam, result);
	}

	virtual LRESULT WindowProc (UINT message, WPARAM wparam, LPARAM lparam)
	{
		if (message == WM_SIZE && m_LastSize.cx > 0 && wparam != SIZE_MINIMIZED) {
			Resize (LOWORD (lparam), HIWORD (lparam));
		}
		return CDialog::WindowProc (message, wparam, lparam);
	}

	void Resize (int width, int height)
	{
		int dx = width - m_LastSize.cx;
		int dy = height - m_LastSize.cy;
		m_LastSize = CSize (width, height);

		const int grow[] = { IDC_CHECK_LIST, IDC_CHECK_SUMMARY };
		for (int index = 0; index < 2; index ++) {
			CWnd *wnd = GetDlgItem (grow[index]);
			CRect rect;
			wnd->GetWindowRect (&rect);
			ScreenToClient (&rect);
			wnd->SetWindowPos (NULL, 0, 0, rect.Width () + dx, rect.Height () + (index == 0 ? dy : 0), SWP_NOMOVE | SWP_NOZORDER);
		}

		const int move[] = { IDC_CHECK_GOTO, IDC_CHECK_RERUN, IDC_CHECK_SAVE, IDCANCEL };
		for (int index = 0; index < 4; index ++) {
			CWnd *wnd = GetDlgItem (move[index]);
			CRect rect;
			wnd->GetWindowRect (&rect);
			ScreenToClient (&rect);
			wnd->SetWindowPos (NULL, rect.left + (move[index] == IDCANCEL ? dx : 0), rect.top + dy, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
		}
		Invalidate ();
		return ;
	}

	void Run_Check (void)
	{
		CWaitCursor wait_cursor;
		LevelCheckerClass::Run (m_Problems);

		CListCtrl *list = (CListCtrl *)GetDlgItem (IDC_CHECK_LIST);
		list->SetRedraw (FALSE);
		list->DeleteAllItems ();
		int counts[3] = { 0 };
		for (size_t index = 0; index < m_Problems.size (); index ++) {
			const LevelProblemStruct &problem = m_Problems[index];
			counts[problem.severity] ++;
			int item = list->InsertItem ((int)index, LevelCheckerClass::Severity_Name (problem.severity));
			CString id_text;
			if (problem.node_id != 0) {
				id_text.Format ("%u", problem.node_id);
			}
			list->SetItemText (item, 1, id_text);
			list->SetItemText (item, 2, (problem.node_id != 0) ? problem.node_name.c_str () : "(level)");
			list->SetItemText (item, 3, problem.message.c_str ());
			list->SetItemData (item, index);
		}
		list->SetRedraw (TRUE);

		CString summary;
		summary.Format ("%d errors, %d warnings, %d notes.  Double-click a line to go to the object.", counts[0], counts[1], counts[2]);
		SetDlgItemText (IDC_CHECK_SUMMARY, summary);
		return ;
	}

	void Go_To (void)
	{
		CListCtrl *list = (CListCtrl *)GetDlgItem (IDC_CHECK_LIST);
		int item = list->GetNextItem (-1, LVNI_SELECTED);
		if (item < 0) {
			return ;
		}
		size_t index = (size_t)list->GetItemData (item);
		if (index >= m_Problems.size () || m_Problems[index].node_id == 0) {
			return ;
		}
		NodeClass *node = NodeMgrClass::Find_Node (m_Problems[index].node_id);
		if (node == NULL) {
			MessageBox ("That object is no longer in the level.", "Check Level", MB_OK | MB_ICONINFORMATION);
			return ;
		}
		NODE_LIST nodes;
		nodes.Add (node);
		EditorCommandsClass::Select_Nodes (nodes, true);
		return ;
	}

	void Save_Report (void)
	{
		CFileDialog dialog (FALSE, ".txt", "level-check.txt", OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT | OFN_EXPLORER,
			"Text report (*.txt)|*.txt|JSON (*.json)|*.json||", this);
		if (dialog.DoModal () != IDOK) {
			return ;
		}
		CString path = dialog.GetPathName ();
		std::string text = (path.Right (5).CompareNoCase (".json") == 0) ?
			LevelCheckerClass::To_Json (m_Problems) : LevelCheckerClass::To_Text (m_Problems);
		SafeSaveFileClass file (path, false);
		if (file.Is_Open ()) {
			file.Write (text.c_str (), (int)text.size ());
			file.Commit ();
		} else {
			EditorSafetyClass::Report_File_Error ("create", path, file.Get_Error ());
		}
		return ;
	}

	std::vector<LevelProblemStruct>	m_Problems;
	CSize									m_LastSize;
	static CheckLevelDialogClass *	Instance;
};

CheckLevelDialogClass *CheckLevelDialogClass::Instance = NULL;


static CString		CapturePath;
static bool			CaptureDone		= false;
static std::string	CaptureError;


bool
Editor_Capture_Pending (void)
{
	return !CapturePath.IsEmpty ();
}


static bool
Get_Encoder_Clsid (const WCHAR *mime_type, CLSID &clsid)
{
	UINT count = 0;
	UINT size = 0;
	Gdiplus::GetImageEncodersSize (&count, &size);
	if (size == 0) {
		return false;
	}

	std::vector<BYTE> buffer (size);
	Gdiplus::ImageCodecInfo *codecs = (Gdiplus::ImageCodecInfo *)&buffer[0];
	Gdiplus::GetImageEncoders (count, size, codecs);
	for (UINT index = 0; index < count; index ++) {
		if (::wcscmp (codecs[index].MimeType, mime_type) == 0) {
			clsid = codecs[index].Clsid;
			return true;
		}
	}
	return false;
}


static bool
Save_Image (const char *path, int width, int height, std::vector<BYTE> &pixels, std::string &error)
{
	int stride = ((width * 3) + 3) & ~3;
	CString extension = ::strrchr (path, '.') ? ::strrchr (path, '.') : "";
	extension.MakeLower ();

	if (extension == ".bmp") {
		BITMAPFILEHEADER file_header = { 0 };
		BITMAPINFOHEADER info = { 0 };
		info.biSize			= sizeof (info);
		info.biWidth		= width;
		info.biHeight		= -height;
		info.biPlanes		= 1;
		info.biBitCount	= 24;
		info.biCompression = BI_RGB;
		info.biSizeImage	= stride * height;
		file_header.bfType	= 0x4D42;
		file_header.bfOffBits = sizeof (file_header) + sizeof (info);
		file_header.bfSize	= file_header.bfOffBits + info.biSizeImage;

		SafeSaveFileClass file (path, false);
		if (!file.Is_Open ()) {
			error = "could not create the image file";
			return false;
		}
		file.Write (&file_header, sizeof (file_header));
		file.Write (&info, sizeof (info));
		file.Write (&pixels[0], stride * height);
		if (!file.Commit (false)) {
			error = "could not write the image file";
			return false;
		}
		return true;
	}

	ULONG_PTR token = 0;
	Gdiplus::GdiplusStartupInput startup;
	if (Gdiplus::GdiplusStartup (&token, &startup, NULL) != Gdiplus::Ok) {
		error = "GDI+ is not available; save as .bmp instead";
		return false;
	}

	bool ok = false;
	{
		Gdiplus::Bitmap bitmap (width, height, stride, PixelFormat24bppRGB, &pixels[0]);
		CLSID clsid;
		const WCHAR *mime = (extension == ".jpg" || extension == ".jpeg") ? L"image/jpeg" : L"image/png";
		if (Get_Encoder_Clsid (mime, clsid)) {
			WCHAR wide_path[MAX_PATH] = { 0 };
			::MultiByteToWideChar (CP_ACP, 0, path, -1, wide_path, MAX_PATH);
			ok = (bitmap.Save (wide_path, &clsid, NULL) == Gdiplus::Ok);
			if (!ok) {
				error = "could not write the image file";
			}
		} else {
			error = "no image encoder for this file type";
		}
	}

	Gdiplus::GdiplusShutdown (token);
	return ok;
}


void
Editor_Capture_Back_Buffer (void)
{
	CString path = CapturePath;
	CapturePath.Empty ();
	CaptureDone = true;
	CaptureError.clear ();

	IDirect3DDevice8 *device = DX8Wrapper::_Get_D3D_Device8 ();
	IDirect3DSurface8 *back_buffer = NULL;
	if (device == NULL || FAILED (device->GetBackBuffer (0, D3DBACKBUFFER_TYPE_MONO, &back_buffer)) || back_buffer == NULL) {
		CaptureError = "the 3D view has no back buffer";
		return ;
	}

	D3DSURFACE_DESC desc;
	back_buffer->GetDesc (&desc);

	IDirect3DSurface8 *image = NULL;
	if (FAILED (device->CreateImageSurface (desc.Width, desc.Height, desc.Format, &image)) ||
		 FAILED (device->CopyRects (back_buffer, NULL, 0, image, NULL)))
	{
		if (image != NULL) {
			image->Release ();
		}
		back_buffer->Release ();
		CaptureError = "could not read the 3D view";
		return ;
	}
	back_buffer->Release ();

	D3DLOCKED_RECT locked;
	if (FAILED (image->LockRect (&locked, NULL, D3DLOCK_READONLY))) {
		image->Release ();
		CaptureError = "could not read the 3D view";
		return ;
	}

	int width = desc.Width;
	int height = desc.Height;
	int stride = ((width * 3) + 3) & ~3;
	std::vector<BYTE> pixels (stride * height);
	bool supported = true;
	for (int y = 0; y < height && supported; y ++) {
		const BYTE *source = (const BYTE *)locked.pBits + y * locked.Pitch;
		BYTE *dest = &pixels[y * stride];
		for (int x = 0; x < width; x ++) {
			BYTE r = 0, g = 0, b = 0;
			switch (desc.Format)
			{
				case D3DFMT_X8R8G8B8:
				case D3DFMT_A8R8G8B8:
					b = source[x * 4 + 0];
					g = source[x * 4 + 1];
					r = source[x * 4 + 2];
					break;

				case D3DFMT_R5G6B5:
				{
					WORD value = ((const WORD *)source)[x];
					r = (BYTE)(((value >> 11) & 0x1F) * 255 / 31);
					g = (BYTE)(((value >> 5) & 0x3F) * 255 / 63);
					b = (BYTE)((value & 0x1F) * 255 / 31);
					break;
				}

				case D3DFMT_X1R5G5B5:
				case D3DFMT_A1R5G5B5:
				{
					WORD value = ((const WORD *)source)[x];
					r = (BYTE)(((value >> 10) & 0x1F) * 255 / 31);
					g = (BYTE)(((value >> 5) & 0x1F) * 255 / 31);
					b = (BYTE)((value & 0x1F) * 255 / 31);
					break;
				}

				default:
					supported = false;
					break;
			}
			dest[x * 3 + 0] = b;
			dest[x * 3 + 1] = g;
			dest[x * 3 + 2] = r;
		}
	}

	image->UnlockRect ();
	image->Release ();

	if (!supported) {
		CaptureError = "the 3D view uses a pixel format this cannot save";
		return ;
	}

	Save_Image (path, width, height, pixels, CaptureError);
	return ;
}


static bool
Can_Draw (CLevelEditView *view, std::string &error)
{
	for (int attempt = 0; attempt < 4; attempt ++) {
		if (attempt > 0) {
			::Sleep (250);
		}
		EditorStandInDeviceClass::Try_Real_Device ();
		IDirect3DDevice8 *device = DX8Wrapper::_Get_D3D_Device8 ();
		HRESULT hr = (device != NULL) ? device->TestCooperativeLevel () : D3DERR_DEVICELOST;
		if (hr == D3DERR_DEVICENOTRESET) {
			view->Repaint_View ();
			hr = device->TestCooperativeLevel ();
		}
		if (SUCCEEDED (hr)) {
			return true;
		}
	}
	error = "the 3D view cannot draw while another program, such as the game, uses the full screen. "
		"Opening, editing and saving levels still work. Try again when that program is minimized or closed.";
	return false;
}


bool
Editor_Capture_Next_Frame (const char *path, std::string &error)
{
	CLevelEditView *view = ::Get_Main_View ();
	if (view == NULL) {
		error = "there is no 3D view";
		return false;
	}

	struct CheckLightingClass
	{
		CheckLightingClass (void)	{ PhysClass::CheckLightingAtOnce = true; }
		~CheckLightingClass (void)	{ PhysClass::CheckLightingAtOnce = false; }
	} check_lighting;

	TextureLoader::Flush_Pending_Load_Tasks ();
	if (!Can_Draw (view, error)) {
		return false;
	}
	view->Repaint_View ();
	TextureLoader::Flush_Pending_Load_Tasks ();

	CapturePath = path;
	CaptureDone = false;
	view->Repaint_View ();
	CapturePath.Empty ();

	if (!CaptureDone) {
		error = "the 3D view did not draw (silent mode, or it is busy)";
		return false;
	}

	view->Repaint_View ();
	if (!CaptureError.empty ()) {
		error = CaptureError;
		return false;
	}

	return true;
}


void
Editor_Extensions_Init_Early (void)
{
	EditorSafetyClass::Initialize ();

	if (!Has_Switch ("-dpi-unaware") && Read_Dpi_Setting ()) {
		::SetProcessDPIAware ();
	}

	return ;
}


void
Editor_Extensions_After_Startup (void)
{
	Load_Settings ();

	bool batch = EditorBatchClass::Parse_Command_Line ();
	if (EditorServeClass::Parse_Command_Line ()) {
		EditorServeClass::Start ();
	}

	if (!batch && !::Is_Unattended_Run () && !::Is_Silent_Mode () && !Has_Switch ("-no-recovery")) {
		EditorSafetyClass::Startup_Recovery_Check ();
	}
	EditorUpdate_After_Startup ();

	return ;
}


void
Editor_Extensions_On_Idle (void)
{
	static bool _running = false;
	if (_running) {
		return ;
	}
	_running = true;

	EditorCollabClass::On_Idle ();
	EditorServeClass::On_Idle ();
	EditorCollabClass::Ensure_Menu ();
	EditorMesh_Ensure_Menu ();

	if (EditorBatchClass::Is_Pending ()) {
		EditorBatchClass::Run_Pending ();
	} else {
		EditorSafetyClass::On_Idle ();
		EditorUpdate_On_Idle ();
	}

	_running = false;
	return ;
}


void
Editor_Extensions_Shutdown (void)
{
	EditorCollabClass::Shutdown ();
	EditorServeClass::Shutdown ();
	EditorSafetyClass::Shutdown ();
	return ;
}


bool
Editor_Extensions_Is_Value_Switch (const char *param)
{
	static const char *SWITCHES[] = { "run", "run-out", "run-events", "serve", "serve-out", "open-level" };
	for (int index = 0; index < sizeof (SWITCHES) / sizeof (SWITCHES[0]); index ++) {
		if (::lstrcmpi (param, SWITCHES[index]) == 0) {
			return true;
		}
	}
	return false;
}


bool
Editor_Extensions_Is_Flag_Switch (const char *param)
{
	static const char *SWITCHES[] = { "run-keep-open", "dpi-unaware", "legacy-undo", "no-recovery" };
	for (int index = 0; index < sizeof (SWITCHES) / sizeof (SWITCHES[0]); index ++) {
		if (::lstrcmpi (param, SWITCHES[index]) == 0) {
			return true;
		}
	}
	return false;
}


static bool
Has_Level (void)
{
	return ::Get_Current_Document () != NULL && ::Get_Scene_Editor () != NULL;
}


void
Editor_Extensions_On_Command (UINT id)
{
	CString error;
	switch (id)
	{
		case IDM_EX_FIND:
			EditorFindDialogClass::Show ();
			break;

		case IDM_EX_SNAP_GRID:
			GridSnapOn = !GridSnapOn;
			theApp.WriteProfileInt (EDITOR_SECTION, "GridSnap", GridSnapOn ? 1 : 0);
			break;

		case IDM_EX_SNAP_ANGLE:
			AngleSnapOn = !AngleSnapOn;
			theApp.WriteProfileInt (EDITOR_SECTION, "AngleSnap", AngleSnapOn ? 1 : 0);
			break;

		case IDM_EX_ALIGN_SURFACE:
		{
			NODE_LIST nodes;
			EditorCommandsClass::Get_Selection (nodes);
			if (!EditorCommandsClass::Drop_To_Surface (nodes, true, error)) {
				::AfxMessageBox ("Could not drop the objects: " + error, MB_OK | MB_ICONINFORMATION);
			}
			break;
		}

		case IDM_EX_SELECT_SAME_PRESET:
			if (EditorCommandsClass::Select_Same_Preset () == 0) {
				::MessageBeep (MB_ICONINFORMATION);
			}
			break;

		case IDM_EX_CHECK_LEVEL:
			CheckLevelDialogClass::Show ();
			break;

		case IDM_EX_EXPORT_JSON:
		{
			CFileDialog dialog (FALSE, ".json", NULL, OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT | OFN_EXPLORER,
				"JSON (*.json)|*.json||", ::AfxGetMainWnd ());
			if (dialog.DoModal () == IDOK) {
				CWaitCursor wait_cursor;
				if (EditorCommandsClass::Export_Level_Json (dialog.GetPathName (), error)) {
					::Output_Message ("Exported the level as JSON to " + dialog.GetPathName () + "\r\n");
				} else {
					::AfxMessageBox ("Could not export the level: " + error, MB_OK | MB_ICONEXCLAMATION);
				}
			}
			break;
		}

		case IDM_EX_RENDER_VIEW:
		{
			CFileDialog dialog (FALSE, ".png", "view.png", OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT | OFN_EXPLORER,
				"PNG image (*.png)|*.png|Bitmap (*.bmp)|*.bmp|JPEG image (*.jpg)|*.jpg||", ::AfxGetMainWnd ());
			if (dialog.DoModal () == IDOK) {
				std::string capture_error;
				if (Editor_Capture_Next_Frame (dialog.GetPathName (), capture_error)) {
					::Output_Message ("Saved the view to " + dialog.GetPathName () + "\r\n");
				} else {
					::AfxMessageBox (CString ("Could not save the view: ") + capture_error.c_str (), MB_OK | MB_ICONEXCLAMATION);
				}
			}
			break;
		}

		case IDM_EX_RUN_SCRIPT:
		{
			CFileDialog dialog (TRUE, ".txt", NULL, OFN_HIDEREADONLY | OFN_FILEMUSTEXIST | OFN_EXPLORER,
				"Command scripts (*.txt;*.lecmd)|*.txt;*.lecmd|All files (*.*)|*.*||", ::AfxGetMainWnd ());
			if (dialog.DoModal () == IDOK) {
				int failed = 0;
				EditorBatchClass::Run_Script (dialog.GetPathName (), failed);
				CString message;
				if (failed == 0) {
					message = "The script finished without errors.";
				} else {
					message.Format ("%d commands in the script failed; see the output window.", failed);
				}
				::AfxMessageBox (message, MB_OK | (failed ? MB_ICONEXCLAMATION : MB_ICONINFORMATION));
			}
			break;
		}

		case IDM_EX_AUTOSAVE_NOW:
			if (EditorSafetyClass::Autosave_Now (true)) {
				::Output_Message ("Saved a recovery copy to " + EditorSafetyClass::Get_Last_Autosave_Path () + "\r\n");
			}
			break;

		case IDM_RECOVER_LEVEL:
			EditorRecoveryClass::Show_Dialog ();
			break;

		case IDM_EX_CHECK_UPDATES:
			EditorUpdate_Show ();
			break;

		case IDM_EX_SETTINGS:
		{
			EditorSettingsDialogClass dialog (::AfxGetMainWnd ());
			dialog.DoModal ();
			break;
		}

		case IDM_EX_OPEN_CRASH_FOLDER:
		{
			CString folder = EditorSafetyClass::Get_User_Folder ("Crashes");
			::ShellExecute (NULL, "open", folder, NULL, NULL, SW_SHOWNORMAL);
			break;
		}

		case IDM_EX_BAKE_LIGHTMAPS:
			EditorLightmap_Show_Window ();
			break;

		default:
			if (!EditorCollabClass::On_Command (id) && !EditorMesh_On_Command (id)) {
				Editor_Features_On_Command (id);
			}
			break;
	}

	return ;
}


void
Editor_Extensions_On_Update_Command (CCmdUI *cmd_ui)
{
	switch (cmd_ui->m_nID)
	{
		case IDM_EX_SNAP_GRID:
			cmd_ui->SetCheck (GridSnapOn ? 1 : 0);
			break;

		case IDM_EX_SNAP_ANGLE:
			cmd_ui->SetCheck (AngleSnapOn ? 1 : 0);
			break;

		case IDM_EX_ALIGN_SURFACE:
		case IDM_EX_SELECT_SAME_PRESET:
			cmd_ui->Enable (Has_Level () && ::Get_Scene_Editor ()->Get_Selection_Mgr ().Get_Count () > 0);
			break;

		case IDM_EX_CHECK_LEVEL:
		case IDM_EX_EXPORT_JSON:
		case IDM_EX_RENDER_VIEW:
		case IDM_EX_FIND:
			cmd_ui->Enable (Has_Level ());
			break;

		case IDM_EX_AUTOSAVE_NOW:
			cmd_ui->Enable ((Has_Level () && ::Get_Current_Document ()->IsModified ()) || PresetMgrClass::Are_Presets_Dirty ());
			break;

		case IDM_EX_BAKE_LIGHTMAPS:
			cmd_ui->Enable (NodeMgrClass::Get_First () != NULL);
			break;

		default:
			if (!EditorCollabClass::On_Update_Command (cmd_ui) && !EditorMesh_On_Update_Command (cmd_ui) && !Editor_Features_On_Update_Command (cmd_ui)) {
				cmd_ui->Enable (TRUE);
			}
			break;
	}

	return ;
}
