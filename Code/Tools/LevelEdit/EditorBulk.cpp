// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#include "stdafx.h"
#include "editorbulk.h"
#include "editorcommands.h"
#include "leveledit.h"
#include "leveleditdoc.h"
#include "sceneeditor.h"
#include "nodemgr.h"
#include "node.h"
#include "preset.h"
#include "presetmgr.h"
#include "mover.h"
#include "utils.h"
#include "phys.h"
#include "rendobj.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <float.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace
{

const float		RAY_DOWN			= 1000.0F;
const int		MOST_SCATTERED	= 5000;

struct BulkErrorClass
{
	BulkErrorClass (const std::string &text) : Text (text) {}
	std::string	Text;
};


std::string
Lower_Text (std::string text)
{
	for (size_t index = 0; index < text.size (); index ++) {
		text[index] = (char)::tolower ((BYTE)text[index]);
	}
	return text;
}


bool
Fits_Mask (const char *mask, const char *text)
{
	const char *star = NULL;
	const char *back = NULL;
	while (*text != 0) {
		if (*mask == '*') {
			star = ++ mask;
			back = text;
		} else if (*mask == '?' || *mask == *text) {
			mask ++;
			text ++;
		} else if (star != NULL) {
			mask = star;
			text = ++ back;
		} else {
			return false;
		}
	}
	while (*mask == '*') {
		mask ++;
	}
	return *mask == 0;
}


class WordsClass
{
public:
	WordsClass (const std::vector<std::string> &tokens)
	{
		for (size_t index = 1; index < tokens.size (); index ++) {
			size_t equals = tokens[index].find ('=');
			if (equals == std::string::npos || equals == 0) {
				throw BulkErrorClass ("expected name=value, not " + tokens[index]);
			}
			Values[Lower_Text (tokens[index].substr (0, equals))].push_back (tokens[index].substr (equals + 1));
		}
	}

	bool Has (const char *name) const	{ return Values.find (name) != Values.end (); }

	std::vector<std::string> Texts (const char *name)
	{
		Used[name] = true;
		std::map<std::string, std::vector<std::string> >::const_iterator found = Values.find (name);
		return (found == Values.end ()) ? std::vector<std::string> () : found->second;
	}

	std::string Text (const char *name, const char *def = "")
	{
		std::vector<std::string> texts = Texts (name);
		if (texts.size () > 1) {
			throw BulkErrorClass (std::string (name) + " is given twice");
		}
		return texts.empty () ? std::string (def) : texts[0];
	}

	std::vector<float> Numbers (const char *name)
	{
		std::vector<float> numbers;
		std::vector<std::string> texts = Texts (name);
		for (size_t index = 0; index < texts.size (); index ++) {
			std::string list = texts[index] + ",";
			for (size_t start = 0, comma; (comma = list.find (',', start)) != std::string::npos; start = comma + 1) {
				std::string text = list.substr (start, comma - start);
				char *end = NULL;
				double number = ::strtod (text.c_str (), &end);
				if (text.empty () || end == NULL || *end != 0 || !_finite (number)) {
					throw BulkErrorClass (std::string (name) + " must be numbers with commas between them");
				}
				numbers.push_back ((float)number);
			}
		}
		return numbers;
	}

	std::vector<float> Numbers (const char *name, size_t count, const char *what)
	{
		std::vector<float> numbers = Numbers (name);
		if (!numbers.empty () && numbers.size () != count) {
			throw BulkErrorClass (std::string (name) + " must be " + what);
		}
		return numbers;
	}

	float Number (const char *name, float def, float least = -FLT_MAX)
	{
		std::vector<float> numbers = Numbers (name, 1, "one number");
		float number = numbers.empty () ? def : numbers[0];
		if (number < least) {
			char text[96];
			::sprintf (text, " must be at least %g", least);
			throw BulkErrorClass (name + std::string (text));
		}
		return number;
	}

	bool Bool (const char *name)
	{
		std::string text = Lower_Text (Text (name, "false"));
		if (text != "true" && text != "false") {
			throw BulkErrorClass (std::string (name) + " must be true or false");
		}
		return text == "true";
	}

	void Check_All_Used (void) const
	{
		std::map<std::string, std::vector<std::string> >::const_iterator item;
		for (item = Values.begin (); item != Values.end (); ++ item) {
			if (Used.find (item->first) == Used.end ()) {
				throw BulkErrorClass ("this command has no " + item->first + "=");
			}
		}
	}

private:
	std::map<std::string, std::vector<std::string> >	Values;
	std::map<std::string, bool>								Used;
};


class AreaClass
{
public:
	AreaClass (WordsClass &words)
	{
		Box = words.Numbers ("box", 4, "x1,y1,x2,y2");
		Circle = words.Numbers ("circle", 3, "x,y,radius");
		Polygon = words.Numbers ("polygon");
		if ((Box.empty () ? 0 : 1) + (Circle.empty () ? 0 : 1) + (Polygon.empty () ? 0 : 1) > 1) {
			throw BulkErrorClass ("give one of box, circle and polygon");
		}
		if (!Box.empty ()) {
			if (Box[0] > Box[2]) {
				std::swap (Box[0], Box[2]);
			}
			if (Box[1] > Box[3]) {
				std::swap (Box[1], Box[3]);
			}
		}
		if (!Circle.empty () && Circle[2] <= 0) {
			throw BulkErrorClass ("the circle's radius must be above 0");
		}
		if (!Polygon.empty () && (Polygon.size () < 6 || Polygon.size () % 2 != 0)) {
			throw BulkErrorClass ("polygon must be at least three points, x,y,x,y,x,y");
		}
	}

	bool Is_Given (void) const		{ return !Box.empty () || !Circle.empty () || !Polygon.empty (); }

	bool Has (float x, float y) const
	{
		if (!Box.empty ()) {
			return x >= Box[0] && x <= Box[2] && y >= Box[1] && y <= Box[3];
		}
		if (!Circle.empty ()) {
			return (x - Circle[0]) * (x - Circle[0]) + (y - Circle[1]) * (y - Circle[1]) <= Circle[2] * Circle[2];
		}
		if (Polygon.empty ()) {
			return true;
		}
		bool inside = false;
		size_t count = Polygon.size () / 2;
		for (size_t index = 0, last = count - 1; index < count; last = index ++) {
			float x1 = Polygon[index * 2];
			float y1 = Polygon[index * 2 + 1];
			float x2 = Polygon[last * 2];
			float y2 = Polygon[last * 2 + 1];
			if ((y1 > y) != (y2 > y) && x < (x2 - x1) * (y - y1) / (y2 - y1) + x1) {
				inside = !inside;
			}
		}
		return inside;
	}

	void Bounds (float &x1, float &y1, float &x2, float &y2) const
	{
		if (!Box.empty ()) {
			x1 = Box[0];
			y1 = Box[1];
			x2 = Box[2];
			y2 = Box[3];
		} else if (!Circle.empty ()) {
			x1 = Circle[0] - Circle[2];
			y1 = Circle[1] - Circle[2];
			x2 = Circle[0] + Circle[2];
			y2 = Circle[1] + Circle[2];
		} else {
			x1 = y1 = FLT_MAX;
			x2 = y2 = -FLT_MAX;
			for (size_t index = 0; index < Polygon.size (); index += 2) {
				x1 = min (x1, Polygon[index]);
				x2 = max (x2, Polygon[index]);
				y1 = min (y1, Polygon[index + 1]);
				y2 = max (y2, Polygon[index + 1]);
			}
		}
	}

private:
	std::vector<float>	Box;
	std::vector<float>	Circle;
	std::vector<float>	Polygon;
};


bool
Is_Ground_Node (NodeClass *node)
{
	return node->Get_Type () == NODE_TYPE_TERRAIN || node->Get_Type () == NODE_TYPE_TERRAIN_SECTION;
}


std::string
Preset_Name (NodeClass *node)
{
	PresetClass *preset = node->Get_Preset ();
	return (preset != NULL && preset->Get_Name () != NULL) ? preset->Get_Name () : "";
}


void
Collect_Ids (const std::vector<std::string> &lists, std::vector<NodeClass *> &nodes)
{
	std::map<NodeClass *, bool> seen;
	for (size_t index = 0; index < lists.size (); index ++) {
		std::string list = lists[index] + ",";
		for (size_t start = 0, comma; (comma = list.find (',', start)) != std::string::npos; start = comma + 1) {
			std::string id = list.substr (start, comma - start);
			size_t dash = id.find ('-', 1);
			if (dash != std::string::npos && id.find_first_not_of ("0123456789-") == std::string::npos) {
				unsigned long first = ::strtoul (id.c_str (), NULL, 10);
				unsigned long last = ::strtoul (id.c_str () + dash + 1, NULL, 10);
				if (last < first || last - first > 100000) {
					throw BulkErrorClass ("the IDs " + id + " are not a range");
				}
				for (unsigned long number = first; number <= last; number ++) {
					NodeClass *node = NodeMgrClass::Find_Node ((uint32)number);
					if (node != NULL && !seen[node]) {
						seen[node] = true;
						nodes.push_back (node);
					}
				}
				continue;
			}
			NodeClass *node = EditorCommandsClass::Find_Node (id.c_str ());
			if (node == NULL) {
				throw BulkErrorClass ("no object with ID or name " + id);
			}
			if (!seen[node]) {
				seen[node] = true;
				nodes.push_back (node);
			}
		}
	}
	return ;
}


void
Collect (WordsClass &words, std::vector<NodeClass *> &nodes)
{
	AreaClass area (words);
	std::vector<std::string> presets = words.Texts ("preset");
	std::vector<std::string> types = words.Texts ("type");
	std::vector<std::string> ids = words.Texts ("ids");
	std::vector<float> heights = words.Numbers ("z", 2, "lowest,highest");
	bool selected = words.Bool ("selected");
	bool all = words.Bool ("all");
	if (!area.Is_Given () && presets.empty () && types.empty () && ids.empty () && heights.empty () && !selected && !all) {
		throw BulkErrorClass ("say which objects: preset, type, box, circle, polygon, z, ids or selected (or all=true for every object)");
	}
	if (!ids.empty () && selected) {
		throw BulkErrorClass ("give ids or selected, not both");
	}

	for (size_t index = 0; index < types.size (); index ++) {
		types[index] = Lower_Text (types[index]);
		int type = 0;
		while (type < NODE_TYPE_COUNT && types[index] != EditorCommandsClass::Get_Node_Type_Name (type)) {
			type ++;
		}
		if (type >= NODE_TYPE_COUNT) {
			throw BulkErrorClass ("there is no object type " + types[index]);
		}
	}

	std::vector<std::string> masks;
	std::vector<PresetClass *> exact;
	for (size_t index = 0; index < presets.size (); index ++) {
		if (presets[index].find_first_of ("*?") != std::string::npos) {
			masks.push_back (Lower_Text (presets[index]));
		} else {
			PresetClass *preset = EditorCommandsClass::Find_Preset (presets[index].c_str ());
			if (preset == NULL) {
				throw BulkErrorClass ("no preset with name or ID " + presets[index]);
			}
			exact.push_back (preset);
		}
	}

	std::vector<NodeClass *> from;
	if (!ids.empty ()) {
		Collect_Ids (ids, from);
	} else if (selected) {
		NODE_LIST selection;
		EditorCommandsClass::Get_Selection (selection);
		for (int index = 0; index < selection.Count (); index ++) {
			from.push_back (selection[index]);
		}
	} else {
		for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
			from.push_back (node);
		}
	}

	bool named = !ids.empty () || selected || !presets.empty () || !types.empty ();
	for (size_t index = 0; index < from.size (); index ++) {
		NodeClass *node = from[index];
		if (node->Get_Type () == NODE_TYPE_TERRAIN_SECTION || (Is_Ground_Node (node) && !named)) {
			continue;
		}
		if (!types.empty () && std::find (types.begin (), types.end (), std::string (EditorCommandsClass::Get_Node_Type_Name (node->Get_Type ()))) == types.end ()) {
			continue;
		}
		if (!presets.empty ()) {
			bool fits = node->Get_Preset () != NULL && std::find (exact.begin (), exact.end (), node->Get_Preset ()) != exact.end ();
			std::string name = Lower_Text (Preset_Name (node));
			for (size_t mask = 0; mask < masks.size () && !fits && !name.empty (); mask ++) {
				fits = Fits_Mask (masks[mask].c_str (), name.c_str ());
			}
			if (!fits) {
				continue;
			}
		}
		Vector3 position = node->Get_Position ();
		if (!area.Has (position.X, position.Y) || (!heights.empty () && (position.Z < heights[0] || position.Z > heights[1]))) {
			continue;
		}
		nodes.push_back (node);
	}
	return ;
}


