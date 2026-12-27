// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorlightmap.h"
#include "editorwork.h"
#include "editormeshcommands.h"
#include "lightmapbake.h"
#include "editorbatch.h"
#include "editorcommands.h"
#include "editorlevelcheck.h"
#include "dialogtemplate.h"
#include "assetpackagemgr.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "sceneeditor.h"
#include "resource.h"
#include "utils.h"
#include "filemgr.h"
#include "node.h"
#include "nodemgr.h"
#include "nodetypes.h"
#include "heightfieldmgr.h"
#include "staticphys.h"
#include "lightphys.h"
#include "light.h"
#include "rendobj.h"
#include "realcrc.h"
#include <atlimage.h>
#include <shlobj.h>
#include <math.h>
#include <algorithm>
#include <map>
#include <new>
#include <set>

extern bool Is_Hidden_Run (void);
extern bool Hidden_Run_Allows_Dialog;

using namespace MeshEdit;

namespace
{

const char *TITLE = "Bake Lightmaps";

std::string
Lower_Text (const std::string &text)
{
	std::string out = text;
	for (size_t index = 0; index < out.size (); index ++) {
		out[index] = (char)::tolower ((unsigned char)out[index]);
	}
	return out;
}

std::string
Number_Text (double value)
{
	char buffer[64];
	::sprintf (buffer, "%.15g", value);
	return buffer;
}

std::string
Count_Text (int count, const char *one, const char *more)
{
	return Number_Text (count) + " " + (count == 1 ? one : more);
}

std::string
File_Part (const std::string &path)
{
	size_t slash = path.find_last_of ("\\/");
	return slash == std::string::npos ? path : path.substr (slash + 1);
}

std::string
Stem (const std::string &path)
{
	std::string file = File_Part (path);
	return file.substr (0, file.find_last_of ('.'));
}

bool
Is_Level_Open (void)
{
	return ::Get_Scene_Editor () != NULL && NodeMgrClass::Get_First () != NULL;
}


struct PrintsStruct
{
	unsigned long	Lights;
	unsigned long	Objects;
	unsigned long	Model;
	PrintsStruct (void) : Lights (0), Objects (0), Model (0) {}
};

class PrintClass
{
public:
	PrintClass (void) : Value (0) {}

	void Add (double value)
	{
		long whole = (long)::floor (value * 100 + 0.5);
		Value = ::CRC_Memory ((const unsigned char *)&whole, sizeof (whole), Value);
	}
	void Add (const Vector3 &value)		{ Add ((double)value.X); Add ((double)value.Y); Add ((double)value.Z); }
	void Add (const std::string &text)	{ Value = ::CRC_Memory ((const unsigned char *)text.c_str (), (unsigned long)text.size () + 1, Value); }
	void Add (const Matrix3D &tm)
	{
		Add (tm.Get_Translation ());
		Add (tm.Get_X_Vector () * 10.0F);
		Add (tm.Get_Y_Vector () * 10.0F);
	}

