// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "AssistantMoreTools.h"
#include "AssistantJson.h"
#include "AssistantNet.h"
#include "editorbatch.h"
#include <stdio.h>
#include <string.h>

using namespace AssistantNet;

namespace
{

class MoreErrorClass
{
public:
	MoreErrorClass (const std::string &text) : Text (text) {}
	std::string Text;
};


std::string
Quote (const std::string &text)
{
	if (text.find_first_of ("\"\r\n") != std::string::npos) {
		throw MoreErrorClass ("values cannot contain double quotes or line breaks");
	}
	return (text.empty () || text.find_first_of (" \t#") != std::string::npos) ? "\"" + text + "\"" : text;
}


std::string
Word (const AJson *value, const char *name)
{
	if (value == NULL) {
		throw MoreErrorClass (std::string (name) + " is missing");
	}
	if (value->Is_String ()) {
		return Quote (Utf8_To_Ansi (value->String));
	}
	if (value->Is_Number () || value->Type == AJson::JBOOL) {
		return value->Dump ();
	}
	throw MoreErrorClass (std::string (name) + " must be text or a number");
}


std::string
Word (const AJson &args, const char *name)
{
	return " " + Word (args.Get (name), name);
}


std::string
Number (double value)
{
	char text[64];
	::sprintf (text, " %.9g", value);
	return text;
}


std::string
Numbers (const AJson &args, const char *name, size_t count)
{
	const AJson *value = args.Get (name);
	if (value == NULL || !value->Is_Array () || value->Items.size () != count) {
		char text[64];
		::sprintf (text, " must be a list of %u numbers", (unsigned)count);
		throw MoreErrorClass (name + std::string (text));
	}
	std::string text;
	for (size_t index = 0; index < count; index ++) {
		if (!value->Items[index].Is_Number ()) {
			throw MoreErrorClass (std::string (name) + " must hold numbers");
		}
		text += Number (value->Items[index].Number);
	}
	return text;
}


std::string
Words (const AJson &args, const char *name)
{
	const AJson *list = args.Get (name);
	if (list == NULL || !list->Is_Array () || list->Items.empty ()) {
		throw MoreErrorClass (std::string (name) + " must be a list");
	}
	std::string text;
	for (size_t index = 0; index < list->Items.size (); index ++) {
		text += " " + Word (&list->Items[index], name);
	}
	return text;
}


std::string
Full_Path (const std::string &utf8)
{
	std::string path = Utf8_To_Ansi (utf8);
	if (path.empty ()) {
		throw MoreErrorClass ("the path is empty");
	}
	return EditorBatchClass::Resolve_Path (path);
}


std::string
Path (const AJson &args, const char *name)
{
	const AJson *value = args.Get (name);
	if (value == NULL || !value->Is_String ()) {
		throw MoreErrorClass (std::string (name) + " must be a path");
	}
	return " " + Quote (Full_Path (value->String));
}


std::string
Paths (const AJson &args, const char *name)
{
	const AJson *list = args.Get (name);
	std::string text;
	for (size_t index = 0; list != NULL && index < list->Items.size (); index ++) {
		text += " " + Quote (Full_Path (list->Items[index].String));
	}
	if (text.empty ()) {
		throw MoreErrorClass (std::string (name) + " must be a list of paths");
	}
	return text;
}


std::string
Run (const std::string &line)
{
	std::string result;
	std::string error;
	if (!EditorBatchClass::Run_Command (line.c_str (), result, error)) {
		throw MoreErrorClass (error.empty () ? "the command failed" : Ansi_To_Utf8 (error));
	}
	return result.empty () ? "null" : Ansi_To_Utf8 (result);
}


std::string
Named (const char *name, const std::string &utf8)
{
	return "{\"" + std::string (name) + "\":" + AJson::Quote (utf8) + "}";
}


std::string
Run_File (const std::string &command, const AJson &args, const char *done = "path", const std::string &rest = std::string ())
{
	Run (command + Path (args, "path") + rest);
	return Named (done, Ansi_To_Utf8 (Full_Path (args.Get_String ("path"))));
}


std::string
Limit (const AJson &args, int def)
{
	return Number (args.Get_Number ("limit", def));
}



std::string
Level_Background (const AJson &args)
{
	std::string line = "background";
	if (args.Has ("music")) {
		line += " music" + (args.Get_String ("music").empty () ? std::string (" none") : Word (args, "music"));
	}
	static const char *words[] = { "time", "light", "moon" };
	for (int index = 0; index < 3; index ++) {
		if (args.Has (words[index])) {
			line += std::string (" ") + words[index] + Word (args, words[index]);
		}
	}
	static const char *numbers[] = { "clouds", "fog_range", "fog_color", "wind" };
	for (int index = 0; index < 4; index ++) {
		if (args.Has (numbers[index])) {
			line += std::string (" ") + numbers[index] + Numbers (args, numbers[index], (index < 2) ? 2 : 3);
		}
	}
	if (args.Has ("fog")) {
		line += args.Get_Bool ("fog") ? " fog on" : " fog off";
	}
	if (args.Has ("precipitation")) {
		line += " precipitation" + Word (args, "precipitation");
		if (args.Get_String ("precipitation") != "none") {
			line += Number (args.Get_Number ("precipitation_density", 0.5));
		}
	}
	if (args.Has ("lightning")) {
		line += " lightning" + Word (args, "lightning");
		if (args.Get_String ("lightning") != "none") {
			if (!args.Has ("lightning_values")) {
				throw MoreErrorClass ("lightning_values are needed with lightning or war_blitz");
			}
			line += Numbers (args, "lightning_values", 5);
		}
	}
	return Run (line);
}


std::string
Level_Lighting (const AJson &args)
{
	if (args.Has ("ambient")) {
		Run ("ambient" + Numbers (args, "ambient", 3));
	}
	if (args.Has ("building_power")) {
		Run (args.Get_Bool ("building_power") ? "building-power on" : "building-power off");
	}
	std::string line = "sunlight";
	if (args.Has ("sun")) {
		line += args.Get_Bool ("sun") ? " on" : " off";
	}
	static const char *keys[] = { "yaw", "pitch", "intensity" };
	for (int index = 0; index < 3; index ++) {
		if (args.Has (keys[index])) {
			line += std::string (" ") + keys[index] + Word (args, keys[index]);
		}
	}
	if (args.Has ("color")) {
		line += " color" + Numbers (args, "color", 3);
	}
	return Run (line);
}


std::string
Camera_Settings (const AJson &args)
{
	std::string result;
	if (args.Has ("mode")) {
		result += ",\"mode\":" + Run ("camera-mode" + Word (args, "mode"));
	}
	if (args.Has ("auto_view_distance")) {
		result += ",\"auto_view_distance\":" + Run (args.Get_Bool ("auto_view_distance") ? "auto-view-distance on" : "auto-view-distance off");
	}
	if (args.Get_Bool ("level")) {
		result += ",\"level\":" + Run ("auto-level");
	}
	if (args.Get_Bool ("vis_camera")) {
		result += ",\"vis_camera\":" + Run ("vis-camera");
	}
	return "{" + (result.empty () ? result : result.substr (1)) + "}";
}


std::string
Harvester_Setup (const AJson &args)
{
	std::string team = Word (args, "team");
	std::string line = "harvester-setup" + team;
	static const char *points[] = { "dock", "creation" };
	for (int index = 0; index < 2; index ++) {
		const AJson *point = args.Get (points[index]);
		if (point != NULL) {
			line += std::string (" ") + points[index] + Numbers (*point, "position", 3) + Word (*point, "heading_deg");
		}
	}
	static const char *areas[] = { "field", "construction" };
	for (int index = 0; index < 2; index ++) {
		const AJson *area = args.Get (areas[index]);
		if (area != NULL) {
			line += std::string (" ") + areas[index] + Numbers (*area, "center", 3);
			line += area->Has ("size") ? Numbers (*area, "size", 2) : std::string ((index == 0) ? " 30 30" : " 12 12");
		}
	}
	const AJson *path = args.Get ("path");
	if (path != NULL && !path->Items.empty ()) {
		line += " path";
		for (size_t index = 0; index < path->Items.size (); index ++) {
			AJson point = AJson::Make_Object ();
			point.Set ("path", path->Items[index]);
			line += Numbers (point, "path", 3);
		}
	}
	std::string result = Run (line);
	if (args.Get_Bool ("generate_pathfind")) {
		Run ("pathfind");
		std::string check = Run ("harvester-check" + team);
		AJson whole;
		AJson checked;
		std::string ignore;
		if (AJson::Parse (result, whole, ignore) && whole.Is_Object () && AJson::Parse (check, checked, ignore) && checked.Has ("teams")) {
			whole.Set ("check", *checked.Get ("teams"));
			whole.Set ("pathfind", AJson::Make_String ("generated"));
			result = whole.Dump ();
		}
	}
	return result;
}


void
Add_Numbers (const AJson &value, const char *name, std::string &text)
{
	if (value.Is_Array ()) {
		for (size_t index = 0; index < value.Items.size (); index ++) {
			Add_Numbers (value.Items[index], name, text);
		}
	} else if (value.Is_Number ()) {
		text += (text.empty () ? "" : ",") + Number (value.Number).substr (1);
	} else {
		throw MoreErrorClass (std::string (name) + " must hold numbers");
	}
	return ;
}


std::string
Settings (const AJson &args, const char *leave_out)
{
	std::string text;
	for (size_t index = 0; index < args.Members.size (); index ++) {
		std::string name = args.Members[index].first;
		const AJson &value = args.Members[index].second;
		if (leave_out != NULL && name == leave_out) {
			continue;
		}
		bool names = (name == "presets" || name == "types" || name == "ids" || name == "on" || name == "avoid");
		if (name == "presets" || name == "types") {
			name.erase (name.size () - 1);
		}
		if (value.Is_Array () && names) {
			for (size_t item = 0; item < value.Items.size (); item ++) {
				const AJson &word = value.Items[item];
				text += " " + Quote (name + "=" + (word.Is_String () ? Utf8_To_Ansi (word.String) : word.Dump ()));
			}
		} else if (value.Is_Array ()) {
			std::string numbers;
			Add_Numbers (value, name.c_str (), numbers);
			text += " " + name + "=" + numbers;
		} else {
			text += " " + Quote (name + "=" + (value.Is_String () ? Utf8_To_Ansi (value.String) : value.Dump ()));
		}
	}
	return text;
}


std::string
Run_Tool (const std::string &name, const AJson &args)
{
	if (name == "objects_scatter") {
		return Run ("scatter" + Settings (args, NULL));
	}
	if (name == "objects_check") {
		return Run ("bulk-check" + Settings (args, NULL));
	}
	if (name == "objects_batch") {
		return Run ("bulk-" + args.Get_String ("action") + Settings (args, "action"));
	}
	if (name == "objects_duplicate") {
		return Run ("duplicate" + Word (args, "dx") + Word (args, "dy") + Word (args, "dz") + Words (args, "ids"));
	}
	if (name == "objects_replace") {
		return Run ("replace" + Word (args, "preset") + Words (args, "ids"));
	}
	if (name == "objects_lock") {
		return Run ((args.Get_Bool ("locked") ? "lock" : "unlock") + Words (args, "ids"));
	}
	if (name == "objects_select_same") {
		return Run ("select-same" + Word (args, "id_or_preset"));
	}
	if (name == "objects_export") {
		return Run_File ("export-objects" + Word (args, "kind"), args);
	}
	if (name == "objects_import") {
		return Run_File ("import-objects" + Word (args, "kind"), args, "imported");
	}
	if (name == "tiles_export") {
		return Run_File ("export-tiles", args);
	}
	if (name == "object_sphere") {
		return Run ("sphere" + Word (args, "id") + (args.Has ("radius") ? Word (args, "radius") : std::string ()));
	}
	if (name == "object_settings") {
		if (args.Has ("parameter") && !args.Has ("value")) {
			throw MoreErrorClass ("give a value with the parameter");
		}
		return Run ("instance-settings" + Word (args, "id") +
			(args.Has ("parameter") ? Word (args, "parameter") + Word (args, "value") : std::string ()));
	}
	if (name == "groups_list") {
		return Run ("groups");
	}
	if (name == "group_create") {
		std::string group = Word (args, "name");
		Run ("select" + Words (args, "ids"));
		return Run ("group-create" + group);
	}
	if (name == "group_select") {
		return Run ("group-select" + Word (args, "name"));
	}
	if (name == "group_delete") {
		return Run ("group-delete" + Word (args, "name"));
	}

	if (name == "building_points") {
		return Run ("points" + Word (args, "id"));
	}
	if (name == "building_add_point") {
		return Run ("add-point" + Word (args, "id") + Numbers (args, "position", 3) + Number (args.Get_Number ("heading_deg", 0)));
	}
	if (name == "building_move_point") {
		return Run ("move-point" + Word (args, "id") + Word (args, "point") + Numbers (args, "position", 3) +
			Number (args.Get_Number ("heading_deg", 0)));
	}
	if (name == "building_remove_point") {
		return Run ("remove-point" + Word (args, "id") + Word (args, "point"));
	}
	if (name == "harvester_check") {
		std::string team = args.Get_String ("team", "both");
		return Run ("harvester-check" + ((team != "both") ? Word (args, "team") : std::string ()) +
			(args.Get_Bool ("test_routes", true) ? "" : " nopaths"));
	}
	if (name == "harvester_setup") {
		return Harvester_Setup (args);
	}

	if (name == "level_background") {
		return Level_Background (args);
	}
	if (name == "level_lighting") {
		return Level_Lighting (args);
	}
	if (name == "light_solve") {
		Run (std::string ("light-solve") + (args.Get_Bool ("occlusion") ? " occlusion" : "") + (args.Get_Bool ("filtering") ? " filtering" : ""));
		return "{\"solved\":true}";
	}
	if (name == "lightmaps") {
		std::string action = args.Get_String ("action", "status");
		return Run ("lightmaps-" + action + ((action != "bake") ? std::string () :
			" quality=" + args.Get_String ("quality", "normal") + (args.Get_Bool ("replace") ? " replace=true" : "")));
	}
	if (name == "lights_export") {
		return Run_File ("export-lights", args);
	}
	if (name == "lights_import") {
		return Run_File (args.Get_Bool ("sun_only") ? "import-sunlight" : "import-lights", args, "imported");
	}

	if (name == "vis_discard") {
		return Run ("vis-discard");
	}
	if (name == "vis_optimize") {
		return Run ("vis-optimize");
	}
	if (name == "vis_stats") {
		return Run ("vis-stats" + Limit (args, 30));
	}
	if (name == "vis_report") {
		return Run ("vis-report" + Limit (args, 25));
	}
	if (name == "vis_point") {
		return Run ("vis-point" + Numbers (args, "camera", 3) + Numbers (args, "target", 3));
	}
	if (name == "vis_import") {
		return Run ("import-vis" + Paths (args, "paths"));
	}
	if (name == "vis_run_job") {
		return Run_File ("run-vis-job", args, "ran");
	}
	if (name == "vis_remap_export") {
		return Run_File ("export-vis-remap", args);
	}
	if (name == "vis_remap_import") {
		return Run_File ("import-vis-remap", args, "imported");
	}
	if (name == "culling_rebuild") {
		Run ("repartition");
		if (args.Get_Bool ("dynamic")) {
			Run ("build-dynamic-culling");
		}
		return Run ("verify-culling");
	}
	if (name == "pathfind_raw_sectors") {
		return Run ("raw-sectors");
	}
	if (name == "pathfind_discard") {
		return Run ("pathfind-discard");
	}
	if (name == "pathfind_import") {
		return Run_File ("import-pathfind", args, "imported");
	}
	if (name == "pathfind_show_sectors") {
		return Run (args.Get_Bool ("show") ? "show-sectors on" : "show-sectors off");
	}
	if (name == "path_test_objects") {
		return Run ("test-goto" + Word (args, "from") + Word (args, "to") + (args.Get_Bool ("vehicle") ? " vehicle" : "") +
			(args.Get_Bool ("animate") ? " animate" : ""));
	}
	if (name == "flight_data_generate") {
		Run ("flight-data");
		return "{\"generated\":true}";
	}

	if (name == "ids_check") {
		return Run ("check-ids");
	}
	if (name == "ids_fix") {
		return Run (args.Get_Bool ("unimportant") ? "remap-unimportant-ids" : "fix-ids");
	}
	if (name == "ids_remap") {
		return Run ("remap-ids" + Words (args, "ids"));
	}
	if (name == "ids_start") {
		return Run ("start-id" + (args.Has ("start_id") ? Word (args, "start_id") : std::string ()));
	}

	if (name == "camera_goto") {
		if (args.Has ("position")) {
			return Run ("goto" + Numbers (args, "position", 3));
		}
		if (!args.Has ("id")) {
			throw MoreErrorClass ("give id or position");
		}
		return Run ("goto" + Word (args, "id"));
	}
	if (name == "camera_settings") {
		return Camera_Settings (args);
	}

	if (name == "string_add") {
		return Run ("string-add" + Word (args, "name") + (args.Get_String ("category").empty () ? std::string (" -") : Word (args, "category")) +
			Word (args, "text"));
	}
	if (name == "string_voice") {
		std::string line = "string-voice" + Word (args, "string");
		if (args.Has ("sound") || args.Has ("animation")) {
			line += args.Has ("sound") ? Word (args, "sound") : std::string (" -");
		}
		return Run (line + (args.Has ("animation") ? Word (args, "animation") : std::string ()));
	}
	if (name == "string_category_add") {
		return Run ("string-category" + Word (args, "name"));
	}
	if (name == "string_ids_export") {
		return Run_File ("export-string-ids", args);
	}
	if (name == "string_ids_import") {
		return Run_File ("import-string-ids", args, "imported");
	}
	if (name == "strings_missing_translations") {
		return Run_File ("missing-translations", args, "path", Number (args.Get_Number ("language", 1)));
	}
	if (name == "strings_export_language") {
		return Run ("export-language" + Path (args, "path") + Word (args, "language") + (args.Get_Bool ("installer") ? " installer" : ""));
	}

	if (name == "package_include") {
		return Run ("include" + (args.Get_String ("file").empty () ? std::string () : Word (args, "file")));
	}
	if (name == "always_export") {
		Run ("export-always" + Path (args, "folder") + " local");
		return Named ("folder", Ansi_To_Utf8 (Full_Path (args.Get_String ("folder"))));
	}
	if (name == "levels_batch_export") {
		return Run ("batch-export" + Path (args, "output_dir") + (args.Get_Bool ("subfolders") ? " yes" : " no") + Paths (args, "levels"));
	}
	if (name == "report_file_usage") {
		return Run_File ("file-usage", args);
	}
	if (name == "level_autosave") {
		return Run ("autosave");
	}
	if (name == "asset_checkin") {
		return Run ("checkin" + Word (args, "file") + (args.Get_String ("comment").empty () ? std::string () : Word (args, "comment")));
	}
	if (name == "git_remote") {
		return Run ("git-" + args.Get_String ("action"));
	}
	if (name == "asset_tree") {
		return Run ("asset-tree" + (args.Has ("path") ? Path (args, "path") : std::string ()));
	}
	if (name == "asset_database") {
		return Run ("asset-database" + (args.Has ("path") ? Path (args, "path") : std::string ()));
	}
	throw MoreErrorClass ("unknown tool " + name);
}


const char *	MoreNames[] =
{
	"objects_scatter", "objects_batch", "objects_check",
	"objects_duplicate", "objects_replace", "objects_lock", "objects_select_same", "objects_export", "objects_import",
	"tiles_export", "object_sphere", "object_settings", "groups_list", "group_create", "group_select", "group_delete",
	"building_points", "building_add_point", "building_move_point", "building_remove_point", "harvester_check", "harvester_setup",
	"level_background", "level_lighting", "light_solve", "lightmaps", "lights_export", "lights_import",
	"vis_discard", "vis_optimize", "vis_stats", "vis_report", "vis_point", "vis_import", "vis_run_job", "vis_remap_export", "vis_remap_import",
	"culling_rebuild", "pathfind_raw_sectors", "pathfind_discard", "pathfind_import", "pathfind_show_sectors", "path_test_objects",
	"flight_data_generate", "ids_check", "ids_fix", "ids_remap", "ids_start", "camera_goto", "camera_settings",
	"string_add", "string_voice", "string_category_add", "string_ids_export", "string_ids_import", "strings_missing_translations",
	"strings_export_language", "package_include", "always_export", "levels_batch_export", "report_file_usage", "level_autosave",
	"asset_checkin", "git_remote", "asset_tree", "asset_database"
};


bool
Is_Type (const AJson &value, const std::string &type)
{
	return	(type == "string" && value.Is_String ()) || (type == "number" && value.Is_Number ()) ||
				(type == "integer" && value.Is_Integer ()) || (type == "boolean" && value.Type == AJson::JBOOL) ||
				(type == "array" && value.Is_Array ()) || (type == "object" && value.Is_Object ());
}


bool
Fits (const AJson &schema, const AJson &value, const std::string &where, std::string &error)
{
	const AJson *type = schema.Get ("type");
	if (type != NULL) {
		std::string wanted;
		bool fits = false;
		for (size_t index = 0; index < (type->Is_Array () ? type->Items.size () : 1); index ++) {
			std::string name = type->Is_Array () ? type->Items[index].String : type->String;
			fits = fits || Is_Type (value, name);
			wanted += (wanted.empty () ? "" : " or ") + name;
		}
		if (!fits) {
			error = where + " must be of type " + wanted;
			return false;
		}
	}
	const AJson *choices = schema.Get ("enum");
	if (choices != NULL) {
		std::string wanted;
		bool fits = false;
		for (size_t index = 0; index < choices->Items.size (); index ++) {
			fits = fits || value.Dump () == choices->Items[index].Dump ();
			wanted += (wanted.empty () ? "" : ", ") + choices->Items[index].String;
		}
		if (!fits) {
			error = where + " must be one of: " + wanted;
			return false;
		}
	}
	if (value.Is_Number () && value.Number < schema.Get_Number ("minimum", value.Number)) {
		error = where + " must be at least " + schema.Get ("minimum")->Dump ();
		return false;
	}
	if (value.Is_Array ()) {
		double count = (double)value.Items.size ();
		if (count < schema.Get_Number ("minItems", count) || count > schema.Get_Number ("maxItems", count)) {
			error = where + " has the wrong number of values";
			return false;
		}
		const AJson *items = schema.Get ("items");
		for (size_t index = 0; items != NULL && index < value.Items.size (); index ++) {
			if (!Fits (*items, value.Items[index], "each value of " + where, error)) {
				return false;
			}
		}
	}
	if (value.Is_Object ()) {
		const AJson *properties = schema.Get ("properties");
		const AJson *required = schema.Get ("required");
		for (size_t index = 0; required != NULL && index < required->Items.size (); index ++) {
			if (!value.Has (required->Items[index].String.c_str ())) {
				error = required->Items[index].String + " is missing" + ((where == "args") ? std::string () : " in " + where);
				return false;
			}
		}
		for (size_t index = 0; properties != NULL && index < value.Members.size (); index ++) {
			const std::string &name = value.Members[index].first;
			const AJson *property = properties->Get (name.c_str ());
			if (property == NULL) {
				error = "there is no argument called " + name;
				return false;
			}
			if (!Fits (*property, value.Members[index].second, name, error)) {
				return false;
			}
		}
	}
	return true;
}


const char *	Questions[][2] =
{
	{ "objects_export", "export the level's objects to %p" },
	{ "objects_import", "import objects from %p (static ones replace the level's; this cannot be undone)" },
	{ "tiles_export", "write a list of the tiles to %p" },
	{ "ids_fix", "give new IDs to objects whose IDs collide (this cannot be undone)" },
	{ "light_solve", "compute the static lighting (this can take minutes)" },
	{ "lightmaps", "bake or remove the terrain's lightmaps (baking can take minutes)" },
	{ "lights_export", "export the lights to %p" },
	{ "lights_import", "import lights from %p (this cannot be undone)" },
	{ "vis_discard", "throw away the level's VIS data (this cannot be undone)" },
	{ "vis_optimize", "optimize the VIS data (this can take minutes)" },
	{ "vis_import", "import VIS data from files, in place of the level's (this cannot be undone)" },
	{ "vis_run_job", "open and run the VIS job %p (this can take hours)" },
	{ "vis_remap_export", "export the VIS remap table to %p" },
	{ "vis_remap_import", "import the VIS remap table from %p (this cannot be undone)" },
	{ "culling_rebuild", "rebuild the culling system (this can take minutes)" },
	{ "pathfind_raw_sectors", "build the raw pathfind sectors, in place of the level's pathfind data (this can take minutes)" },
	{ "pathfind_discard", "throw away the level's pathfind data (this cannot be undone)" },
	{ "pathfind_import", "import pathfind data from %p, in place of the level's (this cannot be undone)" },
	{ "flight_data_generate", "generate flight data (this can take minutes)" },
	{ "string_ids_export", "write the string IDs to %p" },
	{ "string_ids_import", "read string IDs from %p into the strings database" },
	{ "strings_missing_translations", "write a report of missing translations to %p" },
	{ "strings_export_language", "export one language of the strings to %p" },
	{ "report_file_usage", "write a list of the files the level uses to %p" },
	{ "level_autosave", "write a recovery copy of the level" }
};

}


