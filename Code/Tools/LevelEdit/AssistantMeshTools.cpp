// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "AssistantMeshTools.h"
#include "AssistantJson.h"
#include "editormeshcommands.h"
#include <stdio.h>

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

}


bool
AssistantMesh_Is_Tool (const std::string &name)
{
	return name == "mesh_open" || name == "mesh_edit" || name == "mesh_query" || name == "mesh_history" || name == "mesh_save";
}


bool
AssistantMesh_Run (const std::string &name, const AJson &args, std::string &result, std::string &error)
{
	std::string line;
	if (name == "mesh_open" || name == "mesh_save") {
		line = name == "mesh_open" ? "mesh-open" : "mesh-save";
		if (!Add_Object (line, &args, error)) {
			return false;
		}
	} else if (name == "mesh_edit" || name == "mesh_query") {
		std::string command = args.Get_String ("command");
		if (command.empty () || command.find_first_of (" \t\"") != std::string::npos) {
			error = "command is required";
			return false;
		}
		line = "mesh-" + command;
		for (size_t index = 0; index < args.Members.size (); index ++) {
			const std::string &key = args.Members[index].first;
			if (key == "command") {
				continue;
			} else if (key == "region" || key == "args") {
				if (!Add_Object (line, &args.Members[index].second, error)) {
					return false;
				}
			} else if (!Add_Setting (line, key, args.Members[index].second, error)) {
				return false;
			}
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