	unsigned long	Value;
};

void
Add_Light (PrintClass &print, LightClass *light)
{
	Vector3 colour;
	double start = 0, end = 0;
	print.Add ((double)light->Get_Type ());
	print.Add (light->Get_Transform ());
	print.Add ((double)light->Get_Intensity ());
	light->Get_Ambient (&colour);
	print.Add (colour);
	light->Get_Diffuse (&colour);
	print.Add (colour);
	light->Get_Far_Attenuation_Range (start, end);
	print.Add (start);
	print.Add (end);
	if (light->Get_Type () == LightClass::SPOT) {
		print.Add ((double)light->Get_Spot_Angle () * 10);
		print.Add ((double)light->Get_Spot_Exponent ());
	}
}

void
Take_Prints (PrintsStruct &prints)
{
	PhysicsSceneClass *scene = PhysicsSceneClass::Get_Instance ();
	prints.Lights = prints.Objects = 0;

	PrintClass sun;
	LightClass *sun_light = scene->Get_Sun_Light ();
	if (sun_light != NULL) {
		Add_Light (sun, sun_light);
		sun_light->Release_Ref ();
	}
	sun.Add (scene->Get_Ambient_Light ());
	prints.Lights = sun.Value;
	RefPhysListIterator lights = scene->Get_Static_Light_Iterator ();
	for (lights.First (); !lights.Is_Done (); lights.Next ()) {
		LightPhysClass *light = lights.Peek_Obj ()->As_LightPhysClass ();
		if (light != NULL && light->Peek_Model () != NULL && light->Peek_Model ()->Class_ID () == RenderObjClass::CLASSID_LIGHT) {
			PrintClass print;
			Add_Light (print, (LightClass *)light->Peek_Model ());
			prints.Lights += print.Value;
		}
	}
	RefPhysListIterator objects = scene->Get_Static_Object_Iterator ();
	for (objects.First (); !objects.Is_Done (); objects.Next ()) {
		RenderObjClass *model = objects.Peek_Obj ()->Peek_Model ();
		if (model != NULL) {
			PrintClass print;
			print.Add (Lower_Text (model->Get_Name ()));
			print.Add (model->Get_Transform ());
			prints.Objects += print.Value;
		}
	}
	return ;
}

unsigned long
File_Print (const std::string &path)
{
	unsigned long value = 0;
	FILE *file = ::fopen (path.c_str (), "rb");
	if (file != NULL) {
		std::vector<unsigned char> block (65536);
		size_t size;
		while ((size = ::fread (&block[0], 1, block.size (), file)) > 0) {
			value = ::CRC_Memory (&block[0], (unsigned long)size, value);
		}
		::fclose (file);
	}
	return value;
}


struct RecordStruct
{
	bool								Found;
	std::string						Level;
	std::string						When;
	std::string						Quality;
	PrintsStruct					Prints;
	std::vector<std::string>	Pages;
	RecordStruct (void) : Found (false) {}
};

std::string
Record_Path (const std::string &model_file)
{
	std::string folder = AssetPackageMgrClass::Get_Current_Package_Path ();
	while (!folder.empty () && folder[folder.size () - 1] == '\\') {
		folder.erase (folder.size () - 1);
	}
	return folder + "\\EditorCache\\lightmaps\\" + Lower_Text (Stem (model_file)) + ".txt";
}

RecordStruct
Read_Record (const std::string &model_file)
{
	RecordStruct record;
	FILE *file = ::fopen (Record_Path (model_file).c_str (), "rt");
	if (file == NULL) {
		return record;
	}
	char line[1024];
	while (::fgets (line, sizeof (line), file) != NULL) {
		std::string text = line;
		while (!text.empty () && (text[text.size () - 1] == '\n' || text[text.size () - 1] == '\r')) {
			text.erase (text.size () - 1);
		}
		size_t equals = text.find ('=');
		if (equals == std::string::npos) {
			continue;
		}
		std::string key = text.substr (0, equals), value = text.substr (equals + 1);
		if (key == "level") {
			record.Level = value;
		} else if (key == "when") {
			record.When = value;
		} else if (key == "quality") {
			record.Quality = value;
		} else if (key == "lights") {
			record.Prints.Lights = ::strtoul (value.c_str (), NULL, 16);
		} else if (key == "objects") {
			record.Prints.Objects = ::strtoul (value.c_str (), NULL, 16);
		} else if (key == "model") {
			record.Prints.Model = ::strtoul (value.c_str (), NULL, 16);
			record.Found = true;
		} else if (key == "page" && value.find ('+') != std::string::npos && value.find_first_of ("\\/:") == std::string::npos) {
			record.Pages.push_back (value);
		}
	}
	::fclose (file);
	return record;
}

bool
Write_Record (const std::string &model_file, const RecordStruct &record)
{
	std::string path = Record_Path (model_file);
	::SHCreateDirectoryEx (NULL, path.substr (0, path.find_last_of ('\\')).c_str (), NULL);
	FILE *file = ::fopen (path.c_str (), "wt");
	if (file == NULL) {
		return false;
	}
	::fprintf (file, "level=%s\nwhen=%s\nquality=%s\nlights=%08lX\nobjects=%08lX\nmodel=%08lX\n", record.Level.c_str (), record.When.c_str (),
		record.Quality.c_str (), record.Prints.Lights, record.Prints.Objects, record.Prints.Model);
	for (size_t index = 0; index < record.Pages.size (); index ++) {
		::fprintf (file, "page=%s\n", record.Pages[index].c_str ());
	}
	return ::fclose (file) == 0;
}

std::string
Level_Name (void)
{
	CLevelEditDoc *doc = ::Get_Current_Document ();
	return doc != NULL ? Lower_Text (File_Part ((LPCTSTR)doc->GetPathName ())) : std::string ();
}

std::string
Changes_Since (const RecordStruct &record, const PrintsStruct &now)
{
	std::string text;
	if (record.Prints.Lights != now.Lights) {
		text += "lights changed";
	}
	if (record.Prints.Objects != now.Objects) {
		text += std::string (text.empty () ? "" : ", ") + "terrain or buildings were added, removed or moved";
	}
	if (record.Prints.Model != now.Model) {
		text += std::string (text.empty () ? "" : ", ") + "the terrain model changed";
	}
	if (!text.empty () && record.Level != Level_Name ()) {
		return "they were baked in the level " + record.Level;
	}
	return text;
}


struct TerrainStruct
{
	unsigned int			Id;
	std::string				Name;
	std::string				File;
	int						Uses;
	std::string				Error;
	LightmapInfoStruct	Info;
	RecordStruct			Record;
	std::string				Changes;
	TerrainStruct (void) : Id (0), Uses (0) {}
};

void
List_Terrain (std::vector<TerrainStruct> &list, int &heightfields)
{
	std::map<std::string, size_t> known;
	PrintsStruct now;
	Take_Prints (now);
	list.clear ();
	heightfields = HeightfieldMgrClass::Get_Heightfield_Count ();
	for (NodeClass *node = NodeMgrClass::Get_First (NODE_TYPE_TERRAIN); node != NULL; node = NodeMgrClass::Get_Next (node, NODE_TYPE_TERRAIN)) {
		std::string key = Lower_Text (File_Part (EditorMesh_Terrain_File (node)));
		if (key.empty ()) {
			continue;
		}
		if (known.find (key) != known.end ()) {
			list[known[key]].Uses ++;
			continue;
		}
		known[key] = list.size ();
		TerrainStruct terrain;
		terrain.Id = node->Get_ID ();
		terrain.Name = Stem (key);
		terrain.Uses = 1;
		ModelClass model;
		if (EditorMesh_Read_Terrain (node, model, terrain.File, terrain.Error)) {
			Lightmap_Info (model, terrain.Info);
			terrain.Record = Read_Record (key);
			if (terrain.Info.Baked > 0 && terrain.Record.Found) {
				now.Model = File_Print (terrain.File);
				terrain.Changes = Changes_Since (terrain.Record, now);
			}
		}
		list.push_back (terrain);
	}
	return ;
}

std::string
State_Text (const TerrainStruct &terrain)
{
	if (!terrain.Error.empty ()) {
		return "cannot be read";
	}
	if (terrain.Info.Baked > 0) {
		if (!terrain.Record.Found) {
			return "baked";
		}
		return terrain.Changes.empty () ? "baked, up to date" : "out of date: " + terrain.Changes;
	}
	if (terrain.Info.Other > 0) {
		return terrain.Info.Plain == 0 ? "has the lighting it came with" :
			"no lightmaps yet on " + Count_Text (terrain.Info.Plain, "mesh", "meshes") + ", " + Number_Text (terrain.Info.Other) + " with the lighting they came with";
	}
	return terrain.Info.Plain > 0 ? "no lightmaps yet" : "nothing here can take a lightmap";
}


struct RequestStruct
{
	std::string		Quality;
	double			Texel;
	unsigned int	Terrain;
	bool				Replace, Bounce, Leaves, Remove;
	RequestStruct (void) : Quality ("normal"), Texel (0), Terrain (0), Replace (false), Bounce (true), Leaves (true), Remove (false) {}
};

struct OutcomeStruct
{
	int				Models, Meshes, Pages, Skipped, Heightfields;
	std::string		Details;
	OutcomeStruct (void) : Models (0), Meshes (0), Pages (0), Skipped (0), Heightfields (0) {}
};

int			StepNow = 0, StepCount = 1;
bool			(*ShowProgress) (const char *stage, double fraction) = NULL;
EditorWorkClass *	WorkWindow = NULL;

bool
On_Work (const char *stage, double fraction)
{
	return WorkWindow == NULL || WorkWindow->Step (("Baking lightmaps: " + std::string (stage)).c_str (), (float)fraction);
}

bool
On_Progress (const char *stage, double fraction)
{
	return ShowProgress == NULL || ShowProgress (stage, (StepNow + fraction) / StepCount);
}

int
Reply_Number (const std::string &json, const char *key)
{
	size_t at = json.find (std::string ("\"") + key + "\":");
	return at == std::string::npos ? 0 : ::atoi (json.c_str () + at + ::strlen (key) + 3);
}

std::vector<std::string>
Reply_Pages (const std::string &json)
{
	std::vector<std::string> pages;
	size_t at = json.find ("\"textures\":[");
	size_t end = at == std::string::npos ? at : json.find (']', at);
	if (end == std::string::npos) {
		return pages;
	}
	at += 12;
	while (at < end) {
		size_t from = json.find ('"', at), to = from == std::string::npos ? from : json.find ('"', from + 1);
		if (to == std::string::npos || to > end) {
			break;
		}
		pages.push_back (json.substr (from + 1, to - from - 1));
		at = to + 1;
	}
	return pages;
}

std::string
Page_Name (const TerrainStruct &terrain)
{
	if (!terrain.Record.Pages.empty ()) {
		std::string first = terrain.Record.Pages[0];
		return first.substr (0, first.find_last_of ('+'));
	}
	std::string name = terrain.Name;
	for (char letter = 'b'; letter <= 'z' && EditorMesh_Texture_Exists (name + "+0.tga"); letter ++) {
		name = terrain.Name + "_" + letter;
	}
	return name;
}

std::string
Model_Text (unsigned int id)
{
	NodeClass *node = NodeMgrClass::Find_Node ((uint32)id);
	ModelClass model;
	std::string path, error;
	std::vector<u8> data;
	if (node == NULL || !EditorMesh_Read_Terrain (node, model, path, error)) {
		return std::string ();
	}
	model.Save (data);
	return Lower_Text (std::string (data.begin (), data.end ()));
}

void
Forget_Old_Pages (const std::string &before)
{
	FileMgrClass *files = ::Get_File_Mgr ();
	std::vector<std::string> now;
	for (int index = files->Get_File_Count () - 1; index >= 0; index --) {
		std::string path = Lower_Text ((LPCTSTR)files->Get_File_Name (index));
		if (path.find ('+') == std::string::npos) {
			continue;
		}
		std::string name = Stem (path) + ".";
		size_t slash = path.find_last_of ('\\');
		if (files->Is_File_Path_Important (index) && slash != std::string::npos) {
			size_t folder = path.find_last_of ('\\', slash - 1);
			name = path.substr (folder + 1, slash - folder) + name;
		}
		if (name.find ('+') == std::string::npos || before.find (name) == std::string::npos) {
			continue;
		}
		if (now.empty ()) {
			for (NodeClass *node = NodeMgrClass::Get_First (NODE_TYPE_TERRAIN); node != NULL; node = NodeMgrClass::Get_Next (node, NODE_TYPE_TERRAIN)) {
				now.push_back (Model_Text (node->Get_ID ()));
			}
		}
		bool used = false;
		for (size_t model = 0; model < now.size () && !used; model ++) {
			used = now[model].find (name) != std::string::npos;
		}
		for (int count = used ? 0 : (int)files->Get_File_Ref_Count (index); count > 0; count --) {
			files->Remove_File (index);
		}
	}
	return ;
}

bool
Do_Model (const TerrainStruct &terrain, const RequestStruct &request, OutcomeStruct &outcome, std::string &error)
{
	std::string reply, why;
	std::string before = Model_Text (terrain.Id);
	if (!EditorMesh_Run_Line (("mesh-open node=" + Number_Text (terrain.Id)).c_str (), reply, error)) {
		return false;
	}
	std::string line = "mesh-lightmap";
	if (request.Replace) {
		line += " strip=true";
	}
	if (request.Remove) {
		line += " remove=true";
	} else {
		double texel = request.Quality == "draft" ? 1.0 : request.Quality == "high" ? 0.25 : 0.5;
		line += " texel=" + Number_Text (request.Texel > 0 ? request.Texel : texel);
		line += request.Quality == "draft" ? " samples=2 sky=12" : request.Quality == "high" ? " samples=3 sky=48" : " samples=3 sky=24";
		line += request.Bounce ? "" : " bounce=0";
		line += request.Leaves ? "" : " leaves=false";
		line += " \"name=" + Page_Name (terrain) + "\"";
	}
	Lightmap_Set_Progress (On_Progress);
	bool ok = false;
	try {
		ok = EditorMesh_Run_Line (line.c_str (), reply, error);
	} catch (const std::bad_alloc &) {
		error = "not enough memory for this quality; choose a lower one";
	}
	Lightmap_Set_Progress (NULL);
	std::string saved;
	if (ok) {
		ok = EditorMesh_Run_Line ("mesh-save", saved, error);
	}
	EditorMesh_Run_Line ("mesh-close discard=true", saved, why);
	if (!ok) {
		return false;
	}

	Forget_Old_Pages (before);

	RecordStruct record;
	if (!request.Remove) {
		record.Pages = Reply_Pages (reply);
	}
	std::string folder = terrain.File.substr (0, terrain.File.find_last_of ('\\') + 1);
	for (size_t index = 0; index < terrain.Record.Pages.size (); index ++) {
		if (std::find (record.Pages.begin (), record.Pages.end (), terrain.Record.Pages[index]) == record.Pages.end ()) {
			::DeleteFile ((folder + terrain.Record.Pages[index]).c_str ());
		}
	}
	if (request.Remove) {
		::DeleteFile (Record_Path (terrain.File).c_str ());
	} else {
		Take_Prints (record.Prints);
		record.Prints.Model = File_Print (terrain.File);
		record.Level = Level_Name ();
		record.Quality = request.Quality;
		record.When = (LPCTSTR)CTime::GetCurrentTime ().Format ("%Y-%m-%d %H:%M");
		Write_Record (terrain.File, record);
	}
	outcome.Models ++;
	outcome.Meshes += Reply_Number (reply, request.Remove ? "lightmaps_removed_from" : "meshes");
	outcome.Pages += (int)record.Pages.size ();
	outcome.Details += (outcome.Details.empty () ? "" : ",") + std::string ("{\"model\":") + Json_Quote (terrain.Name) + ",\"file\":" + Json_Quote (terrain.File) +
		",\"result\":" + reply + "}";
	return true;
}

bool
Do_Request (const RequestStruct &request, OutcomeStruct &outcome, std::string &error)
{
	if (EditorMesh_Is_Modified ()) {
		error = "the model that is open in the mesh tools (" + EditorMesh_Model_Name () + ") has changes that are not saved. Save or close it first";
		return false;
	}
	std::vector<TerrainStruct> all, work;
	List_Terrain (all, outcome.Heightfields);
	bool found = request.Terrain == 0;
	for (size_t index = 0; index < all.size (); index ++) {
		const TerrainStruct &terrain = all[index];
		if (request.Terrain != 0 && request.Terrain != terrain.Id) {
			continue;
		}
		found = true;
		const LightmapInfoStruct &info = terrain.Info;
		int meshes = info.Baked + (request.Remove ? 0 : info.Plain) + (request.Replace ? info.Other : 0);
		if (!terrain.Error.empty () || meshes == 0) {
			outcome.Skipped ++;
			outcome.Details += (outcome.Details.empty () ? "" : ",") + std::string ("{\"model\":") + Json_Quote (terrain.Name) + ",\"skipped\":" +
				Json_Quote (terrain.Error.empty () ? State_Text (terrain) : terrain.Error) + "}";
			continue;
		}
		work.push_back (terrain);
	}
	if (!found) {
		error = "there is no terrain model with the id " + Number_Text (request.Terrain);
		return false;
	}
	if (work.empty ()) {
		if (request.Remove) {
			error = "there are no baked lightmaps to remove";
		} else if (all.empty () && outcome.Heightfields > 0) {
			error = "this level only has sculpted ground (a heightfield); lightmaps are for terrain models so far";
		} else if (all.empty ()) {
			error = "the level has no terrain";
		} else {
			error = "nothing to bake: the terrain has its own lighting already (replace them to bake new ones) or cannot take any";
		}
		return false;
	}
	EditorJobsClass::Clear_Cancel ();
	StepCount = (int)work.size ();
	for (StepNow = 0; StepNow < StepCount; StepNow ++) {
		std::string why;
		if (!Do_Model (work[StepNow], request, outcome, why)) {
			error = work[StepNow].Name + ": " + why;
			if (StepNow > 0) {
				error += " (" + Count_Text (StepNow, "terrain model was", "terrain models were") + " finished before that)";
			}
			return false;
		}
	}
	return true;
}


enum
{
	IDC_LM_LIST = 3401, IDC_LM_DRAFT, IDC_LM_NORMAL, IDC_LM_HIGH, IDC_LM_REPLACE, IDC_LM_BOUNCE, IDC_LM_LEAVES, IDC_LM_BAR, IDC_LM_INFO,
	IDC_LM_REMOVE
};

const char *SETTINGS = "Lightmaps";

class BakeDialogClass : public CDialog
{
public:
	BakeDialogClass (CWnd *parent)
		:	CDialog (),
			Busy (false),
			Cancelled (false),
			CanBake (false),
			HasOthers (false),
			HasBaked (false),
			Shown (0),
			Started (0)
	{
		typedef DialogTemplateClass T;
		T dlg (Template, DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU, 300, 224, L"Bake Lightmaps");
		dlg.Add (T::STATIC, SS_LEFT, 7, 7, 286, 8, -1, L"Terrain in this level:");
		dlg.Add (T::LISTBOX, LBS_NOINTEGRALHEIGHT | LBS_NOSEL | WS_BORDER | WS_VSCROLL | WS_HSCROLL, 7, 18, 286, 54, IDC_LM_LIST, L"");
		dlg.Add (T::STATIC, SS_LEFT, 7, 80, 40, 8, -1, L"Quality:");
		dlg.Add (T::BUTTON, BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 50, 79, 240, 10, IDC_LM_DRAFT, L"Draft: a quick look, soft edges");
		dlg.Add (T::BUTTON, BS_AUTORADIOBUTTON, 50, 91, 240, 10, IDC_LM_NORMAL, L"Normal: for most maps");
		dlg.Add (T::BUTTON, BS_AUTORADIOBUTTON, 50, 103, 240, 10, IDC_LM_HIGH, L"High: sharper shadows, takes longer and makes a bigger map");
		dlg.Add (T::BUTTON, BS_AUTOCHECKBOX | WS_GROUP | WS_TABSTOP, 50, 119, 240, 10, IDC_LM_BOUNCE, L"Bounced light (tunnels and rooms are less dark)");
		dlg.Add (T::BUTTON, BS_AUTOCHECKBOX | WS_TABSTOP, 50, 131, 240, 10, IDC_LM_LEAVES, L"Light passes through leaves, fences and ladders");
		dlg.Add (T::BUTTON, BS_AUTOCHECKBOX | WS_TABSTOP, 50, 143, 240, 10, IDC_LM_REPLACE, L"Also replace the lighting that came with a terrain");
		dlg.Add (T::STATIC, SS_OWNERDRAW, 7, 159, 286, 9, IDC_LM_BAR, L"");
		dlg.Add (T::STATIC, SS_LEFT | SS_NOPREFIX, 7, 172, 286, 26, IDC_LM_INFO, L"");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_GROUP | WS_TABSTOP, 7, 203, 76, 14, IDC_LM_REMOVE, L"Remove Lightmaps");
		dlg.Add (T::BUTTON, BS_DEFPUSHBUTTON | WS_TABSTOP, 189, 203, 50, 14, IDOK, L"Bake");
		dlg.Add (T::BUTTON, BS_PUSHBUTTON | WS_TABSTOP, 243, 203, 50, 14, IDCANCEL, L"Close");
		InitModalIndirect ((LPCDLGTEMPLATE)&Template[0], parent);
	}

