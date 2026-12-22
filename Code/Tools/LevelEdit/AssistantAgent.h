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

struct AssistantPicture
{
	std::string		Name;
	std::string		MediaType;
	std::string		Base64;
};

struct AssistantAttachment
{
	AssistantAttachment (void) : IsImage (false), IsPdf (false), IsWord (false), Pages (0), PicturesLeftOut (0), Width (0), Height (0), SourceWidth (0), SourceHeight (0) {}

	std::string		Name;
	std::string		Path;
	bool				IsImage;
	bool				IsPdf;
	bool				IsWord;
	int				Pages;
	int				PicturesLeftOut;
	std::vector<AssistantPicture>	Pictures;
	std::string		MediaType;
	std::string		Base64;
	int				Width;
	int				Height;
	int				SourceWidth;
	int				SourceHeight;
	std::string		Text;
	std::string		GameFile;
};

struct AssistantPart
{
	bool				IsPdf;
	std::string		Name;
	std::string		MediaType;
	std::string		Base64;
};

enum AssistantPdfWay
{
	PDF_WHOLE,
	PDF_WHOLE_TEXT,
	PDF_PAGES
};

AssistantPdfWay	Assistant_Pdf_Way (const AssistantConnection &connection);
void					Assistant_Parts (const std::vector<AssistantAttachment> &attachments, const AssistantConnection &connection,
									 std::vector<AssistantPart> &parts);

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
						 const std::string &user_text_utf8, const std::vector<AssistantAttachment> &attachments,
						 AssistantHostClass &host);

	void		Cancel (void);
	const volatile long &	Cancel_Flag (void) const	{ return Cancelled; }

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
								 const std::vector<AssistantPart> &parts, AssistantHostClass &host);
};


bool	Assistant_Bridge_Main (void);


#endif
