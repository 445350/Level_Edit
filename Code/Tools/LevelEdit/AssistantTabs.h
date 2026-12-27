// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __ASSISTANT_TABS_H
#define __ASSISTANT_TABS_H

#include <string>
#include <vector>

class AssistantPageClass;


class AssistantTabsClass : public CDialog
{
public:
	AssistantTabsClass (CWnd *parent_wnd);
	virtual ~AssistantTabsClass (void);

	void				Add_Files (const std::vector<std::wstring> &paths);

	void				Page_Changed (AssistantPageClass *page);
	void				Page_Finished (AssistantPageClass *page);
	void				Settings_Saved (AssistantPageClass *page);
	void				Show_History (AssistantPageClass *page);
	void				Step (int direction);

	void				Level_Changed_By (AssistantPageClass *page);

	bool				Any_Question (void) const;
	bool				Others_Busy (const AssistantPageClass *page) const;
	bool				Other_Ssh_Busy (AssistantPageClass *page) const;

protected:
	virtual BOOL	OnInitDialog (void);
	virtual BOOL	OnCommand (WPARAM wParam, LPARAM lParam);
	virtual BOOL	PreTranslateMessage (MSG *msg);
	virtual void	OnOK (void)			{}
	virtual void	OnCancel (void)	{}
	virtual void	PostNcDestroy (void);

	afx_msg void	OnSize (UINT type, int cx, int cy);
	afx_msg void	OnDestroy (void);
	afx_msg void	OnDrawItem (int id, LPDRAWITEMSTRUCT draw);
	DECLARE_MESSAGE_MAP ()

private:
	enum { MAX_TABS = 12 };
	enum { IDC_T_TAB = 5900, IDC_T_TAB_LAST = IDC_T_TAB + MAX_TABS - 1, IDC_T_ADD, IDC_T_CLOSE };

	struct TabStruct
	{
		AssistantPageClass *	Page;
		bool						Unseen;
	};

	AssistantPageClass *	Add_Tab (void);
	void				Activate (int index);
	void				Close_Tab (int index);
	void				Restore (void);
	void				Remember (void);
	void				Layout (void);
	void				Update_Names (void);
	int				Find (const AssistantPageClass *page) const;

	std::vector<TabStruct>	Tabs;
	int						Active;
	bool						Restoring;
	bool						Marked;
	std::string				Remembered;
	const AssistantPageClass *	CloseAsked;
	DWORD						CloseAskedAt;
	CToolTipCtrl			Tips;
	std::vector<std::wstring>	Names;
	std::vector<BYTE>		Template;
};


#endif