bool
AssistantMore_Is_Tool (const std::string &name)
{
	for (int index = 0; index < (int)(sizeof (MoreNames) / sizeof (MoreNames[0])); index ++) {
		if (name == MoreNames[index]) {
			return true;
		}
	}
	return false;
}


bool
AssistantMore_Run (const std::string &name, const AJson &args, std::string &result, std::string &error)
{
	try {
		result = Run_Tool (name, args);
		return true;
	} catch (const MoreErrorClass &problem) {
		error = problem.Text;
		return false;
	}
}


std::string
AssistantMore_Describe (const std::string &name, const AJson &args, bool &by_arguments)
{
	std::string path = args.Get_String ("path");

	by_arguments = true;
	if (name == "ids_start" && args.Has ("start_id")) {
		return "change the first ID for new objects to " + args.Get ("start_id")->Dump () + " (kept for later sessions)";
	}
	if (name == "asset_tree" && args.Has ("path")) {
		return "change the editor's asset folder to " + path + " (kept for later sessions)";
	}
	if (name == "asset_database" && args.Has ("path")) {
		return "change the editor's asset database to " + path + " (kept for later sessions)";
	}
	if (name == "string_voice" && (args.Has ("sound") || args.Has ("animation"))) {
		return "change the voice of a string (saved in the strings database at once)";
	}
	if (name == "harvester_setup" && args.Get_Bool ("generate_pathfind")) {
		return "set up the " + args.Get_String ("team") + " harvester and generate pathfind data (this can take minutes)";
	}
	if (name == "level_check" && args.Has ("report_path")) {
		return "write the level check to " + args.Get_String ("report_path");
	}
	if (name == "render_view" && args.Has ("path")) {
		return "save a picture of the 3D view as " + path;
	}
	by_arguments = false;

	if (name == "ids_remap") {
		return "give new IDs to objects " + (args.Has ("ids") ? args.Get ("ids")->Dump () : std::string ()) + " (scripts keep the old IDs; this cannot be undone)";
	}
	if (name == "string_add") {
		return "add the string " + args.Get_String ("name") + " (saved in the strings database at once)";
	}
	if (name == "string_category_add") {
		return "add the string category " + args.Get_String ("name") + " (saved in the strings database at once)";
	}
	if (name == "always_export") {
		return "export the always files to " + args.Get_String ("folder") + " (this can take minutes)";
	}
	if (name == "levels_batch_export") {
		const AJson *levels = args.Get ("levels");
		char count[64];
		::sprintf (count, "open and export %u levels to ", (unsigned)((levels != NULL) ? levels->Items.size () : 0));
		return count + args.Get_String ("output_dir") + " (this can take minutes)";
	}
	if (name == "asset_checkin") {
		return "check " + args.Get_String ("file") + " into the asset database";
	}
	if (name == "git_remote") {
		std::string action = args.Get_String ("action");
		if (action == "push") {
			return "push the asset database to its Git server";
		}
		return (action == "pull") ? "pull the asset database from its Git server" : "test the connection to the asset database's Git server";
	}
	for (int index = 0; index < (int)(sizeof (Questions) / sizeof (Questions[0])); index ++) {
		if (name == Questions[index][0]) {
			std::string text = Questions[index][1];
			size_t place = text.find ("%p");
			return (place == std::string::npos) ? text : text.replace (place, 2, path);
		}
	}
	return std::string ();
}


