// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "EditorCinematics.h"
#include "CinematicFiles.h"
#include "editorundosteps.h"
#include "editormissioncommands.h"
#include "editorcommands.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "objectnode.h"
#include "preset.h"
#include "editscript.h"
#include "cameramgr.h"
#include "camera.h"
#include "ffactory.h"
#include "wwfile.h"
#include "filemgr.h"
#include "utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

using namespace MissionFiles;

namespace
{

const char *	CAMERA_BLOCK		= "fixed camera";
const char *	MUSIC_BLOCK			= "music";
const char *	TRIGGER_PRESET		= "Invisible_Object";
const char *	START_SCRIPT		= "Test_Cinematic";

const int		CAMERA_SLOT			= 39;
const int		MUSIC_SLOT			= 38;

const int		MUSIC_STOP			= 8000;

const size_t	MAX_CAMERA_NAME	= 11;
const size_t	MAX_MUSIC_NAME		= 40;
const size_t	MAX_SECTIONS		= 20;
const double	MAX_SECONDS			= 3600;


struct SectionStruct
{
	double		At;
	double		From;
	double		To;
	double		FadeIn;
	std::string	Source;
	std::string	File;
	std::string	Data;
};


std::string
Printed (const char *format, double value)
{
	char text[64];
	::sprintf (text, format, value);
	return text;
}


std::string
Printed (const char *format, int value)
{
	char text[64];
	::sprintf (text, format, value);
	return text;
}


bool
Need_Level (std::string &error)
{
	if (::Get_Current_Document () == NULL || ::Get_Scene_Editor () == NULL) {
		error = "no level is open";
		return false;
	}
	return true;
}


std::string
Cinematics_Path (const std::string &file)
{
	return std::string ((LPCTSTR)::Get_File_Mgr ()->Make_Full_Path (("Cinematics\\" + file).c_str ()));
}


bool
Plain_Name (const std::string &text, size_t most, std::string &name, std::string &error)
{
	name = text;
	if (name.size () > 4 && Lower (name.substr (name.size () - 4)) == ".txt") {
		name.erase (name.size () - 4);
	}
	bool good = !name.empty () && name.size () <= most;
	for (size_t index = 0; index < name.size (); index ++) {
		good = good && (::isalnum ((unsigned char)name[index]) || name[index] == '_' || name[index] == '-');
	}
	if (!good) {
		error = "the cinematic's name has to be " + Printed ("%d", (int)most) + " characters or less: letters, digits, _ and -";
	}
	return good;
}


std::string
Read_Cinematic (const std::string &name)
{
	std::string text;
	Read_Whole (Cinematics_Path (name + ".txt"), text);
	std::string plain;
	for (size_t index = 0; index < text.size (); index ++) {
		if (text[index] != '\r') {
			plain += text[index];
		}
	}
	return plain;
}


void
Find_Starters (const std::string &name, std::vector<ObjectNodeClass *> &nodes)
{
	std::string wanted = Lower (name) + ".txt";
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		ObjectNodeClass *object = node->As_ObjectNodeClass ();
		if (object == NULL) {
			continue;
		}
		SCRIPT_LIST &scripts = object->Get_Scripts ();
		for (int index = 0; index < scripts.Count (); index ++) {
			std::string script = Lower (scripts[index]->Get_Name ());
			LPCTSTR value = scripts[index]->Get_Param_Value (0);
			if ((script == "test_cinematic" || script == "jfw_cinematic") && value != NULL && Lower (value) == wanted) {
				nodes.push_back (object);
				break;
			}
		}
	}
	return ;
}


void
Starters_Json (JsonWriterClass &json, const std::vector<ObjectNodeClass *> &nodes)
{
	json.Begin_Array ("started_by");
	for (size_t index = 0; index < nodes.size (); index ++) {
		json.Unsigned (NULL, nodes[index]->Get_ID ());
	}
	json.End_Array ();
	return ;
}


