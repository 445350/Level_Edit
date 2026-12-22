// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "uiscale.h"
#include "leveledit.h"
#include "VisCheckDialog.h"
#include "utils.h"
#include "sceneeditor.h"
#include "cameramgr.h"
#include "leveleditdoc.h"
#include "box3d.h"
#include "phys.h"
#include "rendobj.h"
#include "pathfind.h"
#include <algorithm>

#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif


static const int		STEP_POSES				= 256;
static const DWORD	FOLLOW_INTERVAL_MS	= 250;

static VisCheckRunClass	_LastRun;
static CString				_LastRunLevel;
static bool					_LastRunValid = false;


static CString
Current_Level_Name (void)
{
	CLevelEditDoc *doc = ::Get_Current_Document ();
	return (doc != NULL) ? doc->GetPathName () : CString ();
}


BEGIN_MESSAGE_MAP(VisCheckDialogClass, CDialog)
	ON_BN_CLICKED(IDC_VISCHECK_START, OnStart)
	ON_BN_CLICKED(IDC_VISCHECK_GOTO, OnGoTo)
	ON_BN_CLICKED(IDC_VISCHECK_FIX, OnFix)
	ON_NOTIFY(NM_DBLCLK, IDC_VISCHECK_LIST, OnDblclkList)
	ON_WM_DESTROY()
	ON_WM_TIMER()
	ON_WM_WINDOWPOSCHANGING()
END_MESSAGE_MAP()


VisCheckDialogClass::VisCheckDialogClass (CWnd *parent)
	:	CDialog (VisCheckDialogClass::IDD, parent),
		m_Running (false),
		m_Cancel (false),
		m_CloseRequested (false),
		m_LastFollow (0),
		m_LastPump (0),
		m_MaxPumpGap (0),
		m_SelfTest (false)
{
	return ;
}

VisCheckDialogClass::~VisCheckDialogClass (void)
{
	Clear_Markers ();
	return ;
}

void
VisCheckDialogClass::DoDataExchange (CDataExchange *pDX)
{
	CDialog::DoDataExchange (pDX);
	DDX_Control (pDX, IDC_VISCHECK_PROGRESS, m_Progress);
	DDX_Control (pDX, IDC_VISCHECK_LIST, m_List);
	return ;
}


BOOL
VisCheckDialogClass::OnInitDialog (void)
{
	CDialog::OnInitDialog ();

	SetDlgItemText (IDC_VISCHECK_SPACING, "4");
	CheckDlgButton (IDC_VISCHECK_FOLLOW, BST_CHECKED);
	m_Progress.SetRange32 (0, 1000);
	m_Progress.SetPos (0);

	m_List.SetExtendedStyle (m_List.GetExtendedStyle () | LVS_EX_FULLROWSELECT);
	m_List.InsertColumn (0, "Objects", LVCFMT_RIGHT, Ui_Scale (50));
	m_List.InsertColumn (1, "Player cells", LVCFMT_RIGHT, Ui_Scale (65));
	m_List.InsertColumn (2, "Cameras", LVCFMT_RIGHT, Ui_Scale (55));
	m_List.InsertColumn (3, "Worst camera", LVCFMT_LEFT, Ui_Scale (105));
	m_List.InsertColumn (4, "Spot (x, y, z)", LVCFMT_LEFT, Ui_Scale (120));
	m_List.InsertColumn (5, "Missing", LVCFMT_LEFT, Ui_Scale (250));

	DynamicVectorClass<PathfindSectorClass *> sectors;
	PathfindClass::Get_Instance ()->Get_Sector_List (sectors);
	if (sectors.Count () == 0) {
		SetDlgItemText (IDC_VISCHECK_STATUS, "This level has no pathfind data, so the bots have nowhere to walk.  Generate pathfind sectors first.");
		GetDlgItem (IDC_VISCHECK_START)->EnableWindow (FALSE);
	} else if (_LastRunValid && _LastRunLevel == Current_Level_Name ()) {
		Fill_List ();
	}

	GetDlgItem (IDC_VISCHECK_GOTO)->EnableWindow (m_Rows.empty () ? FALSE : TRUE);
	GetDlgItem (IDC_VISCHECK_FIX)->EnableWindow ((_LastRunValid && _LastRun.BadPoses > 0) ? TRUE : FALSE);
	if (m_SelfTest) {
		PostMessage (WM_USER + 201);
	}
	return TRUE;
}


