// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "AssistantAgent.h"
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>

using namespace AssistantNet;


struct BridgeCopyStruct
{
	HANDLE	From;
	HANDLE	To;
	bool		FromPipe;
};

static bool
Overlapped_Io (HANDLE handle, bool write, void *buffer, DWORD size, DWORD &done)
{
	OVERLAPPED overlapped;
	::memset (&overlapped, 0, sizeof (overlapped));
	overlapped.hEvent = ::CreateEvent (NULL, TRUE, FALSE, NULL);
	BOOL ok = write	? ::WriteFile (handle, buffer, size, NULL, &overlapped)
							: ::ReadFile (handle, buffer, size, NULL, &overlapped);
	if (!ok && ::GetLastError () != ERROR_IO_PENDING) {
		::CloseHandle (overlapped.hEvent);
		return false;
	}
	ok = ::GetOverlappedResult (handle, &overlapped, &done, TRUE);
	::CloseHandle (overlapped.hEvent);
	return ok != FALSE;
}

static DWORD WINAPI
Bridge_Copy_Proc (LPVOID param)
{
	BridgeCopyStruct *copy = (BridgeCopyStruct *)param;
	char buffer[16384];
	for (;;) {
		DWORD got = 0;
		BOOL ok = copy->FromPipe	? Overlapped_Io (copy->From, false, buffer, sizeof (buffer), got)
											: ::ReadFile (copy->From, buffer, sizeof (buffer), &got, NULL);
		if (!ok || got == 0) {
			return 0;
		}
		DWORD offset = 0;
		while (offset < got) {
			DWORD put = 0;
			ok = copy->FromPipe	? ::WriteFile (copy->To, buffer + offset, got - offset, &put, NULL)
										: Overlapped_Io (copy->To, true, buffer + offset, got - offset, put);
			if (!ok || put == 0) {
				return 0;
			}
			offset += put;
		}
	}
}

