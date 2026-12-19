// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#include "stdafx.h"
#include "AssistantAgent.h"
#include <stdio.h>
#include <stdlib.h>

using namespace AssistantNet;


std::string
AssistantConnection::Display_Name (void) const
{
	std::string name = Title;
	if (!Model.empty ()) {
		name += "  -  " + Model;
	}
	return name;
}


static AssistantConnection
Make_Connection (const char *id, const char *title, int protocol, const char *url, const char *model,
					  const char *effort, bool vision, bool key_required, bool ssh)
{
	AssistantConnection connection;
	connection.Id = id;
	connection.Title = title;
	connection.Protocol = protocol;
	connection.BaseUrl = url;
	connection.Model = model;
	connection.Effort = effort;
	connection.Vision = vision;
	connection.KeyRequired = key_required;
	connection.UseSsh = ssh;
	connection.SshPort = 0;
	return connection;
}


void
AssistantSettingsClass::Default_Connections (std::vector<AssistantConnection> &list)
{
	list.clear ();
	list.push_back (Make_Connection ("claude-code", "Claude Code (your Claude sign-in)", PROTOCOL_CLAUDE_CODE,
		"", "claude-opus-5-5", "medium", true, false, false));
	list.push_back (Make_Connection ("claude", "Claude (Anthropic)", PROTOCOL_ANTHROPIC,
		"https://api.anthropic.com", "claude-opus-5-5", "medium", true, true, false));
	list.push_back (Make_Connection ("openai", "OpenAI", PROTOCOL_OPENAI_RESPONSES,
		"https://api.openai.com/v1", "gpt-6.3-astra", "", true, true, false));
	list.push_back (Make_Connection ("openrouter", "OpenRouter", PROTOCOL_CHAT_COMPLETIONS,
		"https://openrouter.ai/api/v1", "anthropic/claude-opus-5.5", "", true, true, false));
	list.push_back (Make_Connection ("qwen-cloud", "Qwen (Alibaba Cloud)", PROTOCOL_CHAT_COMPLETIONS,
		"https://dashscope-intl.aliyuncs.com/compatible-mode/v1", "qwen4-max", "", false, true, false));
	list.push_back (Make_Connection ("qwen-ssh", "Qwen (your server, over SSH)", PROTOCOL_CHAT_COMPLETIONS,
		"http://127.0.0.1:8000/v1", "qwen4-35b-a3b", "", false, false, true));
	list.push_back (Make_Connection ("ollama", "Ollama (local models)", PROTOCOL_CHAT_COMPLETIONS,
		"http://127.0.0.1:11434/v1", "qwen3", "", false, false, false));
	list.push_back (Make_Connection ("custom", "Other OpenAI-compatible server", PROTOCOL_CHAT_COMPLETIONS,
		"http://127.0.0.1:8080/v1", "", "", false, false, false));
	return ;
}


AssistantSettingsClass::AssistantSettingsClass (void)
	:	CurrentIndex (0),
		ConfirmWrites (true),
		ShareContext (true),
		MaxSteps (25)
{
	Default_Connections (Connections);
	return ;
}


std::string
AssistantSettingsClass::File_Path (void)
{
	return Settings_Folder () + "\\assistant.ini";
}


static std::string
Read_Ini (const std::string &file, const std::string &section, const char *key, const std::string &def)
{
	char buffer[2048] = { 0 };
	::GetPrivateProfileStringA (section.c_str (), key, def.c_str (), buffer, sizeof (buffer), file.c_str ());
	return buffer;
}

static void
Write_Ini (const std::string &file, const std::string &section, const char *key, const std::string &value)
{
	::WritePrivateProfileStringA (section.c_str (), key, value.c_str (), file.c_str ());
	return ;
}

static std::string
Int_Text (int value)
{
	char buffer[32];
	::sprintf (buffer, "%d", value);
	return buffer;
}


