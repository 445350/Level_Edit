// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#ifndef VISCHECKDIALOG_H
#define VISCHECKDIALOG_H

#include "resource.h"
#include "VisCheck.h"
#include <vector>

class RenderObjClass;


class VisCheckDialogClass : public CDialog
{
public:
	VisCheckDialogClass (CWnd *parent = NULL);
	~VisCheckDialogClass (void);

	enum { IDD = IDD_VIS_CHECK };

	static CString	Self_Test (void);

protected:
	virtual void	DoDataExchange (CDataExchange *pDX);
	virtual BOOL	OnInitDialog (void);
	virtual void	OnCancel (void);

	afx_msg void	OnStart (void);
	afx_msg void	OnGoTo (void);
	afx_msg void	OnFix (void);
	afx_msg void	OnDblclkList (NMHDR *pNMHDR, LRESULT *pResult);
	afx_msg void	OnDestroy (void);
	afx_msg void	OnTimer (UINT nIDEvent);
	afx_msg void	OnWindowPosChanging (WINDOWPOS *lpwndpos);
	virtual LRESULT	WindowProc (UINT message, WPARAM wParam, LPARAM lParam);
	DECLARE_MESSAGE_MAP()

private:
	struct RowStruct
	{
		int	Pose;
		int	Cameras;
		int	Objects;
		int	Cells;
		bool	NoSector;
	};

	void	Run_Check (void);
	void	Pump (void);
	void	Run_Self_Test (void);
	void	Run_Fix (void);
	void	Set_Running (bool running);
	void	Update_Status (const CString &text, int done, int total);
	void	Fill_List (void);
	void	Follow (int pose, const VisCheckResultStruct *result);
	void	Show_Markers (int pose, const VisCheckResultStruct *result);
	void	Clear_Markers (void);
	void	Add_Marker (const Vector3 &center, const Vector3 &size, const Vector3 &color);

	CProgressCtrl					m_Progress;
	CListCtrl						m_List;
	bool								m_Running;
	bool								m_Cancel;
	bool								m_CloseRequested;
	DWORD								m_LastFollow;
	DWORD								m_LastPump;
	DWORD								m_MaxPumpGap;
	bool								m_SelfTest;
	CString								m_SelfTestResult;
	std::vector<RowStruct>		m_Rows;
	std::vector<RenderObjClass *>	m_Markers;
};


#endif
