// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorfind.h"
#include "editorcommands.h"
#include "editorpresetcommands.h"
#include "node.h"
#include "nodetypes.h"
#include "objectnode.h"
#include "spawnernode.h"
#include "preset.h"
#include "definition.h"
#include "parameter.h"
#include "parametertypes.h"
#include "editscript.h"


EditorFindClass::EditorFindClass (const char *text, int where)
	:	Text ((text != NULL) ? text : ""),
		Where (where)
{
	for (size_t index = 0; index < Text.size (); index ++) {
		Text[index] = (char)::tolower ((unsigned char)Text[index]);
	}
	return ;
}


const char *
EditorFindClass::Get_Title (int where)
{
	static const char *titles[WHERE_COUNT] = { "Names and IDs", "Scripts and parameters", "Models", "Comments", "All of these" };
	return titles[where];
}


bool
EditorFindClass::Parse (const std::string &name, int &where)
{
	static const char *names[WHERE_COUNT] = { "names", "scripts", "models", "comments", "all" };
	for (int index = 0; index < WHERE_COUNT; index ++) {
		if (::_stricmp (names[index], name.c_str ()) == 0) {
			where = index;
			return true;
		}
	}
	return false;
}


bool
EditorFindClass::Contains (const char *text) const
{
	if (text == NULL) {
		return false;
	}
	std::string low = text;
	for (size_t index = 0; index < low.size (); index ++) {
		low[index] = (char)::tolower ((unsigned char)low[index]);
	}
	return low.find (Text) != std::string::npos;
}


bool
EditorFindClass::Script_Matches (const char *name, const char *params, std::string &why) const
{
	if (name == NULL || name[0] == 0 || (!Contains (name) && !Contains (params))) {
		return false;
	}
	why = std::string ("script ") + name;
	if (params != NULL && params[0] != 0) {
		why += std::string (" (") + params + ")";
	}
	return true;
}


bool
EditorFindClass::Comment_Matches (const char *comment, std::string &why) const
{
	if (comment == NULL || comment[0] == 0 || !Contains (comment)) {
		return false;
	}
	std::string text = comment;
	for (size_t index = 0; index < text.size (); index ++) {
		text[index] = ((unsigned char)text[index] < ' ') ? ' ' : text[index];
	}
	why = "comment " + ((text.size () > 100) ? text.substr (0, 100) + "..." : text);
	return true;
}


bool
EditorFindClass::Search_Preset (PresetClass *preset, std::string &why) const
{
	bool all = (Where == EVERYTHING);
	bool found = false;
	std::vector<DefinitionClass *> definitions;
	if (Where != COMMENTS && preset->Get_Definition () != NULL) {
		Preset_Own_Definitions (preset, definitions);
	}
	for (size_t each = 0; each < definitions.size () && !found; each ++) {
		DefinitionClass *definition = definitions[each];
		for (int index = 0; index < definition->Get_Parameter_Count () && !found; index ++) {
			ParameterClass *parameter = definition->Lock_Parameter (index);
			int type = (parameter != NULL) ? parameter->Get_Type () : -1;
			if (type == ParameterClass::TYPE_SCRIPT && Where != MODELS) {
				ScriptParameterClass *script = (ScriptParameterClass *)parameter;
				found = Script_Matches (script->Get_Script_Name (), script->Get_Params (), why);
			} else if (type == ParameterClass::TYPE_SCRIPTLIST && Where != MODELS) {
				DynamicVectorClass<StringClass> &names = ((ScriptListParameterClass *)parameter)->Get_Name_List ();
				DynamicVectorClass<StringClass> &params = ((ScriptListParameterClass *)parameter)->Get_Param_List ();
				for (int entry = 0; entry < names.Count () && !found; entry ++) {
					found = Script_Matches (names[entry], (entry < params.Count ()) ? (const char *)params[entry] : "", why);
				}
			} else if (type == ParameterClass::TYPE_FILENAME && Where != SCRIPTS) {
				std::string value;
				Preset_Parameter_To_Text (parameter, value);
				size_t slash = value.find_last_of ("\\/");
				std::string file = (slash == std::string::npos) ? value : value.substr (slash + 1);
				if (file.size () > 4 && ::_stricmp (file.c_str () + file.size () - 4, ".w3d") == 0 && Contains (file.c_str ())) {
					why = "model " + file;
					found = true;
				}
			}
			if (parameter != NULL) {
				definition->Unlock_Parameter (index);
			}
		}
	}
	return found || ((all || Where == COMMENTS) && Comment_Matches (preset->Get_Comments (), why));
}


