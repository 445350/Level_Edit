// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "gitdatabase.h"
#include "assetpackagemgr.h"
#include "utils.h"
#include "wwstring.h"
#include "resource.h"
#include <vector>
#include <stdio.h>


static const char *GIT_SECTION = "Editor";


static CString
Settings_Key (void)
{
	CString key_name;
	key_name.Format ("Software\\Westwood Studios\\%s\\%s", ::AfxGetAppName (), GIT_SECTION);
	return key_name;
}


bool
GitDatabaseClass::Get_Setting (const char *name, bool default_value)
{
	DWORD value = default_value ? 1 : 0;
	DWORD size = sizeof (value);
	if (::RegGetValue (HKEY_CURRENT_USER, Settings_Key (), name, RRF_RT_REG_DWORD, NULL, &value, &size) != ERROR_SUCCESS) {
		return default_value;
	}
	return value != 0;
}


void
GitDatabaseClass::Set_Setting (const char *name, bool value)
{
	HKEY key = NULL;
	if (::RegCreateKeyEx (HKEY_CURRENT_USER, Settings_Key (), 0, NULL, 0, KEY_WRITE, NULL, &key, NULL) == ERROR_SUCCESS) {
		DWORD data = value ? 1 : 0;
		::RegSetValueEx (key, name, 0, REG_DWORD, (const BYTE *)&data, sizeof (data));
		::RegCloseKey (key);
	}
	return ;
}


CString
GitDatabaseClass::Get_Text_Setting (const char *name)
{
	char value[MAX_PATH * 2] = { 0 };
	DWORD size = sizeof (value);
	if (::RegGetValue (HKEY_CURRENT_USER, Settings_Key (), name, RRF_RT_REG_SZ, NULL, value, &size) != ERROR_SUCCESS) {
		return CString ();
	}
	return CString (value);
}


void
GitDatabaseClass::Set_Text_Setting (const char *name, const char *value)
{
	HKEY key = NULL;
	if (::RegCreateKeyEx (HKEY_CURRENT_USER, Settings_Key (), 0, NULL, 0, KEY_WRITE, NULL, &key, NULL) == ERROR_SUCCESS) {
		::RegSetValueEx (key, name, 0, REG_SZ, (const BYTE *)value, (DWORD)::lstrlen (value) + 1);
		::RegCloseKey (key);
	}
	return ;
}


std::string
GitDatabaseClass::Ssh_Command (void)
{
	CString key		= Get_Text_Setting ("GitSshKey");
	bool use_agent	= Get_Setting ("GitSshAgent", false);
	key.TrimLeft ();
	key.TrimRight ();
	if (key.IsEmpty () && !use_agent) {
		return std::string ();
	}

	std::string command = "ssh";
	if (use_agent) {

		char windows_dir[MAX_PATH] = { 0 };
		::GetWindowsDirectory (windows_dir, MAX_PATH);
		std::string system32 = std::string (windows_dir) + "\\System32\\OpenSSH\\ssh.exe";
		std::string sysnative = std::string (windows_dir) + "\\Sysnative\\OpenSSH\\ssh.exe";
		if (::GetFileAttributes (sysnative.c_str ()) != INVALID_FILE_ATTRIBUTES ||
			 ::GetFileAttributes (system32.c_str ()) != INVALID_FILE_ATTRIBUTES)
		{
			command = system32;
		}
	}

	for (size_t index = 0; index < command.size (); index ++) {
		if (command[index] == '\\') {
			command[index] = '/';
		}
	}

	command = "\"" + command + "\" -o BatchMode=yes";
	if (!key.IsEmpty ()) {
		std::string key_path = (LPCTSTR)key;
		for (size_t index = 0; index < key_path.size (); index ++) {
			if (key_path[index] == '\\') {
				key_path[index] = '/';
			}
		}
		command += " -o IdentitiesOnly=yes -i \"" + key_path + "\"";
	}

	return command;
}


bool
GitDatabaseClass::Is_Enabled (void)
{
	for (int index = 1; index < __argc; index ++) {
		if (::lstrcmpi (__argv[index], "-git-assets") == 0) {
			return true;
		}
	}
	return Get_Setting ("GitAssets", false);
}


GitDatabaseClass::GitDatabaseClass (void)
	:	m_Commit (Get_Setting ("GitCommit", true)),
		m_Locks (Get_Setting ("GitLocks", false))
{
	return ;
}