void
AssistantSettingsClass::Load (void)
{
	std::string file = File_Path ();
	Default_Connections (Connections);
	for (size_t index = 0; index < Connections.size (); index ++) {
		AssistantConnection &connection = Connections[index];
		const std::string &section = connection.Id;
		connection.BaseUrl	= Read_Ini (file, section, "base_url", connection.BaseUrl);
		connection.Model		= Read_Ini (file, section, "model", connection.Model);
		connection.Effort		= Read_Ini (file, section, "effort", connection.Effort);
		connection.Vision		= ::atoi (Read_Ini (file, section, "vision", connection.Vision ? "1" : "0").c_str ()) != 0;
		connection.UseSsh		= ::atoi (Read_Ini (file, section, "ssh", connection.UseSsh ? "1" : "0").c_str ()) != 0;
		connection.SshLogin	= Read_Ini (file, section, "ssh_login", connection.SshLogin);
		connection.SshPort	= ::atoi (Read_Ini (file, section, "ssh_port", Int_Text (connection.SshPort)).c_str ());
		connection.SshKey		= Read_Ini (file, section, "ssh_key", connection.SshKey);
	}

	std::string current = Read_Ini (file, "assistant", "connection", Connections[0].Id);
	CurrentIndex = 0;
	for (size_t index = 0; index < Connections.size (); index ++) {
		if (Connections[index].Id == current) {
			CurrentIndex = (int)index;
		}
	}
	ConfirmWrites	= ::atoi (Read_Ini (file, "assistant", "confirm_writes", "1").c_str ()) != 0;
	ShareContext	= ::atoi (Read_Ini (file, "assistant", "share_context", "1").c_str ()) != 0;
	MaxSteps			= ::atoi (Read_Ini (file, "assistant", "max_steps", "25").c_str ());
	if (MaxSteps < 1) {
		MaxSteps = 1;
	} else if (MaxSteps > 200) {
		MaxSteps = 200;
	}
	return ;
}


void
AssistantSettingsClass::Save (void) const
{
	std::string file = File_Path ();
	for (size_t index = 0; index < Connections.size (); index ++) {
		const AssistantConnection &connection = Connections[index];
		const std::string &section = connection.Id;
		Write_Ini (file, section, "base_url", connection.BaseUrl);
		Write_Ini (file, section, "model", connection.Model);
		Write_Ini (file, section, "effort", connection.Effort);
		Write_Ini (file, section, "vision", connection.Vision ? "1" : "0");
		Write_Ini (file, section, "ssh", connection.UseSsh ? "1" : "0");
		Write_Ini (file, section, "ssh_login", connection.SshLogin);
		Write_Ini (file, section, "ssh_port", Int_Text (connection.SshPort));
		Write_Ini (file, section, "ssh_key", connection.SshKey);
	}
	Write_Ini (file, "assistant", "connection", Connections[CurrentIndex].Id);
	Write_Ini (file, "assistant", "confirm_writes", ConfirmWrites ? "1" : "0");
	Write_Ini (file, "assistant", "share_context", ShareContext ? "1" : "0");
	Write_Ini (file, "assistant", "max_steps", Int_Text (MaxSteps));
	return ;
}


static std::string
Trim_Slash (const std::string &url)
{
	std::string text = url;
	while (!text.empty () && (text[text.size () - 1] == '/' || text[text.size () - 1] == ' ')) {
		text.resize (text.size () - 1);
	}
	return text;
}


static bool
Ends_With (const std::string &text, const char *tail)
{
	size_t length = ::strlen (tail);
	return text.size () >= length && ::_stricmp (text.c_str () + text.size () - length, tail) == 0;
}


static std::string
Http_Error (int status, const std::string &body)
{
	std::string message;
	AJson json;
	std::string error;
	if (AJson::Parse (body, json, error)) {
		const AJson *inner = json.Get ("error");
		if (inner != NULL && inner->Is_Object ()) {
			message = inner->Get_String ("message");
		} else if (inner != NULL && inner->Is_String ()) {
			message = inner->String;
		}
		if (message.empty ()) {
			message = json.Get_String ("message");
		}
		if (message.empty ()) {
			message = json.Get_String ("detail");
		}
	}
	if (message.empty ()) {
		message = body.substr (0, 400);
	}

	char prefix[96];
	switch (status) {
		case 401:	::strcpy (prefix, "the API key was not accepted (401)");		break;
		case 403:	::strcpy (prefix, "access was refused (403)");					break;
		case 404:	::strcpy (prefix, "not found (404): check the base URL and the model");	break;
		case 429:	::strcpy (prefix, "too many requests or no credit left (429)");	break;
		default:		::sprintf (prefix, "the service answered %d", status);		break;
	}
	return std::string (prefix) + (message.empty () ? "" : ": " + message);
}


