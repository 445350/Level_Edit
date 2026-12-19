// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __ASSISTANT_AGENT_H
#define __ASSISTANT_AGENT_H

#include <string>
#include <vector>
#include "AssistantJson.h"
#include "AssistantNet.h"


enum ASSISTANT_PROTOCOL
{
	PROTOCOL_ANTHROPIC = 0,
	PROTOCOL_OPENAI_RESPONSES,
	PROTOCOL_CHAT_COMPLETIONS,
	PROTOCOL_CLAUDE_CODE,
	PROTOCOL_COUNT
};

struct AssistantConnection
{
	std::string		Id;
	std::string		Title;
	int				Protocol;
	std::string		BaseUrl;
	std::string		Model;
	std::string		Effort;
	bool				Vision;
	bool				KeyRequired;
	bool				UseSsh;
	std::string		SshLogin;
	int				SshPort;
	std::string		SshKey;

	std::string		Display_Name (void) const;
};

class AssistantSettingsClass
{
public:
	AssistantSettingsClass (void);

	void		Load (void);
	void		Save (void) const;
	static std::string	File_Path (void);

	AssistantConnection &			Current (void)		{ return Connections[CurrentIndex]; }
	std::vector<AssistantConnection>	Connections;
	int									CurrentIndex;
	bool									ConfirmWrites;
	bool									ShareContext;
	int									MaxSteps;

	static void		Default_Connections (std::vector<AssistantConnection> &list);
};


struct AssistantToolCall
{
	std::string		Id;
	std::string		Name;
	AJson				Arguments;
	std::string		ArgumentsText;
};

struct AssistantToolResult
{
	AssistantToolResult (void) : IsError (false), Undoable (false) {}

	std::string		CallId;
	std::string		Text;
	bool				IsError;
	std::string		ImageBase64;
	bool				Undoable;
};

class AssistantToolsClass
{
public:
	static AJson		Anthropic_Tools (void);
	static AJson		Responses_Tools (void);
	static AJson		Chat_Tools (void);
	static int			Count (void);

	static void			Run (const AssistantToolCall &call, bool confirm_writes, AssistantToolResult &result);

	static std::string	System_Prompt (void);
	static std::string	Editor_Context (void);

	static void			Undo_Counts (int &undo, int &preset_undo);
};


class AssistantHostClass
{
public:
	virtual ~AssistantHostClass (void) {}

	virtual void		Show (char kind, const std::string &utf8) = 0;
	virtual void		Status (const std::string &utf8) = 0;

	virtual void		Run_Tool (const AssistantToolCall &call, AssistantToolResult &result) = 0;
};


class AssistantProviderClass;

class AssistantAgentClass
{
public:
	AssistantAgentClass (void);
	~AssistantAgentClass (void);

	void		Reset (void);

	bool		Run_Turn (const AssistantConnection &connection, const std::string &api_key, int max_steps,
						 const std::string &user_text_utf8, AssistantHostClass &host);

	void		Cancel (void);

	static bool	List_Models (const AssistantConnection &connection, const std::string &api_key,
								 std::vector<std::string> &models, std::string &error);

	static bool	Effective_Base_Url (const AssistantConnection &connection, std::string &url, std::string &error,
										 volatile long *cancel);

	static std::string	Claude_Work_Folder (void);
	static bool	Claude_Code_Check (const AssistantConnection &connection, std::vector<std::string> &models,
										std::string &error);

private:
	AssistantProviderClass *	Provider;
	std::string						ProviderKey;
	AssistantNet::HttpClass		Http;
	volatile long					Cancelled;
	std::string						ClaudeSession;
	void * volatile				ClaudeJob;

	bool		Run_Claude_Code (const AssistantConnection &connection, int max_steps, const std::string &user_text,
								 AssistantHostClass &host);
};


bool	Assistant_Bridge_Main (void);


#endif