	bool Create_Unseen (void)	{ return CreateIndirect ((LPCDLGTEMPLATE)&Template[0], m_pParentWnd) != FALSE; }

protected:
	BOOL OnInitDialog (void)
	{
		CDialog::OnInitDialog ();
		CString quality = theApp.GetProfileString (SETTINGS, "Quality", "normal");
		CheckRadioButton (IDC_LM_DRAFT, IDC_LM_HIGH, quality == "draft" ? IDC_LM_DRAFT : quality == "high" ? IDC_LM_HIGH : IDC_LM_NORMAL);
		CheckDlgButton (IDC_LM_BOUNCE, theApp.GetProfileInt (SETTINGS, "Bounce", 1));
		CheckDlgButton (IDC_LM_LEAVES, theApp.GetProfileInt (SETTINGS, "Leaves", 1));
		CheckDlgButton (IDC_LM_REPLACE, 0);
		Fill ();
		return TRUE;
	}

	void Fill (void)
	{
		CWaitCursor wait;
		std::vector<TerrainStruct> list;
		int heightfields = 0;
		List_Terrain (list, heightfields);
		SendDlgItemMessage (IDC_LM_LIST, LB_RESETCONTENT, 0, 0);
		CanBake = HasOthers = HasBaked = false;
		CClientDC dc (GetDlgItem (IDC_LM_LIST));
		CFont *old = dc.SelectObject (GetFont ());
		int width = 0;
		for (size_t index = 0; index <= list.size (); index ++) {
			std::string line;
			if (index < list.size ()) {
				const TerrainStruct &terrain = list[index];
				line = terrain.Name + ": " + State_Text (terrain);
				CanBake = CanBake || terrain.Info.Baked + terrain.Info.Plain > 0;
				HasBaked = HasBaked || terrain.Info.Baked > 0;
				HasOthers = HasOthers || terrain.Info.Other > 0;
			} else if (heightfields > 0) {
				line = "Sculpted ground (heightfield): not possible yet, it keeps its present light";
			} else if (list.empty ()) {
				line = "The level has no terrain";
			} else {
				break;
			}
			SendDlgItemMessage (IDC_LM_LIST, LB_ADDSTRING, 0, (LPARAM)line.c_str ());
			width = max (width, (int)dc.GetTextExtent (line.c_str (), (int)line.size ()).cx + 8);
		}
		dc.SelectObject (old);
		SendDlgItemMessage (IDC_LM_LIST, LB_SETHORIZONTALEXTENT, width, 0);
		Update_Buttons ();
		return ;
	}