static std::vector<std::string>
Json_Headers (const AssistantConnection &connection, const std::string &key)
{
	std::vector<std::string> headers;
	headers.push_back ("Content-Type: application/json");
	if (connection.Protocol == PROTOCOL_ANTHROPIC) {
		headers.push_back ("anthropic-version: 2023-06-01");
		if (!key.empty ()) {
			headers.push_back ("x-api-key: " + key);
		}
	} else {
		if (!key.empty ()) {
			headers.push_back ("Authorization: Bearer " + key);
		}
		if (connection.Id == "openrouter") {
			headers.push_back ("X-Title: Renegade Level Editor");
		}
	}
	return headers;
}


bool
AssistantAgentClass::Effective_Base_Url (const AssistantConnection &connection, std::string &url, std::string &error,
													  volatile long *cancel)
{
	url = Trim_Slash (connection.BaseUrl);
	if (!connection.UseSsh) {
		return true;
	}

	bool https = false;
	std::string host;
	std::string path;
	int port = 0;
	if (!Split_Url (url, https, host, port, path)) {
		error = "the base URL is not a web address: " + url;
		return false;
	}

	SshSettings ssh;
	ssh.Login = connection.SshLogin;
	ssh.Port = connection.SshPort;
	ssh.KeyFile = connection.SshKey;
	ssh.RemoteHost = host;
	ssh.RemotePort = port;
	int local_port = 0;
	if (!Ssh_Open (ssh, local_port, error, cancel)) {
		return false;
	}

	char text[64];
	::sprintf (text, "http://127.0.0.1:%d", local_port);
	url = std::string (text) + ((path == "/") ? std::string () : Trim_Slash (path));
	return true;
}


struct ReplyStruct
{
	std::string								Text;
	std::vector<AssistantToolCall>	Calls;
	std::string								Note;
};


class AssistantProviderClass
{
public:
	AssistantProviderClass (void) : LastStatus (0) {}
	virtual ~AssistantProviderClass (void) {}
	virtual void	Add_User (const std::string &text) = 0;
	virtual bool	Send (HttpClass &http, const std::string &base_url, const AssistantConnection &connection,
								const std::string &key, ReplyStruct &reply, std::string &error) = 0;
	virtual void	Add_Results (const std::vector<AssistantToolResult> &results, bool vision) = 0;

protected:
	bool Post (HttpClass &http, const std::string &url, const AssistantConnection &connection, const std::string &key,
				  const std::vector<std::string> &extra_headers, const std::string &body, AJson &json, std::string &text,
				  std::string &error)
	{
		std::vector<std::string> headers = Json_Headers (connection, key);
		headers.insert (headers.end (), extra_headers.begin (), extra_headers.end ());
		int status = 0;
		LastStatus = 0;
		if (!http.Request ("POST", url, headers, body, status, text, error)) {
			return false;
		}
		if (status < 200 || status >= 300) {
			error = Http_Error (status, text);
			LastStatus = status;
			return false;
		}
		LastStatus = status;
		std::string parse_error;
		if (!AJson::Parse (text, json, parse_error)) {
			error = "the reply was not JSON (" + parse_error + "): " + text.substr (0, 200);
			return false;
		}
		return true;
	}

	int LastStatus;
};


static void
Parse_Arguments (const std::string &text, AssistantToolCall &call)
{
	call.ArgumentsText = text;
	std::string error;
	if (text.empty ()) {
		call.Arguments = AJson::Make_Object ();
	} else if (!AJson::Parse (text, call.Arguments, error)) {
		call.Arguments = AJson ();
	}
	return ;
}


class AnthropicProviderClass : public AssistantProviderClass
{
public:
	AnthropicProviderClass (void) : NoFallbacks (false) { Tools = AssistantToolsClass::Anthropic_Tools ().Dump (); }

	struct MessageStruct
	{
		bool			User;
		AJson			Content;
		std::string	Raw;
	};

	void Add_User (const std::string &text)
	{
		AJson block = AJson::Make_Object ();
		block.Set ("type", AJson::Make_String ("text"));
		block.Set ("text", AJson::Make_String (text));
		Append_User_Block (block);
	}

