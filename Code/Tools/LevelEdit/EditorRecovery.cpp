// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.



#include "stdafx.h"
#include <algorithm>
#include <map>
#include <set>
#include "editorrecovery.h"
#include "editorsafety.h"
#include "editorlevelfile.h"
#include "editorcollab.h"
#include "editorcommands.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "assetpackagemgr.h"
#include "definition.h"
#include "filemgr.h"
#include "filelocations.h"
#include "nodemgr.h"
#include "preset.h"
#include "presetmgr.h"
#include "realcrc.h"
#include "resource.h"
#include "utils.h"


static const char		PRESETS_FILE_MARK[8] = { 'L', 'E', 'P', 'R', 'E', 'S', '0', '1' };

enum { KEEP_COPIES = 20, KEEP_DAYS = 60 };

static std::set<uint32>		_Touched;
static unsigned				_PresetVersion = 0;

static RecoveryCopyStruct	_Recovered;
static bool						_LevelSaved = false;


void
EditorRecoveryClass::Preset_Touched (uint32 id)
{
	_Touched.insert (id);
	_PresetVersion ++;
	return ;
}


unsigned
EditorRecoveryClass::Get_Preset_Version (void)
{
	return _PresetVersion;
}


static void
Add_Number (std::string &data, uint32 number)
{
	data.append ((const char *)&number, sizeof (number));
	return ;
}


static bool
Take_Number (const std::string &data, size_t &position, uint32 &number)
{
	if (data.size () - position < sizeof (number)) {
		return false;
	}
	::memcpy (&number, data.data () + position, sizeof (number));
	position += sizeof (number);
	return true;
}


bool
EditorRecoveryClass::Save_Preset_Changes (LPCTSTR path)
{
	std::vector<std::pair<int, uint32> > order;
	for (std::set<uint32>::iterator id = _Touched.begin (); id != _Touched.end (); ++ id) {
		int depth = 0;
		PresetClass *preset = PresetMgrClass::Find_Preset (*id);
		if (preset != NULL && preset->Get_IsTemporary ()) {
			continue;
		}
		while (preset != NULL && depth < 100) {
			preset = preset->Get_Parent ();
			depth ++;
		}
		order.push_back (std::make_pair (depth, *id));
	}
	std::sort (order.begin (), order.end ());

	std::string body;
	Add_Number (body, (uint32)order.size ());
	for (size_t index = 0; index < order.size (); index ++) {
		std::string data;
		bool exists = EditorCollabClass::Get_Preset_Data (order[index].second, data);
		Add_Number (body, order[index].second);
		Add_Number (body, exists ? 1 : 0);
		Add_Number (body, (uint32)data.size ());
		body += data;
	}

	uint32 crc = CRC_Memory ((const unsigned char *)body.data (), (unsigned long)body.size (), 0);
	SafeSaveFileClass file (path, false);
	if (!file.Is_Open ()) {
		EditorSafetyClass::Report_File_Error ("create", path, file.Get_Error ());
		return false;
	}
	file.Write (PRESETS_FILE_MARK, sizeof (PRESETS_FILE_MARK));
	file.Write (&crc, sizeof (crc));
	file.Write (body.data (), (int)body.size ());
	return file.Commit ();
}


bool
EditorRecoveryClass::Load_Preset_Changes (LPCTSTR path, int &count, CString &why)
{
	count = 0;
	why = "the copy of the changed presets is damaged";

	std::string data;
	FILE *file = ::fopen (path, "rb");
	if (file == NULL) {
		why = "the copy of the changed presets can't be read";
		return false;
	}
	char buffer[16384];
	for (size_t read = 0; (read = ::fread (buffer, 1, sizeof (buffer), file)) > 0; ) {
		data.append (buffer, read);
	}
	::fclose (file);

	size_t position = sizeof (PRESETS_FILE_MARK);
	uint32 crc = 0;
	uint32 total = 0;
	if (data.size () < position || ::memcmp (data.data (), PRESETS_FILE_MARK, position) != 0 || !Take_Number (data, position, crc) ||
		CRC_Memory ((const unsigned char *)data.data () + position, (unsigned long)(data.size () - position), 0) != crc ||
		!Take_Number (data, position, total))
	{
		return false;
	}

	int bad = 0;
	for (uint32 index = 0; index < total; index ++) {
		uint32 id = 0;
		uint32 exists = 0;
		uint32 size = 0;
		if (!Take_Number (data, position, id) || !Take_Number (data, position, exists) || !Take_Number (data, position, size) ||
			size > data.size () - position)
		{
			break;
		}
		std::string one = data.substr (position, size);
		position += size;
		if (EditorCollabClass::Set_Preset_Data (id, exists != 0, one)) {
			count ++;
		} else {
			bad ++;
		}
	}
	EditorCollabClass::Preset_Data_Done ();

	if (bad > 0) {
		why.Format ("%d of the changed presets could not be brought back", bad);
	}
	return (bad == 0);
}