	void Update_Buttons (void)
	{
		bool replace = IsDlgButtonChecked (IDC_LM_REPLACE) != 0;
		const int ids[] = { IDC_LM_DRAFT, IDC_LM_NORMAL, IDC_LM_HIGH, IDC_LM_BOUNCE, IDC_LM_LEAVES };
		for (int index = 0; index < 5; index ++) {
			GetDlgItem (ids[index])->EnableWindow (!Busy);
		}
		GetDlgItem (IDC_LM_REPLACE)->EnableWindow (!Busy && HasOthers);
		GetDlgItem (IDOK)->EnableWindow (!Busy && (CanBake || (HasOthers && replace)));
		GetDlgItem (IDC_LM_REMOVE)->EnableWindow (!Busy && HasBaked);
		SetDlgItemText (IDCANCEL, Busy ? "Cancel" : "Close");
		return ;
	}

	void Go (bool remove)
	{
		RequestStruct request;
		request.Quality = IsDlgButtonChecked (IDC_LM_DRAFT) ? "draft" : IsDlgButtonChecked (IDC_LM_HIGH) ? "high" : "normal";
		request.Bounce = IsDlgButtonChecked (IDC_LM_BOUNCE) != 0;
		request.Leaves = IsDlgButtonChecked (IDC_LM_LEAVES) != 0;
		request.Replace = !remove && IsDlgButtonChecked (IDC_LM_REPLACE) != 0;
		request.Remove = remove;
		if (!Is_Hidden_Run ()) {
			theApp.WriteProfileString (SETTINGS, "Quality", request.Quality.c_str ());
			theApp.WriteProfileInt (SETTINGS, "Bounce", request.Bounce);
			theApp.WriteProfileInt (SETTINGS, "Leaves", request.Leaves);
		}

		Busy = true;
		Cancelled = false;
		Started = ::GetTickCount ();
		if (!Is_Hidden_Run ()) {
			GetDlgItem (IDCANCEL)->SetFocus ();
		}
		Update_Buttons ();
		Current = this;
		ShowProgress = On_Step;
		On_Step ("", 0);
		OutcomeStruct outcome;
		std::string error;
		bool ok = Do_Request (request, outcome, error);
		ShowProgress = NULL;
		Current = NULL;
		Busy = false;
		Set_Bar (ok ? 1000 : 0);
		Fill ();

		std::string text;
		if (Cancelled && !ok) {
			text = outcome.Models > 0 ? "Stopped. " + Count_Text (outcome.Models, "terrain was", "terrains were") + " finished before that." :
				std::string ("Stopped. Nothing was changed.");
		} else if (!ok) {
			text = "That did not work: " + error + ".";
		} else if (remove) {
			text = "The lightmaps are gone. Run " + Editor_Menu_Path (IDM_COMPUTE_VERTEX_SOLVE, "Lighting > Compute Vertex Solve") +
				" to light the terrain the old way.";
		} else {
			int seconds = (int)((::GetTickCount () - Started + 500) / 1000);
			text = "Done in " + (seconds < 100 ? Count_Text (seconds, "second", "seconds") : Count_Text ((seconds + 30) / 60, "minute", "minutes")) + ": " +
				Count_Text (outcome.Meshes, "mesh", "meshes") + ", " + Count_Text (outcome.Pages, "lightmap texture", "lightmap textures") +
				". Saved in the mod package. Export the map to see it in the game.";
		}
		SetDlgItemText (IDC_LM_INFO, text.c_str ());
		::Output_Message (("Lightmaps: " + text + "\r\n").c_str ());
		return ;
	}