int
Remove_Locked (std::vector<NodeClass *> &nodes)
{
	std::vector<NodeClass *> unlocked;
	for (size_t index = 0; index < nodes.size (); index ++) {
		if (!nodes[index]->Is_Locked ()) {
			unlocked.push_back (nodes[index]);
		}
	}
	int locked = (int)(nodes.size () - unlocked.size ());
	nodes.swap (unlocked);
	return locked;
}


void
To_List (const std::vector<NodeClass *> &nodes, NODE_LIST &list)
{
	for (size_t index = 0; index < nodes.size (); index ++) {
		list.Add (nodes[index]);
	}
	return ;
}


std::string
Id_Ranges (const std::vector<NodeClass *> &nodes)
{
	std::vector<uint32> ids;
	for (size_t index = 0; index < nodes.size (); index ++) {
		ids.push_back (nodes[index]->Get_ID ());
	}
	std::sort (ids.begin (), ids.end ());
	std::string text;
	size_t first = 0;
	while (first < ids.size ()) {
		size_t last = first;
		while (last + 1 < ids.size () && ids[last + 1] == ids[last] + 1) {
			last ++;
		}
		char range[64];
		if (last == first) {
			::sprintf (range, "%u", (unsigned)ids[first]);
		} else {
			::sprintf (range, "%u-%u", (unsigned)ids[first], (unsigned)ids[last]);
		}
		text += (text.empty () ? "" : ",") + std::string (range);
		first = last + 1;
	}
	return text;
}