bool
AssistantMore_Check_Arguments (const AJson &schema, const AJson &args, std::string &error)
{
	return Fits (schema, args, "args", error);
}


void
AssistantMore_Words (const std::string &line, std::vector<std::string> &words)
{
	words.clear ();
	size_t index = 0;
	for (;;) {
		index = line.find_first_not_of (" \t", index);
		if (index == std::string::npos) {
			return ;
		}
		bool quoted = line[index] == '"';
		size_t start = quoted ? index + 1 : index;
		size_t end = quoted ? line.find ('"', start) : line.find_first_of (" \t", start);
		words.push_back (line.substr (start, (end == std::string::npos) ? end : end - start));
		if (end == std::string::npos) {
			return ;
		}
		index = end + (quoted ? 1 : 0);
	}
}


bool
AssistantMore_Only_Undoable (const std::string &line)
{
	std::vector<std::string> words;
	AssistantMore_Words (line, words);
	if (words.empty ()) {
		return false;
	}

	static const char *undoable[] = { "place", "waypath", "move", "set-position", "rename", "comment", "delete", "drop", "duplicate", "replace",
		"lock", "unlock", "undo", "redo", "scatter", "bulk-move", "bulk-drop", "bulk-turn", "bulk-delete", "bulk-check",
		"group-create", "group-delete", "set-preset", "preset-undo", "preset-redo", "preset-add", "preset-add-class", "preset-rename",
		"mesh-open", "mesh-show", "mesh-apply", "mesh-undo", "mesh-redo", "mesh-close",
		"mesh-add", "mesh-crop", "mesh-cut", "mesh-deform", "mesh-delete", "mesh-delete-faces", "mesh-delete-proxies", "mesh-duplicate",
		"mesh-flags", "mesh-import", "mesh-merge", "mesh-model-rename", "mesh-normals", "mesh-paint", "mesh-rename", "mesh-split",
		"mesh-subdivide", "mesh-texture", "mesh-transform", "mesh-uv" };
	for (int index = 0; index < (int)(sizeof (undoable) / sizeof (undoable[0])); index ++) {
		if (::_stricmp (words[0].c_str (), undoable[index]) == 0) {
			return true;
		}
	}
	return false;
}


