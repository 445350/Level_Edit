// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __ASSISTANT_STREAM_H
#define __ASSISTANT_STREAM_H

#include <string>
#include <vector>
#include "AssistantJson.h"
#include "AssistantNet.h"


class AssistantStreamClass : public AssistantNet::HttpSinkClass
{
public:
	AssistantStreamClass (void) : Done (false), ErrorStatus (0) {}

	virtual void			On_Data (const char *data, size_t size);

	bool						Is_Done (void) const	{ return Done; }
	virtual std::string	Reply (void) const = 0;

	const std::string &	Error (void) const			{ return ErrorBody; }
	int						Error_Status (void) const	{ return ErrorStatus; }

	const std::string &	Text (void) const				{ return TextSoFar; }

protected:
	virtual void			Event (const std::string &name, const std::string &data, const AJson &json) = 0;
	virtual void			End_Of_Data (void) {}
	virtual void			Text_Added (void) {}
	void						Add_Text (const std::string &text);
	void						Set_Error (const std::string &body, int status);

	bool						Done;

private:
	void						Line (const std::string &line);

	std::string				Pending;
	std::string				Name;
	std::string				Data;
	std::string				TextSoFar;
	std::string				ErrorBody;
	int						ErrorStatus;
};


class AnthropicStreamClass : public AssistantStreamClass
{
public:
	std::string				Reply (void) const;

protected:
	void						Event (const std::string &name, const std::string &data, const AJson &json);

private:
	struct BlockStruct
	{
		AJson				Block;
		std::string		Text;
		std::string		Signature;
		std::string		Input;
		bool				Finished;
	};

	std::vector<BlockStruct>	Blocks;
	AJson							Message;
};


class ResponsesStreamClass : public AssistantStreamClass
{
public:
	ResponsesStreamClass (void) : Parts (0) {}
	std::string				Reply (void) const	{ return Response; }

protected:
	void						Event (const std::string &name, const std::string &data, const AJson &json);

private:
	std::string				Response;
	std::vector<std::string>	Items;
	int						Parts;
};


class ChatStreamClass : public AssistantStreamClass
{
public:
	ChatStreamClass (void) : Any (false) { Details = AJson::Make_Array (); }
	std::string				Reply (void) const;

protected:
	void						Event (const std::string &name, const std::string &data, const AJson &json);
	void						End_Of_Data (void)	{ Done = Done || Any; }

private:
	struct CallStruct
	{
		int				Index;
		std::string		Id;
		std::string		Name;
		std::string		Arguments;
	};

	void						Add_Call (const AJson &delta);
	void						Add_Detail (const AJson &detail);

	bool						Any;
	std::vector<CallStruct>	Calls;
	std::string				Reasoning;
	AJson						Details;
	std::string				Finish;
};


#endif