void
Counts_Json (JsonWriterClass &json, const char *key, const std::map<std::string, int> &counts)
{
	json.Begin_Object (key);
	std::map<std::string, int>::const_iterator item;
	for (item = counts.begin (); item != counts.end (); ++ item) {
		json.Integer (item->first.c_str (), item->second);
	}
	json.End_Object ();
	return ;
}


void
Count_Presets (const std::vector<NodeClass *> &nodes, std::map<std::string, int> &counts)
{
	for (size_t index = 0; index < nodes.size (); index ++) {
		std::string name = Preset_Name (nodes[index]);
		counts[name.empty () ? EditorCommandsClass::Get_Node_Type_Name (nodes[index]->Get_Type ()) : name] ++;
	}
	return ;
}


class GroundClass
{
public:
	GroundClass (const std::vector<NodeClass *> *only)
	{
		if (only != NULL) {
			for (size_t index = 0; index < only->size (); index ++) {
				Ignore ((*only)[index]);
			}
		} else {
			for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
				if (!Is_Ground_Node (node)) {
					Ignore (node);
				}
			}
		}
	}

	~GroundClass (void)
	{
		for (size_t index = 0; index < Ignored.size (); index ++) {
			Ignored[index]->Dec_Ignore_Counter ();
			Ignored[index]->Release_Ref ();
		}
	}

	bool Find (float x, float y, float from_z, Vector3 &point, Vector3 &normal, std::string *part = NULL) const
	{
		Vector3 start (x, y, from_z);
		Vector3 end (x, y, from_z - RAY_DOWN);
		CastResultStruct result;
		PhysClass *hit = MoverClass::Cast_Ray (result, start, end, GAME_COLLISION_GROUP);
		if (hit == NULL) {
			return false;
		}
		point = start + (end - start) * result.Fraction;
		normal = result.Normal;
		if (part != NULL) {
			RenderObjClass *model = hit->Peek_Model ();
			*part = (model != NULL && model->Get_Name () != NULL) ? model->Get_Name () : "";
			size_t dot = part->find ('.');
			if (dot != std::string::npos) {
				part->erase (0, dot + 1);
			}
		}
		return true;
	}