void
Change_Includes (const std::vector<std::string> &remove, const std::vector<std::string> &add)
{
	STRING_LIST &list = ::Get_File_Mgr ()->Get_Include_File_List ();
	std::vector<std::string> wanted;
	for (int index = 0; index < list.Count (); index ++) {
		bool stays = true;
		for (size_t other = 0; other < remove.size (); other ++) {
			stays = stays && list[index].CompareNoCase (("Cinematics\\" + remove[other]).c_str ()) != 0;
		}
		if (stays) {
			wanted.push_back ((LPCTSTR)list[index]);
		}
	}
	for (size_t index = 0; index < add.size (); index ++) {
		std::string entry = "Cinematics\\" + add[index];
		bool found = false;
		for (size_t other = 0; other < wanted.size (); other ++) {
			found = found || Lower (wanted[other]) == Lower (entry);
		}
		if (!found) {
			wanted.push_back (entry);
		}
	}
	bool same = ((int)wanted.size () == list.Count ());
	for (size_t index = 0; same && index < wanted.size (); index ++) {
		same = (wanted[index] == (LPCTSTR)list[(int)index]);
	}
	if (!same) {
		EditorUndoScopeClass undo ("Include files", EditorUndoScopeClass::SETTINGS);
		list.Delete_All ();
		for (size_t index = 0; index < wanted.size (); index ++) {
			list.Add (wanted[index].c_str ());
		}
		::Set_Modified (true);
	}
	return ;
}


bool
Save_File (const std::string &file, const std::string &data, std::string &error)
{
	std::string path = Cinematics_Path (file);
	::CreateDirectory (Folder_Of (path).c_str (), NULL);
	if (!Write_Whole (path, data)) {
		error = "could not write " + path;
		return false;
	}
	return true;
}



bool
Optional_Number (const std::vector<std::string> &tokens, size_t index, bool time, double &value)
{
	if (index >= tokens.size () || tokens[index] == "-") {
		return true;
	}
	if (time) {
		return CinematicFiles::Parse_Time (tokens[index], value);
	}
	char *end = NULL;
	value = ::strtod (tokens[index].c_str (), &end);
	return end != tokens[index].c_str () && *end == 0 && ::fabs (value) < 1.0e6;
}