std::string
GitDatabaseClass::Quote (const std::string &text)
{
	std::string result = "\"";
	for (size_t index = 0; index < text.size (); index ++) {
		if (text[index] == '"') {
			result += "\\\"";
		} else {
			result += text[index];
		}
	}
	result += "\"";
	return result;
}


static std::string
Find_Git (void)
{
	static std::string _git;
	if (_git.empty ()) {
		_git = (LPCTSTR)::Find_Program ("git.exe");
	}
	static const char * const FOLDERS[][2] = {
		{ "ProgramW6432",			"\\Git\\cmd\\git.exe" },
		{ "ProgramFiles",			"\\Git\\cmd\\git.exe" },
		{ "ProgramFiles(x86)",	"\\Git\\cmd\\git.exe" },
		{ "LOCALAPPDATA",			"\\Programs\\Git\\cmd\\git.exe" },
	};
	for (int index = 0; index < sizeof (FOLDERS) / sizeof (FOLDERS[0]) && _git.empty (); index ++) {
		char folder[MAX_PATH] = { 0 };
		DWORD length = ::GetEnvironmentVariable (FOLDERS[index][0], folder, MAX_PATH);
		if (length > 0 && length < MAX_PATH && folder[1] == ':') {
			std::string path = std::string (folder) + FOLDERS[index][1];
			if (::GetFileAttributes (path.c_str ()) != INVALID_FILE_ATTRIBUTES) {
				_git = path;
			}
		}
	}
	return _git;
}


bool
GitDatabaseClass::Run_Git (const std::string &args, std::string *output, DWORD *exit_code, DWORD timeout_ms)
{
	std::string folder = m_RepoRoot.empty () ? std::string (AssetPackageMgrClass::Get_Current_Package_Path ()) : m_RepoRoot;
	std::string git = Find_Git ();
	if (git.empty ()) {
		if (output != NULL) {
			*output = "Git was not found. Install Git for Windows, or put its folder on the PATH.";
		}
		return false;
	}
	std::string command_line = "\"" + git + "\" -C " + Quote (folder) + " " + args;

	SECURITY_ATTRIBUTES security = { sizeof (security), NULL, TRUE };
	HANDLE read_pipe = NULL;
	HANDLE write_pipe = NULL;
	if (!::CreatePipe (&read_pipe, &write_pipe, &security, 0)) {
		return false;
	}
	::SetHandleInformation (read_pipe, HANDLE_FLAG_INHERIT, 0);

	STARTUPINFO startup = { sizeof (startup) };
	startup.dwFlags		= STARTF_USESTDHANDLES;
	startup.hStdOutput	= write_pipe;
	startup.hStdError		= write_pipe;
	startup.hStdInput		= NULL;

	PROCESS_INFORMATION process = { 0 };
	std::vector<char> buffer (command_line.begin (), command_line.end ());
	buffer.push_back (0);

	struct { const char *name; std::string value; } overrides[] = {
		{ "GIT_TERMINAL_PROMPT",	"0" },
		{ "GCM_INTERACTIVE",			"never" },
		{ "GIT_SSH_COMMAND",			Ssh_Command () },
	};
	const int override_count = sizeof (overrides) / sizeof (overrides[0]);
	std::string saved[override_count];
	bool had_value[override_count];
	for (int index = 0; index < override_count; index ++) {
		char value[2048] = { 0 };
		DWORD length = ::GetEnvironmentVariable (overrides[index].name, value, sizeof (value));
		had_value[index] = (length > 0 && length < sizeof (value));
		saved[index] = had_value[index] ? value : "";
		if (!overrides[index].value.empty ()) {
			::SetEnvironmentVariable (overrides[index].name, overrides[index].value.c_str ());
		}
	}

	BOOL started = ::CreateProcess (git.c_str (), &buffer[0], NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &startup, &process);

	for (int index = 0; index < override_count; index ++) {
		::SetEnvironmentVariable (overrides[index].name, had_value[index] ? saved[index].c_str () : NULL);
	}
	::CloseHandle (write_pipe);
	if (!started) {
		::CloseHandle (read_pipe);
		return false;
	}

	std::string text;
	char chunk[4096];
	DWORD read = 0;
	DWORD start = ::GetTickCount ();
	for (;;) {
		DWORD available = 0;
		if (::PeekNamedPipe (read_pipe, NULL, 0, NULL, &available, NULL) && available > 0) {
			if (::ReadFile (read_pipe, chunk, sizeof (chunk), &read, NULL) && read > 0) {
				text.append (chunk, read);
			}
			continue;
		}
		if (::WaitForSingleObject (process.hProcess, 20) == WAIT_OBJECT_0) {
			while (::PeekNamedPipe (read_pipe, NULL, 0, NULL, &available, NULL) && available > 0 &&
					 ::ReadFile (read_pipe, chunk, sizeof (chunk), &read, NULL) && read > 0)
			{
				text.append (chunk, read);
			}
			break;
		}
		if ((::GetTickCount () - start) > timeout_ms) {
			::TerminateProcess (process.hProcess, 1);
			text += "\n(git took too long and was stopped)";
			break;
		}
	}

	DWORD code = 1;
	::GetExitCodeProcess (process.hProcess, &code);
	::CloseHandle (process.hProcess);
	::CloseHandle (process.hThread);
	::CloseHandle (read_pipe);

	if (output != NULL) {
		*output = text;
	}
	if (exit_code != NULL) {
		*exit_code = code;
	}
	return code == 0;
}