private:
	GroundClass (const GroundClass &);
	void operator= (const GroundClass &);

	void Ignore (NodeClass *node)
	{
		PhysClass *object = node->Peek_Physics_Obj ();
		if (object != NULL) {
			object->Inc_Ignore_Counter ();
			object->Add_Ref ();
			Ignored.push_back (object);
		}
	}

	std::vector<PhysClass *>	Ignored;
};


Matrix3D
Aligned (const Matrix3D &old, const Vector3 &normal)
{
	Vector3 up = normal;
	up.Normalize ();
	Vector3 x_axis = old.Get_X_Vector ();
	x_axis = x_axis - up * Vector3::Dot_Product (x_axis, up);
	if (x_axis.Length2 () < 0.0001F) {
		x_axis = Vector3 (1, 0, 0) - up * up.X;
	}
	x_axis.Normalize ();
	Vector3 y_axis;
	Vector3::Cross_Product (up, x_axis, &y_axis);
	return Matrix3D (x_axis, y_axis, up, old.Get_Translation ());
}


class DiceClass
{
public:
	DiceClass (unsigned int seed) : State (seed * 2654435761u + 1)
	{
		if (State == 0) {
			State = 1;
		}
	}

	float Next (void)
	{
		State ^= State << 13;
		State ^= State >> 17;
		State ^= State << 5;
		return (float)(State >> 8) / 16777216.0F;
	}

private:
	unsigned int	State;
};


unsigned int
Seed_Of (WordsClass &words)
{
	if (!words.Has ("seed")) {
		return (::GetTickCount () % 100000) + 1;
	}
	return (unsigned int)words.Number ("seed", 1, 0);
}


struct DropStruct
{
	DropStruct (void) : Offset (0), Up (50.0F), Align (false), Anything (false) {}

	void Read (WordsClass &words)
	{
		Offset = words.Number ("offset", 0);
		Up = words.Number ("up", 50.0F, 0);
		Align = words.Bool ("align");
		std::string onto = Lower_Text (words.Text ("onto", "ground"));
		if (onto != "ground" && onto != "anything") {
			throw BulkErrorClass ("onto must be ground or anything");
		}
		Anything = (onto == "anything");
	}

