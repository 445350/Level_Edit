// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#include "stdafx.h"
#include <winsock2.h>
#include <winhttp.h>
#include "editorcollabnet.h"
#include "assistantnet.h"
#include "assistantjson.h"

static const int		LOCAL_PORT		= 47990;
static const DWORD	PART_SIZE		= 64 * 1024;

class GuardClass
{
public:
	GuardClass (void)		{ ::InitializeCriticalSection (&Lock); }
	~GuardClass (void)	{ ::DeleteCriticalSection (&Lock); }
	CRITICAL_SECTION	Lock;
};
static GuardClass		Guard;
static HINTERNET		Waiting			= NULL;


static void
Close_Waiting (void)
{
	::EnterCriticalSection (&Guard.Lock);
	if (Waiting != NULL) {
		::WinHttpCloseHandle (Waiting);
		Waiting = NULL;
	}
	::LeaveCriticalSection (&Guard.Lock);
	return ;
}


void
CollabNet::Cancel (void)
{
	Close_Waiting ();
	return ;
}


static bool
Start_Winsock (std::string &error)
{
	static bool _started = false;
	WSADATA data;
	if (!_started && ::WSAStartup (MAKEWORD (2, 2), &data) != 0) {
		error = "Windows networking did not start";
		return false;
	}
	_started = true;
	return true;
}


static bool
Is_This_PC (const std::string &host)
{
	return ::lstrcmpi (host.c_str (), "localhost") == 0 || host == "127.0.0.1";
}


static bool
Split_Server (const std::string &server, bool &website, bool &https, std::string &host, int &port, std::string &error)
{
	std::string text = server;
	while (!text.empty () && text[text.size () - 1] == '/') {
		text.erase (text.size () - 1);
	}
	website = https = true;
	bool scheme = false;
	if (::_strnicmp (text.c_str (), "https://", 8) == 0) {
		text.erase (0, 8);
		scheme = true;
	} else if (::_strnicmp (text.c_str (), "http://", 7) == 0) {
		text.erase (0, 7);
		https = false;
		scheme = true;
	}
	size_t colon = text.find (':');
	host = text.substr (0, colon);
	bool local = Is_This_PC (host);
	if (local && !scheme) {
		website = https = false;
	}
	port = (colon != std::string::npos) ? ::atoi (text.c_str () + colon + 1) : (!website ? LOCAL_PORT : https ? 443 : 80);
	if (host.empty () || host.find_first_of ("/\\?#@ ") != std::string::npos || port < 1 || port > 65535) {
		error = "there is no server at '" + server + "'";
		return false;
	}
	if (website && !https && !local) {
		error = "this editor only talks to session servers over https";
		return false;
	}
	return true;
}


static std::string
Website_Address (const std::string &server, std::string &error)
{
	bool website, https;
	std::string host;
	int port;
	if (!Split_Server (server, website, https, host, port, error) || !website) {
		if (error.empty ()) {
			error = "this server has no accounts";
		}
		return "";
	}
	char text[32] = { 0 };
	if (port != (https ? 443 : 80)) {
		::sprintf (text, ":%d", port);
	}
	return (https ? "https://" : "http://") + host + text;
}


bool
CollabNet::Is_Website (const std::string &server)
{
	std::string error;
	return !Website_Address (server, error).empty ();
}


static std::string
Key_Name (const std::string &address)
{
	const char *test = ::getenv ("LEVELEDIT_TEST_NAME");
	return "Session server " + address + (test != NULL ? std::string (" ") + test : std::string ());
}


std::string
CollabNet::Account_Name (const std::string &server)
{
	std::string error;
	std::string address = Website_Address (server, error);
	std::string kept;
	if (address.empty () || !AssistantNet::Key_Load (Key_Name (address), kept)) {
		return "";
	}
	size_t space = kept.find (' ');
	return (space == std::string::npos) ? std::string () : AssistantNet::Utf8_To_Ansi (kept.substr (space + 1));
}


void
CollabNet::Sign_Out (const std::string &server)
{
	std::string error;
	std::string address = Website_Address (server, error);
	if (!address.empty ()) {
		AssistantNet::Key_Delete (Key_Name (address));
	}
	return ;
}


static bool
Ask_Website (const std::string &address, const char *path, const std::string &body, AJson &answer, std::string &error)
{
	std::vector<std::string> headers;
	headers.push_back ("Content-Type: application/json");
	headers.push_back ("X-Map-Sessions: 1");
	AssistantNet::HttpClass http;
	http.Set_Reply_Timeout (20000);
	int status = 0;
	std::string reply;
	if (!http.Request ("POST", address + path, headers, body, status, reply, error)) {
		error = "no session server answers at " + address + " (" + error + ")";
		return false;
	}
	std::string problem;
	if (!AJson::Parse (reply, answer, problem) || !answer.Is_Object ()) {
		error = "there is no session server at " + address;
		return false;
	}
	if (status != 200) {
		error = AssistantNet::Utf8_To_Ansi (answer.Get_String ("error", "the server refused"));
		return false;
	}
	return true;
}