	void Add_Results (const std::vector<AssistantToolResult> &results, bool vision)
	{
		MessageStruct message;
		message.User = true;
		message.Content = AJson::Make_Array ();
		for (size_t index = 0; index < results.size (); index ++) {
			const AssistantToolResult &result = results[index];
			AJson content = AJson::Make_Array ();
			AJson text = AJson::Make_Object ();
			text.Set ("type", AJson::Make_String ("text"));
			text.Set ("text", AJson::Make_String (result.Text.empty () ? std::string ("ok") : result.Text));
			content.Add (text);
			if (vision && !result.ImageBase64.empty ()) {
				AJson source = AJson::Make_Object ();
				source.Set ("type", AJson::Make_String ("base64"));
				source.Set ("media_type", AJson::Make_String ("image/jpeg"));
				source.Set ("data", AJson::Make_String (result.ImageBase64));
				AJson image = AJson::Make_Object ();
				image.Set ("type", AJson::Make_String ("image"));
				image.Set ("source", source);
				content.Add (image);
			}
			AJson block = AJson::Make_Object ();
			block.Set ("type", AJson::Make_String ("tool_result"));
			block.Set ("tool_use_id", AJson::Make_String (result.CallId));
			block.Set ("content", content);
			if (result.IsError) {
				block.Set ("is_error", AJson::Make_Bool (true));
			}
			message.Content.Add (block);
		}
		Messages.push_back (message);
	}

	bool Send (HttpClass &http, const std::string &base_url, const AssistantConnection &connection, const std::string &key,
				  ReplyStruct &reply, std::string &error)
	{
		std::string url = base_url;
		url += Ends_With (url, "/v1") ? "/messages" : "/v1/messages";

		for (int attempt = 0; attempt < 2; attempt ++) {
			bool fallbacks = !NoFallbacks && Wants_Fallbacks (connection.Model);

			std::string body = "{\"model\":" + AJson::Quote (connection.Model) + ",\"max_tokens\":16000";
			body += ",\"system\":" + AJson::Quote (AssistantToolsClass::System_Prompt ());
			body += ",\"tools\":" + Tools;
			body += ",\"cache_control\":{\"type\":\"ephemeral\"}";
			if (!connection.Effort.empty ()) {
				body += ",\"output_config\":{\"effort\":" + AJson::Quote (connection.Effort) + "}";
			}
			if (fallbacks) {
				body += ",\"fallbacks\":\"default\"";
			}
			body += ",\"messages\":[";
			for (size_t index = 0; index < Messages.size (); index ++) {
				if (index > 0) {
					body += ",";
				}
				if (Messages[index].User) {
					body += "{\"role\":\"user\",\"content\":" + Messages[index].Content.Dump () + "}";
				} else {
					body += "{\"role\":\"assistant\",\"content\":" + Messages[index].Raw + "}";
				}
			}
			body += "]}";

			std::vector<std::string> extra;
			if (fallbacks) {
				extra.push_back ("anthropic-beta: server-side-fallback-2026-07-01");
			}

			AJson json;
			std::string text;
			if (!Post (http, url, connection, key, extra, body, json, text, error)) {
				if (fallbacks && LastStatus == 400 && error.find ("fallback") != std::string::npos) {
					NoFallbacks = true;
					error.clear ();
					continue;
				}
				return false;
			}

			std::string stop = json.Get_String ("stop_reason");
			const AJson *content = json.Get ("content");
			if (content != NULL && content->Is_Array () && !content->Items.empty ()) {
				MessageStruct message;
				message.User = false;
				message.Raw = content->Raw (text);
				Messages.push_back (message);

				for (size_t index = 0; index < content->Items.size (); index ++) {
					const AJson &block = content->Items[index];
					std::string type = block.Get_String ("type");
					if (type == "text") {
						if (!reply.Text.empty ()) {
							reply.Text += "\n";
						}
						reply.Text += block.Get_String ("text");
					} else if (type == "tool_use") {
						AssistantToolCall call;
						call.Id = block.Get_String ("id");
						call.Name = block.Get_String ("name");
						const AJson *input = block.Get ("input");
						call.Arguments = (input != NULL) ? *input : AJson::Make_Object ();
						call.ArgumentsText = (input != NULL) ? input->Raw (text) : "{}";
						reply.Calls.push_back (call);
					}
				}
			}

			if (stop == "refusal") {
				const AJson *details = json.Get ("stop_details");
				std::string category = (details != NULL) ? details->Get_String ("category") : "";
				reply.Note = "The model declined this request" + (category.empty () ? std::string () : " (" + category + ")") + ".";
			} else if (stop == "max_tokens") {
				reply.Note = "The reply was cut off at the length limit.";
			}
			return true;
		}
		return false;
	}

private:
	void Append_User_Block (const AJson &block)
	{
		if (Messages.empty () || !Messages.back ().User) {
			MessageStruct message;
			message.User = true;
			message.Content = AJson::Make_Array ();
			Messages.push_back (message);
		}
		Messages.back ().Content.Add (block);
	}