	void Set_Bar (int value)
	{
		if (value != Shown) {
			Shown = value;
			GetDlgItem (IDC_LM_BAR)->Invalidate (FALSE);
		}
		return ;
	}

	static bool On_Step (const char *stage, double fraction)
	{
		BakeDialogClass *dialog = Current;
		if (dialog == NULL) {
			return true;
		}
		dialog->Set_Bar ((int)(fraction * 1000));
		std::string text = "Working, " + Number_Text ((int)(fraction * 100)) + "%";
		if (::strcmp (stage, "bounced light") == 0) {
			text += " (bounced light)";
		}
		int seconds = (int)((::GetTickCount () - dialog->Started) / 1000);
		if (fraction > 0.05 && seconds >= 5) {
			int left = (int)(seconds * (1 - fraction) / fraction) + 1;
			text += left > 90 ? ", about " + Count_Text ((left + 30) / 60, "minute", "minutes") + " left" :
				", less than " + Number_Text ((left / 15 + 1) * 15) + " seconds left";
		}
		dialog->SetDlgItemText (IDC_LM_INFO, (text + ".").c_str ());

		MSG msg = { 0 };
		HWND window = dialog->m_hWnd;
		while (::PeekMessage (&msg, window, 0, 0, PM_REMOVE)) {
			if (!::IsDialogMessage (window, &msg)) {
				::TranslateMessage (&msg);
				::DispatchMessage (&msg);
			}
		}
		for (int count = 0; count < 20 && ::PeekMessage (&msg, NULL, WM_PAINT, WM_PAINT, PM_REMOVE); count ++) {
			::DispatchMessage (&msg);
		}
		return !dialog->Cancelled;
	}