bool
Fixed_Camera (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	if (!Need_Level (error)) {
		return false;
	}

	Matrix3D view = ::Get_Camera_Mgr ()->Get_Camera ()->Get_Transform ();
	Vector3 look = -view.Get_Z_Vector ();
	Vector3 at = view.Get_Translation ();
	double x = at.X;
	double y = at.Y;
	double z = at.Z;
	double heading = RAD_TO_DEG (::atan2 (look.Y, look.X));
	double tilt = RAD_TO_DEG (-::asin (WWMath::Clamp (look.Z, -1.0F, 1.0F)));
	double start = 5;
	double length = 10;
	std::string name;
	if (tokens.size () < 2 || tokens.size () > 9 || !Optional_Number (tokens, 2, false, x) || !Optional_Number (tokens, 3, false, y) ||
		 !Optional_Number (tokens, 4, false, z) || !Optional_Number (tokens, 5, false, heading) || !Optional_Number (tokens, 6, false, tilt) ||
		 !Optional_Number (tokens, 7, true, start) || !Optional_Number (tokens, 8, true, length))
	{
		error = "usage: fixed-camera <name> [<x> <y> <z> <heading> <tilt down> <start> <length>], with - for the default";
		return false;
	}
	if (!Plain_Name (tokens[1], MAX_CAMERA_NAME, name, error)) {
		return false;
	}
	if (::fabs (tilt) > 89) {
		error = "the tilt has to be between -89 (up) and 89 (down) degrees";
		return false;
	}
	if (length < 0.5 || start + length > MAX_SECONDS) {
		error = "the camera has to stay for at least half a second, and end within an hour";
		return false;
	}

	std::string text = Read_Cinematic (name);
	std::string others = Lower (CinematicFiles::Remove_Block (CinematicFiles::Remove_Block (text, CAMERA_BLOCK), MUSIC_BLOCK));
	if (others.find ("create_") != std::string::npos || others.find ("control_camera") != std::string::npos) {
		error = name + ".txt already has objects or a camera of its own; use another name";
		return false;
	}
	std::string model = name + "_cam";
	std::string model_file = model + ".w3d";
	if (CinematicFiles::Get_Block (text, CAMERA_BLOCK).empty () && Exists (Cinematics_Path (model_file))) {
		error = "there already is a Cinematics\\" + model_file + " that was not made for this camera; use another name";
		return false;
	}
	PresetClass *preset = EditorCommandsClass::Find_Preset (TRIGGER_PRESET);
	if (preset == NULL) {
		error = std::string ("this mod has no preset ") + TRIGGER_PRESET;
		return false;
	}
	std::vector<ObjectNodeClass *> starters;
	Find_Starters (name, starters);
	if (starters.size () > 1) {
		error = "more than one object starts " + name + ".txt; remove the ones that are not needed";
		return false;
	}

	if (!starters.empty () && (starters[0]->Get_Preset () == NULL || Lower (starters[0]->Get_Preset ()->Get_Name ()) != Lower (TRIGGER_PRESET))) {
		error = "the object that starts it is not a plain " + std::string (TRIGGER_PRESET) + " (ID " + Printed ("%d", (int)starters[0]->Get_ID ()) +
			"), so it is not moved; use another name";
		return false;
	}

	int first = CinematicFiles::Frame (start);
	int last = CinematicFiles::Frame (start + length);
	std::string slot = Printed ("%d", CAMERA_SLOT);
	std::string lines = CinematicFiles::Line (first, "Create_Object, " + slot + ", \"" + model + "\", 0, 0, 0, 0");
	for (int frame = first; frame < last; frame += 60) {
		lines += CinematicFiles::Line (frame, "Control_Camera, " + slot);
	}
	lines += CinematicFiles::Line (last, "Control_Camera, -1");
	lines += CinematicFiles::Line (last + 30, "Destroy_Object, " + slot);
	std::string written;
	if (!Save_File (model_file, CinematicFiles::Camera_Model (model, (float)tilt), error) ||
		 !EditorMission_Write_File (name + ".txt", CinematicFiles::Set_Block (text, CAMERA_BLOCK, lines), written, error))
	{
		return false;
	}
	Change_Includes (std::vector<std::string> (), std::vector<std::string> (1, model_file));

	Matrix3D transform (1);
	transform.Rotate_Z (DEG_TO_RADF ((float)heading));
	transform.Set_Translation (Vector3 ((float)x, (float)y, (float)z));
	CString problem;
	bool moved = !starters.empty ();
	NodeClass *node = moved ? starters[0] : EditorCommandsClass::Place_Preset (preset, &transform, problem);
	if (node == NULL || (moved && !EditorCommandsClass::Set_Node_Transform (node, transform, problem))) {
		error = "the files are written, but the object that starts the cinematic could not be placed: " + std::string ((LPCTSTR)problem);
		return false;
	}
	if (!moved) {
		std::vector<std::string> script;
		script.push_back ("add-script");
		script.push_back ("");
		script.push_back (START_SCRIPT);
		script.push_back (name + ".txt");
		if (!EditorMission_Add_Script (node, script, written, error)) {
			return false;
		}
	}

	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("cinematic", (name + ".txt").c_str ());
	json.String ("model", ("Cinematics\\" + model_file).c_str ());
	json.Unsigned ("trigger", node->Get_ID ());
	json.Bool ("moved", moved);
	json.Vector ("position", Vector3 ((float)x, (float)y, (float)z));
	json.Number ("heading_deg", heading);
	json.Number ("tilt_deg", tilt);
	json.Number ("start", first / 30.0);
	json.Number ("end", last / 30.0);
	json.String ("times_from", "the start of the cinematic, not of its camera");
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}



bool
Read_Music (const std::string &name, std::string &data)
{
	bool full = (name.size () > 1 && (name[1] == ':' || (name[0] == '\\' && name[1] == '\\')));
	if (full) {
		return Read_Whole (name, data);
	}
	if (Read_Whole (std::string ((LPCTSTR)::Get_File_Mgr ()->Make_Full_Path (name.c_str ())), data)) {
		return true;
	}
	bool ok = false;
	FileClass *file = (_TheFileFactory != NULL) ? _TheFileFactory->Get_File (File_Name (name).c_str ()) : NULL;
	if (file != NULL) {
		if (file->Is_Available () && file->Open ()) {
			int size = file->Size ();
			data.resize ((size > 0) ? size : 0);
			ok = size > 0 && file->Read (&data[0], size) == size;
			file->Close ();
		}
		_TheFileFactory->Return_File (file);
	}
	return ok;
}


