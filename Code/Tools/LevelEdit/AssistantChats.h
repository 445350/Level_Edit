// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __ASSISTANT_CHATS_H
#define __ASSISTANT_CHATS_H

#include <string>
#include <vector>
#include "AssistantAgent.h"


struct AssistantChatInfo
{
	std::string		Id;
	std::string		Title;
	std::string		Service;
	std::string		ConnectionId;
	std::string		Key;
	SYSTEMTIME		Time;
	unsigned __int64	Size;
};


class AssistantChatClass
{
public:
	AssistantChatClass (void);
	~AssistantChatClass (void);

	struct EntryStruct
	{
		char				Kind;
		std::string		Text;
	};

	void		Start_New (const AssistantConnection &connection);

	void		Add (char kind, const std::string &text);
	void		Add_Result (const std::string &text);
	std::string	Digest (size_t limit);

	bool		Has_Messages (void);
	const AssistantChatInfo &			Info (void) const		{ return Header; }
	const std::vector<EntryStruct> &	Entries (void) const	{ return List; }

	bool		Save (const AssistantAgentClass &agent, const std::string &key, std::string &error);
	DWORD		Since_Save (void) const	{ return ::GetTickCount () - LastSave; }

	bool		Load (const std::string &id, AJson &state, std::string &error);

	static void		List_Saved (std::vector<AssistantChatInfo> &chats);
	static bool		Delete (const std::string &id);
	static int		Delete_All (void);
	static std::string	Folder (void);

private:
	AssistantChatInfo				Header;
	std::vector<EntryStruct>	List;
	FILETIME							Written;
	DWORD								LastSave;
	CRITICAL_SECTION				Lock;
};


bool		Assistant_Show_History (CWnd *parent, const std::vector<std::string> &open_now, std::string &open_id, std::vector<std::string> &deleted);


#endif