	static bool Wants_Fallbacks (const std::string &model)
	{
		static const char *models[] = { "claude-opus-5-5", "claude-opus-5", "claude-fable-5-2", "claude-fable-5-1", "claude-sonnet-5-5" };
		for (int index = 0; index < (int)(sizeof (models) / sizeof (models[0])); index ++) {
			if (model == models[index]) {
				return true;
			}
		}
		return false;
	}

	std::vector<MessageStruct>	Messages;
	std::string						Tools;
	bool								NoFallbacks;
};


class ResponsesProviderClass : public AssistantProviderClass
{
public:
	ResponsesProviderClass (void) { Tools = AssistantToolsClass::Responses_Tools ().Dump (); Pending = AJson::Make_Array (); }

	void Add_User (const std::string &text)
	{
		AJson item = AJson::Make_Object ();
		item.Set ("role", AJson::Make_String ("user"));
		item.Set ("content", AJson::Make_String (text));
		Pending.Add (item);
	}

	void Add_Results (const std::vector<AssistantToolResult> &results, bool vision)
	{
		AJson images = AJson::Make_Array ();
		for (size_t index = 0; index < results.size (); index ++) {
			const AssistantToolResult &result = results[index];
			AJson item = AJson::Make_Object ();
			item.Set ("type", AJson::Make_String ("function_call_output"));
			item.Set ("call_id", AJson::Make_String (result.CallId));
			item.Set ("output", AJson::Make_String ((result.IsError ? "Error: " : "") + result.Text));
			Pending.Add (item);

			if (vision && !result.ImageBase64.empty ()) {
				AJson image = AJson::Make_Object ();
				image.Set ("type", AJson::Make_String ("input_image"));
				image.Set ("image_url", AJson::Make_String ("data:image/jpeg;base64," + result.ImageBase64));
				images.Add (image);
			}
		}
		if (!images.Items.empty ()) {
			AJson text = AJson::Make_Object ();
			text.Set ("type", AJson::Make_String ("input_text"));
			text.Set ("text", AJson::Make_String ("The view rendered by render_view:"));
			AJson content = AJson::Make_Array ();
			content.Add (text);
			for (size_t index = 0; index < images.Items.size (); index ++) {
				content.Add (images.Items[index]);
			}
			AJson item = AJson::Make_Object ();
			item.Set ("role", AJson::Make_String ("user"));
			item.Set ("content", content);
			Pending.Add (item);
		}
	}

	bool Send (HttpClass &http, const std::string &base_url, const AssistantConnection &connection, const std::string &key,
				  ReplyStruct &reply, std::string &error)
	{
		std::string body = "{\"model\":" + AJson::Quote (connection.Model);
		body += ",\"instructions\":" + AJson::Quote (AssistantToolsClass::System_Prompt ());
		body += ",\"tools\":" + Tools;
		body += ",\"store\":true";
		if (!PreviousId.empty ()) {
			body += ",\"previous_response_id\":" + AJson::Quote (PreviousId);
		}
		if (!connection.Effort.empty ()) {
			body += ",\"reasoning\":{\"effort\":" + AJson::Quote (connection.Effort) + "}";
		}
		body += ",\"input\":" + Pending.Dump () + "}";

		AJson json;
		std::string text;
		std::vector<std::string> extra;
		if (!Post (http, base_url + "/responses", connection, key, extra, body, json, text, error)) {
			return false;
		}

		const AJson *failure = json.Get ("error");
		if (failure != NULL && failure->Is_Object ()) {
			error = "the service reported: " + failure->Get_String ("message");
			return false;
		}

		PreviousId = json.Get_String ("id");
		Pending = AJson::Make_Array ();

		const AJson *output = json.Get ("output");
		if (output != NULL && output->Is_Array ()) {
			for (size_t index = 0; index < output->Items.size (); index ++) {
				const AJson &item = output->Items[index];
				std::string type = item.Get_String ("type");
				if (type == "message") {
					const AJson *content = item.Get ("content");
					for (size_t part = 0; content != NULL && part < content->Items.size (); part ++) {
						std::string part_type = content->Items[part].Get_String ("type");
						if (part_type == "output_text" || part_type == "refusal") {
							if (!reply.Text.empty ()) {
								reply.Text += "\n";
							}
							reply.Text += content->Items[part].Get_String (part_type == "refusal" ? "refusal" : "text");
						}
					}
				} else if (type == "function_call") {
					AssistantToolCall call;
					call.Id = item.Get_String ("call_id");
					call.Name = item.Get_String ("name");
					Parse_Arguments (item.Get_String ("arguments"), call);
					reply.Calls.push_back (call);
				}
			}
		}

		if (json.Get_String ("status") == "incomplete") {
			const AJson *details = json.Get ("incomplete_details");
			reply.Note = "The reply is incomplete" + ((details != NULL) ? " (" + details->Get_String ("reason") + ")" : std::string ()) + ".";
		}
		return true;
	}

private:
	std::string		PreviousId;
	AJson				Pending;
	std::string		Tools;
};