void
Old_Music_Files (const std::string &block, std::vector<std::string> &files)
{
	std::vector<std::string> lines;
	Split_Lines (block, lines);
	for (size_t index = 0; index < lines.size (); index ++) {
		if (lines[index].compare (0, 7, "; file ") == 0 && lines[index].find_first_of ("\\/:", 7) == std::string::npos) {
			files.push_back (lines[index].substr (7));
		}
	}
	return ;
}


bool
Read_Sections (const std::string &name, const std::vector<std::string> &tokens, std::vector<SectionStruct> &sections, std::string &error)
{
	if ((tokens.size () - 2) % 5 != 0 || (tokens.size () - 2) / 5 > MAX_SECTIONS) {
		error = "usage: cinematic-music <name> [none | (<at> <from> <to> <fade in> <file>)...], at most " + Printed ("%d", (int)MAX_SECTIONS) + " parts";
		return false;
	}
	for (size_t at = 2; at < tokens.size (); at += 5) {
		SectionStruct section;
		if (!CinematicFiles::Parse_Time (tokens[at], section.At) || !CinematicFiles::Parse_Time (tokens[at + 1], section.From) ||
			 !CinematicFiles::Parse_Time (tokens[at + 2], section.To) || !CinematicFiles::Parse_Time (tokens[at + 3], section.FadeIn))
		{
			error = "times are seconds or m:ss, for example 42.5 or 1:05";
			return false;
		}
		section.Source = tokens[at + 4];
		std::string part = "part " + Printed ("%d", (int)sections.size () + 1) + ": ";
		if (section.To - section.From < 0.5 || section.At + section.To - section.From > MAX_SECONDS || section.FadeIn > section.To - section.From) {
			error = part + "it has to be at least half a second long, end within an hour, and not fade in for longer than it plays";
			return false;
		}
		if (!sections.empty ()) {
			const SectionStruct &before = sections.back ();
			if (section.At < before.At + before.To - before.From - 0.02) {
				error = part + "it starts before the one before it ends. Only one piece of music plays at a time; give them in order";
				return false;
			}
		}
		std::string music;
		if (!Read_Music (section.Source, music)) {
			error = part + "no music file " + section.Source;
			return false;
		}
		std::string ending;
		std::string problem;
		double length = 0;
		if (!CinematicFiles::Cut_Music (music, section.From, section.To, 0.5, section.Data, ending, length, problem)) {
			error = part + problem;
			return false;
		}
		section.File = name + "_m" + Printed ("%d", (int)sections.size () + 1) + ending;
		sections.push_back (section);
	}
	return true;
}


std::string
Music_Lines (const std::vector<SectionStruct> &sections)
{
	std::string slot = Printed ("%d", MUSIC_SLOT);
	std::string stop = Printed ("%d", MUSIC_STOP);
	std::string attach = "Attach_Script, " + slot + ", ";
	std::string notes;
	std::string lines = CinematicFiles::Line (1, "Create_Real_Object, " + slot + ", \"" + TRIGGER_PRESET + "\"");
	lines += CinematicFiles::Line (1, attach + "\"JFW_Stop_Background_Music_On_Custom\", \"" + stop + "\"");
	std::string events;
	int last = 1;
	for (size_t index = 0; index < sections.size (); index ++) {
		const SectionStruct &section = sections[index];
		std::string number = Printed ("%d", MUSIC_STOP + 1 + (int)index);
		int first = CinematicFiles::Frame (section.At);
		last = CinematicFiles::Frame (section.At + section.To - section.From);
		notes += "; file " + section.File + "\n; " + Printed ("%.2f", section.From) + " to " + Printed ("%.2f s of ", section.To) +
			File_Name (section.Source).substr (0, 80) + "\n";
		if (section.FadeIn > 0) {
			lines += CinematicFiles::Line (1, attach + "\"JFW_Fade_Background_Music_On_Custom\", \"" + number + "," + section.File + ",10," +
				Printed ("%d", (int)(section.FadeIn * 1000 + 0.5)) + "\"");
		} else {
			lines += CinematicFiles::Line (1, attach + "\"JFW_Set_Background_Music_On_Custom\", \"" + number + "," + section.File + "\"");
		}
		events += CinematicFiles::Line (first, "Send_Custom, #" + slot + ", " + number + ", 0");
		if (index + 1 == sections.size () || CinematicFiles::Frame (sections[index + 1].At) > last + 1) {
			events += CinematicFiles::Line (last, "Send_Custom, #" + slot + ", " + stop + ", 0");
		}
	}
	return notes + lines + events + CinematicFiles::Line (last + 30, "Destroy_Object, " + slot);
}


