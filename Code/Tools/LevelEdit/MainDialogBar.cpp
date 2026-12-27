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

// MainDialogBar.cpp : implementation file
//

#include "stdafx.h"

#include "leveledit.h"
#include "maindialogbar.h"
#include "presetslibform.h"
#include "utils.h"
#include "instancespage.h"
#include "overlappage.h"
#include "conversationpage.h"
#include "mainfrm.h"
#include "heightfieldpage.h"
#include "AssistantTabs.h"
#include "uiscale.h"
#include "leveleditview.h"


#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
const int BORDER_WIDTH		= 6;
const int MIN_VIEW_WIDTH	= 320;


/////////////////////////////////////////////////////////////////////////////
//
// MainDialogBarClass dialog
//
/////////////////////////////////////////////////////////////////////////////
MainDialogBarClass::MainDialogBarClass (void)
	:	m_iCurrentTab (0),
		m_PanelWidth (0),
		m_IsDragging (false),
		m_DragStartWidth (0),
		m_DragOffset (0)
{
	//{{AFX_DATA_INIT(MainDialogBarClass)
		// NOTE: the ClassWizard will add member initialization here
	//}}AFX_DATA_INIT

	::memset (m_pTabs, 0, sizeof (m_pTabs));
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
// ~MainDialogBarClass
//
/////////////////////////////////////////////////////////////////////////////
MainDialogBarClass::~MainDialogBarClass (void)
{
	for (int index = 0; index < TAB_COUNT; index ++) {
		SAFE_DELETE (m_pTabs[index]);
	}

	return ;
}


void
MainDialogBarClass::DoDataExchange(CDataExchange* pDX)
{
	CDialogBar::DoDataExchange(pDX);
	//{{AFX_DATA_MAP(MainDialogBarClass)
	DDX_Control(pDX, IDC_LIBRARY_TAB, m_TabCtrl);
	//}}AFX_DATA_MAP
}


BEGIN_MESSAGE_MAP(MainDialogBarClass, CDialogBar)
	//{{AFX_MSG_MAP(MainDialogBarClass)
	ON_WM_SIZE()
	ON_NOTIFY(TCN_SELCHANGE, IDC_LIBRARY_TAB, OnSelchangeLibraryTab)
	ON_WM_ERASEBKGND()
	ON_WM_SETCURSOR()
	ON_WM_LBUTTONDOWN()
	ON_WM_LBUTTONDBLCLK()
	ON_WM_MOUSEMOVE()
	ON_WM_LBUTTONUP()
	ON_WM_CAPTURECHANGED()
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()

/////////////////////////////////////////////////////////////////////////////
//
// MainDialogBarClass message handlers
//
/////////////////////////////////////////////////////////////////////////////
BOOL
MainDialogBarClass::OnInitDialog (void) 
{
	return TRUE;
}


/////////////////////////////////////////////////////////////////////////////
//
//	OnSize
//
/////////////////////////////////////////////////////////////////////////////
void
MainDialogBarClass::OnSize
(
	UINT	nType,
	int	cx,
	int	cy
)
{
	CDialogBar::OnSize (nType, cx, cy);

	if (::IsWindow (m_TabCtrl) && (cx > 0) && (cy > 0)) {
		
		//CRect client_rect;
		//GetClientRect (&client_rect);
		
		int border = Ui_Scale (BORDER_WIDTH);
		m_TabCtrl.SetWindowPos (NULL, border, 3, max (cx - border, 0), cy - 6, SWP_NOZORDER);

		// Get the display rectangle of the tab control
		CRect rect;
		m_TabCtrl.GetWindowRect (&rect);
		m_TabCtrl.AdjustRect (FALSE, &rect);

		// Convert the display rectangle from screen to client coords
		ScreenToClient (&rect);

		//
		// Loop through all the tabs in the library
		//
		for (int tab = 0; tab < TAB_COUNT; tab ++) {
			if (m_pTabs[tab] != NULL) {
				
				//
				// Resize this tab
				//
				m_pTabs[tab]->SetWindowPos (NULL, rect.left, rect.top,
										rect.Width (), rect.Height (), SWP_NOZORDER);
			}
		}
	}
	
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
void
MainDialogBarClass::Restore_Panel_Width (void)
{
	m_sizeDefault.cx += Ui_Scale (BORDER_WIDTH);

	m_PanelWidth = max (Ui_Scale (theApp.GetProfileInt ("Window", "SidePanelWidth", 0)), (int)m_sizeDefault.cx);
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
int
MainDialogBarClass::Limit_Panel_Width (int width) const
{
	CRect rect (0, 0, 0, 0);
	if (GetParent () != NULL) {
		GetParent ()->GetClientRect (&rect);
	}
	width = min (width, rect.Width () - Ui_Scale (MIN_VIEW_WIDTH));
	return max (width, (int)m_sizeDefault.cx);
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
int
MainDialogBarClass::Get_Panel_Width (void) const
{
	return Limit_Panel_Width (m_PanelWidth);
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
void
MainDialogBarClass::Apply_Panel_Width (int width)
{
	width = Limit_Panel_Width (width);
	if (width != Get_Panel_Width ()) {
		m_PanelWidth = width;
		GetParentFrame ()->RecalcLayout ();

		RedrawWindow (NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
	}
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
void
MainDialogBarClass::Set_Panel_Width (int width)
{
	Apply_Panel_Width (width);
	theApp.WriteProfileInt ("Window", "SidePanelWidth", ::MulDiv (m_PanelWidth, 96, Ui_Dpi ()));
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
CSize
MainDialogBarClass::CalcFixedLayout (BOOL bStretch, BOOL bHorz)
{
	CSize size = CDialogBar::CalcFixedLayout (bStretch, bHorz);
	if (!bHorz) {
		size.cx = Get_Panel_Width ();
	}
	return size;
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
BOOL
MainDialogBarClass::OnEraseBkgnd (CDC* pDC)
{
	BOOL retval = CDialogBar::OnEraseBkgnd (pDC);

	CRect rect;
	GetClientRect (&rect);
	pDC->Draw3dRect (Ui_Scale (BORDER_WIDTH) / 2 - 1, 3, 2, rect.Height () - 6,
						  ::GetSysColor (COLOR_3DSHADOW), ::GetSysColor (COLOR_3DHILIGHT));
	return retval;
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
BOOL
MainDialogBarClass::OnSetCursor (CWnd* pWnd, UINT nHitTest, UINT message)
{
	CPoint point;
	::GetCursorPos (&point);
	ScreenToClient (&point);
	if (pWnd == this && nHitTest == HTCLIENT && point.x < Ui_Scale (BORDER_WIDTH)) {
		::SetCursor (::LoadCursor (NULL, IDC_SIZEWE));
		return TRUE;
	}
	return CDialogBar::OnSetCursor (pWnd, nHitTest, message);
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
int
MainDialogBarClass::Dragged_Width (CPoint point) const
{
	CRect rect;
	GetClientRect (&rect);
	return Limit_Panel_Width (rect.Width () - (point.x - m_DragOffset));
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
void
MainDialogBarClass::OnLButtonDown (UINT nFlags, CPoint point)
{
	if (point.x >= Ui_Scale (BORDER_WIDTH)) {
		CDialogBar::OnLButtonDown (nFlags, point);
		return ;
	}

	m_IsDragging = true;
	m_DragOffset = point.x;
	m_DragStartWidth = m_PanelWidth;
	SetCapture ();
	if (::Get_Main_View () != NULL) {
		::Get_Main_View ()->Set_Live_Resize (true);
	}
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
void
MainDialogBarClass::OnLButtonDblClk (UINT nFlags, CPoint point)
{
	if (point.x >= Ui_Scale (BORDER_WIDTH)) {
		CDialogBar::OnLButtonDblClk (nFlags, point);
		return ;
	}

	Set_Panel_Width (Get_Default_Panel_Width ());
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
void
MainDialogBarClass::OnMouseMove (UINT nFlags, CPoint point)
{
	if (m_IsDragging) {
		Apply_Panel_Width (Dragged_Width (point));
		return ;
	}
	CDialogBar::OnMouseMove (nFlags, point);
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
void
MainDialogBarClass::OnLButtonUp (UINT nFlags, CPoint point)
{
	if (!m_IsDragging) {
		CDialogBar::OnLButtonUp (nFlags, point);
		return ;
	}

	if (point.x != m_DragOffset) {
		Apply_Panel_Width (Dragged_Width (point));
	}
	::ReleaseCapture ();
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
bool
MainDialogBarClass::Cancel_Drag (void)
{
	if (!m_IsDragging) {
		return false;
	}

	Apply_Panel_Width (m_DragStartWidth);
	m_PanelWidth = m_DragStartWidth;
	::ReleaseCapture ();
	return true;
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
void
MainDialogBarClass::OnCaptureChanged (CWnd* pWnd)
{
	if (m_IsDragging) {
		m_IsDragging = false;
		if (::Get_Main_View () != NULL) {
			::Get_Main_View ()->Set_Live_Resize (false);
		}
		Set_Panel_Width (m_PanelWidth);
	}
	CDialogBar::OnCaptureChanged (pWnd);
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
// OnSelchangeLibraryTab
//
/////////////////////////////////////////////////////////////////////////////
void
MainDialogBarClass::OnSelchangeLibraryTab
(
	NMHDR* pNMHDR,
	LRESULT* pResult
) 
{
	// Which tab is selected?
	int newtab = m_TabCtrl.GetCurSel ();

	// Is this a new tab?
	if (m_iCurrentTab != newtab) {
		
		// Is the old tab valid?
		if (m_pTabs[m_iCurrentTab] != NULL) {
			
			// Hide the contents of the old tab
			m_pTabs[m_iCurrentTab]->ShowWindow (SW_HIDE);
		}

		// Is the new tab valid?
		if (m_pTabs[newtab] != NULL) {
			
			// Show the contents of the new tab
			m_pTabs[newtab]->ShowWindow (SW_SHOW);
		}

		// Remember what our new current tab is
		m_iCurrentTab = newtab;		
	}

	
	(*pResult) = 0;
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
void
MainDialogBarClass::Attach_To_Assistant (const std::vector<std::wstring> &paths)
{
	if (m_pTabs[TAB_ASSISTANT] == NULL) {
		return ;
	}

	LRESULT result = 0;
	m_TabCtrl.SetCurSel (TAB_ASSISTANT);
	OnSelchangeLibraryTab (NULL, &result);
	((AssistantTabsClass *)m_pTabs[TAB_ASSISTANT])->Add_Files (paths);
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
//
/////////////////////////////////////////////////////////////////////////////
void
MainDialogBarClass::Mark_Assistant (bool question)
{
	TC_ITEM tab_info = { 0 };
	tab_info.mask		= TCIF_TEXT;
	tab_info.pszText	= question ? "Assistant (?)" : "Assistant";
	m_TabCtrl.SetItem (TAB_ASSISTANT, &tab_info);

	m_TabCtrl.UpdateWindow ();
	if (m_pTabs[m_iCurrentTab] != NULL) {
		m_pTabs[m_iCurrentTab]->RedrawWindow (NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
	}
	return ;
}


/////////////////////////////////////////////////////////////////////////////
//
// Initialize
//
/////////////////////////////////////////////////////////////////////////////
void
MainDialogBarClass::Initialize (void)
{
	UpdateData (FALSE);
	
	TC_ITEM tab_info = { 0 };
	tab_info.mask = TCIF_TEXT;
	tab_info.pszText = "Presets";
	m_TabCtrl.InsertItem (TAB_GLOBAL, &tab_info);

	tab_info.mask = TCIF_TEXT;
	tab_info.pszText = "Instances";
	m_TabCtrl.InsertItem (TAB_INSTANCES, &tab_info);

	tab_info.mask = TCIF_TEXT;
	tab_info.pszText = "Conversations";
	m_TabCtrl.InsertItem (TAB_CONVERSATION, &tab_info);

	tab_info.mask = TCIF_TEXT;
	tab_info.pszText = "Overlap";
	m_TabCtrl.InsertItem (TAB_OVERLAP, &tab_info);

	//
	// Create the form's to add to the different tabs
	//
	Write_ProcMap_Batch_Trace ("tab bar created");
	m_pTabs[TAB_GLOBAL]			= new PresetsFormClass (this);
	Write_ProcMap_Batch_Trace ("presets page");
	m_pTabs[TAB_INSTANCES]		= new InstancesPageClass (this);
	Write_ProcMap_Batch_Trace ("instances page");
	m_pTabs[TAB_CONVERSATION]	= new ConversationPageClass (this);
	Write_ProcMap_Batch_Trace ("conversations page");
	m_pTabs[TAB_OVERLAP]			= new OverlapPageClass (this);
	Write_ProcMap_Batch_Trace ("overlap page");
	
//#ifndef PUBLIC_EDITOR_VER  (gth) go ahead and give the heightfield away!

	//
	//	Install the heightfield tab
	//
	tab_info.mask		= TCIF_TEXT;
	tab_info.pszText	= "Heightfield";
	m_TabCtrl.InsertItem (TAB_HEIGHTFIELD, &tab_info);	

	m_pTabs[TAB_HEIGHTFIELD] = new HeightfieldPageClass (this);
	Write_ProcMap_Batch_Trace ("heightfield page");

//#endif //PUBLIC_EDITOR_VER

	//
	//
	tab_info.mask		= TCIF_TEXT;
	tab_info.pszText	= "Assistant";
	m_TabCtrl.InsertItem (TAB_ASSISTANT, &tab_info);

	m_pTabs[TAB_ASSISTANT] = new AssistantTabsClass (this);
	Write_ProcMap_Batch_Trace ("assistant page");

	//
	// Loop through and create the tabs
	//
	for (int index = 0; index < TAB_COUNT; index ++) {		
		if (m_pTabs[index] != NULL) {
			m_pTabs[index]->ShowWindow ((index == 0) ? SW_SHOW : SW_HIDE);
		}
	}

	return ;
}

BOOL MainDialogBarClass::PreTranslateMessage(MSG* pMsg) 
{
	// TODO: Add your specialized code here and/or call the base class
	
	/*CMainFrame *main_wnd = (CMainFrame *)::AfxGetMainWnd ();
	if (main_wnd !=  NULL) {
		HACCEL accel_table = main_wnd->GetDefaultAccelerator ();
		if (::TranslateAccelerator (main_wnd->m_hWnd, accel_table, pMsg)) {
			return 1;
		}		
	}*/
	
	return CDialogBar::PreTranslateMessage(pMsg);
}