bool
GitDatabaseClass::Relative_Path (LPCTSTR local_filename, std::string &relative)
{
	if (m_RepoRoot.empty () || local_filename == NULL) {
		return false;
	}

	char full[MAX_PATH] = { 0 };
	::GetFullPathName (local_filename, MAX_PATH, full, NULL);
	std::string path = full;
	for (size_t index = 0; index < path.size (); index ++) {
		if (path[index] == '\\') {
			path[index] = '/';
		}
	}

	std::string root = m_RepoRoot + "/";
	if (path.size () <= root.size () || ::_strnicmp (path.c_str (), root.c_str (), root.size ()) != 0) {
		return false;
	}

	relative = path.substr (root.size ());
	return true;
}


bool
GitDatabaseClass::Open_Database (LPCTSTR ini_filename, LPCTSTR username, LPCTSTR password)
{
	bool retval = MixFileDatabaseClass::Open_Database (ini_filename, username, password);

	std::string output;
	if (Run_Git ("rev-parse --show-toplevel", &output)) {
		while (!output.empty () && (output[output.size () - 1] == '\n' || output[output.size () - 1] == '\r')) {
			output.erase (output.size () - 1);
		}
		m_RepoRoot = output;

		CString message;
		message.Format ("Git asset tracking: %s is in the repository %s (commit on save: %s, locks: %s).\r\n",
			AssetPackageMgrClass::Get_Current_Package_Path (), m_RepoRoot.c_str (), m_Commit ? "on" : "off", m_Locks ? "on" : "off");
		::Output_Message (message);
	} else {
		CString message;
		message.Format ("Git asset tracking is on, but %s is not in a Git repository (or git.exe is not on the PATH). "
			"Files are saved as usual and not tracked.\r\n", AssetPackageMgrClass::Get_Current_Package_Path ());
		::Output_Message (message);
	}

	return retval;
}


bool
GitDatabaseClass::Add_File (LPCTSTR local_filename, LPCTSTR comment)
{
	return Check_In (local_filename, comment);
}


bool
GitDatabaseClass::Check_In (LPCTSTR local_filename, LPCTSTR comment)
{
	std::string relative;
	if (!Relative_Path (local_filename, relative) || ::GetFileAttributes (local_filename) == INVALID_FILE_ATTRIBUTES) {
		return true;
	}

	std::string output;
	if (!Run_Git ("add -- " + Quote (relative), &output)) {
		CString message;
		message.Format ("git add failed for %s: %s\r\n", relative.c_str (), output.c_str ());
		::Output_Message (message);
		return false;
	}

	if (m_Commit) {

		DWORD code = 0;
		Run_Git ("diff --cached --quiet -- " + Quote (relative), NULL, &code);
		if (code == 1) {
			std::string text = (comment != NULL && comment[0] != 0) ? comment : ("Level Editor: update " + relative);
			if (!Run_Git ("commit -q -m " + Quote (text) + " -- " + Quote (relative), &output)) {
				CString message;
				message.Format ("git commit failed for %s: %s\r\n", relative.c_str (), output.c_str ());
				::Output_Message (message);
				return false;
			}
		}
	}

	if (m_Locks) {
		Run_Git ("lfs unlock " + Quote (relative));
	}

	return true;
}


bool
GitDatabaseClass::Check_Out (LPCTSTR local_filename, bool get_locally)
{
	if (get_locally && ::GetFileAttributes (local_filename) == INVALID_FILE_ATTRIBUTES) {
		MixFileDatabaseClass::Get (local_filename);
	}

	std::string relative;
	if (!m_Locks || !Relative_Path (local_filename, relative)) {
		return true;
	}

	std::string output;
	if (Run_Git ("lfs lock " + Quote (relative), &output)) {
		return true;
	}

	if (Get_File_Status (local_filename) == CHECKED_OUT_TO_ME) {
		return true;
	}

	CString message;
	message.Format ("Could not lock %s with Git LFS: %s\r\n", relative.c_str (), output.c_str ());
	::Output_Message (message);
	return false;
}