bool
Cinematic_Music (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	if (!Need_Level (error)) {
		return false;
	}
	std::string name;
	if (tokens.size () < 2) {
		error = "usage: cinematic-music <name> [none | (<at> <from> <to> <fade in> <file>)...]";
		return false;
	}
	if (!Plain_Name (tokens[1], MAX_MUSIC_NAME, name, error)) {
		return false;
	}
	std::string text = Read_Cinematic (name);
	std::string block = CinematicFiles::Get_Block (text, MUSIC_BLOCK);

	bool show = (tokens.size () == 2);
	bool none = (tokens.size () == 3 && Lower (tokens[2]) == "none");
	std::vector<SectionStruct> sections;
	if (!show && !none && !Read_Sections (name, tokens, sections, error)) {
		return false;
	}

	if (!show && !(none && block.empty ())) {
		std::vector<std::string> old_files;
		std::vector<std::string> new_files;
		Old_Music_Files (block, old_files);
		for (size_t index = 0; index < sections.size (); index ++) {
			const std::string &file = sections[index].File;
			bool ours = false;
			for (size_t other = 0; other < old_files.size (); other ++) {
				ours = ours || Lower (old_files[other]) == Lower (file);
			}
			if (!ours && Exists (Cinematics_Path (file))) {
				error = "there already is a Cinematics\\" + file + " that was not made for this cinematic; rename it or use another name";
				return false;
			}
			new_files.push_back (file);
		}
		for (size_t index = 0; index < sections.size (); index ++) {
			if (!Save_File (sections[index].File, sections[index].Data, error)) {
				return false;
			}
		}
		block = none ? std::string () : Music_Lines (sections);
		std::string written;
		if (!EditorMission_Write_File (name + ".txt", none ? CinematicFiles::Remove_Block (text, MUSIC_BLOCK) :
			CinematicFiles::Set_Block (text, MUSIC_BLOCK, block), written, error))
		{
			return false;
		}
		Change_Includes (old_files, new_files);
		for (size_t index = 0; index < old_files.size (); index ++) {
			bool used = false;
			for (size_t other = 0; other < new_files.size (); other ++) {
				used = used || Lower (old_files[index]) == Lower (new_files[other]);
			}
			if (!used) {
				::DeleteFile (Cinematics_Path (old_files[index]).c_str ());
			}
		}
	}

	std::vector<ObjectNodeClass *> starters;
	Find_Starters (name, starters);
	JsonWriterClass json;
	json.Begin_Object ();
	json.String ("cinematic", (name + ".txt").c_str ());
	json.String ("times_from", "the start of the cinematic, not of its camera");
	json.Begin_Array ("parts");
	for (size_t index = 0; index < sections.size (); index ++) {
		const SectionStruct &section = sections[index];
		json.Begin_Object ();
		json.Number ("at", section.At);
		json.Number ("until", section.At + section.To - section.From);
		json.Number ("from", section.From);
		json.Number ("to", section.To);
		json.String ("file", ("Cinematics\\" + section.File).c_str ());
		json.Integer ("bytes", (int)section.Data.size ());
		json.End_Object ();
	}
	json.End_Array ();
	if (show) {
		json.String ("lines", block.c_str ());
	}
	Starters_Json (json, starters);
	if (starters.empty ()) {
		json.String ("note", ("no object in the level starts it yet: use fixed-camera with this name, or put the script Test_Cinematic with " +
			name + ".txt on an object").c_str ());
	}
	json.End_Object ();
	result = json.Get_Text ();
	return true;
}

}


bool
EditorCinematics_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	std::string command = tokens.empty () ? std::string () : Lower (tokens[0]);
	handled = (command == "fixed-camera" || command == "cinematic-music");
	if (command == "fixed-camera") {
		return Fixed_Camera (tokens, result, error);
	}
	if (command == "cinematic-music") {
		return Cinematic_Music (tokens, result, error);
	}
	return false;
}