	void OnCancel (void)
	{
		if (Busy) {
			Cancelled = true;
			return ;
		}
		CDialog::OnCancel ();
		return ;
	}

	void OnOK (void)
	{
		if (!Busy) {
			Go (false);
		}
		return ;
	}

	BOOL OnCommand (WPARAM wparam, LPARAM lparam)
	{
		if (HIWORD (wparam) == BN_CLICKED && LOWORD (wparam) == IDC_LM_REMOVE && !Busy) {
			Go (true);
			return TRUE;
		}
		if (HIWORD (wparam) == BN_CLICKED && LOWORD (wparam) == IDC_LM_REPLACE) {
			Update_Buttons ();
			return TRUE;
		}
		return CDialog::OnCommand (wparam, lparam);
	}

	LRESULT WindowProc (UINT message, WPARAM wparam, LPARAM lparam)
	{
		if (message == WM_DRAWITEM && wparam == IDC_LM_BAR) {
			DRAWITEMSTRUCT *item = (DRAWITEMSTRUCT *)lparam;
			RECT rect = item->rcItem;
			::DrawEdge (item->hDC, &rect, BDR_SUNKENOUTER, BF_RECT | BF_ADJUST);
			RECT done = rect;
			done.right = rect.left + ::MulDiv (rect.right - rect.left, Shown, 1000);
			rect.left = done.right;
			::FillRect (item->hDC, &done, ::GetSysColorBrush (COLOR_HIGHLIGHT));
			::FillRect (item->hDC, &rect, ::GetSysColorBrush (COLOR_BTNFACE));
			return TRUE;
		}
		return CDialog::WindowProc (message, wparam, lparam);
	}

private:
	std::vector<BYTE>	Template;
	bool					Busy, Cancelled;
	bool					CanBake, HasOthers, HasBaked;
	int					Shown;
	DWORD					Started;
	static BakeDialogClass *	Current;
};