bool
GitDatabaseClass::Undo_Check_Out (LPCTSTR local_filename)
{
	std::string relative;
	if (m_Locks && Relative_Path (local_filename, relative)) {
		Run_Git ("lfs unlock " + Quote (relative));
	}
	return true;
}


bool
GitDatabaseClass::Retry_Check_Out (LPCTSTR local_filename, int attempts, int delay)
{
	for (int attempt = 0; attempt < attempts; attempt ++) {
		if (Check_Out (local_filename, true)) {
			return true;
		}
		::Sleep (delay);
	}
	return false;
}


bool
GitDatabaseClass::Retry_Check_In (LPCTSTR local_filename, int attempts, int delay)
{
	for (int attempt = 0; attempt < attempts; attempt ++) {
		if (Check_In (local_filename)) {
			return true;
		}
		::Sleep (delay);
	}
	return false;
}


AssetDatabaseClass::FILE_STATUS
GitDatabaseClass::Get_File_Status (LPCTSTR local_filename, StringClass *checked_out_user_name)
{
	std::string relative;
	if (!m_Locks || !Relative_Path (local_filename, relative)) {
		return CHECKED_OUT_TO_ME;
	}

	std::string output;
	if (!Run_Git ("lfs locks --verify --json --path=" + Quote (relative), &output)) {
		return UNKNOWN;
	}

	size_t ours = output.find ("\"ours\":[");
	size_t theirs = output.find ("\"theirs\":[");
	if (ours != std::string::npos && output.compare (ours + 8, 1, "]") != 0) {
		return CHECKED_OUT_TO_ME;
	}
	if (theirs != std::string::npos && output.compare (theirs + 10, 1, "]") != 0) {
		if (checked_out_user_name != NULL) {
			size_t name = output.find ("\"name\":\"", theirs);
			if (name != std::string::npos) {
				name += 8;
				size_t end = output.find ('"', name);
				*checked_out_user_name = output.substr (name, end - name).c_str ();
			}
		}
		return CHECKED_OUT;
	}

	return NOT_CHECKED_OUT;
}


static std::string
Trim (const std::string &text)
{
	size_t first = text.find_first_not_of (" \t\r\n");
	size_t last = text.find_last_not_of (" \t\r\n");
	return (first == std::string::npos) ? std::string () : text.substr (first, last - first + 1);
}


