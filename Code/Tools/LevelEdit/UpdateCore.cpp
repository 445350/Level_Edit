// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "UpdateCore.h"
#include "AssistantJson.h"
#include <winhttp.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <set>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma comment (lib, "winhttp.lib")
#pragma comment (lib, "crypt32.lib")
#pragma comment (lib, "bcrypt.lib")


namespace UpdateCore
{

static const char *	PRODUCT				= "renegade-level-editor";
static const char *	PROGRAM_NAME		= "LevelEdit.exe";
static const char *	NEW_SUFFIX			= ".update-new";
static const char *	OLD_SUFFIX			= ".update-old";

enum
{
	MAX_ENVELOPE	= 1024 * 1024,
	MAX_FILE			= 128 * 1024 * 1024,
	MAX_TOTAL		= 512 * 1024 * 1024,
	MAX_FILES		= 1000
};


static std::string
Windows_Error (DWORD code)
{
	char text[512] = { 0 };
	::FormatMessageA (FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS,
		::GetModuleHandleA ("winhttp.dll"), code, 0, text, sizeof (text) - 1, NULL);
	std::string result = text;
	while (!result.empty () && (unsigned char)result[result.size () - 1] <= ' ') {
		result.erase (result.size () - 1);
	}
	char number[32];
	::sprintf_s (number, "error %lu", code);
	return result.empty () ? std::string (number) : result + " (" + number + ")";
}


static bool
Exists (const std::string &path)
{
	return ::GetFileAttributesA (path.c_str ()) != INVALID_FILE_ATTRIBUTES;
}


static bool
Remove_File (const std::string &path)
{
	if (!Exists (path)) {
		return true;
	}
	::SetFileAttributesA (path.c_str (), FILE_ATTRIBUTE_NORMAL);
	return ::DeleteFileA (path.c_str ()) != FALSE;
}


static bool
Write_File (const std::string &path, const std::string &data, std::string &error)
{
	HANDLE file = ::CreateFileA (path.c_str (), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		error = "could not write " + path + ": " + Windows_Error (::GetLastError ());
		return false;
	}
	DWORD written = 0;
	bool ok = ::WriteFile (file, data.data (), (DWORD)data.size (), &written, NULL) != FALSE && written == data.size ();
	ok = ok && ::FlushFileBuffers (file) != FALSE;
	DWORD code = ::GetLastError ();
	::CloseHandle (file);
	if (!ok) {
		error = "could not write " + path + ": " + Windows_Error (code);
		::DeleteFileA (path.c_str ());
	}
	return ok;
}


static bool
Decode_Base64 (const std::string &text, std::string &bytes)
{
	bytes.clear ();
	DWORD size = 0;
	if (text.empty () || !::CryptStringToBinaryA (text.c_str (), (DWORD)text.size (), CRYPT_STRING_BASE64, NULL, &size, NULL, NULL) || size == 0) {
		return false;
	}
	bytes.resize (size);
	return ::CryptStringToBinaryA (text.c_str (), (DWORD)text.size (), CRYPT_STRING_BASE64, (BYTE *)&bytes[0], &size, NULL, NULL) &&
		size == bytes.size ();
}


class HashClass
{
public:
	HashClass (void) : Algorithm (NULL), Hash (NULL), Good (false)
	{
		Good = ::BCryptOpenAlgorithmProvider (&Algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) >= 0 &&
			::BCryptCreateHash (Algorithm, &Hash, NULL, 0, NULL, 0, 0) >= 0;
	}

	~HashClass (void)
	{
		if (Hash != NULL) {
			::BCryptDestroyHash (Hash);
		}
		if (Algorithm != NULL) {
			::BCryptCloseAlgorithmProvider (Algorithm, 0);
		}
	}

	void		Add (const void *data, DWORD size)
	{
		Good = Good && (size == 0 || ::BCryptHashData (Hash, (PUCHAR)data, size, 0) >= 0);
	}