bool
EditorFindClass::Matches (PresetClass *preset, std::string &why)
{
	why = "";
	if (Where == NAMES || Where == EVERYTHING) {
		char id[32];
		::sprintf (id, "%u", preset->Get_ID ());
		if (Contains (preset->Get_Name ()) || Text == id) {
			return true;
		}
	}
	return (Where != NAMES) && Search_Preset (preset, why);
}


bool
EditorFindClass::Matches (NodeClass *node, std::string &why)
{
	why = "";
	bool all = (Where == EVERYTHING);
	PresetClass *preset = node->Get_Preset ();
	if (all || Where == NAMES) {
		char id[32];
		::sprintf (id, "%u", node->Get_ID ());
		if (Contains (node->Get_Name ()) || Text == id || (preset != NULL && Contains (preset->Get_Name ()))) {
			return true;
		}
	}
	if (all || Where == SCRIPTS) {
		SCRIPT_LIST *scripts = NULL;
		if (node->Get_Type () == NODE_TYPE_SPAWNER) {
			scripts = &((SpawnerNodeClass *)node)->Get_Scripts ();
		} else if (node->As_ObjectNodeClass () != NULL) {
			scripts = &node->As_ObjectNodeClass ()->Get_Scripts ();
		}
		for (int index = 0; scripts != NULL && index < scripts->Count (); index ++) {
			if (Script_Matches ((*scripts)[index]->Get_Name (), (*scripts)[index]->Get_Composite_String (), why)) {
				return true;
			}
		}
	}
	if (all || Where == MODELS) {
		const char *model = node->Get_Model_Name ();
		if (model != NULL && model[0] != 0 && Contains (model)) {
			why = std::string ("model ") + model;
			return true;
		}
	}
	if ((all || Where == COMMENTS) && Comment_Matches (node->Get_Comments (), why)) {
		return true;
	}
	if (preset == NULL || Where == NAMES || Where == COMMENTS) {
		return false;
	}

	std::map<PresetClass *, std::pair<bool, std::string> >::iterator known = Presets.find (preset);
	if (known == Presets.end ()) {
		std::string text;
		bool found = Search_Preset (preset, text) && text.compare (0, 8, "comment ") != 0;
		known = Presets.insert (std::make_pair (preset, std::make_pair (found, text + " of its preset"))).first;
	}
	if (known->second.first) {
		why = known->second.second;
	}
	return known->second.first;
}


bool
Editor_Find_Take_Where (const std::vector<std::string> &tokens, size_t &argc, int &where, std::string &error)
{
	if (argc >= 1 && tokens[argc].compare (0, 3, "in=") == 0) {
		if (!EditorFindClass::Parse (tokens[argc].substr (3), where)) {
			error = "in= needs names, scripts, models, comments or all";
			return false;
		}
		argc --;
	}
	return true;
}


void
Editor_Find_Reasons_Json (JsonWriterClass &json, const std::vector<std::pair<unsigned long, std::string> > &reasons)
{
	if (reasons.empty ()) {
		return ;
	}
	json.Begin_Array ("found_in");
	for (size_t index = 0; index < reasons.size (); index ++) {
		json.Begin_Object ();
		json.Unsigned ("id", reasons[index].first);
		json.String ("text", reasons[index].second.c_str ());
		json.End_Object ();
	}
	json.End_Array ();
	return ;
}