bool
GitDatabaseClass::Remote_Command (const char *operation, std::string &report)
{
	CString key = Get_Text_Setting ("GitSshKey");
	key.TrimLeft ();
	key.TrimRight ();
	if (!key.IsEmpty () && ::GetFileAttributes (key) == INVALID_FILE_ATTRIBUTES) {
		report = std::string ("The SSH key chosen in Tools > Editor Settings does not exist: ") + (LPCTSTR)key;
		return false;
	}

	GitDatabaseClass git;
	std::string output;
	if (!git.Run_Git ("rev-parse --show-toplevel", &output)) {
		report = "The mod package folder is not in a Git repository (or git is not installed).\n" + Trim (output);
		return false;
	}
	git.m_RepoRoot = Trim (output);

	std::string branch;
	if (!git.Run_Git ("symbolic-ref --short -q HEAD", &branch)) {
		branch.clear ();
	}
	branch = Trim (branch);

	std::string remote;
	if (branch.empty () || !git.Run_Git ("config --get " + Quote ("branch." + branch + ".remote"), &remote)) {
		remote.clear ();
	}
	remote = Trim (remote);
	if (remote.empty ()) {
		remote = "origin";
	}

	std::string url;
	if (!git.Run_Git ("remote get-url " + Quote (remote), &url)) {
		report = "The repository has no remote called " + remote + " to talk to (git remote add " + remote + " <url>).";
		return false;
	}
	url = Trim (url);

	bool is_ssh = (url.find ("://") == std::string::npos) ? (url.find (':') != std::string::npos && url.find (":\\") == std::string::npos && url.find (":/") != 1)
																		  : (url.compare (0, 6, "ssh://") == 0 || url.compare (0, 10, "git+ssh://") == 0);
	std::string how = is_ssh ? (Ssh_Command ().empty () ? "SSH, with your usual SSH keys" : "SSH, with the key from Editor Settings")
									 : "not SSH, so no SSH key is used";

	std::string args;
	DWORD timeout = 60000;
	if (::lstrcmpi (operation, "test") == 0) {
		args = "ls-remote --heads " + Quote (remote);
		timeout = 30000;
	} else if (::lstrcmpi (operation, "pull") == 0) {
		args = "pull --ff-only " + Quote (remote);
		timeout = 300000;
	} else if (::lstrcmpi (operation, "push") == 0) {
		if (branch.empty ()) {
			report = "There is no branch with commits to push yet.";
			return false;
		}
		args = "push " + Quote (remote) + " " + Quote (branch);
		timeout = 300000;
	} else {
		report = std::string ("unknown git operation ") + operation;
		return false;
	}

	DWORD exit_code = 1;
	bool ok = git.Run_Git (args, &output, &exit_code, timeout);
	output = Trim (output);

	report = std::string (ok ? "OK" : "Failed") + ": " + operation + " " + remote + " (" + url + ", " + how + ")";
	if (::lstrcmpi (operation, "test") == 0 && ok) {
		int heads = 0;
		for (size_t pos = output.find ("refs/heads/"); pos != std::string::npos; pos = output.find ("refs/heads/", pos + 1)) {
			heads ++;
		}
		char buffer[64];
		::sprintf (buffer, "\nThe remote answered with %d branch%s.", heads, heads == 1 ? "" : "es");
		report += buffer;
	} else if (!output.empty ()) {
		report += "\n" + output;
	}

	if (!ok && is_ssh && (output.find ("Permission denied") != std::string::npos ||
								 output.find ("passphrase") != std::string::npos ||
								 output.find ("Host key verification failed") != std::string::npos))
	{
		report += "\n\nThe editor cannot answer SSH questions.  Check the key in Tools > Editor Settings; "
					 "for a key with a passphrase, load it into the Windows SSH agent (ssh-add) and tick "
					 "\"Use the Windows SSH agent\"; for a new server, connect once with ssh from a command "
					 "prompt so its host key is saved.";
	}

	return ok;
}


void
GitDatabaseClass::Settings_Init (CWnd *dialog)
{
	dialog->SetDlgItemText (IDC_SET_GIT_SSHKEY, Get_Text_Setting ("GitSshKey"));
	dialog->CheckDlgButton (IDC_SET_GIT_AGENT, Get_Setting ("GitSshAgent", false) ? BST_CHECKED : BST_UNCHECKED);
	return ;
}


void
GitDatabaseClass::Settings_Save (CWnd *dialog)
{
	CString key;
	dialog->GetDlgItemText (IDC_SET_GIT_SSHKEY, key);
	key.TrimLeft ();
	key.TrimRight ();
	Set_Text_Setting ("GitSshKey", key);
	Set_Setting ("GitSshAgent", dialog->IsDlgButtonChecked (IDC_SET_GIT_AGENT) == BST_CHECKED);
	return ;
}


bool
GitDatabaseClass::Settings_Command (CWnd *dialog, UINT id)
{
	if (id == IDC_SET_GIT_SSHBROWSE) {
		char ssh_dir[MAX_PATH] = { 0 };
		::ExpandEnvironmentStrings ("%USERPROFILE%\\.ssh", ssh_dir, MAX_PATH);
		CFileDialog file_dialog (TRUE, NULL, NULL, OFN_HIDEREADONLY | OFN_FILEMUSTEXIST | OFN_EXPLORER,
										 "Private key files|*.*||", dialog);
		file_dialog.m_ofn.lpstrInitialDir = ssh_dir;
		file_dialog.m_ofn.lpstrTitle = "Choose your private SSH key (not the .pub file)";
		if (file_dialog.DoModal () == IDOK) {
			dialog->SetDlgItemText (IDC_SET_GIT_SSHKEY, file_dialog.GetPathName ());
		}
		return true;
	}

	if (id == IDC_SET_GIT_TEST) {

		CString old_key		= Get_Text_Setting ("GitSshKey");
		bool old_agent			= Get_Setting ("GitSshAgent", false);
		Settings_Save (dialog);

		CWaitCursor wait_cursor;
		std::string report;
		bool ok = Remote_Command ("test", report);

		Set_Text_Setting ("GitSshKey", old_key);
		Set_Setting ("GitSshAgent", old_agent);
		dialog->MessageBox (report.c_str (), "Git Connection", MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONEXCLAMATION));
		return true;
	}

	return false;
}