BakeDialogClass *	BakeDialogClass::Current = NULL;

bool
Test_Window (const std::string &what, std::string &result, std::string &error)
{
	static BakeDialogClass *_dialog = NULL;
	if (!Is_Hidden_Run ()) {
		error = "only for a hidden editor";
		return false;
	}
	if (_dialog == NULL) {
		Hidden_Run_Allows_Dialog = true;
		_dialog = new BakeDialogClass (::AfxGetMainWnd ());
		bool made = _dialog->Create_Unseen ();
		Hidden_Run_Allows_Dialog = false;
		if (!made) {
			delete _dialog;
			_dialog = NULL;
			error = "the window could not be made";
			return false;
		}
	}
	int id = (what == "bake" || what == "cancel") ? IDOK : what == "remove" ? IDC_LM_REMOVE : what == "replace" ? IDC_LM_REPLACE :
		what == "draft" ? IDC_LM_DRAFT : what == "normal" ? IDC_LM_NORMAL : 0;
	if (id != 0) {
		CWnd *button = _dialog->GetDlgItem (id);
		if (!button->IsWindowEnabled ()) {
			error = "that button is disabled";
			return false;
		}
		if (what == "cancel") {
			_dialog->PostMessage (WM_COMMAND, IDCANCEL, 0);
		}
		if (what == "draft" || what == "normal") {
			_dialog->CheckRadioButton (IDC_LM_DRAFT, IDC_LM_HIGH, id);
		} else {
			if (what == "replace") {
				_dialog->CheckDlgButton (id, !_dialog->IsDlgButtonChecked (id));
			}
			_dialog->SendMessage (WM_COMMAND, MAKEWPARAM (id, BN_CLICKED), (LPARAM)button->m_hWnd);
		}
	}
	CString info;
	_dialog->GetDlgItemText (IDC_LM_INFO, info);
	result = "{\"list\":[";
	int count = (int)_dialog->SendDlgItemMessage (IDC_LM_LIST, LB_GETCOUNT, 0, 0);
	for (int index = 0; index < count; index ++) {
		CString line;
		((CListBox *)_dialog->GetDlgItem (IDC_LM_LIST))->GetText (index, line);
		result += (index > 0 ? "," : "") + Json_Quote ((LPCTSTR)line);
	}
	result += "],\"info\":" + Json_Quote ((LPCTSTR)info) + ",\"can_bake\":" + (_dialog->GetDlgItem (IDOK)->IsWindowEnabled () ? "true" : "false") +
		",\"can_remove\":" + (_dialog->GetDlgItem (IDC_LM_REMOVE)->IsWindowEnabled () ? "true" : "false") + "}";
	if (what.size () > 4 && what.substr (what.size () - 4) == ".png") {
		CRect rect;
		_dialog->GetWindowRect (rect);
		CImage image;
		image.Create (rect.Width (), rect.Height (), 24);
		_dialog->SendMessage (WM_PRINT, (WPARAM)image.GetDC (), PRF_CLIENT | PRF_NONCLIENT | PRF_CHILDREN | PRF_ERASEBKGND);
		image.ReleaseDC ();
		image.Save (what.c_str ());
	}
	if (what == "close") {
		_dialog->DestroyWindow ();
		delete _dialog;
		_dialog = NULL;
	}
	return true;
}

}


void
EditorLightmap_Show_Window (void)
{
	CWnd *main = ::AfxGetMainWnd ();
	if (!Is_Level_Open ()) {
		return ;
	}
	if (EditorMesh_Is_Modified ()) {
		main->MessageBox (("The model " + EditorMesh_Model_Name () + " has changes in the mesh tools that are not saved. Save or close it first.").c_str (), TITLE,
			MB_ICONINFORMATION | MB_OK);
		return ;
	}
	BakeDialogClass dialog (main);
	dialog.DoModal ();
	return ;
}


