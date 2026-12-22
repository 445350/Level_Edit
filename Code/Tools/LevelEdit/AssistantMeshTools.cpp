// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "AssistantMeshTools.h"
#include "AssistantJson.h"
#include "editormeshcommands.h"
#include <stdio.h>
#include <math.h>
#include <vector>

namespace
{

std::string
Number_Text (double value)
{
	char buffer[64];
	if (value == (double)(long long)value && value > -1e15 && value < 1e15) {
		::sprintf (buffer, "%lld", (long long)value);
	} else {
		::sprintf (buffer, "%.9g", value);
	}
	return buffer;
}

bool
Value_Text (const AJson &value, std::string &text, std::string &error)
{
	switch (value.Type) {
		case AJson::JNUMBER:
			text = Number_Text (value.Number);
			return true;
		case AJson::JBOOL:
			text = value.Bool ? "true" : "false";
			return true;
		case AJson::JSTRING:
			text = value.String;
			return true;
		case AJson::JARRAY:
			text.erase ();
			for (size_t index = 0; index < value.Items.size (); index ++) {
				const AJson &item = value.Items[index];
				std::string part;
				if (item.Is_Array ()) {
					for (size_t k = 0; k < item.Items.size (); k ++) {
						if (!item.Items[k].Is_Number ()) {
							error = "point lists must hold numbers";
							return false;
						}
						part += (k ? "," : "") + Number_Text (item.Items[k].Number);
					}
					text += (index ? ";" : "") + part;
				} else if (!Value_Text (item, part, error)) {
					return false;
				} else {
					text += (index ? "," : "") + part;
				}
			}
			return true;
		default:
			error = "settings must be numbers, text, true/false or lists";
			return false;
	}
}

bool
Add_Setting (std::string &line, const std::string &key, const AJson &value, std::string &error)
{
	std::string text;
	if (!Value_Text (value, text, error)) {
		error = key + ": " + error;
		return false;
	}
	if (text.find_first_of ("\"\r\n") != std::string::npos || key.find_first_of (" \t=\"") != std::string::npos) {
		error = key + ": settings cannot contain quotes or line breaks";
		return false;
	}
	line += " ";
	if (text.empty () || text.find_first_of (" \t") != std::string::npos) {
		line += "\"" + key + "=" + text + "\"";
	} else {
		line += key + "=" + text;
	}
	return true;
}

bool
Add_Object (std::string &line, const AJson *object, std::string &error)
{
	if (object == NULL) {
		return true;
	}
	if (!object->Is_Object ()) {
		error = "region and args must be objects";
		return false;
	}
	for (size_t index = 0; index < object->Members.size (); index ++) {
		if (!Add_Setting (line, object->Members[index].first, object->Members[index].second, error)) {
			return false;
		}
	}
	return true;
}

bool
Edit_Line (const AJson &args, std::string &line, std::string &error)
{
	std::string command = args.Get_String ("command");
	if (command.empty () || command.find_first_of (" \t\"") != std::string::npos) {
		error = "command is required";
		return false;
	}
	line = "mesh-" + command;
	for (size_t index = 0; index < args.Members.size (); index ++) {
		const std::string &key = args.Members[index].first;
		if (key == "command" || key == "repeat") {
			continue;
		} else if (key == "region" || key == "args") {
			if (!Add_Object (line, &args.Members[index].second, error)) {
				return false;
			}
		} else if (!Add_Setting (line, key, args.Members[index].second, error)) {
			return false;
		}
	}
	return true;
}

const size_t MAX_BATCH_EDITS = 1000;
const double DEGREES = 180.0 / 3.14159265358979323846;

struct StopStruct
{
	double	X, Y, Z;
	double	Heading;
};

bool
Read_Point (const AJson &value, size_t least, double *xyz)
{
	if (!value.Is_Array () || value.Items.size () < least || value.Items.size () > 3) {
		return false;
	}
	xyz[0] = xyz[1] = xyz[2] = 0;
	for (size_t index = 0; index < value.Items.size (); index ++) {
		if (!value.Items[index].Is_Number ()) {
			return false;
		}
		xyz[index] = value.Items[index].Number;
	}
	return true;
}

bool
Repeat_Stops (const AJson &repeat, std::vector<StopStruct> &stops, std::string &error)
{
	const AJson *along = repeat.Get ("along");
	double every = repeat.Get_Number ("every", 0);
	double start = repeat.Get_Number ("start", 0);
	if (along == NULL || !along->Is_Array () || along->Items.size () < 2 || !(every > 0) || start < 0) {
		error = "repeat needs along: [[x,y,z],[x,y,z],...] and every: a distance above 0";
		return false;
	}
	double done = 0;
	for (size_t index = 0; index + 1 < along->Items.size (); index ++) {
		double a[3], b[3];
		if (!Read_Point (along->Items[index], 3, a) || !Read_Point (along->Items[index + 1], 3, b)) {
			error = "repeat: each point of along must be [x,y,z]";
			return false;
		}
		double length = ::sqrt ((b[0] - a[0]) * (b[0] - a[0]) + (b[1] - a[1]) * (b[1] - a[1]));
		if (length < 1e-6) {
			continue;
		}
		bool last = index + 2 == along->Items.size ();
		for (;;) {
			double next = start + every * (double)stops.size ();
			if (next > done + length + 1e-6 || (!last && next > done + length - 1e-6)) {
				break;
			}
			double t = (next - done) / length;
			StopStruct stop;
			stop.X = a[0] + (b[0] - a[0]) * t;
			stop.Y = a[1] + (b[1] - a[1]) * t;
			stop.Z = a[2] + (b[2] - a[2]) * t;
			stop.Heading = ::atan2 (b[1] - a[1], b[0] - a[0]) * DEGREES;
			stops.push_back (stop);
			if (stops.size () > MAX_BATCH_EDITS) {
				error = "repeat makes too many copies; use a larger every";
				return false;
			}
		}
		done += length;
	}
	if (stops.empty ()) {
		error = "repeat: start is past the end of the route";
		return false;
	}
	return true;
}

void
Move_Point (AJson &point, const double *xyz, const StopStruct &stop)
{
	double angle = stop.Heading / DEGREES;
	double out[3];
	out[0] = stop.X + xyz[0] * ::cos (angle) - xyz[1] * ::sin (angle);
	out[1] = stop.Y + xyz[0] * ::sin (angle) + xyz[1] * ::cos (angle);
	out[2] = stop.Z + xyz[2];
	for (size_t index = 0; index < point.Items.size (); index ++) {
		point.Items[index] = AJson::Make_Number (out[index]);
	}
}

bool
Edit_At_Stop (const AJson &edit, const StopStruct &stop, int number, AJson &out, std::string &error)
{
	std::string command = edit.Get_String ("command");
	out = edit;
	AJson *args = out.Get ("args");
	if ((command != "add" && command != "import") || args == NULL || !args->Is_Object ()) {
		error = "repeat works for add and import, with args";
		return false;
	}
	std::string type = args->Get_String ("type");
	if (command == "add" && (type == "grid" || type == "prism" || args->Has ("min") || args->Has ("max") || args->Has ("waypath"))) {
		error = "repeat needs positions it can move: center and size, from and to, or points with x,y,z";
		return false;
	}
	static const char *keys[] = { "center", "from", "to" };
	bool moved = false;
	for (int index = 0; index < 3; index ++) {
		AJson *point = args->Get (keys[index]);
		if (point == NULL) {
			continue;
		}
		double xyz[3];
		if (!Read_Point (*point, 3, xyz)) {
			error = std::string ("repeat: ") + keys[index] + " must be [x,y,z]";
			return false;
		}
		Move_Point (*point, xyz, stop);
		moved = true;
	}
	AJson *points = args->Get ("points");
	if (points != NULL && !points->Is_Array ()) {
		error = "repeat: points must be [[x,y,z],...]";
		return false;
	}
	for (size_t index = 0; points != NULL && index < points->Items.size (); index ++) {
		double xyz[3];
		if (!Read_Point (points->Items[index], 3, xyz)) {
			error = "repeat: points must be [[x,y,z],...]";
			return false;
		}
		Move_Point (points->Items[index], xyz, stop);
		moved = true;
	}
	if (!moved) {
		error = command == "import" ? "repeat: give to: [x,y,z], where the copy goes at each stop" :
			"repeat needs center, from and to, or points";
		return false;
	}
	if (command == "import" || type == "box") {
		args->Set ("heading", AJson::Make_Number (args->Get_Number ("heading", 0) + stop.Heading));
	}
	if (args->Has ("name")) {
		char text[32];
		::sprintf (text, "_%02d", number);
		args->Set ("name", AJson::Make_String (args->Get_String ("name") + text));
	}
	return true;
}

AJson
Short_Result (const std::string &command, const std::string &text)
{
	AJson full;
	std::string ignore;
	if (!AJson::Parse (text, full, ignore) || !full.Is_Object ()) {
		return AJson::Make_String (text);
	}
	AJson out = AJson::Make_Object ();
	for (size_t index = 0; index < full.Members.size (); index ++) {
		const std::string &key = full.Members[index].first;
		if (key == "undo_steps" ||
			 (command == "add" && key != "mesh" && key != "triangles" && key != "warning" && key != "ignored_parameters")) {
			continue;
		}
		out.Set (key.c_str (), full.Members[index].second);
	}
	return out;
}

bool
Run_Batch (const AJson &args, std::string &result, std::string &error)
{
	const AJson *edits = args.Get ("edits");
	if (edits == NULL || !edits->Is_Array () || edits->Items.empty ()) {
		error = "edits must be a list of {command, meshes, region, args}";
		return false;
	}
	if (!EditorMesh_Is_Open ()) {
		error = "no model is open: use mesh_open first";
		return false;
	}

	static const char *session_commands[] = { "open", "save", "show", "undo", "redo", "apply", "close", "status", "help" };
	std::vector<std::vector<std::string> > lines (edits->Items.size ());
	size_t total = 0;
	for (size_t index = 0; index < edits->Items.size (); index ++) {
		const AJson &edit = edits->Items[index];
		char where[48];
		::sprintf (where, "edit %u: ", (unsigned)(index + 1));
		std::string command = edit.Get_String ("command");
		for (int check = 0; check < (int)(sizeof (session_commands) / sizeof (session_commands[0])); check ++) {
			if (command == session_commands[check]) {
				error = std::string (where) + command + " cannot be in a batch (use its own tool); nothing was changed";
				return false;
			}
		}
		const AJson *repeat = edit.Has ("repeat") ? edit.Get ("repeat") : args.Get ("repeat");
		std::vector<StopStruct> stops;
		bool ok = repeat == NULL || Repeat_Stops (*repeat, stops, error);
		size_t copies = repeat == NULL ? 1 : stops.size ();
		for (size_t copy = 0; ok && copy < copies; copy ++) {
			AJson moved;
			std::string line;
			ok = (repeat == NULL || Edit_At_Stop (edit, stops[copy], (int)copy + 1, moved, error)) &&
				Edit_Line (repeat == NULL ? edit : moved, line, error);
			lines[index].push_back (line);
			total ++;
		}
		if (ok && total > MAX_BATCH_EDITS) {
			error = "too many edits in one batch (1000 at most, copies included)";
			ok = false;
		}
		if (!ok) {
			error = where + error + "; nothing was changed";
			return false;
		}
	}

	AJson results = AJson::Make_Array ();
	std::string failed;
	EditorMesh_Begin_Batch ();
	for (size_t index = 0; index < lines.size () && failed.empty (); index ++) {
		std::string command = edits->Items[index].Get_String ("command");
		bool repeated = lines[index].size () > 1;
		AJson entry = AJson::Make_Object ();
		AJson names = AJson::Make_Array ();
		for (size_t copy = 0; copy < lines[index].size (); copy ++) {
			std::string text;
			std::string why;
			if (!EditorMesh_Run_Line (lines[index][copy].c_str (), text, why)) {
				char where[96];
				if (repeated) {
					::sprintf (where, "edit %u, copy %u of %u: ", (unsigned)(index + 1), (unsigned)(copy + 1), (unsigned)lines[index].size ());
				} else {
					::sprintf (where, "edit %u: ", (unsigned)(index + 1));
				}
				failed = where + why;
				break;
			}
			AJson brief = Short_Result (command, text);
			if (!repeated) {
				entry = brief;
				continue;
			}
			if (brief.Has ("mesh")) {
				names.Add (*brief.Get ("mesh"));
			}
			if (brief.Has ("warning")) {
				entry.Set ("warning", *brief.Get ("warning"));
			}
			if (brief.Has ("ignored_parameters")) {
				entry.Set ("ignored_parameters", *brief.Get ("ignored_parameters"));
			}
		}
		if (failed.empty ()) {
			if (repeated) {
				entry.Set ("copies", AJson::Make_Number ((double)lines[index].size ()));
				if (!names.Items.empty ()) {
					entry.Set ("first", names.Items.front ());
					entry.Set ("last", names.Items.back ());
				}
			}
			results.Add (entry);
		}
	}
	std::string not_shown;
	bool changed = EditorMesh_End_Batch (true, not_shown);

	if (!failed.empty ()) {
		error = failed + (changed ? ". The edits before it are in place (one undo step); send only the rest again." :
			". Nothing was changed.");
		return false;
	}
	AJson answer = AJson::Make_Object ();
	answer.Set ("done", AJson::Make_Number ((double)total));
	answer.Set ("results", results);
	if (changed) {
		answer.Set ("shown_in_editor", AJson::Make_Bool (not_shown.empty ()));
		if (!not_shown.empty ()) {
			answer.Set ("not_shown_because", AJson::Make_String (not_shown));
		}
	}
	result = answer.Dump ();
	return true;
}

}