CString
RecoveryCopyStruct::Describe_Level (void) const
{
	if (!Level.IsEmpty ()) {
		return ::Get_Filename_From_Path (Level);
	}
	return HasLevel ? "(never saved)" : "(none)";
}


CString
RecoveryCopyStruct::Describe_Time (void) const
{
	FILETIME local_time;
	SYSTEMTIME time;
	::FileTimeToLocalFileTime (&Time, &local_time);
	::FileTimeToSystemTime (&local_time, &time);
	CString text;
	text.Format ("%04d-%02d-%02d %02d:%02d", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute);
	return text;
}


CString
RecoveryCopyStruct::Describe_Contents (void) const
{
	return (HasLevel && HasPresets) ? "Level and changed presets" : (HasLevel ? "Level" : "Changed presets");
}


void
EditorRecoveryClass::Write_Info
(
	LPCTSTR			info_path,
	unsigned long	pid,
	LPCTSTR			package,
	LPCTSTR			level,
	LPCTSTR			autosave,
	LPCTSTR			presets
)
{
	FILE *file = ::fopen (info_path, "wt");
	if (file != NULL) {
		char exe_path[MAX_PATH] = { 0 };
		::GetModuleFileName (NULL, exe_path, MAX_PATH);
		::fprintf (file, "pid=%lu\n", pid);
		::fprintf (file, "exe=%s\n", exe_path);
		::fprintf (file, "package=%s\n", package);
		::fprintf (file, "level=%s\n", level);
		::fprintf (file, "autosave=%s\n", autosave);
		::fprintf (file, "presets=%s\n", presets);
		::fclose (file);
	}

	return ;
}


static CString
Read_Text (LPCTSTR path)
{
	char buffer[4096] = { 0 };
	FILE *file = ::fopen (path, "rt");
	if (file != NULL) {
		buffer[::fread (buffer, 1, sizeof (buffer) - 1, file)] = 0;
		::fclose (file);
	}
	return buffer;
}


static bool
File_Exists (LPCTSTR path)
{
	return path[0] != 0 && ::GetFileAttributes (path) != INVALID_FILE_ATTRIBUTES;
}


static bool
Fill_Times (RecoveryCopyStruct &copy)
{
	WIN32_FILE_ATTRIBUTE_DATA info;
	::memset (&copy.Time, 0, sizeof (copy.Time));
	copy.HasLevel = (::GetFileAttributesEx (copy.Level_Path (), GetFileExInfoStandard, &info) != FALSE);
	if (copy.HasLevel) {
		copy.Time = info.ftLastWriteTime;
	}
	copy.HasPresets = (::GetFileAttributesEx (copy.Presets_Path (), GetFileExInfoStandard, &info) != FALSE);
	if (copy.HasPresets && ::CompareFileTime (&info.ftLastWriteTime, &copy.Time) > 0) {
		copy.Time = info.ftLastWriteTime;
	}
	return copy.HasLevel || copy.HasPresets;
}