void
VisCheckDialogClass::OnCancel (void)
{
	if (m_Running) {
		m_Cancel = true;
		m_CloseRequested = true;
		return ;
	}

	Clear_Markers ();
	::Refresh_Main_View ();
	CDialog::OnCancel ();
	return ;
}

void
VisCheckDialogClass::OnDestroy (void)
{
	Clear_Markers ();
	CDialog::OnDestroy ();
	return ;
}


void
VisCheckDialogClass::OnStart (void)
{
	if (m_Running) {
		m_Cancel = true;
		return ;
	}

	Run_Check ();
	if (m_CloseRequested) {
		OnCancel ();
	}
	return ;
}


void
VisCheckDialogClass::Set_Running (bool running)
{
	m_Running = running;
	m_Cancel = false;
	SetDlgItemText (IDC_VISCHECK_START, running ? "&Cancel" : "&Start");
	GetDlgItem (IDC_VISCHECK_SPACING)->EnableWindow (!running);
	GetDlgItem (IDC_VISCHECK_GOTO)->EnableWindow ((!running && !m_Rows.empty ()) ? TRUE : FALSE);
	GetDlgItem (IDC_VISCHECK_FIX)->EnableWindow ((!running && _LastRunValid && _LastRun.BadPoses > 0) ? TRUE : FALSE);
	m_List.EnableWindow (!running);
	return ;
}


void
VisCheckDialogClass::Update_Status (const CString &text, int done, int total)
{
	SetDlgItemText (IDC_VISCHECK_STATUS, text);
	m_Progress.SetPos ((total > 0) ? (int)(1000.0 * (double)done / (double)total) : 0);
	return ;
}


void
VisCheckDialogClass::Run_Check (void)
{
	CString spacing_text;
	GetDlgItemText (IDC_VISCHECK_SPACING, spacing_text);
	float spacing = (float)::atof (spacing_text);
	if (spacing < 1.0F) {
		spacing = 1.0F;
	}

	Clear_Markers ();
	m_Rows.clear ();
	m_List.DeleteAllItems ();
	_LastRunValid = false;
	Set_Running (true);
	Update_Status ("Placing bots on the walkable spots...", 0, 1);
	::General_Pump_Messages ();

	std::vector<VisCheckPoseStruct> poses;
	int sector_count = 0;
	int spots = Vis_Check_Build_Poses (spacing, 0.5F, poses, sector_count);
	_LastRun.Init (poses, 0);
	_LastRunLevel = Current_Level_Name ();

	DWORD start = ::GetTickCount ();
	m_LastFollow = 0;
	m_LastPump = start;
	bool follow = (IsDlgButtonChecked (IDC_VISCHECK_FOLLOW) == BST_CHECKED);
	while (!_LastRun.Is_Done () && !m_Cancel) {
		_LastRun.Step (STEP_POSES);

		if (follow && (::GetTickCount () - m_LastFollow) >= FOLLOW_INTERVAL_MS) {
			int pose = (_LastRun.Last_Bad_Pose >= 0) ? _LastRun.Last_Bad_Pose : (_LastRun.Get_Done () - 1);
			Follow (pose, (_LastRun.Last_Bad_Pose >= 0) ? &_LastRun.Results[pose] : NULL);
			m_LastFollow = ::GetTickCount ();
		}

		CString text;
		text.Format ("%d bots, %d cameras: checked %d.  Errors so far: %d cameras (%d miss objects, %d miss player/vehicle cells), %d outside every VIS sector.  %.0f s",
			spots, _LastRun.Get_Total (), _LastRun.Get_Done (), _LastRun.BadPoses, _LastRun.BadObjectPoses, _LastRun.BadCellPoses,
			_LastRun.NoSector, (::GetTickCount () - start) / 1000.0);
		Update_Status (text, _LastRun.Get_Done (), _LastRun.Get_Total ());
		Pump ();
		follow = (IsDlgButtonChecked (IDC_VISCHECK_FOLLOW) == BST_CHECKED);
	}

	bool cancelled = !_LastRun.Is_Done ();
	_LastRunValid = true;
	Clear_Markers ();
	Fill_List ();
	Set_Running (false);

	CString text;
	text.Format ("%s %d of %d cameras (%d bots, %.0f s).  %d cameras (%.1f%%) see something the VIS table hides: %d miss objects, %d miss player/vehicle cells.  %d cameras are outside every VIS sector.",
		cancelled ? "Cancelled after" : "Checked", _LastRun.Get_Done (), _LastRun.Get_Total (), spots, (::GetTickCount () - start) / 1000.0,
		_LastRun.BadPoses, (_LastRun.Get_Done () > 0) ? (100.0 * _LastRun.BadPoses / _LastRun.Get_Done ()) : 0.0,
		_LastRun.BadObjectPoses, _LastRun.BadCellPoses, _LastRun.NoSector);
	Update_Status (text, _LastRun.Get_Done (), _LastRun.Get_Total ());
	return ;
}