class ChatProviderClass : public AssistantProviderClass
{
public:
	ChatProviderClass (void) : NextId (1)
	{
		Tools = AssistantToolsClass::Chat_Tools ().Dump ();
		Messages = AJson::Make_Array ();
		AJson system = AJson::Make_Object ();
		system.Set ("role", AJson::Make_String ("system"));
		system.Set ("content", AJson::Make_String (AssistantToolsClass::System_Prompt ()));
		Messages.Add (system);
	}

	void Add_User (const std::string &text)
	{
		AJson message = AJson::Make_Object ();
		message.Set ("role", AJson::Make_String ("user"));
		message.Set ("content", AJson::Make_String (text));
		Messages.Add (message);
	}

	void Add_Results (const std::vector<AssistantToolResult> &results, bool vision)
	{
		AJson images = AJson::Make_Array ();
		for (size_t index = 0; index < results.size (); index ++) {
			const AssistantToolResult &result = results[index];
			AJson message = AJson::Make_Object ();
			message.Set ("role", AJson::Make_String ("tool"));
			message.Set ("tool_call_id", AJson::Make_String (result.CallId));
			message.Set ("content", AJson::Make_String ((result.IsError ? "Error: " : "") + (result.Text.empty () ? std::string ("ok") : result.Text)));
			Messages.Add (message);

			if (vision && !result.ImageBase64.empty ()) {
				AJson url = AJson::Make_Object ();
				url.Set ("url", AJson::Make_String ("data:image/jpeg;base64," + result.ImageBase64));
				AJson image = AJson::Make_Object ();
				image.Set ("type", AJson::Make_String ("image_url"));
				image.Set ("image_url", url);
				images.Add (image);
			}
		}
		if (!images.Items.empty ()) {
			AJson text = AJson::Make_Object ();
			text.Set ("type", AJson::Make_String ("text"));
			text.Set ("text", AJson::Make_String ("The view rendered by render_view:"));
			AJson content = AJson::Make_Array ();
			content.Add (text);
			for (size_t index = 0; index < images.Items.size (); index ++) {
				content.Add (images.Items[index]);
			}
			AJson message = AJson::Make_Object ();
			message.Set ("role", AJson::Make_String ("user"));
			message.Set ("content", content);
			Messages.Add (message);
		}
	}