bool
EditorRecoveryClass::Take_Session (const CString &text, RecoveryCopyStruct &copy)
{
	CString autosave	= Read_Session_Value (text, "autosave");
	CString presets	= Read_Session_Value (text, "presets");
	bool has_level		= File_Exists (autosave);
	bool has_presets	= File_Exists (presets);
	if (!has_level && !has_presets) {
		return false;
	}

	copy.Package	= Read_Session_Value (text, "package");
	copy.Level		= Read_Session_Value (text, "level");

	CString old_path = has_level ? autosave : presets;
	WIN32_FILE_ATTRIBUTE_DATA info = { 0 };
	::GetFileAttributesEx (old_path, GetFileExInfoStandard, &info);
	FILETIME local_time;
	SYSTEMTIME time;
	::FileTimeToLocalFileTime (&info.ftLastWriteTime, &local_time);
	::FileTimeToSystemTime (&local_time, &time);

	CString name = copy.Level.IsEmpty () ? CString ("untitled") : CString (::Get_Filename_From_Path (copy.Level));
	int dot = name.ReverseFind ('.');
	if (dot > 0) {
		name = name.Left (dot);
	}
	CString base;
	base.Format ("%s\\%s-%04d%02d%02d-%02d%02d%02d", (LPCTSTR)::Strip_Filename_From_Path (old_path), (LPCTSTR)name,
		time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
	copy.Base = base;
	for (int number = 2; File_Exists (copy.Level_Path ()) || File_Exists (copy.Presets_Path ()); number ++) {
		copy.Base.Format ("%s-%d", (LPCTSTR)base, number);
	}

	CString old_level_info = autosave.Left (autosave.ReverseFind ('.')) + ".txt";
	CString old_presets_info = presets.Left (presets.ReverseFind ('.')) + ".txt";
	if (has_level && ::MoveFile (autosave, copy.Level_Path ())) {
		::DeleteFile (old_level_info);
		::DeleteFile (autosave + ".bak");
	}
	if (has_presets && ::MoveFile (presets, copy.Presets_Path ())) {
		::DeleteFile (old_presets_info);
	}
	Write_Info (copy.Info_Path (), 0, copy.Package, copy.Level, has_level ? (LPCTSTR)copy.Level_Path () : "", has_presets ? (LPCTSTR)copy.Presets_Path () : "");
	return Fill_Times (copy);
}


static bool
Is_Newer (const RecoveryCopyStruct &a, const RecoveryCopyStruct &b)
{
	return ::CompareFileTime (&a.Time, &b.Time) > 0;
}


void
EditorRecoveryClass::Get_Copies (std::vector<RecoveryCopyStruct> &copies)
{
	copies.clear ();
	CString folder = EditorSafetyClass::Get_User_Folder ("Recovery");

	WIN32_FIND_DATA package_data;
	HANDLE packages = ::FindFirstFile (folder + "\\*.*", &package_data);
	if (packages == INVALID_HANDLE_VALUE) {
		return ;
	}
	do {
		CString package = package_data.cFileName;
		if ((package_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || package == "." || package == "..") {
			continue;
		}

		std::map<CString, bool> bases;
		const char * const extensions[] = { ".lvl", ".presets" };
		for (int kind = 0; kind < 2; kind ++) {
			WIN32_FIND_DATA file_data;
			HANDLE files = ::FindFirstFile (folder + "\\" + package + "\\*" + extensions[kind], &file_data);
			if (files != INVALID_HANDLE_VALUE) {
				do {
					CString name = file_data.cFileName;
					name = name.Left (name.ReverseFind ('.'));
					bases[folder + "\\" + package + "\\" + name] = true;
				} while (::FindNextFile (files, &file_data));
				::FindClose (files);
			}
		}

		for (std::map<CString, bool>::iterator item = bases.begin (); item != bases.end (); ++ item) {
			RecoveryCopyStruct copy;
			copy.Base = item->first;
			copy.Package = package;

			DWORD pid = 0;
			CString exe;
			if (File_Exists (copy.Info_Path ())) {
				CString text = Read_Text (copy.Info_Path ());
				copy.Level = Read_Session_Value (text, "level");
				pid = (DWORD)::strtoul (Read_Session_Value (text, "pid"), NULL, 10);
				exe = Read_Session_Value (text, "exe");
			} else {
				CString name = copy.Base.Mid (copy.Base.ReverseFind ('\\') + 1);
				int dash = name.ReverseFind ('-');
				if (dash > 0) {
					pid = (DWORD)::strtoul (name.Mid (dash + 1), NULL, 10);
					name = name.Left (dash);
				}
				if (name != "untitled") {
					copy.Level = name + ".lvl";
				}
			}
			if (pid != 0 && (pid == ::GetCurrentProcessId () || Is_Process_Running (pid, exe))) {
				continue;
			}
			if (Fill_Times (copy)) {
				copies.push_back (copy);
			}
		}
	} while (::FindNextFile (packages, &package_data));
	::FindClose (packages);

	std::sort (copies.begin (), copies.end (), Is_Newer);
	return ;
}


void
EditorRecoveryClass::Delete_Copy (const RecoveryCopyStruct &copy)
{
	if (!copy.Base.IsEmpty ()) {
		::DeleteFile (copy.Level_Path ());
		::DeleteFile (copy.Level_Path () + ".bak");
		::DeleteFile (copy.Presets_Path ());
		::DeleteFile (copy.Info_Path ());
	}
	return ;
}


void
EditorRecoveryClass::Clean_Up (const std::vector<CString> &keep_bases)
{
	std::vector<RecoveryCopyStruct> copies;
	Get_Copies (copies);

	FILETIME now_time;
	::GetSystemTimeAsFileTime (&now_time);
	ULONGLONG now = ((ULONGLONG)now_time.dwHighDateTime << 32) | now_time.dwLowDateTime;

	int deleted = 0;
	for (size_t index = 0; index < copies.size (); index ++) {
		ULONGLONG saved = ((ULONGLONG)copies[index].Time.dwHighDateTime << 32) | copies[index].Time.dwLowDateTime;
		bool old = (now > saved) && (now - saved) / 10000000 / 86400 >= KEEP_DAYS;
		bool keep = (std::find (keep_bases.begin (), keep_bases.end (), copies[index].Base) != keep_bases.end ());
		if (!keep && (old || index >= KEEP_COPIES)) {
			Delete_Copy (copies[index]);
			deleted ++;
		}
	}
	if (deleted > 0) {
		CString message;
		message.Format ("Deleted %d old recovery copies (they are kept for %d days, the newest %d at most).\r\n", deleted, KEEP_DAYS, KEEP_COPIES);
		::Output_Message (message);
	}
	return ;
}


bool
EditorRecoveryClass::Recover (const RecoveryCopyStruct &given, CString &message)
{
	RecoveryCopyStruct copy = given;
	CLevelEditDoc *doc = ::Get_Current_Document ();
	if (doc == NULL || !Fill_Times (copy)) {
		message = "This recovery copy is no longer there.";
		return false;
	}
	CString package = AssetPackageMgrClass::Get_Current_Package ();
	if (copy.Package.CompareNoCase (package.IsEmpty () ? CString ("default") : package) != 0 && !(copy.Package.IsEmpty () && package.IsEmpty ())) {
		message = "This copy belongs to the mod package " + copy.Package + ". Start the Level Editor with that package to recover it.";
		return false;
	}

	CString why;
	if (copy.HasLevel) {
		std::vector<char> bytes;
		if (!EditorLevelFileClass::Read (copy.Level_Path (), bytes, why)) {
			message = EditorLevelFileClass::Describe (copy.Level_Path (), why);
			return false;
		}
	}

	CString note;
	int presets = 0;
	if (copy.HasPresets) {
		if (copy.HasLevel) {
			doc->OnNewDocument ();
		}
		if (!Load_Preset_Changes (copy.Presets_Path (), presets, why)) {
			note = "\nHowever, " + why + ".";
			if (!copy.HasLevel && presets == 0) {
				message = CString ("Nothing was recovered: ") + why + ".";
				return false;
			}
		}
	}

	if (copy.HasLevel) {

		CString level = copy.Level;
		WIN32_FILE_ATTRIBUTE_DATA info;
		bool own_name = !level.IsEmpty () && level.Find ('\\') >= 0 &&
			::GetFileAttributesEx (level, GetFileExInfoStandard, &info) && ::CompareFileTime (&info.ftLastWriteTime, &copy.Time) <= 0;
		if (!own_name) {
			CString name = level.IsEmpty () ? CString ("untitled") : CString (::Get_Filename_From_Path (level));
			int dot = name.ReverseFind ('.');
			if (dot > 0) {
				name = name.Left (dot);
			}
			CString date = copy.Describe_Time ();
			date.Remove ('-');
			date.Remove (':');
			date.Replace (' ', '-');
			CString folder = ::Get_File_Mgr ()->Make_Full_Path (LEVELS_ASSET_DIR);
			::CreateDirectory (folder, NULL);
			CString first = folder + "\\" + name + "-recovered-" + date;
			level = first + ".lvl";
			for (int number = 2; File_Exists (level); number ++) {
				level.Format ("%s-%d.lvl", (LPCTSTR)first, number);
			}
			if (!::CopyFile (copy.Level_Path (), level, TRUE)) {
				message = "The recovered level could not be written to " + level + ".";
				return false;
			}
		}

		if (!doc->OnOpenDocument (copy.Level_Path ())) {
			message = EditorLevelFileClass::Get_Last_Error ();
			return false;
		}
		doc->SetPathName (level, FALSE);
		EditorLevelFileClass::Show_Title ();
		EditorSafetyClass::On_Level_Changed (level);
		::Set_Modified (true);
	}

	_Recovered = copy;
	_LevelSaved = !copy.HasLevel;
	EditorSafetyClass::Autosave_Now ();

	message = copy.HasLevel ? CString ("Recovered ") + doc->GetPathName () + "." : CString ("The changed presets were recovered.");
	if (copy.HasLevel) {
		message += " It has not been saved yet: use File > Save to keep it.";
	}
	if (presets > 0) {
		message += copy.HasLevel ? " The changed presets came back too; they have not been saved to the mod yet." :
			" They have not been saved to the mod yet.";
	}
	message += note;
	::Output_Message (message + "\r\n");
	return true;
}


void
EditorRecoveryClass::On_Level_Changed (void)
{
	_Recovered = RecoveryCopyStruct ();
	return ;
}


void
EditorRecoveryClass::On_Level_Saved (void)
{
	_LevelSaved = true;
	On_Idle ();
	return ;
}


void
EditorRecoveryClass::On_Idle (void)
{
	if (!_Touched.empty () && !PresetMgrClass::Are_Presets_Dirty ()) {
		_Touched.clear ();
	}

	if (!_Recovered.Base.IsEmpty () && _LevelSaved && !(_Recovered.HasPresets && PresetMgrClass::Are_Presets_Dirty ())) {
		Delete_Copy (_Recovered);
		_Recovered = RecoveryCopyStruct ();
	}
	return ;
}


class RecoverLevelDialogClass : public CDialog
{
public:
	RecoverLevelDialogClass (CWnd *parent) : CDialog (IDD_RECOVER_LEVEL, parent)	{}

protected:
	virtual BOOL	OnInitDialog (void);
	virtual void	OnOK (void);
	virtual BOOL	OnCommand (WPARAM wparam, LPARAM lparam);
	virtual BOOL	OnNotify (WPARAM wparam, LPARAM lparam, LRESULT *result);

private:
	void				Fill_List (void);
	void				Update_Buttons (void);
	int				Get_Selection (void)		{ return m_List.GetNextItem (-1, LVNI_SELECTED); }

	CListCtrl									m_List;
	std::vector<RecoveryCopyStruct>		m_Copies;
};


BOOL
RecoverLevelDialogClass::OnInitDialog (void)
{
	CDialog::OnInitDialog ();
	m_List.Attach (::GetDlgItem (m_hWnd, IDC_RECOVER_LIST));
	m_List.SetExtendedStyle (LVS_EX_FULLROWSELECT);

	CRect rect;
	m_List.GetClientRect (&rect);
	int width = rect.Width () - ::GetSystemMetrics (SM_CXVSCROLL);
	m_List.InsertColumn (0, "Level", LVCFMT_LEFT, width * 32 / 100);
	m_List.InsertColumn (1, "Mod package", LVCFMT_LEFT, width * 22 / 100);
	m_List.InsertColumn (2, "Saved", LVCFMT_LEFT, width * 20 / 100);
	m_List.InsertColumn (3, "Contains", LVCFMT_LEFT, width * 26 / 100);

	CString text;
	text.Format ("Copies the editor made of levels and presets that were not saved when it stopped. "
		"They are kept for %d days, the newest %d at most.", KEEP_DAYS, KEEP_COPIES);
	SetDlgItemText (IDC_RECOVER_TEXT, text);
	Fill_List ();
	return TRUE;
}


void
RecoverLevelDialogClass::Fill_List (void)
{
	EditorRecoveryClass::Get_Copies (m_Copies);
	m_List.DeleteAllItems ();
	for (int index = 0; index < (int)m_Copies.size (); index ++) {
		m_List.InsertItem (index, m_Copies[index].Describe_Level ());
		m_List.SetItemText (index, 1, m_Copies[index].Package);
		m_List.SetItemText (index, 2, m_Copies[index].Describe_Time ());
		m_List.SetItemText (index, 3, m_Copies[index].Describe_Contents ());
	}
	if (!m_Copies.empty ()) {
		m_List.SetItemState (0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
	}
	Update_Buttons ();
	return ;
}


void
RecoverLevelDialogClass::Update_Buttons (void)
{
	int index = Get_Selection ();
	bool selected = (index >= 0 && index < (int)m_Copies.size ());
	GetDlgItem (IDOK)->EnableWindow (selected);
	GetDlgItem (IDC_RECOVER_DELETE)->EnableWindow (selected);

	CString text;
	if (m_Copies.empty ()) {
		text = "There are no recovery copies.";
	} else if (selected) {
		text = m_Copies[index].Level;
	}
	SetDlgItemText (IDC_RECOVER_PATH, text);
	return ;
}


BOOL
RecoverLevelDialogClass::OnCommand (WPARAM wparam, LPARAM lparam)
{
	int index = Get_Selection ();
	if (LOWORD (wparam) == IDC_RECOVER_DELETE && index >= 0 && index < (int)m_Copies.size ()) {
		CString question = "Delete this recovery copy of " + m_Copies[index].Describe_Level () + ", saved " +
			m_Copies[index].Describe_Time () + "? It can't be brought back.";
		if (::MessageBox (m_hWnd, question, "Recover Level", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) == IDYES) {
			EditorRecoveryClass::Delete_Copy (m_Copies[index]);
			Fill_List ();
		}
		return TRUE;
	}
	return CDialog::OnCommand (wparam, lparam);
}


BOOL
RecoverLevelDialogClass::OnNotify (WPARAM wparam, LPARAM lparam, LRESULT *result)
{
	NMHDR *header = (NMHDR *)lparam;
	if (header->idFrom == IDC_RECOVER_LIST) {
		if (header->code == LVN_ITEMCHANGED) {
			Update_Buttons ();
		} else if (header->code == NM_DBLCLK && Get_Selection () >= 0) {
			PostMessage (WM_COMMAND, IDOK);
		}
	}
	return CDialog::OnNotify (wparam, lparam, result);
}


void
RecoverLevelDialogClass::OnOK (void)
{
	int index = Get_Selection ();
	if (index < 0 || index >= (int)m_Copies.size ()) {
		return ;
	}

	if (m_Copies[index].HasLevel && !::Get_Current_Document ()->SaveModified ()) {
		return ;
	}

	CWaitCursor wait_cursor;
	CString message;
	bool ok = EditorRecoveryClass::Recover (m_Copies[index], message);
	::MessageBox (m_hWnd, message, "Recover Level", MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
	if (ok) {
		CDialog::OnOK ();
	} else {
		Fill_List ();
	}
	return ;
}


void
EditorRecoveryClass::Show_Dialog (void)
{
	RecoverLevelDialogClass dialog (::AfxGetMainWnd ());
	dialog.DoModal ();
	return ;
}


bool
EditorRecoveryClass::Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = !tokens.empty () && (tokens[0] == "recovery-list" || tokens[0] == "recover");
	if (!handled) {
		return false;
	}

	std::vector<RecoveryCopyStruct> copies;
	Get_Copies (copies);

	if (tokens[0] == "recovery-list") {
		JsonWriterClass json;
		json.Begin_Array ();
		for (size_t index = 0; index < copies.size (); index ++) {
			json.Begin_Object ();
			json.String ("path", copies[index].Base);
			json.String ("level", copies[index].Level);
			json.String ("package", copies[index].Package);
			json.String ("saved", copies[index].Describe_Time ());
			json.Bool ("has_level", copies[index].HasLevel);
			json.Bool ("has_presets", copies[index].HasPresets);
			json.End_Object ();
		}
		json.End_Array ();
		result = json.Get_Text ();
		return true;
	}

	if (tokens.size () != 2) {
		error = "usage: recover <path from recovery-list>";
		return false;
	}
	for (size_t index = 0; index < copies.size (); index ++) {
		if (copies[index].Base.CompareNoCase (tokens[1].c_str ()) == 0) {
			CString message;
			bool ok = Recover (copies[index], message);
			(ok ? result : error) = ok ? "\"" + JsonWriterClass::Escape (message) + "\"" : std::string (message);
			return ok;
		}
	}
	error = "there is no recovery copy " + tokens[1] + " (see recovery-list)";
	return false;
}