std::string
EditorLightmap_Out_Of_Date (void)
{
	std::string text;
	PrintsStruct now;
	bool taken = false;
	std::set<std::string> known;
	for (NodeClass *node = NodeMgrClass::Get_First (NODE_TYPE_TERRAIN); node != NULL; node = NodeMgrClass::Get_Next (node, NODE_TYPE_TERRAIN)) {
		std::string file = EditorMesh_Terrain_File (node);
		std::string name = Lower_Text (Stem (file));
		if (name.empty () || !known.insert (name).second) {
			continue;
		}
		RecordStruct record = Read_Record (file);
		if (!record.Found) {
			continue;
		}

		ModelClass model;
		std::string path, error;
		LightmapInfoStruct info;
		if (!EditorMesh_Read_Terrain (node, model, path, error)) {
			continue;
		}
		Lightmap_Info (model, info);
		if (info.Baked == 0) {
			continue;
		}
		if (!taken) {
			Take_Prints (now);
			taken = true;
		}
		now.Model = File_Print (path);
		std::string changes = Changes_Since (record, now);
		if (!changes.empty ()) {
			text += (text.empty () ? "" : "; ") + name + " (" + changes + ")";
		}
	}
	if (text.empty ()) {
		return text;
	}
	return "The lightmaps are older than the level: " + text + ". Bake them again with " +
		Editor_Menu_Path (IDM_EX_BAKE_LIGHTMAPS, "Lighting > Bake Lightmaps") + ".";
}


bool
EditorLightmap_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = false;
	if (tokens.empty ()) {
		return false;
	}
	std::string command = Lower_Text (tokens[0]);
	if (command.compare (0, 10, "lightmaps-") != 0) {
		return false;
	}
	handled = true;
	command = command.substr (10);
	if (!Is_Level_Open ()) {
		error = "open a level first";
		return false;
	}
	if (command == "window") {
		return Test_Window (tokens.size () > 1 ? tokens[1] : "", result, error);
	}
	MeshParams params;
	if (!params.Parse (tokens, 1, error)) {
		return false;
	}
	if (command == "status") {
		std::vector<TerrainStruct> list;
		int heightfields = 0;
		List_Terrain (list, heightfields);
		JsonWriterClass json;
		json.Begin_Object ();
		json.Begin_Array ("terrain");
		for (size_t index = 0; index < list.size (); index ++) {
			const TerrainStruct &terrain = list[index];
			json.Begin_Object ();
			json.Unsigned ("id", terrain.Id);
			json.String ("model", terrain.Name.c_str ());
			json.String ("state", State_Text (terrain).c_str ());
			json.Bool ("out_of_date", !terrain.Changes.empty ());
			json.Integer ("meshes_baked", terrain.Info.Baked);
			json.Integer ("meshes_with_other_lightmaps", terrain.Info.Other);
			json.Integer ("meshes_without", terrain.Info.Plain);
			json.Integer ("meshes_that_cannot", terrain.Info.Unusable);
			if (terrain.Uses > 1) {
				json.Integer ("placed_times", terrain.Uses);
			}
			if (terrain.Info.Baked > 0 && terrain.Record.Found) {
				json.String ("baked", terrain.Record.When.c_str ());
				json.String ("quality", terrain.Record.Quality.c_str ());
			}
			json.End_Object ();
		}
		json.End_Array ();
		json.Integer ("heightfields_not_supported", heightfields);
		json.End_Object ();
		result = json.Get_Text ();
		return true;
	}
	if (command != "bake" && command != "remove") {
		error = "lightmaps-status | lightmaps-bake [quality=draft|normal|high] [terrain=<id>] [replace=false] [bounce=true] [leaves=true] [texel=<metres>] | "
			"lightmaps-remove [terrain=<id>]";
		return false;
	}
	RequestStruct request;
	request.Remove = command == "remove";
	request.Terrain = (unsigned int)params.Number ("terrain", 0);
	if (!request.Remove) {
		request.Quality = Lower_Text (params.Get ("quality", "normal"));
		request.Texel = params.Number ("texel", 0);
		request.Replace = params.Bool ("replace", false);
		request.Bounce = params.Bool ("bounce", true);
		request.Leaves = params.Bool ("leaves", true);
	}
	if (request.Quality != "draft" && request.Quality != "normal" && request.Quality != "high") {
		error = "quality is draft, normal or high";
		return false;
	}
	std::string unused = params.Unused ();
	if (!unused.empty ()) {
		error = "unknown parameter: " + unused;
		return false;
	}
	OutcomeStruct outcome;
	bool ok = false;
	{
		EditorWorkClass work ("Bake Lightmaps");
		WorkWindow = &work;
		ShowProgress = On_Work;
		ok = Do_Request (request, outcome, error);
		ShowProgress = NULL;
		WorkWindow = NULL;
	}
	if (!ok) {
		return false;
	}
	result = std::string ("{\"") + (request.Remove ? "removed_from" : "baked") + "\":" + Number_Text (outcome.Models) + ",\"meshes\":" + Number_Text (outcome.Meshes) +
		",\"textures\":" + Number_Text (outcome.Pages) + ",\"skipped\":" + Number_Text (outcome.Skipped) + ",\"heightfields_not_supported\":" +
		Number_Text (outcome.Heightfields) + ",\"models\":[" + outcome.Details + "],\"note\":" +
		Json_Quote (request.Remove ? "run light-solve to light the terrain with vertex colours again" : "saved in the mod package; export the map to see it in the game") + "}";
	return true;
}