bool
CollabNet::Sign_In_Start (const std::string &server, std::string &code, std::string &url, std::string &secret, std::string &error)
{
	std::string address = Website_Address (server, error);
	AJson answer;
	if (address.empty () || !Ask_Website (address, "/api/editor-start", "{}", answer, error)) {
		return false;
	}
	code		= answer.Get_String ("code");
	secret	= answer.Get_String ("secret");
	url		= address + "/#connect";
	if (code.empty () || secret.empty ()) {
		error = "there is no session server at " + address;
		return false;
	}
	return true;
}


bool
CollabNet::Sign_In_Wait (const std::string &server, const std::string &secret, bool &done, std::string &error)
{
	done = false;
	std::string address = Website_Address (server, error);
	AJson answer;
	if (address.empty () || !Ask_Website (address, "/api/editor-wait", "{\"secret\":" + AJson::Quote (secret) + "}", answer, error)) {
		return false;
	}
	std::string key = answer.Get_String ("key");
	if (key.empty ()) {
		return true;
	}
	done = true;
	return AssistantNet::Key_Save (Key_Name (address), key + " " + answer.Get_String ("name"), error);
}


struct BridgeStruct
{
	BridgeStruct (void) : Inside (INVALID_SOCKET), Session (NULL), Connection (NULL), Socket (NULL), Reader (NULL) {}

	~BridgeStruct (void)
	{
		if (Socket != NULL) {
			::WinHttpCloseHandle (Socket);
		}
		if (Connection != NULL) {
			::WinHttpCloseHandle (Connection);
		}
		if (Session != NULL) {
			::WinHttpCloseHandle (Session);
		}
		if (Inside != INVALID_SOCKET) {
			::closesocket (Inside);
		}
		if (Reader != NULL) {
			::CloseHandle (Reader);
		}
	}

	SOCKET		Inside;
	HINTERNET	Session;
	HINTERNET	Connection;
	HINTERNET	Socket;
	HANDLE		Reader;
};


static bool
Send_All (SOCKET socket, const char *data, int size)
{
	while (size > 0) {
		int count = ::send (socket, data, size, 0);
		if (count <= 0) {
			return false;
		}
		data += count;
		size -= count;
	}
	return true;
}


static DWORD WINAPI
Reader_Thread (LPVOID parameter)
{
	BridgeStruct *bridge = (BridgeStruct *)parameter;
	std::vector<char> buffer (PART_SIZE);
	for (;;) {
		DWORD size = 0;
		WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
		if (::WinHttpWebSocketReceive (bridge->Socket, &buffer[0], PART_SIZE, &size, &type) != NO_ERROR ||
			type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE || !Send_All (bridge->Inside, &buffer[0], (int)size))
		{
			break;
		}
	}
	::shutdown (bridge->Inside, SD_SEND);
	return 0;
}


static DWORD WINAPI
Writer_Thread (LPVOID parameter)
{
	BridgeStruct *bridge = (BridgeStruct *)parameter;
	std::vector<char> buffer (PART_SIZE);
	int size = 0;
	while ((size = ::recv (bridge->Inside, &buffer[0], PART_SIZE, 0)) > 0) {
		if (::WinHttpWebSocketSend (bridge->Socket, WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE, &buffer[0], (DWORD)size) != NO_ERROR) {
			break;
		}
	}
	::WinHttpWebSocketShutdown (bridge->Socket, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, NULL, 0);
	::shutdown (bridge->Inside, SD_BOTH);
	if (::WaitForSingleObject (bridge->Reader, 3000) != WAIT_OBJECT_0) {
		::WinHttpCloseHandle (bridge->Socket);
		bridge->Socket = NULL;
		::WaitForSingleObject (bridge->Reader, INFINITE);
	}
	delete bridge;
	return 0;
}


static bool
Make_Pair (SOCKET &one, SOCKET &two)
{
	one = two = INVALID_SOCKET;
	SOCKET door = ::socket (AF_INET, SOCK_STREAM, IPPROTO_TCP);
	sockaddr_in address = { 0 };
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = ::htonl (INADDR_LOOPBACK);
	int size = sizeof (address);
	bool ok = (door != INVALID_SOCKET && ::bind (door, (sockaddr *)&address, sizeof (address)) == 0 &&
		::listen (door, 1) == 0 && ::getsockname (door, (sockaddr *)&address, &size) == 0);
	if (ok) {
		one = ::socket (AF_INET, SOCK_STREAM, IPPROTO_TCP);
		ok = (one != INVALID_SOCKET && ::connect (one, (sockaddr *)&address, sizeof (address)) == 0);
	}
	if (ok) {
		sockaddr_in mine = { 0 };
		sockaddr_in caller = { 0 };
		size = sizeof (mine);
		::getsockname (one, (sockaddr *)&mine, &size);
		size = sizeof (caller);
		two = ::accept (door, (sockaddr *)&caller, &size);
		ok = (two != INVALID_SOCKET && caller.sin_port == mine.sin_port && caller.sin_addr.s_addr == mine.sin_addr.s_addr);
	}
	if (door != INVALID_SOCKET) {
		::closesocket (door);
	}
	if (!ok) {
		if (one != INVALID_SOCKET) {
			::closesocket (one);
		}
		if (two != INVALID_SOCKET) {
			::closesocket (two);
		}
		one = two = INVALID_SOCKET;
	}
	return ok;
}