	float	Offset;
	float	Up;
	bool	Align;
	bool	Anything;
};


void
Drop (const std::vector<NodeClass *> &nodes, const DropStruct &how, JsonWriterClass &json)
{
	std::vector<NodeClass *> no_ground;
	float most_up = 0;
	float most_down = 0;
	int dropped = 0;
	{
		GroundClass ground (how.Anything ? &nodes : NULL);
		for (size_t index = 0; index < nodes.size (); index ++) {
			NodeClass *node = nodes[index];
			Vector3 old = node->Get_Position ();
			Vector3 point;
			Vector3 normal;
			if (!ground.Find (old.X, old.Y, old.Z + how.Up, point, normal)) {
				no_ground.push_back (node);
				continue;
			}
			Matrix3D tm = node->Get_Transform ();
			if (how.Align && node->Can_Be_Rotated_Freely () && !node->Is_Rotation_Restricted ()) {
				tm = Aligned (tm, normal);
			}
			float z = point.Z + how.Offset + EditorCommandsClass::Get_Origin_Height (node);
			tm.Set_Translation (Vector3 (old.X, old.Y, z));
			node->Set_Transform (tm);
			most_up = max (most_up, z - old.Z);
			most_down = max (most_down, old.Z - z);
			dropped ++;
		}
	}
	json.Integer ("dropped", dropped);
	json.Number ("most_up", most_up);
	json.Number ("most_down", most_down);
	if (!no_ground.empty ()) {
		json.Integer ("without_ground", (int)no_ground.size ());
		json.String ("without_ground_ids", Id_Ranges (no_ground).c_str ());
	}
	return ;
}


void
Begin_Move (const std::vector<NodeClass *> &nodes)
{
	NODE_LIST list;
	To_List (nodes, list);
	::Get_Scene_Editor ()->Begin_Operation (OPERATION_MOVE, &list);
	return ;
}


void
Finish_Move (void)
{
	::Get_Scene_Editor ()->End_Operation ();
	::Set_Modified ();
	::Refresh_Main_View ();
	return ;
}


void
Run_Bulk (const std::string &action, WordsClass &words, JsonWriterClass &json)
{
	bool lists = (action == "list" || action == "select");
	bool moves = (action == "move" || action == "drop" || action == "turn");
	if (!lists && !moves && action != "delete") {
		throw BulkErrorClass ("there is no command bulk-" + action);
	}
	std::vector<NodeClass *> nodes;
	Collect (words, nodes);

	if (lists) {
		int limit = (int)words.Number ("limit", 0, 0);
		words.Check_All_Used ();
		if (action == "select") {
			NODE_LIST list;
			To_List (nodes, list);
			EditorCommandsClass::Select_Nodes (list);
		}
		std::map<std::string, int> counts;
		Count_Presets (nodes, counts);
		json.Integer ("count", (int)nodes.size ());
		Counts_Json (json, "presets", counts);
		json.String ("ids", Id_Ranges (nodes).c_str ());
		if (limit > 0) {
			json.Begin_Array ("objects");
			for (size_t index = 0; index < nodes.size () && (int)index < limit; index ++) {
				json.Begin_Object ();
				json.Unsigned ("id", nodes[index]->Get_ID ());
				json.String ("preset", Preset_Name (nodes[index]).c_str ());
				json.Vector ("position", nodes[index]->Get_Position ());
				json.End_Object ();
			}
			json.End_Array ();
		}
		return ;
	}

	int locked = Remove_Locked (nodes);
	std::map<std::string, int> counts;
	Count_Presets (nodes, counts);

	if (action == "delete") {
		words.Check_All_Used ();
		json.Integer ("deleted", (int)nodes.size ());
		if (!nodes.empty ()) {
			NODE_LIST list;
			To_List (nodes, list);
			CString error;
			if (!EditorCommandsClass::Delete_Nodes (list, error)) {
				throw BulkErrorClass ((LPCTSTR)error);
			}
			::Set_Modified ();
		}
	} else {
		Vector3 offset (0, 0, 0);
		bool drop = (action == "drop");
		bool one_heading = false;
		float heading = 0;
		unsigned int seed = 0;
		if (action == "move") {
			offset.Set (words.Number ("dx", 0), words.Number ("dy", 0), words.Number ("dz", 0));
			drop = words.Bool ("drop");
			if (offset.Length2 () == 0 && !drop) {
				throw BulkErrorClass ("give dx, dy or dz");
			}
		} else if (action == "turn") {
			one_heading = words.Has ("heading");
			heading = words.Number ("heading", 0);
			seed = Seed_Of (words);
		}
		DropStruct how;
		if (drop) {
			how.Read (words);
		}
		words.Check_All_Used ();

		if (action != "drop") {
			json.Integer ((action == "move") ? "moved" : "turned", (int)nodes.size ());
		}
		if (nodes.empty ()) {
			if (drop) {
				json.Integer ("dropped", 0);
			}
		} else {
			Begin_Move (nodes);
			if (offset.Length2 () != 0) {
				for (size_t index = 0; index < nodes.size (); index ++) {
					nodes[index]->Translate (offset);
				}
			}
			if (action == "turn") {
				DiceClass dice (seed);
				for (size_t index = 0; index < nodes.size (); index ++) {
					Matrix3D tm (1);
					tm.Rotate_Z (DEG_TO_RADF (one_heading ? heading : dice.Next () * 360.0F));
					tm.Set_Translation (nodes[index]->Get_Position ());
					nodes[index]->Set_Transform (tm);
				}
			}
			if (drop) {
				Drop (nodes, how, json);
			}
			Finish_Move ();
		}
	}

	Counts_Json (json, "presets", counts);
	if (locked > 0) {
		json.Integer ("locked_left_alone", locked);
	}
	return ;
}


