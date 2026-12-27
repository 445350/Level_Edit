// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __ASSISTANT_PAGE_H
#define __ASSISTANT_PAGE_H

#include "AssistantAgent.h"
#include "AssistantImages.h"
#include "AssistantChats.h"
#include "AssistantQuestion.h"


class AssistantTabsClass;

class AssistantPageClass : public CDialog, public AssistantHostClass
{
public:
	AssistantPageClass (AssistantTabsClass *tabs, bool first);
	virtual ~AssistantPageClass (void);

	void				Show (char kind, const std::string &utf8);
	void				Status (const std::string &utf8);
	void				Show_Partial (const std::string &utf8);
	void				Drop_Partial (void);
	std::string		Digest (size_t limit);
	void				Record_Result (const std::string &utf8);
	void				Save_Point (void);
	void				Run_Tool (const AssistantToolCall &call, AssistantToolResult &result);
	void				Run_On_Editor (const AssistantToolCall &call, AssistantToolResult &result);
	void				Allow_Questions (bool allow);

	void				Add_Files (const std::vector<std::wstring> &paths);

	static bool		Chats_Are_Kept (void);
	std::string		Title (void) const;
	std::string		Saved_Chat_Id (void);
	bool				Is_Busy (void) const				{ return Busy != 0; }
	bool				Has_Question (void) const		{ return Card.Is_Open (); }
	bool				Has_Unsent (void);
	void				Open_Later (const AssistantChatInfo &chat, bool one_of_several);
	void				Load_Waiting_Chat (void);
	void				Open_Chat (const std::string &id, bool at_start);
	void				Start_Over (void)					{ On_New_Chat (); }
	void				Reload_Settings (void);
	void				Focus_Message (void);
	void				Say_Status (const std::string &utf8);
	void				Set_Mixed (void)					{ Mixed = true; }
	bool				Needs_Other_Tunnel (const AssistantPageClass &busy);
	void				Begin_Closing (void);

protected:
	virtual BOOL	OnInitDialog (void);
	virtual BOOL	OnCommand (WPARAM wParam, LPARAM lParam);
	virtual BOOL	PreTranslateMessage (MSG *msg);
	virtual LRESULT WindowProc (UINT message, WPARAM wParam, LPARAM lParam);
	virtual void	OnOK (void)			{}
	virtual void	OnCancel (void)	{}

	afx_msg void	OnSize (UINT type, int cx, int cy);
	afx_msg void	OnDestroy (void);
	DECLARE_MESSAGE_MAP ()

private:
	void				Layout (void);
	void				Fill_Connections (void);
	void				Update_Buttons (void);
	void				Update_Idle_Status (void);
	void				Append (const std::wstring &text);

	struct PlaceStruct
	{
		DWORD		Start;
		DWORD		End;
		int		Top;
		bool		Follow;
	};
	void				Remember_Place (PlaceStruct &place);
	void				Return_To_Place (const PlaceStruct &place);
	void				Append_Utf8 (char kind, const std::string &utf8);

	void				Append_Partial (const std::string &utf8);
	void				End_Partial (bool remove);

	void				Say (char kind, const std::string &utf8);
	void				Save_Chat (void);
	void				On_History (void);
	void				On_Send (void);
	void				On_Stop (void);
	void				On_Undo_Reply (void);
	void				On_New_Chat (void);
	void				On_Settings (void);

	void				On_Attach (void);
	void				Add_Drop (HDROP drop);
	bool				Paste_Attachments (void);
	bool				Add_Attachment (const AssistantAttachment &attachment, HBITMAP thumbnail);
	void				Remove_Attachment (int index);
	void				Take_Attachments (std::vector<AssistantAttachment> &attachments);
	void				Update_Attachments (void);
	void				Draw_Attachment (const DRAWITEMSTRUCT &draw);
	void				Wait_For_Worker (DWORD timeout_ms);

	bool				Wait_For_Answer (void);
	void				Show_Question (const AssistantQuestion &question);
	void				Take_Answer (void);
	void				Close_Question (void);
	void				Mark_Question (bool open);

	void				Test_Start (void);
	void				Test_Log (const std::string &line);
	void				Test_Send (const std::string &message);
	bool				Test_Next_Message (void);
	void				Test_Attach (void);
	void				Test_Finish (void);
	void				Not_Sent (const std::string &reason);
	void				Test_Show_Page (void);
	void				Test_Screenshot (const std::string &path, bool redraw = true);
	void				Test_Question (void);

	static UINT __cdecl	Worker_Proc (LPVOID param);

	HWND						Control (int id)	{ return ::GetDlgItem (m_hWnd, id); }

	AssistantTabsClass *		Tabs;
	AssistantChatInfo			Waiting;
	bool							OneOfSeveral;
	bool							Mixed;

	AssistantSettingsClass	Settings;
	AssistantAgentClass		Agent;
	AssistantChatClass		Chat;
	bool							KeepChats;
	bool							SaveFailed;

	HANDLE						Worker;
	volatile long				Busy;
	volatile long				Closing;
	AssistantConnection		TurnConnection;
	std::string					TurnKey;
	std::string					TurnText;
	std::vector<AssistantAttachment>	TurnAttachments;
	int							TurnSteps;

	AssistantQuestionClass	Card;
	HANDLE						Answered;
	AssistantAnswer			LastAnswer;
	volatile long				QuestionsOff;

	int							UndoBefore;
	int							PresetUndoBefore;
	int							UndoAfter;
	int							PresetUndoAfter;

	std::vector<BYTE>			Template;

	std::vector<AssistantAttachment>	Attachments;
	std::vector<HBITMAP>		Thumbnails;

	std::string					TestSpec;
	std::string					TestOut;
	std::string					TestLog;
	std::string					TestKey;
	bool							TestKeyGiven;
	DWORD							TestStarted;
	int							TestUndoBeforeKeys;
	int							TestMessage;
	int							TestQuestions;
	char							LastKind;
	int							PartialStart;
};


#endif