	bool		Finish (unsigned char digest[32])
	{
		Good = Good && ::BCryptFinishHash (Hash, digest, 32, 0) >= 0;
		return Good;
	}

private:
	BCRYPT_ALG_HANDLE		Algorithm;
	BCRYPT_HASH_HANDLE	Hash;
	bool						Good;
};


static std::string
To_Hex (const unsigned char digest[32])
{
	std::string hex;
	char pair[4];
	for (int index = 0; index < 32; index ++) {
		::sprintf_s (pair, "%02x", digest[index]);
		hex += pair;
	}
	return hex;
}


std::string
Sha256_Hex (const void *data, size_t size)
{
	unsigned char digest[32];
	HashClass hash;
	hash.Add (data, (DWORD)size);
	return hash.Finish (digest) ? To_Hex (digest) : std::string ();
}


bool
Sha256_File (const std::string &path, std::string &hex)
{
	hex.clear ();
	HANDLE file = ::CreateFileA (path.c_str (), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
		OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		return false;
	}

	HashClass hash;
	std::vector<char> buffer (256 * 1024);
	bool ok = true;
	for (;;) {
		DWORD read = 0;
		if (!::ReadFile (file, &buffer[0], (DWORD)buffer.size (), &read, NULL)) {
			ok = false;
			break;
		}
		if (read == 0) {
			break;
		}
		hash.Add (&buffer[0], read);
	}
	::CloseHandle (file);

	unsigned char digest[32];
	if (!ok || !hash.Finish (digest)) {
		return false;
	}
	hex = To_Hex (digest);
	return true;
}


static bool
Verify_Signature (const std::string &message, const std::string &signature, const std::string &public_key)
{
	if (signature.size () != 64 || public_key.size () != 64) {
		return false;
	}

	unsigned char digest[32];
	HashClass hash;
	hash.Add (message.data (), (DWORD)message.size ());
	if (!hash.Finish (digest)) {
		return false;
	}

	std::vector<unsigned char> blob (sizeof (BCRYPT_ECCKEY_BLOB) + 64);
	BCRYPT_ECCKEY_BLOB *header = (BCRYPT_ECCKEY_BLOB *)&blob[0];
	header->dwMagic	= BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
	header->cbKey		= 32;
	::memcpy (&blob[sizeof (BCRYPT_ECCKEY_BLOB)], public_key.data (), 64);

	BCRYPT_ALG_HANDLE algorithm = NULL;
	BCRYPT_KEY_HANDLE key = NULL;
	bool good = false;
	if (::BCryptOpenAlgorithmProvider (&algorithm, BCRYPT_ECDSA_P256_ALGORITHM, NULL, 0) >= 0) {
		if (::BCryptImportKeyPair (algorithm, NULL, BCRYPT_ECCPUBLIC_BLOB, &key, &blob[0], (ULONG)blob.size (), 0) >= 0) {
			good = (::BCryptVerifySignature (key, NULL, digest, sizeof (digest), (PUCHAR)signature.data (), (ULONG)signature.size (), 0) == 0);
			::BCryptDestroyKey (key);
		}
		::BCryptCloseAlgorithmProvider (algorithm, 0);
	}
	return good;
}


static bool
Parse_Version (const std::string &text, int parts[4])
{
	int count = 0;
	size_t pos = 0;
	parts[0] = parts[1] = parts[2] = parts[3] = 0;
	while (count < 4) {
		size_t start = pos;
		int value = 0;
		while (pos < text.size () && text[pos] >= '0' && text[pos] <= '9') {
			value = value * 10 + (text[pos] - '0');
			pos ++;
			if (pos - start > 6) {
				return false;
			}
		}
		if (pos == start) {
			return false;
		}
		parts[count ++] = value;
		if (pos == text.size ()) {
			return count >= 2;
		}
		if (text[pos] != '.') {
			return false;
		}
		pos ++;
	}
	return false;
}


bool
Is_Version (const std::string &text)
{
	int parts[4];
	return Parse_Version (text, parts);
}


bool
Is_Newer (const std::string &candidate, const std::string &current)
{
	int left[4];
	int right[4];
	if (!Parse_Version (candidate, left) || !Parse_Version (current, right)) {
		return false;
	}
	for (int index = 0; index < 4; index ++) {
		if (left[index] != right[index]) {
			return left[index] > right[index];
		}
	}
	return false;
}


bool
Is_Safe_Path (const std::string &path)
{
	if (path.empty () || path.size () > 150) {
		return false;
	}

	size_t start = 0;
	while (start <= path.size ()) {
		size_t end = path.find ('/', start);
		if (end == std::string::npos) {
			end = path.size ();
		}
		std::string part = path.substr (start, end - start);
		if (part.empty () || part[0] == '.' || part[0] == ' ' || part[part.size () - 1] == '.' || part[part.size () - 1] == ' ') {
			return false;
		}
		for (size_t index = 0; index < part.size (); index ++) {
			char letter = part[index];
			if (!((letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9') ||
				(letter != 0 && ::strchr ("._- +()&", letter) != NULL))) {
				return false;
			}
		}

		std::string stem = part.substr (0, part.find ('.'));
		static const char *DEVICES[] = { "con", "prn", "aux", "nul" };
		for (int index = 0; index < 4; index ++) {
			if (::_stricmp (stem.c_str (), DEVICES[index]) == 0) {
				return false;
			}
		}
		if (stem.size () == 4 && (::_strnicmp (stem.c_str (), "com", 3) == 0 || ::_strnicmp (stem.c_str (), "lpt", 3) == 0)) {
			return false;
		}
		start = end + 1;
	}
	return true;
}


std::string
Quote_Argument (const std::string &text)
{
	std::string result = "\"";
	int slashes = 0;
	for (size_t index = 0; index < text.size (); index ++) {
		if (text[index] == '\\') {
			slashes ++;
			continue;
		}
		if (text[index] == '"') {
			result.append (slashes * 2 + 1, '\\');
		} else {
			result.append (slashes, '\\');
		}
		slashes = 0;
		result += text[index];
	}
	result.append (slashes * 2, '\\');
	return result + "\"";
}


bool
Read_Release
(
	const std::string &	envelope,
	const KeyStruct *		keys,
	int						key_count,
	ReleaseStruct &		release,
	std::string &			error
)
{
	release = ReleaseStruct ();

	AJson root;
	std::string json_error;
	if (envelope.size () > MAX_ENVELOPE || !AJson::Parse (envelope, root, json_error) || !root.Is_Object ()) {
		error = "the answer is not a release description";
		return false;
	}
	if (root.Get_Number ("format") != 1) {
		error = "the new version can't be installed by this editor; download it from the website";
		return false;
	}

	std::string manifest;
	const AJson *signatures = root.Get ("signatures");
	bool good = false;
	if (Decode_Base64 (root.Get_String ("manifest"), manifest) && signatures != NULL && signatures->Is_Array ()) {
		for (size_t index = 0; index < signatures->Items.size () && index < 8 && !good; index ++) {
			const AJson &item = signatures->Items[index];
			std::string signature;
			if (!Decode_Base64 (item.Get_String ("value"), signature)) {
				continue;
			}
			for (int key = 0; key < key_count && !good; key ++) {
				std::string public_key;
				good = keys[key].Name != NULL && item.Get_String ("key") == keys[key].Name &&
					Decode_Base64 (keys[key].PublicKey, public_key) && Verify_Signature (manifest, signature, public_key);
			}
		}
	}
	if (!good) {
		error = "the release is not signed by the makers of this editor, so it was refused";
		return false;
	}

	AJson info;
	if (!AJson::Parse (manifest, info, json_error) || !info.Is_Object () || info.Get_String ("product") != PRODUCT) {
		error = "the release description is not for this editor";
		return false;
	}
	release.Version	= info.Get_String ("version");
	release.Released	= info.Get_String ("released");
	release.Notes		= info.Get_String ("notes");

	const AJson *files = info.Get ("files");
	bool has_program = false;
	double total = 0;
	std::set<std::string> seen;
	bool valid = Is_Version (release.Version) && files != NULL && files->Is_Array () && files->Items.size () <= MAX_FILES;
	for (size_t index = 0; valid && index < files->Items.size (); index ++) {
		const AJson &item = files->Items[index];
		FileStruct file;
		file.Path	= item.Get_String ("path");
		file.Sha256	= item.Get_String ("sha256");
		double size	= item.Get_Number ("size", -1);
		total			+= size;

		std::string lower = file.Path;
		for (size_t pos = 0; pos < lower.size (); pos ++) {
			lower[pos] = (char)::tolower ((unsigned char)lower[pos]);
		}
		valid = Is_Safe_Path (file.Path) && size >= 0 && size <= MAX_FILE && total <= MAX_TOTAL && file.Sha256.size () == 64 &&
			file.Sha256.find_first_not_of ("0123456789abcdef") == std::string::npos && seen.insert (lower).second;
		file.Size	= valid ? (unsigned int)size : 0;
		has_program = has_program || file.Path == PROGRAM_NAME;
		release.Files.push_back (file);
	}
	if (!valid || !has_program) {
		release = ReleaseStruct ();
		error = "the release description has a mistake in it";
		return false;
	}
	return true;
}


ProgressClass::ProgressClass (void)
	:	Done (0), Total (0), Cancelled (0), Active (NULL)
{
	::InitializeCriticalSection (&Lock);
}


ProgressClass::~ProgressClass (void)
{
	::DeleteCriticalSection (&Lock);
}


void
ProgressClass::Reset (void)
{
	Done = Total = 0;
	Cancelled = 0;
}


void
ProgressClass::Cancel (void)
{
	::EnterCriticalSection (&Lock);
	Cancelled = 1;
	if (Active != NULL) {
		::WinHttpCloseHandle ((HINTERNET)Active);
		Active = NULL;
	}
	::LeaveCriticalSection (&Lock);
}


bool
ProgressClass::Begin_Request (void *request)
{
	::EnterCriticalSection (&Lock);
	bool go = (Cancelled == 0);
	if (go) {
		Active = request;
	}
	::LeaveCriticalSection (&Lock);
	if (!go) {
		::WinHttpCloseHandle ((HINTERNET)request);
	}
	return go;
}


void
ProgressClass::End_Request (void *request)
{
	::EnterCriticalSection (&Lock);
	if (Active == request) {
		::WinHttpCloseHandle ((HINTERNET)request);
		Active = NULL;
	}
	::LeaveCriticalSection (&Lock);
}


bool
Download
(
	const std::string &	url,
	const char *			user_agent,
	size_t					max_size,
	ProgressClass &		progress,
	int &						status,
	std::string &			reply,
	std::string &			error
)
{
	status = 0;
	reply.clear ();

	std::vector<WCHAR> wide_url (url.size () + 1, 0);
	WCHAR wide_agent[128] = { 0 };
	::MultiByteToWideChar (CP_UTF8, 0, url.c_str (), -1, &wide_url[0], (int)wide_url.size ());
	::MultiByteToWideChar (CP_UTF8, 0, user_agent, -1, wide_agent, 127);

	WCHAR host[256] = { 0 };
	URL_COMPONENTS parts;
	::memset (&parts, 0, sizeof (parts));
	parts.dwStructSize		= sizeof (parts);
	parts.lpszHostName		= host;
	parts.dwHostNameLength	= 256;
	parts.dwUrlPathLength	= (DWORD)-1;
	if (!::WinHttpCrackUrl (&wide_url[0], 0, 0, &parts)) {
		error = "not a web address: " + url;
		return false;
	}

	HINTERNET session = ::WinHttpOpen (wide_agent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
		WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (session == NULL) {
		session = ::WinHttpOpen (wide_agent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
			WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	}
	HINTERNET connection = (session != NULL) ? ::WinHttpConnect (session, host, parts.nPort, 0) : NULL;
	HINTERNET request = (connection != NULL) ? ::WinHttpOpenRequest (connection, L"GET", parts.lpszUrlPath, NULL,
		WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, (parts.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0) : NULL;

	DWORD code = ::GetLastError ();
	bool ok = false;
	bool too_big = false;
	if (request != NULL) {
		DWORD disable = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
		::WinHttpSetOption (request, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof (disable));
		::WinHttpSetTimeouts (request, 15000, 15000, 30000, 30000);

		if (progress.Begin_Request (request)) {
			ok = ::WinHttpSendRequest (request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) != FALSE &&
				::WinHttpReceiveResponse (request, NULL) != FALSE;
			if (ok) {
				DWORD value = 0;
				DWORD size = sizeof (value);
				::WinHttpQueryHeaders (request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
					&value, &size, WINHTTP_NO_HEADER_INDEX);
				status = (int)value;
			}

			std::vector<char> buffer (64 * 1024);
			while (ok) {
				DWORD read = 0;
				if (!::WinHttpReadData (request, &buffer[0], (DWORD)buffer.size (), &read)) {
					ok = false;
				} else if (read == 0) {
					break;
				} else if (reply.size () + read > max_size && status == 200) {
					too_big = true;
					ok = false;
				} else if (status == 200) {
					reply.append (&buffer[0], read);
					::InterlockedExchangeAdd (&progress.Done, (LONG)read);
				} else {
					break;
				}
			}
			code = ::GetLastError ();
			progress.End_Request (request);
		}
	}
	if (connection != NULL) {
		::WinHttpCloseHandle (connection);
	}
	if (session != NULL) {
		::WinHttpCloseHandle (session);
	}

	if (progress.Is_Cancelled ()) {
		error = "cancelled";
		return false;
	}
	if (!ok) {
		error = too_big ? std::string ("the server sent more than expected") : "the update server could not be reached: " + Windows_Error (code);
	}
	return ok;
}


bool
Check
(
	const std::string &	address,
	const char *			user_agent,
	const KeyStruct *		keys,
	int						key_count,
	ProgressClass &		progress,
	bool &					found,
	ReleaseStruct &		release,
	std::string &			error
)
{
	found = false;
	int status = 0;
	std::string reply;
	if (!Download (address + "/latest.json", user_agent, MAX_ENVELOPE, progress, status, reply, error)) {
		return false;
	}
	if (status == 404) {
		return true;
	}
	if (status != 200) {
		char text[96];
		::sprintf_s (text, "the update server answered with status %d; try again later", status);
		error = text;
		return false;
	}
	found = Read_Release (reply, keys, key_count, release, error);
	return found;
}


InstallerClass::InstallerClass (const std::string &exe_path)
	:	ExePath (exe_path), Mutex (NULL)
{
	size_t slash = ExePath.find_last_of ("\\/");
	Folder		= (slash == std::string::npos) ? std::string () : ExePath.substr (0, slash + 1);
	StatePath	= ExePath + ".update-state";
}


InstallerClass::~InstallerClass (void)
{
	Unlock ();
}


bool
InstallerClass::Lock (void)
{
	if (Mutex != NULL) {
		return true;
	}
	std::string lower = ExePath;
	::CharLowerBuffA (&lower[0], (DWORD)lower.size ());
	std::string name = "Local\\RenegadeLevelEditorUpdate-" + Sha256_Hex (lower.data (), lower.size ()).substr (0, 32);

	Mutex = ::CreateMutexA (NULL, FALSE, name.c_str ());
	if (Mutex != NULL && ::GetLastError () == ERROR_ALREADY_EXISTS) {
		::CloseHandle (Mutex);
		Mutex = NULL;
	}
	return Mutex != NULL;
}


void
InstallerClass::Unlock (void)
{
	if (Mutex != NULL) {
		::CloseHandle (Mutex);
		Mutex = NULL;
	}
}


std::string
InstallerClass::Target (const std::string &path) const
{
	if (path == PROGRAM_NAME) {
		return ExePath;
	}
	std::string result = Folder + path;
	for (size_t index = Folder.size (); index < result.size (); index ++) {
		if (result[index] == '/') {
			result[index] = '\\';
		}
	}
	return result;
}


bool
InstallerClass::Write_State (const char *state)
{
	std::string text = std::string ("state=") + state + "\r\nversion=" + Version + "\r\nfrom=" + FromVersion + "\r\n";
	for (size_t index = 0; index < Files.size (); index ++) {
		text += "file=" + Files[index].Path + "\r\n";
	}

	std::string error;
	return Write_File (StatePath + "-new", text, error) &&
		::MoveFileExA ((StatePath + "-new").c_str (), StatePath.c_str (), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}


bool
InstallerClass::Read_State (std::string &state)
{
	state.clear ();
	Files.clear ();
	Version.clear ();
	FromVersion.clear ();
	FILE *file = ::fopen (StatePath.c_str (), "rb");
	if (file == NULL) {
		return false;
	}
	char line[512];
	while (::fgets (line, sizeof (line), file) != NULL) {
		std::string text = line;
		while (!text.empty () && (text[text.size () - 1] == '\r' || text[text.size () - 1] == '\n')) {
			text.erase (text.size () - 1);
		}
		size_t equals = text.find ('=');
		if (equals == std::string::npos) {
			continue;
		}
		std::string name = text.substr (0, equals);
		std::string value = text.substr (equals + 1);
		if (name == "state") {
			state = value;
		} else if (name == "version" && Is_Version (value)) {
			Version = value;
		} else if (name == "from" && Is_Version (value)) {
			FromVersion = value;
		} else if (name == "file" && Is_Safe_Path (value)) {
			FileStruct entry;
			entry.Path = value;
			entry.Size = 0;
			Files.push_back (entry);
		}
	}
	::fclose (file);
	return true;
}


bool
InstallerClass::Stage
(
	const std::string &		address,
	const char *				user_agent,
	const ReleaseStruct &	release,
	const std::string &		from_version,
	ProgressClass &			progress,
	std::string &				error
)
{
	if (!Lock ()) {
		error = "another editor started from this folder is updating it";
		return false;
	}

	if (Exists (StatePath)) {
		error = "an earlier update is still being finished; start the editor again and retry";
		return false;
	}

	Version		= release.Version;
	FromVersion	= from_version;
	Files.clear ();
	FileStruct program;
	bool have_program = false;
	double total = 0;
	for (size_t index = 0; index < release.Files.size (); index ++) {
		const FileStruct &file = release.Files[index];
		std::string installed;
		if (Sha256_File (Target (file.Path), installed) && installed == file.Sha256) {
			continue;
		}
		total += file.Size;
		if (file.Path == PROGRAM_NAME) {
			program = file;
			have_program = true;
		} else {
			Files.push_back (file);
		}
	}
	if (have_program) {
		Files.push_back (program);
	}
	::InterlockedExchange (&progress.Done, 0);
	::InterlockedExchange (&progress.Total, (LONG)total);

	if (!Write_State ("staged")) {
		Files.clear ();
		error = "the editor's folder can't be written to (" + Folder + "). Move the editor to a folder of your own, or download the new version from the website";
		return false;
	}

	for (size_t index = 0; index < Files.size (); index ++) {
		const FileStruct &file = Files[index];
		int status = 0;
		std::string data;
		bool ok = Download (address + "/files/" + file.Sha256, user_agent, file.Size, progress, status, data, error);
		if (ok && status != 200) {
			char text[64];
			::sprintf_s (text, " could not be downloaded (status %d)", status);
			error = file.Path + text;
			ok = false;
		}
		if (ok && (data.size () != file.Size || Sha256_Hex (data.data (), data.size ()) != file.Sha256)) {
			error = file.Path + " did not arrive as it was released, so the update was refused";
			ok = false;
		}
		if (ok) {
			std::string path = Target (file.Path);
			for (size_t pos = path.find ('\\', Folder.size ()); pos != std::string::npos; pos = path.find ('\\', pos + 1)) {
				::CreateDirectoryA (path.substr (0, pos).c_str (), NULL);
			}
			ok = Write_File (path + NEW_SUFFIX, data, error);
		}
		if (!ok) {
			Discard ();
			Unlock ();
			return false;
		}
	}
	return true;
}


void
InstallerClass::Discard (void)
{
	for (size_t index = 0; index < Files.size (); index ++) {
		Remove_File (Target (Files[index].Path) + NEW_SUFFIX);
	}
	Files.clear ();
	Remove_File (StatePath);
}


void
InstallerClass::Undo (void)
{
	bool all = true;
	for (size_t index = Files.size (); index > 0; index --) {
		std::string target = Target (Files[index - 1].Path);
		if (Exists (target + OLD_SUFFIX)) {
			all = ::MoveFileExA ((target + OLD_SUFFIX).c_str (), target.c_str (), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE && all;
		}
		Remove_File (target + NEW_SUFFIX);
	}
	if (all) {
		Remove_File (StatePath);
	}
}


bool
InstallerClass::Install (std::string &error)
{
	if (Files.empty ()) {
		error = "there is nothing to install";
		return false;
	}

	for (size_t index = 0; index < Files.size (); index ++) {
		std::string target = Target (Files[index].Path);
		std::string hash;
		if (!Sha256_File (target + NEW_SUFFIX, hash) || hash != Files[index].Sha256) {
			error = Files[index].Path + " was changed or removed after it was downloaded";
			Discard ();
			return false;
		}
		if (!Remove_File (target + OLD_SUFFIX)) {
			error = target + OLD_SUFFIX + " is in the way: " + Windows_Error (::GetLastError ());
			Discard ();
			return false;
		}
	}
	if (!Write_State ("installing")) {
		error = "the editor's folder can't be written to";
		Discard ();
		return false;
	}

	for (size_t index = 0; index < Files.size (); index ++) {
		std::string target = Target (Files[index].Path);
		bool ok = true;
		if (Exists (target)) {

			ok = ::MoveFileExA (target.c_str (), (target + OLD_SUFFIX).c_str (), MOVEFILE_WRITE_THROUGH) != FALSE;
		}
		ok = ok && ::MoveFileExA ((target + NEW_SUFFIX).c_str (), target.c_str (), MOVEFILE_WRITE_THROUGH) != FALSE;
		if (!ok) {
			error = target + " could not be replaced: " + Windows_Error (::GetLastError ());
			Undo ();
			return false;
		}
	}
	Write_State ("installed");
	return true;
}


static void
Remove_Old_Backups (const std::string &backup_folder, const std::string &keep, const std::string &below)
{
	std::string folder = backup_folder + "\\" + below;
	WIN32_FIND_DATAA info;
	HANDLE find = ::FindFirstFileA ((folder + "*").c_str (), &info);
	if (find == INVALID_HANDLE_VALUE) {
		return ;
	}
	do {
		std::string name = info.cFileName;
		if (name == "." || name == ".." || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
			continue;
		}
		if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
			if (!below.empty () || (Is_Version (name) && name != keep)) {
				Remove_Old_Backups (backup_folder, keep, below + name + "\\");
				::RemoveDirectoryA ((folder + name).c_str ());
			}
		} else if (!below.empty ()) {
			Remove_File (folder + name);
		}
	} while (::FindNextFileA (find, &info));
	::FindClose (find);
}


InstallerClass::LEFTOVER
InstallerClass::Clean_Up (const std::string &backup_folder, std::string &version)
{
	version.clear ();
	if (!Exists (StatePath)) {
		return NOTHING;
	}
	if (!Lock ()) {
		return PENDING;
	}

	std::string state;
	Read_State (state);
	version = Version;
	LEFTOVER result = NOTHING;

	bool complete = (state == "installed");
	if (state == "installing" && !Files.empty () && Files.back ().Path == PROGRAM_NAME) {
		complete = Exists (ExePath) && Exists (ExePath + OLD_SUFFIX) && !Exists (ExePath + NEW_SUFFIX);
	}

	if (complete) {
		std::string folder = backup_folder + "\\" + (FromVersion.empty () ? std::string ("0.0") : FromVersion);
		::CreateDirectoryA (backup_folder.c_str (), NULL);
		::CreateDirectoryA (folder.c_str (), NULL);
		bool all = true;
		for (size_t index = 0; index < Files.size (); index ++) {
			std::string old = Target (Files[index].Path) + OLD_SUFFIX;
			if (!Exists (old)) {
				continue;
			}
			std::string backup = folder + "\\" + Files[index].Path;
			for (size_t pos = folder.size () + 1; pos < backup.size (); pos ++) {
				if (backup[pos] == '/') {
					backup[pos] = '\\';
					::CreateDirectoryA (backup.substr (0, pos).c_str (), NULL);
				}
			}

			bool copied = ::CopyFileA (old.c_str (), backup.c_str (), FALSE) != FALSE;
			all = copied && Remove_File (old) && all;
		}
		if (all) {
			Remove_File (StatePath);
			Remove_Old_Backups (backup_folder, FromVersion, "");
		}
		result = all ? UPDATED : PENDING;
	} else if (state == "installing") {
		Undo ();
		result = Exists (StatePath) ? PENDING : UNDONE;
	} else {
		Discard ();
	}
	Files.clear ();
	Unlock ();
	return result;
}

}