bool
AssistantMore_Is_Incomplete (const std::string &line, std::string &usage)
{
	static const struct
	{
		const char *	Command;
		size_t			Least;
		const char *	Usage;
	}
	commands[] =
	{
		{ "open", 1, "open <level file>" }, { "save-copy", 1, "save-copy <file>" }, { "include", 0, "" },
		{ "export-game", 1, "export-game <file.mix>" }, { "export-json", 1, "export-json <file>" },
		{ "export-pathfind", 1, "export-pathfind <file>" }, { "export-vis", 1, "export-vis <file>" },
		{ "export-strings", 1, "export-strings <file>" }, { "import-strings", 1, "import-strings <file>" },
		{ "export-objects", 2, "export-objects <dynamic or static> <file>" }, { "import-objects", 2, "import-objects <dynamic or static> <file>" },
		{ "export-tiles", 1, "export-tiles <file>" }, { "export-lights", 1, "export-lights <file>" }, { "import-lights", 1, "import-lights <file>" },
		{ "import-vis", 1, "import-vis <file>..." }, { "import-pathfind", 1, "import-pathfind <file>" }, { "run-vis-job", 1, "run-vis-job <file.job>" },
		{ "presets-export", 2, "presets-export <preset or class> <file>" }, { "presets-import", 1, "presets-import <file>" },
		{ "render", 1, "render <picture file> [x y z tx ty tz]" }, { "preset-delete", 1, "preset-delete <preset>" },
		{ "remap-ids", 1, "remap-ids <id>..." }, { "add-script", 2, "add-script <id> <script> [parameters]" },
		{ "remove-script", 2, "remove-script <id> <script>" }, { "zone-size", 4, "zone-size <id> <size x> <size y> <size z>" },
		{ "import-mix", 1, "import-mix <file.mix>" }, { "file-usage", 1, "file-usage <file>" }
	};
	std::vector<std::string> words;
	AssistantMore_Words (line, words);
	for (int index = 0; !words.empty () && index < (int)(sizeof (commands) / sizeof (commands[0])); index ++) {
		if (::_stricmp (words[0].c_str (), commands[index].Command) == 0) {
			usage = commands[index].Usage;
			return words.size () - 1 < commands[index].Least;
		}
	}
	return false;
}