bool
Assistant_Bridge_Main (void)
{
	const char *command_line = ::GetCommandLineA ();
	const char *flag = ::strstr (command_line, "-assistant-bridge ");
	if (flag == NULL) {
		return false;
	}
	std::string name = flag + ::strlen ("-assistant-bridge ");
	while (!name.empty () && (name[0] == ' ' || name[0] == '"')) {
		name.erase (0, 1);
	}
	size_t end = name.find_first_of (" \"");
	if (end != std::string::npos) {
		name.erase (end);
	}

	HANDLE pipe = INVALID_HANDLE_VALUE;
	for (int attempt = 0; attempt < 200 && pipe == INVALID_HANDLE_VALUE; attempt ++) {
		pipe = ::CreateFileA (name.c_str (), GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
		if (pipe == INVALID_HANDLE_VALUE) {
			if (::GetLastError () == ERROR_PIPE_BUSY) {
				::WaitNamedPipeA (name.c_str (), 1000);
			} else {
				::Sleep (50);
			}
		}
	}
	if (pipe == INVALID_HANDLE_VALUE) {
		::ExitProcess (2);
	}

	BridgeCopyStruct in = { ::GetStdHandle (STD_INPUT_HANDLE), pipe, false };
	BridgeCopyStruct out = { pipe, ::GetStdHandle (STD_OUTPUT_HANDLE), true };
	HANDLE threads[2];
	threads[0] = ::CreateThread (NULL, 0, Bridge_Copy_Proc, &in, 0, NULL);
	threads[1] = ::CreateThread (NULL, 0, Bridge_Copy_Proc, &out, 0, NULL);
	::WaitForMultipleObjects (2, threads, FALSE, INFINITE);
	::ExitProcess (0);
	return true;
}


struct McpServerStruct
{
	HANDLE						Pipe;
	AssistantHostClass *		Host;
	bool							Vision;
	volatile long				Calls;
	volatile long				Round;
	int							MaxRounds;
	DWORD							Started;
};

static std::string
Progress_Text (const McpServerStruct &server, const std::string &what)
{
	DWORD seconds = (::GetTickCount () - server.Started) / 1000;
	char text[96];
	::sprintf (text, " (round %ld of %d, %lu min %02lu s)", (server.Round > 0) ? (long)server.Round : 1L, server.MaxRounds,
		seconds / 60, seconds % 60);
	return what + text;
}

static bool
Pipe_Write_Line (HANDLE pipe, const std::string &line)
{
	std::string data = line + "\n";
	DWORD offset = 0;
	while (offset < data.size ()) {
		DWORD put = 0;
		if (!::WriteFile (pipe, data.data () + offset, (DWORD)data.size () - offset, &put, NULL) || put == 0) {
			return false;
		}
		offset += put;
	}
	return true;
}

static std::string
Short_Line (const std::string &text, size_t length)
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

static AJson
Mcp_Answer (McpServerStruct *server, const AJson &request)
{
	std::string method = request.Get_String ("method");
	const AJson *params = request.Get ("params");
	AJson result = AJson::Make_Object ();

	if (method == "initialize") {
		std::string version = (params != NULL) ? params->Get_String ("protocolVersion") : std::string ();
		result.Set ("protocolVersion", AJson::Make_String (version.empty () ? "2025-06-18" : version));
		AJson capabilities = AJson::Make_Object ();
		capabilities.Set ("tools", AJson::Make_Object ());
		result.Set ("capabilities", capabilities);
		AJson info = AJson::Make_Object ();
		info.Set ("name", AJson::Make_String ("renegade-leveledit-tab"));
		info.Set ("version", AJson::Make_String ("1"));
		result.Set ("serverInfo", info);

	} else if (method == "tools/list") {
		AJson tools = AssistantToolsClass::Anthropic_Tools ();
		AJson list = AJson::Make_Array ();
		for (size_t index = 0; index < tools.Items.size (); index ++) {
			const AJson &tool = tools.Items[index];
			AJson entry = AJson::Make_Object ();
			entry.Set ("name", AJson::Make_String (tool.Get_String ("name")));
			entry.Set ("description", AJson::Make_String (tool.Get_String ("description")));
			const AJson *schema = tool.Get ("input_schema");
			entry.Set ("inputSchema", (schema != NULL) ? *schema : AJson::Make_Object ());
			list.Add (entry);
		}
		result.Set ("tools", list);

	} else if (method == "tools/call") {
		AssistantToolCall call;
		call.Name = (params != NULL) ? params->Get_String ("name") : std::string ();
		const AJson *arguments = (params != NULL) ? params->Get ("arguments") : NULL;
		call.Arguments = (arguments != NULL && arguments->Is_Object ()) ? *arguments : AJson::Make_Object ();
		call.ArgumentsText = call.Arguments.Dump ();
		char id[32];
		::sprintf (id, "mcp%ld", ::InterlockedIncrement (&server->Calls));
		call.Id = id;
		AssistantToolsClass::Unwrap (call);

		AssistantToolResult tool_result;
		server->Host->Status (Progress_Text (*server, "Running " + call.Name + "..."));
		server->Host->Run_Tool (call, tool_result);
		std::string line = call.Name + " " + Short_Line (call.ArgumentsText, 160);
		line += tool_result.IsError ? "  ->  failed: " + Short_Line (tool_result.Text, 300) : "  ->  ok";
		if (call.Name != "ask_user" || tool_result.IsError) {
			server->Host->Show ('t', line);
		}
		server->Host->Record_Result (tool_result.Text);
		server->Host->Status (Progress_Text (*server, "Claude is thinking..."));

		AJson content = AJson::Make_Array ();
		AJson text = AJson::Make_Object ();
		text.Set ("type", AJson::Make_String ("text"));
		text.Set ("text", AJson::Make_String (tool_result.Text.empty () ? std::string ("ok") : tool_result.Text));
		content.Add (text);
		if (server->Vision && !tool_result.ImageBase64.empty ()) {
			AJson image = AJson::Make_Object ();
			image.Set ("type", AJson::Make_String ("image"));
			image.Set ("data", AJson::Make_String (tool_result.ImageBase64));
			image.Set ("mimeType", AJson::Make_String (Assistant_Picture_Type (tool_result.ImageBase64)));
			content.Add (image);
		}
		result.Set ("content", content);
		result.Set ("isError", AJson::Make_Bool (tool_result.IsError));

	} else if (method == "ping") {

	} else {
		AJson error = AJson::Make_Object ();
		error.Set ("code", AJson::Make_Number (-32601));
		error.Set ("message", AJson::Make_String ("unknown method " + method));
		AJson reply = AJson::Make_Object ();
		reply.Set ("jsonrpc", AJson::Make_String ("2.0"));
		reply.Set ("id", *request.Get ("id"));
		reply.Set ("error", error);
		return reply;
	}

	AJson reply = AJson::Make_Object ();
	reply.Set ("jsonrpc", AJson::Make_String ("2.0"));
	reply.Set ("id", *request.Get ("id"));
	reply.Set ("result", result);
	return reply;
}

static DWORD WINAPI
Mcp_Server_Proc (LPVOID param)
{
	McpServerStruct *server = (McpServerStruct *)param;
	if (!::ConnectNamedPipe (server->Pipe, NULL) && ::GetLastError () != ERROR_PIPE_CONNECTED) {
		return 0;
	}

	std::string pending;
	char buffer[16384];
	for (;;) {
		DWORD got = 0;
		if (!::ReadFile (server->Pipe, buffer, sizeof (buffer), &got, NULL) || got == 0) {
			return 0;
		}
		pending.append (buffer, got);
		size_t end;
		while ((end = pending.find ('\n')) != std::string::npos) {
			std::string line = pending.substr (0, end);
			pending.erase (0, end + 1);
			AJson request;
			std::string error;
			if (line.find_first_not_of (" \r\t") == std::string::npos || !AJson::Parse (line, request, error)) {
				continue;
			}
			if (!request.Has ("id") || !request.Has ("method")) {
				continue;
			}
			if (!Pipe_Write_Line (server->Pipe, Mcp_Answer (server, request).Dump ())) {
				return 0;
			}
		}
	}
}


static std::wstring
Quote_Argument (const std::wstring &argument)
{
	if (!argument.empty () && argument.find_first_of (L" \t\"") == std::wstring::npos) {
		return argument;
	}
	std::wstring quoted = L"\"";
	int slashes = 0;
	for (size_t index = 0; index < argument.size (); index ++) {
		wchar_t c = argument[index];
		if (c == L'\\') {
			slashes ++;
			continue;
		}
		if (c == L'"') {
			quoted.append (slashes * 2 + 1, L'\\');
		} else {
			quoted.append (slashes, L'\\');
		}
		slashes = 0;
		quoted += c;
	}
	quoted.append (slashes * 2, L'\\');
	quoted += L"\"";
	return quoted;
}

static bool
File_Exists (const std::wstring &path)
{
	DWORD attributes = ::GetFileAttributesW (path.c_str ());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static std::wstring
Search_Path (const wchar_t *exe_name)
{
	DWORD size = ::GetEnvironmentVariableW (L"PATH", NULL, 0);
	std::vector<wchar_t> buffer (size + 1, 0);
	if (size > 0) {
		::GetEnvironmentVariableW (L"PATH", &buffer[0], size);
	}
	std::wstring list = &buffer[0];
	for (size_t start = 0; start < list.size (); ) {
		size_t end = list.find (L';', start);
		end = (end == std::wstring::npos) ? list.size () : end;
		std::wstring folder;
		for (size_t index = start; index < end; index ++) {
			if (list[index] != L'"') {
				folder += list[index];
			}
		}
		start = end + 1;
		bool drive = folder.size () >= 3 && folder[1] == L':' && (folder[2] == L'\\' || folder[2] == L'/');
		if ((drive || folder.compare (0, 2, L"\\\\") == 0) && File_Exists (folder + L"\\" + exe_name)) {
			return folder + L"\\" + exe_name;
		}
	}
	return std::wstring ();
}

static std::wstring
Find_Claude (const AssistantConnection &connection)
{
	if (!connection.BaseUrl.empty ()) {
		return Utf8_To_Wide (connection.BaseUrl);
	}
	std::wstring found = Search_Path (L"claude.exe");
	if (!found.empty ()) {
		return found;
	}
	wchar_t profile[MAX_PATH] = { 0 };
	if (::GetEnvironmentVariableW (L"USERPROFILE", profile, MAX_PATH) > 0) {
		std::wstring path = std::wstring (profile) + L"\\.local\\bin\\claude.exe";
		if (File_Exists (path)) {
			return path;
		}
	}
	return L"";
}

static bool
Write_File (const std::string &path, const std::string &data)
{
	FILE *file = ::fopen (path.c_str (), "wb");
	if (file == NULL) {
		return false;
	}
	::fwrite (data.data (), 1, data.size (), file);
	::fclose (file);
	return true;
}

static std::wstring
Child_Environment (void)
{
	static const wchar_t *skip[] = { L"CLAUDE", L"ANTHROPIC_", L"MCP_" };
	std::wstring block;
	wchar_t *strings = ::GetEnvironmentStringsW ();
	for (const wchar_t *entry = strings; entry != NULL && *entry != 0; entry += ::wcslen (entry) + 1) {
		bool keep = true;
		for (int index = 0; index < sizeof (skip) / sizeof (skip[0]); index ++) {
			if (::_wcsnicmp (entry, skip[index], ::wcslen (skip[index])) == 0) {
				keep = false;
			}
		}
		if (keep) {
			block += entry;
			block += L'\0';
		}
	}
	::FreeEnvironmentStringsW (strings);
	block += L"MCP_TOOL_TIMEOUT=86400000";
	block += L'\0';
	block += L"CLAUDE_CODE_MCP_TOOL_IDLE_TIMEOUT=0";
	block += L'\0';
	block += L"MCP_TIMEOUT=60000";
	block += L'\0';
	block += L'\0';
	return block;
}

struct StdinStruct
{
	HANDLE			Pipe;
	std::string		Data;
};

static DWORD WINAPI
Stdin_Proc (LPVOID param)
{
	StdinStruct *input = (StdinStruct *)param;
	size_t offset = 0;
	while (offset < input->Data.size ()) {
		DWORD put = 0;
		if (!::WriteFile (input->Pipe, input->Data.data () + offset, (DWORD)(input->Data.size () - offset), &put, NULL) || put == 0) {
			break;
		}
		offset += put;
	}
	::CloseHandle (input->Pipe);
	return 0;
}

static std::string
Stream_Json_Message (const std::string &user_text, const std::vector<AssistantPart> &parts)
{
	std::string line = "{\"type\":\"user\",\"message\":{\"role\":\"user\",\"content\":[";
	for (size_t index = 0; index < parts.size (); index ++) {
		line += parts[index].IsPdf ? "{\"type\":\"document\"" : "{\"type\":\"image\"";
		line += ",\"source\":{\"type\":\"base64\",\"media_type\":" + AJson::Quote (parts[index].MediaType);
		line += ",\"data\":\"" + parts[index].Base64 + "\"}},";
	}
	line += "{\"type\":\"text\",\"text\":" + AJson::Quote (user_text) + "}]}}\n";
	return line;
}

class RunFilesClass
{
public:
	RunFilesClass (const std::string &first, const std::string &second) : First (first), Second (second) {}
	~RunFilesClass (void)
	{
		::DeleteFileA (First.c_str ());
		::DeleteFileA (Second.c_str ());
	}

private:
	std::string		First;
	std::string		Second;
};


std::string
AssistantAgentClass::Claude_Work_Folder (void)
{
	std::string folder = Settings_Folder () + "\\claude-code";
	::CreateDirectoryA (folder.c_str (), NULL);
	folder += "\\work";
	::CreateDirectoryA (folder.c_str (), NULL);
	return folder;
}

bool
AssistantAgentClass::Run_Claude_Code
(
	const AssistantConnection &	connection,
	int									max_steps,
	const std::string &				user_text,
	const std::vector<AssistantPart> &	parts,
	AssistantHostClass &				host
)
{
	bool pieces = true;
	std::string text = user_text;
	for (int attempt = 0; attempt < 3; attempt ++) {
		std::string problem;
		bool ok = Run_Claude_Once (connection, max_steps, text, parts, host, pieces, problem);
		if (problem.empty () || Cancelled != 0) {
			return ok;
		}
		if (pieces && problem.find ("include-partial-messages") != std::string::npos) {
			pieces = false;
			continue;
		}
		bool lost = problem.find ("No conversation found") != std::string::npos;
		bool full = problem.find ("rompt is too long") != std::string::npos || problem.find ("context window") != std::string::npos;
		std::string digest = (!ClaudeSession.empty () && (lost || full)) ? host.Digest (30000) : std::string ();
		if (digest.empty ()) {
			host.Show ('e', problem);
			return false;
		}
		host.Show ('n', lost ? "Claude Code no longer has this conversation, so it goes on from a short summary of it." :
			"The conversation no longer fitted in the model's memory, so it goes on from a short summary of the earlier part. The chat above is still complete.");
		ClaudeSession.clear ();
		text = "[The earlier part of this conversation is no longer available. This is a short record of it, oldest first. It may already include "
			"work on the message below.]\n" + digest + "\n[End of the record]\n\nThe user's message:\n" + user_text;
	}
	return false;
}


bool
AssistantAgentClass::Run_Claude_Once
(
	const AssistantConnection &	connection,
	int									max_steps,
	const std::string &				user_text,
	const std::vector<AssistantPart> &	parts,
	AssistantHostClass &				host,
	bool									pieces,
	std::string &						problem
)
{
	std::wstring claude = Find_Claude (connection);
	if (claude.empty () || !File_Exists (claude)) {
		host.Show ('e', "Claude Code was not found. Install it from claude.com/claude-code and sign in once by running "
			"\"claude\" in a terminal, or put the full path of claude.exe in Settings, in the Base URL box.");
		return false;
	}

	std::string folder = Settings_Folder () + "\\claude-code";
	std::string work = Claude_Work_Folder ();
	char pipe_name[96];
	static volatile long run_count = 0;
	long run_number = ::InterlockedIncrement (&run_count);
	::sprintf (pipe_name, "\\\\.\\pipe\\renegade-assistant-%lu-%lu-%ld", ::GetCurrentProcessId (), ::GetTickCount (), run_number);
	char exe[MAX_PATH] = { 0 };
	::GetModuleFileNameA (NULL, exe, MAX_PATH);

	std::string prompt = AssistantToolsClass::System_Prompt () +
		"\n\nYou run as Claude Code inside the editor's Assistant tab. The editor tools are the mcp__leveledit__* "
		"tools. Besides them you can only read and write files in your work folder (" + Ansi_To_Utf8 (work) +
		"); you have no shell.";
	char own[48];
	::sprintf (own, "-%lu-%ld", ::GetCurrentProcessId (), run_number);
	std::string prompt_file = folder + "\\system-prompt" + own + ".txt";
	std::string mcp_file = folder + "\\mcp" + own + ".json";
	RunFilesClass run_files (prompt_file, mcp_file);

	AJson args = AJson::Make_Array ();
	args.Add (AJson::Make_String ("-assistant-bridge"));
	args.Add (AJson::Make_String (pipe_name));
	AJson server = AJson::Make_Object ();
	server.Set ("type", AJson::Make_String ("stdio"));
	server.Set ("command", AJson::Make_String (Ansi_To_Utf8 (exe)));
	server.Set ("args", args);
	AJson servers = AJson::Make_Object ();
	servers.Set ("leveledit", server);
	AJson config = AJson::Make_Object ();
	config.Set ("mcpServers", servers);
	if (!Write_File (prompt_file, prompt) || !Write_File (mcp_file, config.Dump ())) {
		host.Show ('e', "Could not write Claude Code's settings in " + Ansi_To_Utf8 (folder) + ".");
		return false;
	}

	McpServerStruct mcp;
	mcp.Pipe = ::CreateNamedPipeA (pipe_name, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1,
		65536, 65536, 0, NULL);
	mcp.Host = &host;
	mcp.Vision = connection.Vision;
	mcp.Calls = 0;
	mcp.Round = 0;
	mcp.MaxRounds = max_steps;
	mcp.Started = ::GetTickCount ();
	if (mcp.Pipe == INVALID_HANDLE_VALUE) {
		host.Show ('e', "Could not create the pipe for Claude Code.");
		return false;
	}
	host.Allow_Questions (true);
	HANDLE server_thread = ::CreateThread (NULL, 0, Mcp_Server_Proc, &mcp, 0, NULL);

	std::wstring command = Quote_Argument (claude);
	command += L" -p --output-format stream-json --verbose";
	if (pieces) {
		command += L" --include-partial-messages";
	}
	if (!parts.empty ()) {
		command += L" --input-format stream-json";
	}
	command += L" --tools Read,Write,Edit,Glob,Grep --permission-mode acceptEdits";
	command += L" --allowedTools mcp__leveledit --strict-mcp-config --mcp-config " + Quote_Argument (Utf8_To_Wide (Ansi_To_Utf8 (mcp_file)));
	command += L" --setting-sources project --disable-slash-commands";
	command += L" --append-system-prompt-file " + Quote_Argument (Utf8_To_Wide (Ansi_To_Utf8 (prompt_file)));
	if (!connection.Model.empty ()) {
		command += L" --model " + Quote_Argument (Utf8_To_Wide (connection.Model));
	}
	if (!connection.Effort.empty ()) {
		command += L" --effort " + Quote_Argument (Utf8_To_Wide (connection.Effort));
	}
	if (!ClaudeSession.empty ()) {
		command += L" --resume " + Quote_Argument (Utf8_To_Wide (ClaudeSession));
	}

	SECURITY_ATTRIBUTES inherit = { sizeof (SECURITY_ATTRIBUTES), NULL, TRUE };
	HANDLE stdin_read = NULL, stdin_write = NULL, stdout_read = NULL, stdout_write = NULL;
	::CreatePipe (&stdin_read, &stdin_write, &inherit, 0);
	::CreatePipe (&stdout_read, &stdout_write, &inherit, 0);
	::SetHandleInformation (stdin_write, HANDLE_FLAG_INHERIT, 0);
	::SetHandleInformation (stdout_read, HANDLE_FLAG_INHERIT, 0);

	HANDLE job = ::CreateJobObject (NULL, NULL);
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
	::memset (&limits, 0, sizeof (limits));
	limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
	::SetInformationJobObject (job, JobObjectExtendedLimitInformation, &limits, sizeof (limits));

	STARTUPINFOW startup;
	::memset (&startup, 0, sizeof (startup));
	startup.cb = sizeof (startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdInput = stdin_read;
	startup.hStdOutput = stdout_write;
	startup.hStdError = stdout_write;
	PROCESS_INFORMATION process;
	::memset (&process, 0, sizeof (process));
	std::wstring environment = Child_Environment ();
	std::wstring work_wide = Utf8_To_Wide (Ansi_To_Utf8 (work));
	std::vector<wchar_t> command_buffer (command.begin (), command.end ());
	command_buffer.push_back (0);
	BOOL started = ::CreateProcessW (NULL, &command_buffer[0], NULL, NULL, TRUE,
		CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED, (LPVOID)environment.c_str (),
		work_wide.c_str (), &startup, &process);
	::CloseHandle (stdin_read);
	::CloseHandle (stdout_write);

	bool ok = false;
	StdinStruct input;
	HANDLE stdin_thread = NULL;
	if (!started) {
		char text[64];
		::sprintf (text, " (Windows error %lu)", ::GetLastError ());
		host.Show ('e', "Could not start Claude Code" + std::string (text) + ".");
		::CloseHandle (stdin_write);
	} else {
		::AssignProcessToJobObject (job, process.hProcess);
		::InterlockedExchangePointer ((PVOID *)&ClaudeJob, job);
		::ResumeThread (process.hThread);
		if (Cancelled) {
			::TerminateJobObject (job, 1);
		}

		input.Pipe = stdin_write;
		input.Data = parts.empty () ? user_text : Stream_Json_Message (user_text, parts);
		stdin_thread = ::CreateThread (NULL, 0, Stdin_Proc, &input, 0, NULL);
		if (stdin_thread == NULL) {
			Stdin_Proc (&input);
		}

		host.Status (Progress_Text (mcp, "Claude is thinking..."));
		std::string pending;
		std::string tail;
		std::vector<std::string> tool_messages;
		std::string partial;
		size_t shown = 0;
		DWORD last_shown = 0;
		bool got_result = false;
		bool paused = false;
		char buffer[16384];
		for (;;) {
			DWORD got = 0;
			if (!::ReadFile (stdout_read, buffer, sizeof (buffer), &got, NULL) || got == 0) {
				break;
			}
			pending.append (buffer, got);
			size_t end;
			while ((end = pending.find ('\n')) != std::string::npos) {
				std::string line = pending.substr (0, end);
				pending.erase (0, end + 1);
				AJson event;
				std::string error;
				if (!AJson::Parse (line, event, error)) {
					if (line.find_first_not_of (" \r\t") != std::string::npos) {
						tail = Short_Line (line, 400);
					}
					continue;
				}
				std::string type = event.Get_String ("type");
				std::string session = event.Get_String ("session_id");
				if (!session.empty () && (type != "result" || !event.Get_Bool ("is_error"))) {
					ClaudeSession = session;
				}
				bool own = !event.Has ("parent_tool_use_id") || event.Get_String ("parent_tool_use_id").empty ();

				if (type == "stream_event" && own) {
					const AJson *inner = event.Get ("event");
					const AJson *delta = (inner != NULL) ? inner->Get ("delta") : NULL;
					if (inner != NULL && inner->Get_String ("type") == "message_start" && !partial.empty ()) {
						host.Drop_Partial ();
						partial.clear ();
						shown = 0;
					}
					if (delta != NULL && delta->Get_String ("type") == "text_delta") {
						partial += delta->Get_String ("text");
						DWORD now = ::GetTickCount ();
						if (now - last_shown >= 60) {
							host.Show_Partial (partial.substr (shown));
							shown = partial.size ();
							last_shown = now;
						}
					}
					continue;
				}
				if (type == "system" && event.Get_String ("subtype") == "api_retry") {
					char text[128];
					::sprintf (text, "The service is busy (%d). Claude Code tries again in %d s (%d of %d)...", (int)event.Get_Number ("error_status"),
						(int)((event.Get_Number ("retry_delay_ms") + 999) / 1000), (int)event.Get_Number ("attempt"), (int)event.Get_Number ("max_retries"));
					host.Status (text);
					continue;
				}

				if (type == "system" && event.Get_String ("subtype") == "init") {
					const AJson *list = event.Get ("mcp_servers");
					for (size_t index = 0; list != NULL && index < list->Items.size (); index ++) {
						if (list->Items[index].Get_String ("name") == "leveledit" &&
							 list->Items[index].Get_String ("status") != "connected") {
							host.Show ('e', "Claude Code could not reach the editor's tools (" +
								list->Items[index].Get_String ("status") + ").");
						}
					}
				} else if (type == "assistant") {
					const AJson *message = event.Get ("message");
					const AJson *content = (message != NULL) ? message->Get ("content") : NULL;
					for (size_t index = 0; content != NULL && index < content->Items.size (); index ++) {
						const AJson &block = content->Items[index];
						std::string kind = block.Get_String ("type");
						if (kind == "text" && !block.Get_String ("text").empty ()) {
							host.Show ('a', block.Get_String ("text"));
							partial.clear ();
							shown = 0;
							host.Save_Point ();
						} else if (kind == "tool_use") {
							std::string name = block.Get_String ("name");
							if (name.compare (0, 15, "mcp__leveledit_") != 0) {
								const AJson *input = block.Get ("input");
								std::string path = (input != NULL) ? input->Get_String ("file_path") : std::string ();
								host.Show ('t', name + (path.empty () ? std::string () : " " + path));
							}
							host.Save_Point ();
							std::string id = message->Get_String ("id");
							bool known = false;
							for (size_t seen = 0; seen < tool_messages.size (); seen ++) {
								known = known || tool_messages[seen] == id;
							}
							if (!known) {
								tool_messages.push_back (id);
								::InterlockedExchange (&mcp.Round, (long)tool_messages.size ());
								if ((int)tool_messages.size () > max_steps && !paused) {
									paused = true;
									::TerminateJobObject (job, 1);
								}
							}
						}
					}
				} else if (type == "result") {
					got_result = true;
					if (event.Get_Bool ("is_error")) {
						std::string text = event.Get_String ("result");
						const AJson *errors = event.Get ("errors");
						if (text.empty () && errors != NULL && !errors->Items.empty ()) {
							text = errors->Items[0].String;
						}
						if (text.empty ()) {
							text = event.Get_String ("subtype");
						}
						problem = "Claude Code: " + text;
					} else {
						ok = true;
					}
				}
			}
		}
		::WaitForSingleObject (process.hProcess, 10000);

		if (!partial.empty ()) {
			host.Show ('a', partial);
		}
		if (Cancelled) {
			host.Show ('n', "Stopped.");
			ok = false;
		} else if (paused) {
			char text[160];
			::sprintf (text, "Paused after %d tool rounds. Send \"continue\" to let it go on.", max_steps);
			host.Show ('n', text);
			ok = true;
		} else if (!got_result) {
			problem = "Claude Code stopped without an answer" + (tail.empty () ? std::string (".") : ": " + tail);
		}
		::CloseHandle (process.hThread);
		::CloseHandle (process.hProcess);
	}

	host.Allow_Questions (false);
	::InterlockedExchangePointer ((PVOID *)&ClaudeJob, NULL);
	::TerminateJobObject (job, 0);
	::CloseHandle (job);
	::CloseHandle (stdout_read);
	if (stdin_thread != NULL) {
		::WaitForSingleObject (stdin_thread, INFINITE);
		::CloseHandle (stdin_thread);
	}
	HANDLE poke = ::CreateFileA (pipe_name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	if (poke != INVALID_HANDLE_VALUE) {
		::CloseHandle (poke);
	}
	if (::WaitForSingleObject (server_thread, 5000) == WAIT_TIMEOUT) {
		::CancelSynchronousIo (server_thread);
		::WaitForSingleObject (server_thread, 2000);
	}
	::CloseHandle (server_thread);
	::CloseHandle (mcp.Pipe);
	host.Allow_Questions (true);
	return ok;
}


struct QuickRunStruct
{
	std::wstring	Command;
	std::string		Input;
	DWORD				Timeout;
	std::string		Output;
	bool				Finished;
};

static DWORD WINAPI
Quick_Run_Proc (LPVOID param)
{
	QuickRunStruct *run = (QuickRunStruct *)param;
	run->Finished = false;

	wchar_t folder[MAX_PATH] = { 0 };
	wchar_t in_name[MAX_PATH] = { 0 };
	wchar_t out_name[MAX_PATH] = { 0 };
	::GetTempPathW (MAX_PATH, folder);
	if (::GetTempFileNameW (folder, L"rai", 0, in_name) == 0) {
		return 0;
	}
	if (::GetTempFileNameW (folder, L"rao", 0, out_name) == 0) {
		::DeleteFileW (in_name);
		return 0;
	}
	SECURITY_ATTRIBUTES inherit = { sizeof (SECURITY_ATTRIBUTES), NULL, TRUE };
	const DWORD access = GENERIC_READ | GENERIC_WRITE;
	const DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE;
	HANDLE in = ::CreateFileW (in_name, access, share, &inherit, OPEN_EXISTING, 0, NULL);
	HANDLE out = ::CreateFileW (out_name, access, share, &inherit, OPEN_EXISTING, 0, NULL);
	HANDLE null_out = ::CreateFileW (L"NUL", GENERIC_WRITE, share, &inherit, OPEN_EXISTING, 0, NULL);
	if (in != INVALID_HANDLE_VALUE && out != INVALID_HANDLE_VALUE) {
		DWORD put = 0;
		::WriteFile (in, run->Input.data (), (DWORD)run->Input.size (), &put, NULL);
		::SetFilePointer (in, 0, NULL, FILE_BEGIN);

		STARTUPINFOW startup;
		::memset (&startup, 0, sizeof (startup));
		startup.cb = sizeof (startup);
		startup.dwFlags = STARTF_USESTDHANDLES;
		startup.hStdInput = in;
		startup.hStdOutput = out;
		startup.hStdError = null_out;
		PROCESS_INFORMATION process;
		::memset (&process, 0, sizeof (process));
		std::wstring environment = Child_Environment ();
		std::wstring work = Utf8_To_Wide (Ansi_To_Utf8 (AssistantAgentClass::Claude_Work_Folder ()));
		std::vector<wchar_t> command (run->Command.begin (), run->Command.end ());
		command.push_back (0);
		if (::CreateProcessW (NULL, &command[0], NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
				(LPVOID)environment.c_str (), work.c_str (), &startup, &process)) {
			if (::WaitForSingleObject (process.hProcess, run->Timeout) == WAIT_OBJECT_0) {
				run->Finished = true;
			} else {
				::TerminateProcess (process.hProcess, 1);
				::WaitForSingleObject (process.hProcess, 2000);
			}
			::CloseHandle (process.hThread);
			::CloseHandle (process.hProcess);
			::SetFilePointer (out, 0, NULL, FILE_BEGIN);
			char buffer[16384];
			DWORD got = 0;
			while (::ReadFile (out, buffer, sizeof (buffer), &got, NULL) && got > 0) {
				run->Output.append (buffer, got);
			}
		}
	}
	if (in != INVALID_HANDLE_VALUE) {
		::CloseHandle (in);
	}
	if (out != INVALID_HANDLE_VALUE) {
		::CloseHandle (out);
	}
	if (null_out != INVALID_HANDLE_VALUE) {
		::CloseHandle (null_out);
	}
	::DeleteFileW (in_name);
	::DeleteFileW (out_name);
	return 0;
}

static bool
Split_Model (const std::string &model, std::string &family, int &major_number, int &minor_number)
{
	char name[64] = { 0 };
	char rest = 0;
	major_number = minor_number = 0;
	int read = ::sscanf (model.c_str (), "claude-%63[a-z]-%d-%d%c", name, &major_number, &minor_number, &rest);
	family = name;
	return (read == 2 || read == 3) && major_number > 0 && major_number < 100 && minor_number >= 0 && minor_number < 100;
}

static std::string
Model_Name (const std::string &family, int major_number, int minor_number)
{
	char text[128];
	::sprintf (text, "claude-%s-%d-%d", family.c_str (), major_number, minor_number);
	return text;
}

static void
Try_Models (const std::wstring &claude, const std::vector<std::string> &names, std::vector<bool> &works)
{
	std::vector<QuickRunStruct> runs (names.size ());
	std::vector<HANDLE> threads (names.size (), (HANDLE)NULL);
	works.assign (names.size (), false);
	for (size_t index = 0; index < names.size (); index ++) {
		runs[index].Command = Quote_Argument (claude) + L" -p --output-format json --tools \"\" --strict-mcp-config --setting-sources project "
			L"--no-session-persistence --effort low --system-prompt \"Reply with OK.\" --model " + Utf8_To_Wide (names[index]);
		runs[index].Input = "Reply with OK";
		runs[index].Timeout = 20000;
		runs[index].Finished = false;
		threads[index] = ::CreateThread (NULL, 0, Quick_Run_Proc, &runs[index], 0, NULL);
	}
	for (size_t index = 0; index < names.size (); index ++) {
		if (threads[index] == NULL) {
			continue;
		}
		::WaitForSingleObject (threads[index], INFINITE);
		::CloseHandle (threads[index]);
		AJson answer;
		std::string ignore;
		size_t start = runs[index].Output.find ('{');
		if (runs[index].Finished && start != std::string::npos && AJson::Parse (runs[index].Output.substr (start), answer, ignore)) {
			const AJson *used = answer.Get ("modelUsage");
			works[index] = !answer.Get_Bool ("is_error", true) && used != NULL && used->Has (names[index].c_str ());
		}
	}
	return ;
}

bool
AssistantAgentClass::Claude_Code_Check (const AssistantConnection &connection, std::vector<std::string> &models,
													 std::string &error)
{
	std::wstring claude = Find_Claude (connection);
	if (claude.empty () || !File_Exists (claude)) {
		error = "Claude Code (claude.exe) was not found";
		return false;
	}
	models.clear ();

	QuickRunStruct run;
	run.Command = Quote_Argument (claude) + L" -p --input-format stream-json --output-format stream-json --verbose --tools \"\" "
		L"--strict-mcp-config --setting-sources project --no-session-persistence";
	run.Input = "{\"type\":\"control_request\",\"request_id\":\"models\",\"request\":{\"subtype\":\"initialize\"}}\n";
	run.Timeout = 30000;
	Quick_Run_Proc (&run);
	std::string output = run.Output + "\n";
	size_t begin = 0;
	size_t end;
	while ((end = output.find ('\n', begin)) != std::string::npos) {
		AJson event;
		std::string ignore;
		if (AJson::Parse (output.substr (begin, end - begin), event, ignore) && event.Get_String ("type") == "control_response") {
			const AJson *outer = event.Get ("response");
			const AJson *inner = (outer != NULL) ? outer->Get ("response") : NULL;
			const AJson *list = (inner != NULL) ? inner->Get ("models") : NULL;
			for (size_t index = 0; list != NULL && index < list->Items.size (); index ++) {
				std::string id = list->Items[index].Get_String ("resolvedModel", list->Items[index].Get_String ("value").c_str ());
				if (!id.empty () && id != "default" && std::find (models.begin (), models.end (), id) == models.end ()) {
					models.push_back (id);
				}
			}
		}
		begin = end + 1;
	}
	if (models.empty ()) {
		error = run.Finished ? "Claude Code did not give a model list. Run \"claude\" in a terminal and check that it is signed in." :
			"Claude Code did not answer in time";
		return false;
	}

	std::vector<std::string> families;
	std::vector<int> major_numbers;
	std::vector<int> minor_numbers;
	for (size_t index = 0; index < models.size (); index ++) {
		std::string family;
		int major_number = 0;
		int minor_number = 0;
		if (!Split_Model (models[index], family, major_number, minor_number)) {
			continue;
		}
		size_t at = std::find (families.begin (), families.end (), family) - families.begin ();
		if (at == families.size ()) {
			families.push_back (family);
			major_numbers.push_back (major_number);
			minor_numbers.push_back (minor_number);
		} else if (major_number > major_numbers[at] || (major_number == major_numbers[at] && minor_number > minor_numbers[at])) {
			major_numbers[at] = major_number;
			minor_numbers[at] = minor_number;
		}
	}
	std::vector<bool> active (families.size (), true);
	for (int step = 1; step <= 3; step ++) {
		std::vector<std::string> names;
		std::vector<size_t> owners;
		for (size_t index = 0; index < families.size () && index < 6; index ++) {
			if (active[index]) {
				names.push_back (Model_Name (families[index], major_numbers[index], minor_numbers[index] + step));
				owners.push_back (index);
			}
		}
		if (names.empty ()) {
			break;
		}
		std::vector<bool> works;
		Try_Models (claude, names, works);
		std::vector<std::string> found;
		for (size_t index = 0; index < names.size (); index ++) {
			active[owners[index]] = works[index];
			if (works[index]) {
				found.push_back (names[index]);
			}
		}
		models.insert (models.begin (), found.begin (), found.end ());
	}
	return true;
}