bool
AssistantMesh_Is_Tool (const std::string &name)
{
	return name == "mesh_open" || name == "mesh_edit" || name == "mesh_batch" || name == "mesh_query" ||
		name == "mesh_history" || name == "mesh_save";
}


bool
AssistantMesh_Run (const std::string &name, const AJson &args, std::string &result, std::string &error)
{
	if (name == "mesh_batch") {
		return Run_Batch (args, result, error);
	}
	std::string line;
	if (name == "mesh_open" || name == "mesh_save") {
		line = name == "mesh_open" ? "mesh-open" : "mesh-save";
		if (!Add_Object (line, &args, error)) {
			return false;
		}
	} else if (name == "mesh_edit" || name == "mesh_query") {
		if (!Edit_Line (args, line, error)) {
			return false;
		}
	} else if (name == "mesh_history") {
		std::string action = args.Get_String ("action");
		line = "mesh-" + action;
		if (args.Has ("steps") && !Add_Setting (line, "steps", *args.Get ("steps"), error)) {
			return false;
		}
		if (args.Has ("discard") && !Add_Setting (line, "discard", *args.Get ("discard"), error)) {
			return false;
		}
	} else {
		error = "not a mesh tool";
		return false;
	}
	return EditorMesh_Run_Line (line.c_str (), result, error);
}