	bool Send (HttpClass &http, const std::string &base_url, const AssistantConnection &connection, const std::string &key,
				  ReplyStruct &reply, std::string &error)
	{
		std::string body = "{\"model\":" + AJson::Quote (connection.Model) + ",\"stream\":false";
		body += ",\"tools\":" + Tools;
		if (!connection.Effort.empty ()) {
			body += ",\"reasoning_effort\":" + AJson::Quote (connection.Effort);
		}
		body += ",\"messages\":" + Messages.Dump () + "}";

		AJson json;
		std::string text;
		std::vector<std::string> extra;
		if (!Post (http, base_url + "/chat/completions", connection, key, extra, body, json, text, error)) {
			return false;
		}

		const AJson *choices = json.Get ("choices");
		if (choices == NULL || !choices->Is_Array () || choices->Items.empty ()) {
			const AJson *failure = json.Get ("error");
			error = (failure != NULL) ? "the service reported: " + Http_Error (200, text) : "the reply had no answer in it";
			return false;
		}
		const AJson &choice = choices->Items[0];
		const AJson *message = choice.Get ("message");
		if (message == NULL) {
			error = "the reply had no message in it";
			return false;
		}

		const AJson *content = message->Get ("content");
		if (content != NULL && content->Is_String ()) {
			reply.Text = content->String;
		} else if (content != NULL && content->Is_Array ()) {
			for (size_t index = 0; index < content->Items.size (); index ++) {
				reply.Text += content->Items[index].Get_String ("text");
			}
		}

		AJson calls = AJson::Make_Array ();
		const AJson *tool_calls = message->Get ("tool_calls");
		for (size_t index = 0; tool_calls != NULL && index < tool_calls->Items.size (); index ++) {
			const AJson &tool_call = tool_calls->Items[index];
			const AJson *function = tool_call.Get ("function");
			if (function == NULL) {
				continue;
			}
			AssistantToolCall call;
			call.Id = tool_call.Get_String ("id");
			if (call.Id.empty ()) {
				char id[32];
				::sprintf (id, "call_%d", NextId ++);
				call.Id = id;
			}
			call.Name = function->Get_String ("name");
			const AJson *arguments = function->Get ("arguments");
			std::string arguments_text = "{}";
			if (arguments != NULL && arguments->Is_String ()) {
				arguments_text = arguments->String;
			} else if (arguments != NULL && arguments->Is_Object ()) {
				arguments_text = arguments->Dump ();
			}
			Parse_Arguments (arguments_text, call);
			reply.Calls.push_back (call);

			AJson normal_function = AJson::Make_Object ();
			normal_function.Set ("name", AJson::Make_String (call.Name));
			normal_function.Set ("arguments", AJson::Make_String (arguments_text));
			AJson normal = AJson::Make_Object ();
			normal.Set ("id", AJson::Make_String (call.Id));
			normal.Set ("type", AJson::Make_String ("function"));
			normal.Set ("function", normal_function);
			calls.Add (normal);
		}

		AJson stored = AJson::Make_Object ();
		stored.Set ("role", AJson::Make_String ("assistant"));
		if (reply.Text.empty () && !calls.Items.empty ()) {
			stored.Set ("content", AJson ());
		} else {
			stored.Set ("content", AJson::Make_String (reply.Text));
		}
		if (!calls.Items.empty ()) {
			stored.Set ("tool_calls", calls);
		}

		static const char *keep[] = { "reasoning_content", "reasoning_details" };
		for (int index = 0; index < 2; index ++) {
			const AJson *value = message->Get (keep[index]);
			if (value != NULL && value->Type != AJson::JNULL) {
				stored.Set (keep[index], *value);
			}
		}
		Messages.Add (stored);

		std::string finish = choice.Get_String ("finish_reason");
		if (finish == "length") {
			reply.Note = "The reply was cut off at the length limit.";
		} else if (finish == "content_filter") {
			reply.Note = "The service filtered this reply.";
		}
		return true;
	}

private:
	AJson				Messages;
	std::string		Tools;
	int				NextId;
};


AssistantAgentClass::AssistantAgentClass (void)
	:	Provider (NULL),
		Cancelled (0),
		ClaudeJob (NULL)
{
	return ;
}


AssistantAgentClass::~AssistantAgentClass (void)
{
	delete Provider;
	Provider = NULL;
	return ;
}


void
AssistantAgentClass::Reset (void)
{
	delete Provider;
	Provider = NULL;
	ProviderKey.clear ();
	ClaudeSession.clear ();
	return ;
}


void
AssistantAgentClass::Cancel (void)
{
	::InterlockedExchange (&Cancelled, 1);
	Http.Cancel ();
	HANDLE job = (HANDLE)ClaudeJob;
	if (job != NULL) {
		::TerminateJobObject (job, 1);
	}
	return ;
}


static std::string
Short_Text (const std::string &text, size_t length)
{
	std::string flat = text;
	for (size_t index = 0; index < flat.size (); index ++) {
		if (flat[index] == '\r' || flat[index] == '\n' || flat[index] == '\t') {
			flat[index] = ' ';
		}
	}
	if (flat.size () > length) {
		while (length > 0 && (flat[length] & 0xC0) == 0x80) {
			length --;
		}
		flat = flat.substr (0, length) + "...";
	}
	return flat;
}