struct OffStruct
{
	NodeClass *	Node;
	float			Height;
};

bool
Is_Worse (const OffStruct &a, const OffStruct &b)
{
	return ::fabs (a.Height) > ::fabs (b.Height);
}


void
Run_Check (WordsClass &words, JsonWriterClass &json)
{
	std::vector<NodeClass *> nodes;
	Collect (words, nodes);
	float tolerance = words.Number ("tolerance", 0.5F, 0);
	float spacing = words.Number ("spacing", 0, 0);
	int limit = (int)words.Number ("limit", 20, 0);
	bool fix = words.Bool ("fix");
	DropStruct how;
	how.Read (words);
	words.Check_All_Used ();

	std::vector<OffStruct> off;
	std::vector<NodeClass *> wrong;
	std::vector<NodeClass *> no_ground;
	int floating = 0;
	int buried = 0;
	{
		GroundClass ground (how.Anything ? &nodes : NULL);
		for (size_t index = 0; index < nodes.size (); index ++) {
			Vector3 position = nodes[index]->Get_Position ();
			Vector3 point;
			Vector3 normal;
			if (!ground.Find (position.X, position.Y, position.Z + how.Up, point, normal)) {
				no_ground.push_back (nodes[index]);
				continue;
			}
			OffStruct item;
			item.Node = nodes[index];
			item.Height = position.Z - point.Z - how.Offset - EditorCommandsClass::Get_Origin_Height (nodes[index]);
			if (::fabs (item.Height) > tolerance) {
				floating += (item.Height > 0) ? 1 : 0;
				buried += (item.Height < 0) ? 1 : 0;
				off.push_back (item);
				wrong.push_back (nodes[index]);
			}
		}
	}
	std::sort (off.begin (), off.end (), Is_Worse);

	json.Integer ("checked", (int)nodes.size ());
	json.Integer ("floating", floating);
	json.Integer ("buried", buried);
	json.Integer ("without_ground", (int)no_ground.size ());
	if (!no_ground.empty ()) {
		json.String ("without_ground_ids", Id_Ranges (no_ground).c_str ());
	}
	if (!off.empty ()) {
		json.String ("off_ground_ids", Id_Ranges (wrong).c_str ());
		json.Begin_Array ("worst");
		for (size_t index = 0; index < off.size () && (int)index < limit; index ++) {
			json.Begin_Object ();
			json.Unsigned ("id", off[index].Node->Get_ID ());
			json.String ("preset", Preset_Name (off[index].Node).c_str ());
			json.Vector ("position", off[index].Node->Get_Position ());
			json.Number ("above_ground", off[index].Height);
			json.End_Object ();
		}
		json.End_Array ();
	}

	if (spacing > 0) {
		std::vector<std::pair<float, NodeClass *> > row;
		for (size_t index = 0; index < nodes.size (); index ++) {
			row.push_back (std::make_pair (nodes[index]->Get_Position ().X, nodes[index]));
		}
		std::sort (row.begin (), row.end ());
		int pairs = 0;
		json.Begin_Array ("too_close");
		for (size_t index = 0; index < row.size (); index ++) {
			Vector3 here = row[index].second->Get_Position ();
			for (size_t other = index + 1; other < row.size () && row[other].first - row[index].first < spacing; other ++) {
				Vector3 apart = row[other].second->Get_Position () - here;
				float distance = (float)::sqrt (apart.X * apart.X + apart.Y * apart.Y);
				if (distance >= spacing) {
					continue;
				}
				pairs ++;
				if (pairs <= limit) {
					json.Begin_Object ();
					json.Unsigned ("id", row[index].second->Get_ID ());
					json.Unsigned ("other", row[other].second->Get_ID ());
					json.Number ("distance", distance);
					json.End_Object ();
				}
			}
		}
		json.End_Array ();
		json.Integer ("too_close_pairs", pairs);
	}

	if (fix) {
		int locked = Remove_Locked (wrong);
		if (locked > 0) {
			json.Integer ("locked_left_alone", locked);
		}
		json.Begin_Object ("fixed");
		if (wrong.empty ()) {
			json.Integer ("dropped", 0);
		} else {
			Begin_Move (wrong);
			Drop (wrong, how, json);
			Finish_Move ();
		}
		json.End_Object ();
	}
	return ;
}