void
VisCheckDialogClass::Fill_List (void)
{
	m_Rows.clear ();
	m_List.DeleteAllItems ();

	for (int first = 0; first < _LastRun.Get_Done (); first += VIS_CHECK_CAMERAS_PER_SPOT) {
		RowStruct row = { -1, 0, 0, 0, false };
		int worst = -1;
		for (int pose = first; pose < first + VIS_CHECK_CAMERAS_PER_SPOT && pose < _LastRun.Get_Done (); pose ++) {
			const VisCheckResultStruct &result = _LastRun.Results[pose];
			if (result.Sector == -1) {
				row.NoSector = true;
				if (row.Pose == -1) {
					row.Pose = pose;
				}
			}
			if (result.Is_Bad ()) {
				row.Cameras ++;
				int weight = result.MissingObjects * 4 + result.MissingCells;
				if (weight > worst) {
					worst = weight;
					row.Pose = pose;
					row.Objects = result.MissingObjects;
					row.Cells = result.MissingCells;
				}
			}
		}
		if (row.Pose >= 0) {
			m_Rows.push_back (row);
		}
	}

	std::stable_sort (m_Rows.begin (), m_Rows.end (), [] (const RowStruct &a, const RowStruct &b) {
		if (a.Objects != b.Objects) {
			return a.Objects > b.Objects;
		}
		if (a.Cells != b.Cells) {
			return a.Cells > b.Cells;
		}
		return a.Cameras > b.Cameras;
	});

	const int MAX_ROWS = 5000;
	m_List.SetItemCount (WWMath::Min ((int)m_Rows.size (), MAX_ROWS));
	for (int index = 0; index < (int)m_Rows.size () && index < MAX_ROWS; index ++) {
		const RowStruct &row = m_Rows[index];
		const VisCheckPoseStruct &pose = _LastRun.Poses[row.Pose];
		const VisCheckResultStruct &result = _LastRun.Results[row.Pose];
		CString text;
		text.Format ("%d", row.Objects);
		int item = m_List.InsertItem (index, text);
		m_List.SetItemData (item, (DWORD)index);
		text.Format ("%d", row.Cells);
		m_List.SetItemText (item, 1, text);
		text.Format ("%d", row.Cameras);
		m_List.SetItemText (item, 2, text);
		m_List.SetItemText (item, 3, row.NoSector && !result.Is_Bad () ? "(no VIS sector)" : Vis_Check_Kind_Name (pose.Kind));
		text.Format ("%.1f, %.1f, %.1f", pose.Feet.X, pose.Feet.Y, pose.Feet.Z);
		m_List.SetItemText (item, 4, text);

		CString names;
		for (size_t id = 0; id < result.ObjectIds.size () && id < 4; id ++) {
			PhysClass *obj = _LastRun.Ids.Find_Object (result.ObjectIds[id]);
			RenderObjClass *model = (obj != NULL) ? obj->Peek_Model () : NULL;
			names += (model != NULL) ? model->Get_Name () : "?";
			names += "  ";
		}
		if (row.NoSector) {
			names += "camera outside every VIS sector";
		}
		m_List.SetItemText (item, 5, names);
	}

	if (!m_Rows.empty ()) {
		m_List.SetItemState (0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
	}
	return ;
}


void
VisCheckDialogClass::Add_Marker (const Vector3 &center, const Vector3 &size, const Vector3 &color)
{
	Box3DClass *box = new Box3DClass (size);
	box->Set_Color (color);
	box->Set_Transform (Matrix3D (center));
	::Get_Scene_Editor ()->Add_Render_Object (box);
	m_Markers.push_back (box);
	return ;
}

void
VisCheckDialogClass::Clear_Markers (void)
{
	for (size_t index = 0; index < m_Markers.size (); index ++) {
		::Get_Scene_Editor ()->Remove_Render_Object (m_Markers[index]);
		m_Markers[index]->Release_Ref ();
	}
	m_Markers.clear ();
	return ;
}

void
VisCheckDialogClass::Show_Markers (int pose, const VisCheckResultStruct *result)
{
	Clear_Markers ();
	const VisCheckPoseStruct &spot = _LastRun.Poses[pose];
	Add_Marker (spot.Feet + Vector3 (0, 0, 0.9F), Vector3 (0.6F, 0.6F, 1.8F), Vector3 (0.1F, 1.0F, 0.2F));
	if (result == NULL) {
		return ;
	}

	Add_Marker (result->Camera, Vector3 (0.3F, 0.3F, 0.3F), Vector3 (0.2F, 0.6F, 1.0F));
	for (size_t index = 0; index < result->ObjectIds.size () && index < 8; index ++) {
		PhysClass *obj = _LastRun.Ids.Find_Object (result->ObjectIds[index]);
		if (obj != NULL) {
			const AABoxClass &box = obj->Get_Cull_Box ();
			Add_Marker (box.Center, box.Extent * 2.0F + Vector3 (0.2F, 0.2F, 0.2F), Vector3 (1.0F, 0.15F, 0.1F));
		}
	}
	for (size_t index = 0; index < result->CellIds.size () && index < 8; index ++) {
		AABoxClass box;
		if (_LastRun.Ids.Find_Cell (result->CellIds[index], &box)) {
			Add_Marker (box.Center, box.Extent * 2.0F, Vector3 (1.0F, 0.9F, 0.1F));
		}
	}
	return ;
}


void
VisCheckDialogClass::Follow (int pose, const VisCheckResultStruct *result)
{
	if (pose < 0) {
		return ;
	}

	Show_Markers (pose, result);
	::Get_Camera_Mgr ()->Set_Transform (Vis_Check_View_Transform (_LastRun.Poses[pose]));
	::Refresh_Main_View ();
	return ;
}


void
VisCheckDialogClass::OnGoTo (void)
{
	int item = m_List.GetNextItem (-1, LVNI_SELECTED);
	if (item < 0 || m_Running) {
		return ;
	}

	const RowStruct &row = m_Rows[m_List.GetItemData (item)];
	const VisCheckResultStruct &result = _LastRun.Results[row.Pose];
	const VisCheckPoseStruct &pose = _LastRun.Poses[row.Pose];

	Vector3 target = pose.Feet + Vector3 (0, 0, 1.0F);
	AABoxClass cell;
	if (!result.ObjectIds.empty () && _LastRun.Ids.Find_Object (result.ObjectIds[0]) != NULL) {
		target = _LastRun.Ids.Find_Object (result.ObjectIds[0])->Get_Cull_Box ().Center;
	} else if (!result.CellIds.empty () && _LastRun.Ids.Find_Cell (result.CellIds[0], &cell)) {
		target = cell.Center;
	}

	Vector3 from = result.Is_Bad () ? result.Camera : Vis_Check_Camera_Point (pose.Feet, pose.Kind);
	if ((target - from).Length () < 0.5F) {
		target = from + Vector3 (1.0F, 0, 0);
	}

	Show_Markers (row.Pose, result.Is_Bad () ? &result : NULL);
	Matrix3D tm (1);
	tm.Look_At (from, target, 0);
	::Get_Camera_Mgr ()->Fly_To_Transform (tm);
	::Refresh_Main_View ();
	return ;
}

void
VisCheckDialogClass::OnDblclkList (NMHDR *pNMHDR, LRESULT *pResult)
{
	OnGoTo ();
	(*pResult) = 0;
	return ;
}


void
VisCheckDialogClass::OnFix (void)
{
	if (m_Running || !_LastRunValid || _LastRun.BadPoses == 0) {
		return ;
	}

	Run_Fix ();
	if (m_CloseRequested) {
		OnCancel ();
	}
	return ;
}

void
VisCheckDialogClass::Run_Fix (void)
{
	Clear_Markers ();
	Set_Running (true);
	Update_Status ("Adding VIS samples where cameras found errors...", 0, 1);
	::General_Pump_Messages ();

	DWORD start = ::GetTickCount ();
	m_LastPump = start;
	VisCheckFixClass fixer;
	fixer.Init (_LastRun);
	int total = fixer.Get_Remaining ();
	bool done = false;
	while (!done && !m_Cancel) {
		done = fixer.Step (STEP_POSES);

		CString text;
		text.Format ("Round %d: %d VIS samples added, %d of %d failing cameras left.  %.0f s",
			fixer.Get_Rounds (), (int)fixer.Added.size (), fixer.Get_Remaining (), total, (::GetTickCount () - start) / 1000.0);
		Update_Status (text, total - fixer.Get_Remaining (), total);
		Pump ();
	}

	if (!fixer.Added.empty ()) {
		::Set_Modified (true);
	}
	int saved = ::Vis_Check_Append_Fix_Points (fixer.Added);
	Set_Running (false);

	CString text;
	text.Format ("%s: %d VIS samples added (%.0f s).  %s  Press Start to check again.",
		done ? "Fixed" : "Stopped", (int)fixer.Added.size (), (::GetTickCount () - start) / 1000.0,
		(saved > 0) ? "The points are also kept in " + Vis_Check_Fix_File () + " for future Generate VIS runs." :
						  "The level has no file yet, so the points are not kept for future Generate VIS runs (the VIS data itself is updated).");
	Update_Status (text, done ? 1 : 0, 1);
	_LastRunValid = false;
	m_Rows.clear ();
	m_List.DeleteAllItems ();
	GetDlgItem (IDC_VISCHECK_GOTO)->EnableWindow (FALSE);
	GetDlgItem (IDC_VISCHECK_FIX)->EnableWindow (FALSE);
	return ;
}


void
VisCheckDialogClass::Pump (void)
{
	DWORD now = ::GetTickCount ();
	if (m_LastPump != 0 && (now - m_LastPump) > m_MaxPumpGap) {
		m_MaxPumpGap = now - m_LastPump;
	}
	::General_Pump_Messages ();
	m_LastPump = ::GetTickCount ();
	return ;
}

void
VisCheckDialogClass::OnTimer (UINT nIDEvent)
{
	if (nIDEvent == 1) {
		KillTimer (1);
		if (m_Running) {
			OnStart ();
		}
	}
	CDialog::OnTimer (nIDEvent);
	return ;
}


void
VisCheckDialogClass::OnWindowPosChanging (WINDOWPOS *lpwndpos)
{
	if (m_SelfTest) {
		lpwndpos->flags &= ~SWP_SHOWWINDOW;
		lpwndpos->flags |= SWP_NOACTIVATE;
	}
	CDialog::OnWindowPosChanging (lpwndpos);
	return ;
}


CString
VisCheckDialogClass::Self_Test (void)
{
	VisCheckDialogClass dialog (::AfxGetMainWnd ());
	dialog.m_SelfTest = true;
	dialog.DoModal ();
	return dialog.m_SelfTestResult;
}

LRESULT
VisCheckDialogClass::WindowProc (UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_USER + 201) {
		Run_Self_Test ();
		EndDialog (IDOK);
		return 0;
	}
	return CDialog::WindowProc (message, wParam, lParam);
}