static SOCKET
Connect_Website (const std::string &server, const std::string &host, int port, bool https, bool &sign_in, std::string &error)
{
	std::string problem;
	std::string address = Website_Address (server, problem);
	std::string kept;
	if (!AssistantNet::Key_Load (Key_Name (address), kept)) {
		sign_in = true;
		error = "sign in first";
		return INVALID_SOCKET;
	}
	kept = kept.substr (0, kept.find (' '));

	error = "no session server answers at " + address;
	BridgeStruct *bridge = new BridgeStruct;
	bridge->Session = ::WinHttpOpen (L"RenegadeLevelEditor-Sessions/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	bridge->Connection = (bridge->Session != NULL) ? ::WinHttpConnect (bridge->Session, AssistantNet::Utf8_To_Wide (host).c_str (), (INTERNET_PORT)port, 0) : NULL;
	HINTERNET request = (bridge->Connection != NULL) ? ::WinHttpOpenRequest (bridge->Connection, L"GET", L"/socket", NULL, WINHTTP_NO_REFERER,
		WINHTTP_DEFAULT_ACCEPT_TYPES, https ? WINHTTP_FLAG_SECURE : 0) : NULL;
	if (request == NULL) {
		delete bridge;
		return INVALID_SOCKET;
	}

	::EnterCriticalSection (&Guard.Lock);
	Waiting = request;
	::LeaveCriticalSection (&Guard.Lock);

	DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
	::WinHttpSetOption (request, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof (never));
	::WinHttpSetTimeouts (request, 10000, 10000, 30000, 20000);
	std::wstring header = L"Authorization: Bearer " + AssistantNet::Utf8_To_Wide (kept);
	bool ok = ::WinHttpSetOption (request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, NULL, 0) != FALSE &&
		::WinHttpSendRequest (request, header.c_str (), (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) != FALSE &&
		::WinHttpReceiveResponse (request, NULL) != FALSE;
	DWORD status = 0;
	DWORD size = sizeof (status);
	if (ok) {
		::WinHttpQueryHeaders (request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
		if (status == HTTP_STATUS_SWITCH_PROTOCOLS) {
			::WinHttpSetTimeouts (request, 10000, 10000, 30000, 0);
			bridge->Socket = ::WinHttpWebSocketCompleteUpgrade (request, NULL);
		} else if (status == HTTP_STATUS_DENIED) {
			sign_in = true;
			error = "sign in again; the server does not know this editor any more";
		}
	}
	Close_Waiting ();

	SOCKET outside = INVALID_SOCKET;
	if (bridge->Socket == NULL || !Make_Pair (outside, bridge->Inside)) {
		delete bridge;
		return INVALID_SOCKET;
	}
	BOOL no_delay = TRUE;
	::setsockopt (bridge->Inside, IPPROTO_TCP, TCP_NODELAY, (const char *)&no_delay, sizeof (no_delay));

	DWORD thread_id = 0;
	bridge->Reader = ::CreateThread (NULL, 0, Reader_Thread, bridge, 0, &thread_id);
	HANDLE writer = (bridge->Reader != NULL) ? ::CreateThread (NULL, 0, Writer_Thread, bridge, 0, &thread_id) : NULL;
	if (writer == NULL) {
		::closesocket (outside);
		return INVALID_SOCKET;
	}
	::CloseHandle (writer);
	error.erase ();
	return outside;
}


static SOCKET
Connect_Here (const std::string &server, int port, std::string &error)
{
	sockaddr_in address = { 0 };
	address.sin_family = AF_INET;
	address.sin_port = ::htons ((u_short)port);
	address.sin_addr.s_addr = ::htonl (INADDR_LOOPBACK);
	SOCKET socket = ::socket (AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (socket == INVALID_SOCKET || ::connect (socket, (sockaddr *)&address, sizeof (address)) != 0) {
		if (socket != INVALID_SOCKET) {
			::closesocket (socket);
		}
		error = "no session server answers at " + server;
		return INVALID_SOCKET;
	}
	return socket;
}


SOCKET
CollabNet::Connect (const std::string &server, bool &sign_in, std::string &error)
{
	sign_in = false;
	bool website, https;
	std::string host;
	int port;
	if (!Start_Winsock (error) || !Split_Server (server, website, https, host, port, error)) {
		return INVALID_SOCKET;
	}
	return website ? Connect_Website (server, host, port, https, sign_in, error) : Connect_Here (server, port, error);
}