bool
AssistantAgentClass::Run_Turn
(
	const AssistantConnection &	connection,
	const std::string &				api_key,
	int									max_steps,
	const std::string &				user_text,
	AssistantHostClass &				host
)
{
	::InterlockedExchange (&Cancelled, 0);
	Http.Reset_Cancel ();
	Http.Set_Reply_Timeout (900000);

	if (connection.Model.empty ()) {
		host.Show ('e', "No model is set for " + connection.Title + ": choose one in Settings.");
		return false;
	}
	if (connection.KeyRequired && api_key.empty ()) {
		host.Show ('e', connection.Title + " needs an API key: add it in Settings (it is kept in the Windows Credential Manager).");
		return false;
	}

	char protocol[16];
	::sprintf (protocol, "%d", connection.Protocol);
	std::string provider_key = connection.Id + "|" + protocol + "|" + connection.BaseUrl + "|" + connection.Model;
	if (Provider == NULL || provider_key != ProviderKey) {
		if (Provider != NULL) {
			host.Show ('n', "The connection changed, so a new conversation starts.");
		}
		ClaudeSession.clear ();
		delete Provider;
		switch (connection.Protocol) {
			case PROTOCOL_ANTHROPIC:			Provider = new AnthropicProviderClass;		break;
			case PROTOCOL_OPENAI_RESPONSES:	Provider = new ResponsesProviderClass;		break;
			default:									Provider = new ChatProviderClass;			break;
		}
		ProviderKey = provider_key;
	}

	if (connection.Protocol == PROTOCOL_CLAUDE_CODE) {
		return Run_Claude_Code (connection, max_steps, user_text, host);
	}

	std::string base_url;
	std::string error;
	if (connection.UseSsh) {
		host.Status ("Opening the SSH tunnel to " + connection.SshLogin + "...");
	}
	if (!Effective_Base_Url (connection, base_url, error, &Cancelled)) {
		host.Show ('e', error);
		return false;
	}

	Provider->Add_User (user_text);

	for (int step = 0; step < max_steps; step ++) {
		host.Status ("Waiting for " + connection.Model + "...");
		ReplyStruct reply;
		if (!Provider->Send (Http, base_url, connection, api_key, reply, error)) {
			host.Show (Cancelled ? 'n' : 'e', Cancelled ? std::string ("Stopped.") : error);
			return false;
		}
		if (!reply.Text.empty ()) {
			host.Show ('a', reply.Text);
		}
		if (!reply.Note.empty ()) {
			host.Show ('n', reply.Note);
		}
		if (reply.Calls.empty ()) {
			return true;
		}

		std::vector<AssistantToolResult> results;
		for (size_t index = 0; index < reply.Calls.size (); index ++) {
			const AssistantToolCall &call = reply.Calls[index];
			AssistantToolResult result;
			result.CallId = call.Id;
			if (Cancelled) {
				result.IsError = true;
				result.Text = "the user stopped the assistant before this ran";
			} else {
				host.Status ("Running " + call.Name + "...");
				host.Run_Tool (call, result);
				std::string line = call.Name + " " + Short_Text (call.ArgumentsText, 160);
				line += result.IsError ? "  ->  failed: " + Short_Text (result.Text, 300) : "  ->  ok";
				host.Show ('t', line);
			}
			results.push_back (result);
		}
		Provider->Add_Results (results, connection.Vision);

		if (Cancelled) {
			host.Show ('n', "Stopped.");
			return false;
		}
	}

	char text[160];
	::sprintf (text, "Paused after %d tool rounds. Send \"continue\" to let it go on.", max_steps);
	host.Show ('n', text);
	return true;
}


bool
AssistantAgentClass::List_Models (const AssistantConnection &connection, const std::string &api_key,
											 std::vector<std::string> &models, std::string &error)
{
	models.clear ();
	if (connection.Protocol == PROTOCOL_CLAUDE_CODE) {
		return Claude_Code_Check (connection, models, error);
	}
	std::string base_url;
	if (!Effective_Base_Url (connection, base_url, error, NULL)) {
		return false;
	}

	std::string url = base_url;
	if (connection.Protocol == PROTOCOL_ANTHROPIC) {
		url += Ends_With (url, "/v1") ? "/models?limit=100" : "/v1/models?limit=100";
	} else {
		url += "/models";
	}

	HttpClass http;
	http.Set_Reply_Timeout (30000);
	std::vector<std::string> headers = Json_Headers (connection, api_key);
	int status = 0;
	std::string text;
	if (!http.Request ("GET", url, headers, "", status, text, error)) {
		return false;
	}
	if (status < 200 || status >= 300) {
		error = Http_Error (status, text);
		return false;
	}

	AJson json;
	std::string parse_error;
	if (!AJson::Parse (text, json, parse_error)) {
		error = "the model list was not JSON";
		return false;
	}
	const AJson *data = json.Get ("data");
	if (data == NULL) {
		data = json.Get ("models");
	}
	for (size_t index = 0; data != NULL && index < data->Items.size (); index ++) {
		std::string id = data->Items[index].Get_String ("id");
		if (id.empty ()) {
			id = data->Items[index].Get_String ("name");
		}
		if (!id.empty ()) {
			models.push_back (id);
		}
	}
	return true;
}