void
VisCheckDialogClass::Run_Self_Test (void)
{
	CString part;

	CString fix_file = Vis_Check_Fix_File ();
	::DeleteFile (fix_file);

	DWORD t0 = ::GetTickCount ();
	m_MaxPumpGap = 0;
	SetTimer (1, 3000, NULL);
	Run_Check ();
	part.Format (" ui_cancel_ms=%u ui_cancel_done=%d ui_cancel_total=%d ui_cancel_rows=%d ui_cancel_max_gap_ms=%u",
		::GetTickCount () - t0, _LastRun.Get_Done (), _LastRun.Get_Total (), (int)m_Rows.size (), m_MaxPumpGap);
	m_SelfTestResult += part;

	t0 = ::GetTickCount ();
	m_MaxPumpGap = 0;
	int markers_seen = 0;
	CheckDlgButton (IDC_VISCHECK_FOLLOW, BST_CHECKED);
	Run_Check ();
	part.Format (" ui_check_ms=%u ui_check_poses=%d ui_check_bad=%d ui_check_no_sector=%d ui_check_rows=%d ui_check_list_items=%d ui_check_max_gap_ms=%u",
		::GetTickCount () - t0, _LastRun.Get_Done (), _LastRun.BadPoses, _LastRun.NoSector, (int)m_Rows.size (), m_List.GetItemCount (), m_MaxPumpGap);
	m_SelfTestResult += part;

	if (m_List.GetItemCount () > 0) {
		m_List.SetItemState (0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
		OnGoTo ();
		markers_seen = (int)m_Markers.size ();
		Vector3 cam = ::Get_Camera_Mgr ()->Get_Camera ()->Get_Transform ().Get_Translation ();
		CString first;
		m_List.GetItemText (0, 5, first.GetBuffer (512), 512);
		first.ReleaseBuffer ();
		first.Replace (' ', '_');
		part.Format (" ui_goto_markers=%d ui_goto_cam=%.1f,%.1f,%.1f ui_worst=%s", markers_seen, cam.X, cam.Y, cam.Z, (LPCTSTR)first);
		m_SelfTestResult += part;
	}

	t0 = ::GetTickCount ();
	m_MaxPumpGap = 0;
	int bits_before = Vis_Check_Total_Bits ();
	Run_Fix ();
	int fix_lines = 0;
	FILE *file = ::fopen (fix_file, "rb");
	if (file != NULL) {
		char line[128];
		while (::fgets (line, sizeof (line), file) != NULL) {
			fix_lines ++;
		}
		::fclose (file);
	}
	part.Format (" ui_fix_ms=%u ui_fix_max_gap_ms=%u ui_fix_bits_before=%d ui_fix_bits_after=%d ui_fix_file_points=%d",
		::GetTickCount () - t0, m_MaxPumpGap, bits_before, Vis_Check_Total_Bits (), fix_lines);
	m_SelfTestResult += part;

	t0 = ::GetTickCount ();
	m_MaxPumpGap = 0;
	CheckDlgButton (IDC_VISCHECK_FOLLOW, BST_UNCHECKED);
	Run_Check ();
	part.Format (" ui_recheck_ms=%u ui_recheck_bad=%d ui_recheck_max_gap_ms=%u",
		::GetTickCount () - t0, _LastRun.BadPoses, m_MaxPumpGap);
	m_SelfTestResult += part;

	Clear_Markers ();
	return ;
}
