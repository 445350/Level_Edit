// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __ASSISTANT_QUESTION_H
#define __ASSISTANT_QUESTION_H

#include "AssistantAgent.h"

#define WM_ASSISTANT_ANSWERED		(WM_APP + 0x340)

class AssistantQuestionClass : public CWnd
{
public:
	AssistantQuestionClass (void);
	virtual ~AssistantQuestionClass (void);

	bool				Create (CWnd *parent, HFONT font);

	void				Open (const AssistantQuestion &question);
	void				Close (void);
	bool				Is_Open (void) const		{ return Opened; }
	const AssistantQuestion &	Question (void) const	{ return Current; }

	void				Set_Typed (bool typed);

	int				Height_For (int width, int limit);
	void				Place (int x, int y, int width, int height);

	int				Answer (void) const			{ return Chosen; }

	HWND				Text_Window (void) const	{ return Text; }
	HWND				Button (int index)			{ return ::GetDlgItem (m_hWnd, FIRST_BUTTON + index); }
	HWND				Typed_Button (void)			{ return ::GetDlgItem (m_hWnd, TYPED_BUTTON); }

protected:
	virtual LRESULT WindowProc (UINT message, WPARAM wParam, LPARAM lParam);

private:
	enum
	{
		FIRST_BUTTON	= 100,
		TYPED_BUTTON	= FIRST_BUTTON + ASSISTANT_MAX_CHOICES,
		TEXT_ID,

		GUARD_MS			= 700
	};

	int				Arrange (int width, int height, bool move);
	int				Measure (HFONT font, const std::wstring &text, int width) const;
	void				Paint (HDC dc);
	void				Draw_Button (const DRAWITEMSTRUCT &draw);
	std::wstring	Label (int id) const;
	std::wstring	Description (int id) const;

	AssistantQuestion	Current;
	bool				Opened;
	int				Chosen;
	DWORD				OpenedAt;
	HWND				Text;
	HFONT				Font;
	HFONT				Bold;
};


#endif
