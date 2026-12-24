// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "AssistantMoreTools.h"
#include "AssistantMeshTools.h"
#include "AssistantAgent.h"
#include "editormissioncommands.h"
#include "leveledit.h"
#include <string.h>

using namespace AssistantNet;

extern bool Is_Hidden_Run (void);


static bool
Read_Json (const std::string &path, AJson &value, std::string &error)
{
	std::string text;
	if (!MissionFiles::Read_Whole (path, text)) {
		error = "could not read " + path;
		return false;
	}
	std::string problem;
	if (!AJson::Parse (text, value, problem) || !value.Is_Object ()) {
		error = path + " does not hold a JSON object" + (problem.empty () ? problem : ": " + problem);
		return false;
	}
	return true;
}


static bool
List_Tools (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	AJson answer = AJson::Make_Object ();
	AJson tools = AssistantToolsClass::Describe_All ();
	AJson sent = AJson::Make_Object ();
	sent.Set ("claude", AJson::Make_Number ((double)AssistantToolsClass::Anthropic_Tools ().Dump ().size ()));
	sent.Set ("openai", AJson::Make_Number ((double)AssistantToolsClass::Responses_Tools ().Dump ().size ()));
	sent.Set ("chat", AJson::Make_Number ((double)AssistantToolsClass::Chat_Tools ().Dump ().size ()));
	sent.Set ("instructions", AJson::Make_Number ((double)AssistantToolsClass::System_Prompt ().size ()));
	answer.Set ("characters_sent", sent);
	answer.Set ("tools", tools);
	if (tokens.size () < 2) {
		result = Utf8_To_Ansi (answer.Dump ());
		return true;
	}
	std::string path = MissionFiles::Join (tokens, 1);
	if (!MissionFiles::Write_Whole (path, answer.Dump ())) {
		error = "could not write " + path;
		return false;
	}
	result = "{\"tools\":" + AJson::Make_Number ((double)tools.Items.size ()).Dump () + "}";
	return true;
}


static bool
Run_One_Tool (const std::vector<std::string> &tokens, std::string &result, std::string &error)
{
	if (tokens.size () != 3) {
		error = "usage: assistant-tool <tool name> <file with its arguments as JSON>";
		return false;
	}
	AssistantToolCall call;
	call.Id = "test";
	call.Name = tokens[1];
	if (!Read_Json (tokens[2], call.Arguments, error)) {
		return false;
	}
	call.ArgumentsText = call.Arguments.Dump ();
	AssistantToolsClass::Unwrap (call);
	AssistantToolsClass::Last_Question ();
	AssistantToolResult tool_result;
	AssistantToolsClass::Run (call, true, tool_result);
	AJson answer = AJson::Make_Object ();
	answer.Set ("text", AJson::Make_String (tool_result.Text));
	answer.Set ("is_error", AJson::Make_Bool (tool_result.IsError));
	answer.Set ("asked", AJson::Make_String (AssistantToolsClass::Last_Question ()));
	answer.Set ("picture", AJson::Make_String (tool_result.ImageBase64.substr (0, 8)));
	result = Utf8_To_Ansi (answer.Dump ());
	return true;
}


bool
EditorAssistant_Run_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled)
{
	handled = true;
	std::string command = tokens.empty () ? std::string () : MissionFiles::Lower (tokens[0]);
	if (command == "assistant-tools") {
		return List_Tools (tokens, result, error);
	}
	if (command == "mesh-batch") {
		AJson args;
		if (tokens.size () != 2) {
			error = "usage: mesh-batch <file with {\"edits\":[...]}>";
			return false;
		}
		return Read_Json (tokens[1], args, error) && AssistantMesh_Run ("mesh_batch", args, result, error);
	}
	if (command == "mission-file-edit") {
		std::string old_text;
		std::string new_text;
		if (tokens.size () != 4) {
			error = "usage: mission-file-edit <name> <file with the old text> <file with the new text>";
			return false;
		}
		if (!MissionFiles::Read_Whole (tokens[2], old_text) || !MissionFiles::Read_Whole (tokens[3], new_text)) {
			error = "could not read the old or the new text";
			return false;
		}
		return EditorMission_Edit_File (tokens[1], old_text, new_text, result, error);
	}
	if (command == "assistant-tool" && ::Is_Hidden_Run ()) {
		return Run_One_Tool (tokens, result, error);
	}
	handled = false;
	return false;
}
