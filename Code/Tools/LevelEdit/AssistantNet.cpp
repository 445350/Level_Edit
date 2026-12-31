// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#include "stdafx.h"
#include <winsock2.h>
#include <winhttp.h>
#include <wincred.h>
#include <shlobj.h>
#include "AssistantNet.h"

extern bool Is_Hidden_Run (void);
extern CString Find_Program (LPCTSTR exe_name);
extern CString Hidden_Run_Suffix (void);

#pragma comment (lib, "winhttp.lib")
#pragma comment (lib, "ws2_32.lib")
#pragma comment (lib, "advapi32.lib")


namespace AssistantNet
{

std::wstring
Utf8_To_Wide (const std::string &text)
{
	if (text.empty ()) {
		return std::wstring ();
	}
	int count = ::MultiByteToWideChar (CP_UTF8, 0, text.data (), (int)text.size (), NULL, 0);
	if (count <= 0) {
		count = ::MultiByteToWideChar (CP_ACP, 0, text.data (), (int)text.size (), NULL, 0);
		std::wstring wide (count, L'\0');
		::MultiByteToWideChar (CP_ACP, 0, text.data (), (int)text.size (), &wide[0], count);
		return wide;
	}
	std::wstring wide (count, L'\0');
	::MultiByteToWideChar (CP_UTF8, 0, text.data (), (int)text.size (), &wide[0], count);
	return wide;
}

std::string
Wide_To_Utf8 (const std::wstring &text)
{
	if (text.empty ()) {
		return std::string ();
	}
	int count = ::WideCharToMultiByte (CP_UTF8, 0, text.data (), (int)text.size (), NULL, 0, NULL, NULL);
	std::string out (count, '\0');
	::WideCharToMultiByte (CP_UTF8, 0, text.data (), (int)text.size (), &out[0], count, NULL, NULL);
	return out;
}

std::string
Ansi_To_Utf8 (const std::string &text)
{
	if (text.empty ()) {
		return std::string ();
	}
	int count = ::MultiByteToWideChar (CP_ACP, 0, text.data (), (int)text.size (), NULL, 0);
	std::wstring wide (count, L'\0');
	::MultiByteToWideChar (CP_ACP, 0, text.data (), (int)text.size (), &wide[0], count);
	return Wide_To_Utf8 (wide);
}

std::string
Utf8_To_Ansi (const std::string &text)
{
	std::wstring wide = Utf8_To_Wide (text);
	if (wide.empty ()) {
		return std::string ();
	}
	int count = ::WideCharToMultiByte (CP_ACP, 0, wide.data (), (int)wide.size (), NULL, 0, NULL, NULL);
	std::string out (count, '\0');
	::WideCharToMultiByte (CP_ACP, 0, wide.data (), (int)wide.size (), &out[0], count, NULL, NULL);
	return out;
}

std::string
Base64 (const std::string &bytes)
{
	static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	out.reserve (((bytes.size () + 2) / 3) * 4);
	size_t index = 0;
	for (; index + 2 < bytes.size (); index += 3) {
		unsigned long value = ((unsigned char)bytes[index] << 16) | ((unsigned char)bytes[index + 1] << 8) | (unsigned char)bytes[index + 2];
		out += table[(value >> 18) & 63];
		out += table[(value >> 12) & 63];
		out += table[(value >> 6) & 63];
		out += table[value & 63];
	}
	if (index < bytes.size ()) {
		unsigned long value = (unsigned char)bytes[index] << 16;
		if (index + 1 < bytes.size ()) {
			value |= (unsigned char)bytes[index + 1] << 8;
		}
		out += table[(value >> 18) & 63];
		out += table[(value >> 12) & 63];
		out += (index + 1 < bytes.size ()) ? table[(value >> 6) & 63] : '=';
		out += '=';
	}
	return out;
}

std::string
Settings_Folder (void)
{
	char path[MAX_PATH] = { 0 };
	if (FAILED (::SHGetFolderPathA (NULL, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE, NULL, 0, path))) {
		::GetTempPathA (MAX_PATH, path);
	}
	std::string folder = path;
	if (!folder.empty () && folder[folder.size () - 1] != '\\') {
		folder += '\\';
	}
	folder += Is_Hidden_Run () ? "Renegade Level Editor Test" : "Renegade Level Editor";
	if (Is_Hidden_Run ()) {
		folder += (LPCTSTR)Hidden_Run_Suffix ();
	}
	::CreateDirectoryA (folder.c_str (), NULL);
	return folder;
}


bool
Split_Url (const std::string &url, bool &https, std::string &host, int &port, std::string &path)
{
	size_t start = 0;
	if (::_strnicmp (url.c_str (), "https://", 8) == 0) {
		https = true;
		start = 8;
	} else if (::_strnicmp (url.c_str (), "http://", 7) == 0) {
		https = false;
		start = 7;
	} else {
		return false;
	}

	size_t slash = url.find ('/', start);
	std::string authority = url.substr (start, (slash == std::string::npos) ? std::string::npos : slash - start);
	path = (slash == std::string::npos) ? std::string ("/") : url.substr (slash);
	port = https ? 443 : 80;

	size_t colon = authority.rfind (':');
	size_t bracket = authority.rfind (']');
	if (colon != std::string::npos && (bracket == std::string::npos || colon > bracket)) {
		port = ::atoi (authority.substr (colon + 1).c_str ());
		authority = authority.substr (0, colon);
	}
	host = authority;
	return !host.empty () && port > 0 && port < 65536;
}


static std::string
WinHttp_Error_Text (DWORD code)
{
	switch (code) {
		case ERROR_WINHTTP_TIMEOUT:					return "the request timed out";
		case ERROR_WINHTTP_NAME_NOT_RESOLVED:		return "the server name could not be found";
		case ERROR_WINHTTP_CANNOT_CONNECT:			return "could not connect to the server";
		case ERROR_WINHTTP_CONNECTION_ERROR:		return "the connection was reset";
		case ERROR_WINHTTP_SECURE_FAILURE:			return "the server's HTTPS certificate was not accepted";
		case ERROR_WINHTTP_OPERATION_CANCELLED:	return "cancelled";
		case ERROR_WINHTTP_INVALID_URL:				return "the URL is not valid";
	}

	char buffer[512] = { 0 };
	HMODULE module = ::GetModuleHandleA ("winhttp.dll");
	DWORD length = ::FormatMessageA (FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS,
		module, code, 0, buffer, sizeof (buffer) - 1, NULL);
	while (length > 0 && (buffer[length - 1] == '\r' || buffer[length - 1] == '\n' || buffer[length - 1] == '.')) {
		buffer[-- length] = 0;
	}
	char number[64];
	::sprintf (number, " (error %lu)", code);
	return std::string (length > 0 ? buffer : "network error") + number;
}


HttpClass::HttpClass (void)
	:	Session (NULL),
		Active (NULL),
		Cancelled (0),
		ReplyTimeout (900000),
		Stream (false),
		Lost (false),
		RetryAfter (-1)
{
	::InitializeCriticalSection (&Lock);
	return ;
}


HttpClass::~HttpClass (void)
{
	Cancel ();
	if (Session != NULL) {
		::WinHttpCloseHandle ((HINTERNET)Session);
		Session = NULL;
	}
	::DeleteCriticalSection (&Lock);
	return ;
}


void
HttpClass::Cancel (void)
{
	::EnterCriticalSection (&Lock);
	::InterlockedExchange (&Cancelled, 1);
	if (Active != NULL) {
		::WinHttpCloseHandle ((HINTERNET)Active);
		Active = NULL;
	}
	::LeaveCriticalSection (&Lock);
	return ;
}


void
HttpClass::Reset_Cancel (void)
{
	::InterlockedExchange (&Cancelled, 0);
	return ;
}


static std::string
Header_Text (HINTERNET request, const wchar_t *name)
{
	wchar_t value[256] = { 0 };
	DWORD size = sizeof (value) - sizeof (wchar_t);
	if (!::WinHttpQueryHeaders (request, WINHTTP_QUERY_CUSTOM, name, value, &size, WINHTTP_NO_HEADER_INDEX)) {
		return std::string ();
	}
	return Wide_To_Utf8 (value);
}


static int
Wait_Seconds (const std::string &text)
{
	if (text.empty ()) {
		return -1;
	}
	if (text[0] >= '0' && text[0] <= '9') {
		double seconds = ::atof (text.c_str ());
		return (seconds > 1000000) ? 1000000 : (int)(seconds + 0.999);
	}
	SYSTEMTIME then;
	FILETIME then_file;
	FILETIME now_file;
	if (!::WinHttpTimeToSystemTime (Utf8_To_Wide (text).c_str (), &then) || !::SystemTimeToFileTime (&then, &then_file)) {
		return -1;
	}
	::GetSystemTimeAsFileTime (&now_file);
	ULARGE_INTEGER until = { then_file.dwLowDateTime, then_file.dwHighDateTime };
	ULARGE_INTEGER now = { now_file.dwLowDateTime, now_file.dwHighDateTime };
	return (until.QuadPart > now.QuadPart) ? (int)((until.QuadPart - now.QuadPart) / 10000000) + 1 : 0;
}


static bool
Read_Address (const std::string &host, int parts[4])
{
	char rest = 0;
	return ::sscanf (host.c_str (), "%3d.%3d.%3d.%3d%c", &parts[0], &parts[1], &parts[2], &parts[3], &rest) == 4 &&
		host.find_first_not_of ("0123456789.") == std::string::npos &&
		parts[0] < 256 && parts[1] < 256 && parts[2] < 256 && parts[3] < 256;
}


static bool
May_Use_Http (const std::string &host, const std::vector<std::string> &headers, std::string &error)
{
	int parts[4] = { 0 };
	bool number = Read_Address (host, parts);
	if (::_stricmp (host.c_str (), "localhost") == 0 || host == "[::1]" || (number && parts[0] == 127)) {
		return true;
	}
	bool own_network = number && (parts[0] == 10 || (parts[0] == 192 && parts[1] == 168) ||
		(parts[0] == 172 && parts[1] >= 16 && parts[1] < 32) || (parts[0] == 169 && parts[1] == 254));
	bool own_name = !number && host.find_first_of (".:[]") == std::string::npos;
	if (!own_network && !own_name) {
		error = "the address must start with https://, because http:// is not encrypted (it only works for this PC and your own network)";
		return false;
	}
	for (size_t index = 0; index < headers.size (); index ++) {
		if (::_strnicmp (headers[index].c_str (), "Authorization:", 14) == 0 || ::_strnicmp (headers[index].c_str (), "x-api-key:", 10) == 0) {
			error = "an API key is not sent over http://, because it is not encrypted. Use https:// or the SSH tunnel, or take the key out if the server needs none";
			return false;
		}
	}
	return true;
}


bool
HttpClass::Request
(
	const char *							method,
	const std::string &					url,
	const std::vector<std::string> &	headers,
	const std::string &					body,
	int &										status,
	std::string &							reply,
	std::string &							error,
	HttpSinkClass *						sink
)
{
	status = 0;
	reply.clear ();
	Stream = false;
	Lost = false;
	RetryAfter = -1;
	ShouldRetry.clear ();
	if (Cancelled != 0) {
		error = "cancelled";
		return false;
	}

	bool https = true;
	std::string host;
	std::string path;
	int port = 0;
	if (!Split_Url (url, https, host, port, path)) {
		error = "not a web address: " + url;
		return false;
	}

	if (!https && !May_Use_Http (host, headers, error)) {
		return false;
	}

	if (Session == NULL) {
		Session = ::WinHttpOpen (L"RenegadeLevelEditor-Assistant/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
			WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
		if (Session == NULL) {
			Session = ::WinHttpOpen (L"RenegadeLevelEditor-Assistant/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
				WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
		}
		if (Session == NULL) {
			error = "WinHTTP is not available: " + WinHttp_Error_Text (::GetLastError ());
			return false;
		}
	}

	HINTERNET connection = ::WinHttpConnect ((HINTERNET)Session, Utf8_To_Wide (host).c_str (), (INTERNET_PORT)port, 0);
	if (connection == NULL) {
		error = WinHttp_Error_Text (::GetLastError ());
		return false;
	}

	HINTERNET request = ::WinHttpOpenRequest (connection, Utf8_To_Wide (method).c_str (), Utf8_To_Wide (path).c_str (),
		NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, https ? WINHTTP_FLAG_SECURE : 0);
	if (request == NULL) {
		error = WinHttp_Error_Text (::GetLastError ());
		::WinHttpCloseHandle (connection);
		return false;
	}

	DWORD off = WINHTTP_DISABLE_REDIRECTS;
	DWORD logon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
	if (!::WinHttpSetOption (request, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof (off)) ||
		 !::WinHttpSetOption (request, WINHTTP_OPTION_AUTOLOGON_POLICY, &logon, sizeof (logon)))
	{
		error = WinHttp_Error_Text (::GetLastError ());
		::WinHttpCloseHandle (request);
		::WinHttpCloseHandle (connection);
		return false;
	}

	::WinHttpSetTimeouts (request, 30000, 30000, 120000, ReplyTimeout);

	::EnterCriticalSection (&Lock);
	bool cancelled = (Cancelled != 0);
	if (!cancelled) {
		Active = request;
	}
	::LeaveCriticalSection (&Lock);
	if (cancelled) {
		::WinHttpCloseHandle (request);
		::WinHttpCloseHandle (connection);
		error = "cancelled";
		return false;
	}

	std::wstring header_text;
	for (size_t index = 0; index < headers.size (); index ++) {
		header_text += Utf8_To_Wide (headers[index]);
		header_text += L"\r\n";
	}

	bool ok = (::WinHttpSendRequest (request, header_text.empty () ? WINHTTP_NO_ADDITIONAL_HEADERS : header_text.c_str (),
		(DWORD)-1L, body.empty () ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data (), (DWORD)body.size (),
		(DWORD)body.size (), 0) != FALSE);
	ok = ok && (::WinHttpReceiveResponse (request, NULL) != FALSE);

	if (ok) {
		DWORD code = 0;
		DWORD size = sizeof (code);
		::WinHttpQueryHeaders (request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
			&code, &size, WINHTTP_NO_HEADER_INDEX);
		status = (int)code;
		RetryAfter = Wait_Seconds (Header_Text (request, L"Retry-After"));
		ShouldRetry = Header_Text (request, L"x-should-retry");
		Stream = ::_strnicmp (Header_Text (request, L"Content-Type").c_str (), "text/event-stream", 17) == 0;

		for (;;) {
			DWORD available = 0;
			if (!::WinHttpQueryDataAvailable (request, &available)) {
				ok = false;
				break;
			}
			if (available == 0) {
				break;
			}
			size_t old_size = reply.size ();
			reply.resize (old_size + available);
			DWORD read = 0;
			if (!::WinHttpReadData (request, &reply[old_size], available, &read)) {
				ok = false;
				break;
			}
			reply.resize (old_size + read);
			if (sink != NULL && Stream && status >= 200 && status < 300) {
				sink->On_Data (reply.data () + old_size, read);
			}
		}
	}

	DWORD last_error = ::GetLastError ();

	::EnterCriticalSection (&Lock);
	if (Active == request) {
		::WinHttpCloseHandle (request);
		Active = NULL;
	}
	::LeaveCriticalSection (&Lock);
	::WinHttpCloseHandle (connection);

	if (Cancelled != 0) {
		error = "cancelled";
		return false;
	}
	if (!ok) {
		Lost = (last_error == ERROR_WINHTTP_CONNECTION_ERROR || last_error == ERROR_WINHTTP_INVALID_SERVER_RESPONSE);
		error = WinHttp_Error_Text (last_error);
		return false;
	}
	return true;
}


static CRITICAL_SECTION	SshLock;
static bool					SshLockReady = false;
static SshSettings		SshCurrent;
static HANDLE				SshProcess = NULL;
static HANDLE				SshJob = NULL;
static HANDLE				SshErrors = NULL;
static int					SshLocalPort = 0;


static void
Init_Ssh_Lock (void)
{
	if (!SshLockReady) {
		::InitializeCriticalSection (&SshLock);
		SshLockReady = true;
	}
	return ;
}


static std::string
Find_Ssh (void)
{
	char windows[MAX_PATH] = { 0 };
	::GetWindowsDirectoryA (windows, MAX_PATH);

	BOOL wow64 = FALSE;
	::IsWow64Process (::GetCurrentProcess (), &wow64);
	std::string candidates[2];
	candidates[0] = std::string (windows) + (wow64 ? "\\Sysnative\\OpenSSH\\ssh.exe" : "\\System32\\OpenSSH\\ssh.exe");
	candidates[1] = std::string (windows) + "\\System32\\OpenSSH\\ssh.exe";
	for (int index = 0; index < 2; index ++) {
		if (::GetFileAttributesA (candidates[index].c_str ()) != INVALID_FILE_ATTRIBUTES) {
			return candidates[index];
		}
	}

	return (LPCSTR)::Find_Program ("ssh.exe");
}


static int
Free_Local_Port (void)
{
	WSADATA data;
	::WSAStartup (MAKEWORD (2, 2), &data);
	SOCKET sock = ::socket (AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (sock == INVALID_SOCKET) {
		::WSACleanup ();
		return 0;
	}
	sockaddr_in address = { 0 };
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = ::htonl (INADDR_LOOPBACK);
	address.sin_port = 0;
	int port = 0;
	if (::bind (sock, (sockaddr *)&address, sizeof (address)) == 0) {
		int length = sizeof (address);
		if (::getsockname (sock, (sockaddr *)&address, &length) == 0) {
			port = ::ntohs (address.sin_port);
		}
	}
	::closesocket (sock);
	::WSACleanup ();
	return port;
}


static bool
Local_Port_Answers (int port)
{
	WSADATA data;
	::WSAStartup (MAKEWORD (2, 2), &data);
	SOCKET sock = ::socket (AF_INET, SOCK_STREAM, IPPROTO_TCP);
	bool ok = false;
	if (sock != INVALID_SOCKET) {
		sockaddr_in address = { 0 };
		address.sin_family = AF_INET;
		address.sin_addr.s_addr = ::htonl (INADDR_LOOPBACK);
		address.sin_port = ::htons ((u_short)port);
		ok = (::connect (sock, (sockaddr *)&address, sizeof (address)) == 0);
		::closesocket (sock);
	}
	::WSACleanup ();
	return ok;
}


static std::string
Read_Ssh_Errors (void)
{
	std::string text;
	if (SshErrors == NULL) {
		return text;
	}
	for (;;) {
		DWORD available = 0;
		if (!::PeekNamedPipe (SshErrors, NULL, 0, NULL, &available, NULL) || available == 0) {
			break;
		}
		char buffer[1024];
		DWORD read = 0;
		if (!::ReadFile (SshErrors, buffer, (available < sizeof (buffer)) ? available : sizeof (buffer), &read, NULL) || read == 0) {
			break;
		}
		text.append (buffer, read);
	}
	while (!text.empty () && (text[text.size () - 1] == '\r' || text[text.size () - 1] == '\n')) {
		text.resize (text.size () - 1);
	}
	return text;
}


static void
Close_Ssh_Locked (void)
{
	if (SshProcess != NULL) {
		::TerminateProcess (SshProcess, 0);
		::WaitForSingleObject (SshProcess, 2000);
		::CloseHandle (SshProcess);
		SshProcess = NULL;
	}
	if (SshErrors != NULL) {
		::CloseHandle (SshErrors);
		SshErrors = NULL;
	}
	SshLocalPort = 0;
	return ;
}


bool
Ssh_Is_Open (void)
{
	Init_Ssh_Lock ();
	::EnterCriticalSection (&SshLock);
	bool open = (SshProcess != NULL && ::WaitForSingleObject (SshProcess, 0) == WAIT_TIMEOUT);
	::LeaveCriticalSection (&SshLock);
	return open;
}


void
Ssh_Close (void)
{
	Init_Ssh_Lock ();
	::EnterCriticalSection (&SshLock);
	Close_Ssh_Locked ();
	::LeaveCriticalSection (&SshLock);
	return ;
}


static bool
Safe_Ssh_Text (const std::string &text)
{
	for (size_t index = 0; index < text.size (); index ++) {
		char ch = text[index];
		if (ch == '"' || ch == '\r' || ch == '\n') {
			return false;
		}
	}
	return true;
}


bool
Ssh_Open (const SshSettings &settings, int &local_port, std::string &error, volatile long *cancel)
{
	Init_Ssh_Lock ();
	::EnterCriticalSection (&SshLock);

	if (SshProcess != NULL && ::WaitForSingleObject (SshProcess, 0) == WAIT_TIMEOUT && SshCurrent == settings &&
		 Local_Port_Answers (SshLocalPort))
	{
		local_port = SshLocalPort;
		::LeaveCriticalSection (&SshLock);
		return true;
	}
	Close_Ssh_Locked ();

	if (settings.Login.empty () || settings.RemoteHost.empty () || settings.RemotePort <= 0) {
		error = "the SSH login (user@host) and the model server address are needed";
		::LeaveCriticalSection (&SshLock);
		return false;
	}
	if (!Safe_Ssh_Text (settings.Login) || !Safe_Ssh_Text (settings.KeyFile) || !Safe_Ssh_Text (settings.RemoteHost) ||
		 settings.Login[0] == '-' || settings.RemoteHost.find_first_of (" \t") != std::string::npos)
	{
		error = "the SSH settings contain characters that cannot be passed to ssh";
		::LeaveCriticalSection (&SshLock);
		return false;
	}
	if (!settings.KeyFile.empty () && ::GetFileAttributesA (settings.KeyFile.c_str ()) == INVALID_FILE_ATTRIBUTES) {
		error = "the SSH key file does not exist: " + settings.KeyFile;
		::LeaveCriticalSection (&SshLock);
		return false;
	}

	std::string ssh = Find_Ssh ();
	if (ssh.empty ()) {
		error = "ssh.exe was not found (install the Windows OpenSSH client)";
		::LeaveCriticalSection (&SshLock);
		return false;
	}

	int port = Free_Local_Port ();
	if (port == 0) {
		error = "no free local port for the tunnel";
		::LeaveCriticalSection (&SshLock);
		return false;
	}

	char forward[512];
	::sprintf (forward, "127.0.0.1:%d:%s:%d", port, settings.RemoteHost.c_str (), settings.RemotePort);

	std::string command = "\"" + ssh + "\" -N -T -o BatchMode=yes -o ExitOnForwardFailure=yes "
		"-o ServerAliveInterval=30 -o ServerAliveCountMax=3 -o ConnectTimeout=15 "
		"-o StrictHostKeyChecking=accept-new -L " + std::string (forward);
	if (settings.Port > 0) {
		char text[32];
		::sprintf (text, " -p %d", settings.Port);
		command += text;
	}
	if (!settings.KeyFile.empty ()) {
		command += " -o IdentitiesOnly=yes -i \"" + settings.KeyFile + "\"";
	}
	command += " -- " + settings.Login;

	SECURITY_ATTRIBUTES security = { sizeof (security), NULL, TRUE };
	HANDLE read_end = NULL;
	HANDLE write_end = NULL;
	if (!::CreatePipe (&read_end, &write_end, &security, 16384)) {
		error = "could not create a pipe for ssh";
		::LeaveCriticalSection (&SshLock);
		return false;
	}
	::SetHandleInformation (read_end, HANDLE_FLAG_INHERIT, 0);
	HANDLE null_in = ::CreateFileA ("NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, 0, NULL);

	STARTUPINFOA startup = { sizeof (startup) };
	startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
	startup.wShowWindow = SW_HIDE;
	startup.hStdInput = null_in;
	startup.hStdOutput = null_in;
	startup.hStdError = write_end;

	if (SshJob == NULL) {
		SshJob = ::CreateJobObjectA (NULL, NULL);
		if (SshJob != NULL) {
			JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = { 0 };
			limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
			::SetInformationJobObject (SshJob, JobObjectExtendedLimitInformation, &limits, sizeof (limits));
		}
	}

	PROCESS_INFORMATION process = { 0 };
	std::vector<char> command_line (command.begin (), command.end ());
	command_line.push_back (0);
	BOOL started = ::CreateProcessA (NULL, &command_line[0], NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
		NULL, NULL, &startup, &process);
	DWORD start_error = ::GetLastError ();
	::CloseHandle (write_end);
	if (null_in != INVALID_HANDLE_VALUE) {
		::CloseHandle (null_in);
	}
	if (!started) {
		::CloseHandle (read_end);
		char text[64];
		::sprintf (text, "could not start ssh.exe (error %lu)", start_error);
		error = text;
		::LeaveCriticalSection (&SshLock);
		return false;
	}
	if (SshJob != NULL) {
		::AssignProcessToJobObject (SshJob, process.hProcess);
	}
	::ResumeThread (process.hThread);
	::CloseHandle (process.hThread);

	SshProcess = process.hProcess;
	SshErrors = read_end;
	SshCurrent = settings;
	SshLocalPort = port;

	DWORD start = ::GetTickCount ();
	bool ready = false;
	while (::GetTickCount () - start < 30000) {
		if (cancel != NULL && *cancel != 0) {
			error = "cancelled";
			break;
		}
		if (::WaitForSingleObject (SshProcess, 0) != WAIT_TIMEOUT) {
			std::string text = Read_Ssh_Errors ();
			error = "ssh could not connect" + (text.empty () ? std::string () : ": " + text);
			if (text.find ("Permission denied") != std::string::npos) {
				error += " (the editor signs in with a key or the Windows ssh-agent only; passwords and passphrase prompts are not supported)";
			}
			break;
		}
		if (Local_Port_Answers (port)) {
			ready = true;
			break;
		}
		::Sleep (200);
	}
	if (!ready && error.empty ()) {
		error = "ssh did not set up the tunnel within 30 seconds";
	}
	if (!ready) {
		Close_Ssh_Locked ();
		::LeaveCriticalSection (&SshLock);
		return false;
	}

	local_port = port;
	::LeaveCriticalSection (&SshLock);
	return true;
}


static std::wstring
Credential_Name (const std::string &name)
{
	return (Is_Hidden_Run () ? L"Renegade Level Editor Test/Assistant/" : L"Renegade Level Editor/Assistant/") + Utf8_To_Wide (name);
}


bool
Key_Save (const std::string &name, const std::string &key, std::string &error)
{
	std::wstring target = Credential_Name (name);
	CREDENTIALW credential = { 0 };
	credential.Type = CRED_TYPE_GENERIC;
	credential.TargetName = (LPWSTR)target.c_str ();
	credential.CredentialBlobSize = (DWORD)key.size ();
	credential.CredentialBlob = (LPBYTE)key.data ();
	credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
	credential.UserName = (LPWSTR)L"api-key";
	if (!::CredWriteW (&credential, 0)) {
		char text[96];
		::sprintf (text, "the Windows Credential Manager refused the key (error %lu)", ::GetLastError ());
		error = text;
		return false;
	}
	return true;
}


bool
Key_Load (const std::string &name, std::string &key)
{
	key.clear ();
	PCREDENTIALW credential = NULL;
	if (!::CredReadW (Credential_Name (name).c_str (), CRED_TYPE_GENERIC, 0, &credential) || credential == NULL) {
		return false;
	}
	key.assign ((const char *)credential->CredentialBlob, credential->CredentialBlobSize);
	::SecureZeroMemory (credential->CredentialBlob, credential->CredentialBlobSize);
	::CredFree (credential);
	return !key.empty ();
}


bool
Key_Delete (const std::string &name)
{
	return ::CredDeleteW (Credential_Name (name).c_str (), CRED_TYPE_GENERIC, 0) != FALSE;
}


bool
Key_Exists (const std::string &name)
{
	PCREDENTIALW credential = NULL;
	if (!::CredReadW (Credential_Name (name).c_str (), CRED_TYPE_GENERIC, 0, &credential) || credential == NULL) {
		return false;
	}
	::CredFree (credential);
	return true;
}

}