bool
Fits_Any (const std::vector<std::string> &masks, const std::string &text)
{
	for (size_t index = 0; index < masks.size (); index ++) {
		if (Fits_Mask (masks[index].c_str (), text.c_str ())) {
			return true;
		}
	}
	return false;
}


void
Run_Scatter (WordsClass &words, JsonWriterClass &json)
{
	AreaClass area (words);
	if (!area.Is_Given ()) {
		throw BulkErrorClass ("say where: box, circle or polygon");
	}
	std::vector<std::string> names = words.Texts ("preset");
	if (names.empty ()) {
		throw BulkErrorClass ("say what to place: preset");
	}
	std::vector<PresetClass *> presets;
	for (size_t index = 0; index < names.size (); index ++) {
		PresetClass *preset = EditorCommandsClass::Find_Preset (names[index].c_str ());
		if (preset == NULL) {
			throw BulkErrorClass ("no preset with name or ID " + names[index]);
		}
		presets.push_back (preset);
	}
	std::vector<float> weights = words.Numbers ("weights");
	if (weights.empty ()) {
		weights.resize (presets.size (), 1.0F);
	}
	float total_weight = 0;
	bool below = false;
	for (size_t index = 0; index < weights.size (); index ++) {
		total_weight += weights[index];
		below = below || weights[index] < 0;
	}
	if (weights.size () != presets.size () || total_weight <= 0 || below) {
		throw BulkErrorClass ("weights must be one number for each preset, none below 0");
	}
	int count = (int)words.Number ("count", 0, 0);
	if (count < 1 || count > MOST_SCATTERED) {
		throw BulkErrorClass ("count must be 1 to 5000");
	}
	float spacing = words.Number ("spacing", 2.0F, 0);
	float clear = words.Number ("clear", 0.5F, 0);
	float max_slope = words.Number ("max_slope", 45.0F, 0);
	float offset = words.Number ("offset", 0);
	bool align = words.Bool ("align");
	bool one_heading = words.Has ("heading");
	float heading = words.Number ("heading", 0);
	std::vector<float> heights = words.Numbers ("z", 2, "lowest,highest");
	std::vector<std::string> on = words.Texts ("on");
	std::vector<std::string> avoid = words.Texts ("avoid");
	std::transform (on.begin (), on.end (), on.begin (), Lower_Text);
	std::transform (avoid.begin (), avoid.end (), avoid.begin (), Lower_Text);
	unsigned int seed = Seed_Of (words);
	words.Check_All_Used ();

	std::vector<AABoxClass> boxes;
	float top = 0;
	float x1 = 0;
	float y1 = 0;
	float x2 = 0;
	float y2 = 0;
	area.Bounds (x1, y1, x2, y2);
	for (NodeClass *node = NodeMgrClass::Get_First (); node != NULL; node = NodeMgrClass::Get_Next (node)) {
		PhysClass *object = node->Peek_Physics_Obj ();
		if (Is_Ground_Node (node) || object == NULL || object->Peek_Model () == NULL) {
			continue;
		}
		const AABoxClass &box = object->Get_Cull_Box ();
		if (box.Center.X + box.Extent.X + clear >= x1 && box.Center.X - box.Extent.X - clear <= x2 &&
			 box.Center.Y + box.Extent.Y + clear >= y1 && box.Center.Y - box.Extent.Y - clear <= y2)
		{
			boxes.push_back (box);
		}
	}
	Vector3 level_min;
	Vector3 level_max;
	::Get_Scene_Editor ()->Get_Level_Extents (level_min, level_max);
	top = max (level_max.Z, -RAY_DOWN) + 1.0F;
	top = min (top, RAY_DOWN);

	DiceClass dice (seed);
	std::vector<Matrix3D> places;
	std::vector<size_t> kinds;
	std::map<std::string, int> refused;
	std::map<std::string, int> parts;
	{
		GroundClass ground (NULL);
		float slope_z = (float)::cos (DEG_TO_RADF (min (max_slope, 90.0F))) - 0.0001F;
		int tries = count * 40 + 500;
		while (tries -- > 0 && (int)places.size () < count) {
			float x = x1 + (x2 - x1) * dice.Next ();
			float y = y1 + (y2 - y1) * dice.Next ();
			float turn = dice.Next () * 360.0F;
			float pick = dice.Next () * total_weight;
			if (!area.Has (x, y)) {
				continue;
			}
			bool close = false;
			for (size_t index = 0; index < places.size () && !close; index ++) {
				float dx = places[index].Get_X_Translation () - x;
				float dy = places[index].Get_Y_Translation () - y;
				close = dx * dx + dy * dy < spacing * spacing;
			}
			if (close) {
				refused["too close to another new one"] ++;
				continue;
			}
			Vector3 point;
			Vector3 normal;
			std::string part;
			if (!ground.Find (x, y, top, point, normal, &part)) {
				refused["no ground"] ++;
				continue;
			}
			if (!heights.empty () && (point.Z < heights[0] || point.Z > heights[1])) {
				refused["outside z"] ++;
				continue;
			}
			std::string low_part = Lower_Text (part);
			if ((!on.empty () && !Fits_Any (on, low_part)) || Fits_Any (avoid, low_part)) {
				refused["on " + part] ++;
				continue;
			}
			if (normal.Z < slope_z) {
				refused["too steep"] ++;
				continue;
			}
			for (size_t index = 0; index < boxes.size () && !close; index ++) {
				const AABoxClass &box = boxes[index];
				close = ::fabs (box.Center.X - x) < box.Extent.X + clear && ::fabs (box.Center.Y - y) < box.Extent.Y + clear &&
					point.Z < box.Center.Z + box.Extent.Z && point.Z > box.Center.Z - box.Extent.Z - 3.0F;
			}
			if (close) {
				refused["another object is there"] ++;
				continue;
			}
			size_t kind = 0;
			while (kind + 1 < presets.size () && pick >= weights[kind]) {
				pick -= weights[kind];
				kind ++;
			}
			Matrix3D tm (1);
			tm.Rotate_Z (DEG_TO_RADF (one_heading ? heading : turn));
			tm.Set_Translation (point + Vector3 (0, 0, offset));
			if (align) {
				tm = Aligned (tm, normal);
			}
			places.push_back (tm);
			kinds.push_back (kind);
			parts[part] ++;
		}
	}

	std::vector<NodeClass *> placed;
	std::string problem;
	if (!places.empty ()) {
		EditorAddTrackerClass tracker;
		for (size_t index = 0; index < places.size (); index ++) {
			CString error;
			NodeClass *node = EditorCommandsClass::Place_Preset (presets[kinds[index]], &places[index], error);
			if (node == NULL) {
				problem = names[kinds[index]] + ": " + (LPCTSTR)error;
				break;
			}
			float lift = EditorCommandsClass::Get_Origin_Height (node);
			if (lift > 0) {
				node->Translate (Vector3 (0, 0, lift));
			}
			placed.push_back (node);
		}
	}
	if (placed.empty () && !problem.empty ()) {
		throw BulkErrorClass (problem);
	}
	if (!placed.empty ()) {
		::Set_Modified ();
	}
	::Refresh_Main_View ();

	std::map<std::string, int> counts;
	Count_Presets (placed, counts);
	json.Integer ("placed", (int)placed.size ());
	json.Integer ("asked_for", count);
	if (!problem.empty ()) {
		json.String ("stopped", problem.c_str ());
	}
	json.String ("ids", Id_Ranges (placed).c_str ());
	Counts_Json (json, "presets", counts);
	Counts_Json (json, "on_parts", parts);
	if ((int)placed.size () < count) {
		Counts_Json (json, "places_refused", refused);
	}
	json.Unsigned ("seed", seed);
	return ;
}

}


bool
EditorBulk_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	std::string command = tokens.empty () ? std::string () : Lower_Text (tokens[0]);
	handled = (command == "scatter" || command.compare (0, 5, "bulk-") == 0);
	if (!handled) {
		return false;
	}
	if (::Get_Current_Document () == NULL || ::Get_Scene_Editor () == NULL) {
		error = "no level is open";
		return false;
	}
	try {
		WordsClass words (tokens);
		JsonWriterClass json;
		json.Begin_Object ();
		if (command == "scatter") {
			Run_Scatter (words, json);
		} else if (command == "bulk-check") {
			Run_Check (words, json);
		} else {
			Run_Bulk (command.substr (5), words, json);
		}
		json.End_Object ();
		result = json.Get_Text ();
	} catch (const BulkErrorClass &problem) {
		error = problem.Text;
		return false;
	}
	return true;
}