bool
AssistantMore_Only_Reads (const std::string &line)
{
	std::vector<std::string> words;
	AssistantMore_Words (line, words);
	if (words.empty ()) {
		return true;
	}

	static const char *read_only[] = { "help", "describe", "footprint", "list", "bulk-list", "bulk-select", "status", "presets", "preset", "groups", "echo",
		"preset-classes", "preset-uses", "preset-files", "preset-files-check", "missing-models",
		"scripts", "script-list", "spawn-points", "strings", "conversations", "conversation", "path-test", "mission-files",
		"mission-file-read", "mission-file-search", "game-test-report",
		"find", "points", "bounds", "check-ids", "vis-stats", "vis-report", "harvester-check", "verify-culling", "test-goto", "collision-ray",
		"vis-check-model", "vis-hash", "light-solve-hash",
		"mesh-info", "mesh-height", "mesh-raycast", "mesh-vertices", "mesh-check", "mesh-proxies", "mesh-inside", "mesh-status", "mesh-help",
		"select", "select-same", "group-select", "goto", "camera-mode", "auto-level", "vis-camera", "auto-view-distance", "show-sectors" };
	for (int index = 0; index < (int)(sizeof (read_only) / sizeof (read_only[0])); index ++) {
		if (::_stricmp (words[0].c_str (), read_only[index]) == 0) {
			for (size_t word = 1; word < words.size (); word ++) {
				if (::_stricmp (words[0].c_str (), "test-goto") == 0 && ::_stricmp (words[word].c_str (), "animate") == 0) {
					return false;
				}
			}
			return true;
		}
	}

	static const struct
	{
		const char *	Command;
		size_t			Most;
	}
	settings[] =
	{
		{ "check", 0 }, { "start-id", 0 }, { "asset-tree", 0 }, { "asset-database", 0 }, { "background", 0 }, { "ambient", 0 },
		{ "building-power", 0 }, { "sunlight", 0 }, { "level-settings", 0 }, { "include", 0 }, { "game-test-setup", 0 },
		{ "assistant-tools", 0 }, { "sphere", 1 }, { "instance-settings", 1 }, { "string-voice", 1 }
	};
	for (int index = 0; index < (int)(sizeof (settings) / sizeof (settings[0])); index ++) {
		if (::_stricmp (words[0].c_str (), settings[index].Command) == 0) {
			return words.size () - 1 <= settings[index].Most;
		}
	}
	return false;
}
