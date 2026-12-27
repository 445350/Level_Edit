// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_WORK_H
#define __EDITOR_WORK_H

class EditorWorkClass
{
public:
	EditorWorkClass (LPCTSTR title);
	~EditorWorkClass (void);

	bool					Step (LPCTSTR text, float fraction);

	static bool			Is_Active (void)		{ return Active != NULL; }
	static void			Stop (void);

	static void			Set_Stop_Button (HWND button)	{ StopButton = button; }
	static HWND			Get_Stop_Button (void)			{ return StopButton; }

private:
	EditorWorkClass (const EditorWorkClass &);
	void operator= (const EditorWorkClass &);

	void					Create (void);
	bool					Is_Allowed (const MSG &msg) const;
	static LRESULT CALLBACK		Window_Proc (HWND window, UINT message, WPARAM wparam, LPARAM lparam);

	static EditorWorkClass *	Active;
	static HWND				StopButton;

	EditorWorkClass *	Outer;
	CString				Title;
	HWND					Window;
	HWND					Label;
	HWND					Bar;
	HWND					Button;
	DWORD					Started;
	bool					Stopped;
};

#endif
