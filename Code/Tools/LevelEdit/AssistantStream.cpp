// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "AssistantStream.h"


void
AssistantStreamClass::On_Data (const char *data, size_t size)
{
	size_t from = 0;
	for (size_t index = 0; index < size; index ++) {
		if (data[index] == '\n') {
			Pending.append (data + from, index - from);
			if (!Pending.empty () && Pending[Pending.size () - 1] == '\r') {
				Pending.resize (Pending.size () - 1);
			}
			std::string line;
			line.swap (Pending);
			Line (line);
			from = index + 1;
		}
	}
	Pending.append (data + from, size - from);
	return ;
}


void
AssistantStreamClass::Line (const std::string &line)
{
	if (!line.empty ()) {
		size_t colon = line.find (':');
		std::string field = line.substr (0, colon);
		std::string value = (colon == std::string::npos) ? std::string () : line.substr (colon + 1);
		if (!value.empty () && value[0] == ' ') {
			value.erase (0, 1);
		}
		if (field == "event") {
			Name = value;
		} else if (field == "data") {
			Data += (Data.empty () ? "" : "\n") + value;
		}
		return ;
	}

	std::string name;
	std::string data;
	name.swap (Name);
	data.swap (Data);
	if (data == "[DONE]") {
		End_Of_Data ();
		return ;
	}
	AJson json;
	std::string ignore;
	if (!data.empty () && AJson::Parse (data, json, ignore) && json.Is_Object ()) {
		Event (name.empty () ? json.Get_String ("type") : name, data, json);
	}
	return ;
}


void
AssistantStreamClass::Add_Text (const std::string &text)
{
	if (!text.empty ()) {
		TextSoFar += text;
		Text_Added ();
	}
	return ;
}


void
AssistantStreamClass::Set_Error (const std::string &body, int status)
{
	if (ErrorBody.empty ()) {
		ErrorBody = body;
		ErrorStatus = status;
	}
	return ;
}


void
AnthropicStreamClass::Event (const std::string &name, const std::string &data, const AJson &json)
{
	if (name == "message_start") {
		const AJson *message = json.Get ("message");
		Message = (message != NULL) ? *message : AJson::Make_Object ();

	} else if (name == "content_block_start") {
		const AJson *block = json.Get ("content_block");
		size_t index = (size_t)json.Get_Number ("index");
		if (block == NULL || index != Blocks.size ()) {
			return ;
		}
		BlockStruct entry;
		entry.Block = *block;
		entry.Text = block->Get_String ("type") == "thinking" ? block->Get_String ("thinking") : block->Get_String ("text");
		entry.Signature = block->Get_String ("signature");
		entry.Finished = false;
		Blocks.push_back (entry);
		if (block->Get_String ("type") == "text") {
			Add_Text ((Text ().empty () ? "" : "\n") + entry.Text);
		}

	} else if (name == "content_block_delta") {
		const AJson *delta = json.Get ("delta");
		size_t index = (size_t)json.Get_Number ("index");
		if (delta == NULL || index >= Blocks.size ()) {
			return ;
		}
		BlockStruct &entry = Blocks[index];
		std::string type = delta->Get_String ("type");
		if (type == "text_delta") {
			entry.Text += delta->Get_String ("text");
			Add_Text (delta->Get_String ("text"));
		} else if (type == "input_json_delta") {
			entry.Input += delta->Get_String ("partial_json");
		} else if (type == "thinking_delta") {
			entry.Text += delta->Get_String ("thinking");
		} else if (type == "signature_delta") {
			entry.Signature += delta->Get_String ("signature");
		} else if (type == "citations_delta" && delta->Has ("citation")) {
			AJson *list = entry.Block.Get ("citations");
			if (list == NULL || !list->Is_Array ()) {
				entry.Block.Set ("citations", AJson::Make_Array ());
				list = entry.Block.Get ("citations");
			}
			list->Add (*delta->Get ("citation"));
		}

	} else if (name == "content_block_stop") {
		size_t index = (size_t)json.Get_Number ("index");
		if (index < Blocks.size ()) {
			Blocks[index].Finished = true;
		}

	} else if (name == "message_delta") {
		const AJson *delta = json.Get ("delta");
		for (size_t index = 0; delta != NULL && index < delta->Members.size (); index ++) {
			Message.Set (delta->Members[index].first.c_str (), delta->Members[index].second);
		}

	} else if (name == "message_stop") {
		Done = true;

	} else if (name == "error") {
		const AJson *error = json.Get ("error");
		std::string type = (error != NULL) ? error->Get_String ("type") : std::string ();
		static const struct { const char *Type; int Status; } kinds[] = { { "overloaded_error", 529 }, { "rate_limit_error", 429 },
			{ "api_error", 500 }, { "timeout_error", 504 }, { "invalid_request_error", 400 }, { "request_too_large", 413 } };
		int status = 0;
		for (int index = 0; index < (int)(sizeof (kinds) / sizeof (kinds[0])); index ++) {
			status = (type == kinds[index].Type) ? kinds[index].Status : status;
		}
		Set_Error (data, status);
	}
	return ;
}


std::string
AnthropicStreamClass::Reply (void) const
{
	std::string content = "[";
	for (size_t index = 0; index < Blocks.size (); index ++) {
		const BlockStruct &entry = Blocks[index];
		AJson block = entry.Block;
		std::string type = block.Get_String ("type");
		std::string text;
		if (type == "text") {
			block.Set ("text", AJson::Make_String (entry.Text));
			text = entry.Text.empty () ? std::string () : block.Dump ();
		} else if (type == "thinking") {
			block.Set ("thinking", AJson::Make_String (entry.Text));
			block.Set ("signature", AJson::Make_String (entry.Signature));
			text = block.Dump ();
		} else if (type == "tool_use" && !entry.Input.empty ()) {
			AJson input;
			std::string ignore;
			if (entry.Finished && AJson::Parse (entry.Input, input, ignore) && input.Is_Object ()) {
				text = "{";
				for (size_t member = 0; member < block.Members.size (); member ++) {
					const std::string &key = block.Members[member].first;
					text += (member > 0 ? "," : "") + AJson::Quote (key) + ":" +
						(key == "input" ? entry.Input : block.Members[member].second.Dump ());
				}
				text += "}";
			}
		} else if (entry.Finished) {
			text = block.Dump ();
		}
		if (!text.empty ()) {
			content += (content.size () > 1 ? "," : "") + text;
		}
	}
	content += "]";

	std::string reply = "{\"content\":" + content;
	for (size_t index = 0; index < Message.Members.size (); index ++) {
		if (Message.Members[index].first != "content") {
			reply += "," + AJson::Quote (Message.Members[index].first) + ":" + Message.Members[index].second.Dump ();
		}
	}
	return reply + "}";
}


void
ResponsesStreamClass::Event (const std::string &name, const std::string &data, const AJson &json)
{
	if (name == "response.output_text.delta" || name == "response.refusal.delta") {
		Add_Text (json.Get_String ("delta"));

	} else if (name == "response.content_part.added") {
		if (Parts ++ > 0 && !Text ().empty ()) {
			Add_Text ("\n");
		}

	} else if (name == "response.output_item.done") {
		const AJson *item = json.Get ("item");
		if (item != NULL) {
			Items.push_back (item->Raw (data));
		}

	} else if (name == "response.completed" || name == "response.incomplete" || name == "response.failed") {
		const AJson *response = json.Get ("response");
		if (response == NULL) {
			return ;
		}
		const AJson *output = response->Get ("output");
		if (!Items.empty () && (output == NULL || !output->Is_Array () || output->Items.empty ())) {
			Response = "{\"output\":[";
			for (size_t index = 0; index < Items.size (); index ++) {
				Response += (index > 0 ? "," : "") + Items[index];
			}
			Response += "]";
			for (size_t index = 0; index < response->Members.size (); index ++) {
				if (response->Members[index].first != "output") {
					Response += "," + AJson::Quote (response->Members[index].first) + ":" + response->Members[index].second.Dump ();
				}
			}
			Response += "}";
		} else {
			Response = response->Raw (data);
		}
		if (name == "response.failed") {
			const AJson *error = response->Get ("error");
			std::string code = (error != NULL) ? error->Get_String ("code") : std::string ();
			Set_Error (Response, (code == "server_error") ? 500 : (code == "rate_limit_exceeded") ? 429 : 400);
		} else {
			Done = true;
		}

	} else if (name == "error") {
		const AJson *inner = json.Get ("error");
		const AJson &error = (inner != NULL && inner->Is_Object ()) ? *inner : json;
		std::string code = error.Get_String ("code");
		AJson body = AJson::Make_Object ();
		body.Set ("error", error);
		Set_Error (body.Dump (), (code == "server_error") ? 500 : (code == "rate_limit_exceeded") ? 429 : 400);
	}
	return ;
}


void
ChatStreamClass::Event (const std::string &name, const std::string &data, const AJson &json)
{
	const AJson *error = json.Get ("error");
	if (error != NULL && error->Type != AJson::JNULL) {
		int status = error->Is_Object () ? (int)error->Get_Number ("code") : 0;
		Set_Error (data, (status >= 400 && status < 600) ? status : 0);
		return ;
	}
	const AJson *choices = json.Get ("choices");
	if (choices == NULL || choices->Items.empty ()) {
		return ;
	}
	const AJson &choice = choices->Items[0];
	Any = true;
	const AJson *delta = choice.Get ("delta");
	if (delta == NULL) {
		delta = choice.Get ("message");
	}
	if (delta != NULL) {
		const AJson *content = delta->Get ("content");
		if (content != NULL && content->Is_String ()) {
			Add_Text (content->String);
		} else if (content != NULL && content->Is_Array ()) {
			for (size_t index = 0; index < content->Items.size (); index ++) {
				Add_Text (content->Items[index].Get_String ("text"));
			}
		}
		Reasoning += delta->Get_String ("reasoning_content");
		const AJson *details = delta->Get ("reasoning_details");
		for (size_t index = 0; details != NULL && index < details->Items.size (); index ++) {
			Add_Detail (details->Items[index]);
		}
		const AJson *calls = delta->Get ("tool_calls");
		for (size_t index = 0; calls != NULL && index < calls->Items.size (); index ++) {
			Add_Call (calls->Items[index]);
		}
	}
	std::string finish = choice.Get_String ("finish_reason");
	if (!finish.empty ()) {
		Finish = finish;
		Done = true;
	}
	return ;
}


void
ChatStreamClass::Add_Call (const AJson &delta)
{
	const AJson *function = delta.Get ("function");
	std::string id = delta.Get_String ("id");
	std::string call_name = (function != NULL) ? function->Get_String ("name") : std::string ();
	const AJson *number = delta.Get ("index");
	int index = (number != NULL && number->Is_Number ()) ? (int)number->Number : -1;

	CallStruct *call = NULL;
	if (index >= 0) {
		for (size_t known = Calls.size (); known > 0 && call == NULL; known --) {
			call = (Calls[known - 1].Index == index) ? &Calls[known - 1] : NULL;
		}
	} else if (!Calls.empty ()) {
		call = &Calls.back ();
	}
	if (call != NULL && !call_name.empty () && !call->Name.empty () && ((index < 0 && id != call->Id) || (!id.empty () && id != call->Id) ||
		 (id.empty () && !call->Arguments.empty ()))) {
		call = NULL;
	}
	if (call == NULL) {
		CallStruct fresh;
		fresh.Index = index;
		Calls.push_back (fresh);
		call = &Calls.back ();
	}
	call->Id = id.empty () ? call->Id : id;
	call->Name = call_name.empty () ? call->Name : call_name;
	const AJson *arguments = (function != NULL) ? function->Get ("arguments") : NULL;
	if (arguments != NULL && arguments->Is_String ()) {
		call->Arguments += arguments->String;
	} else if (arguments != NULL && arguments->Is_Object ()) {
		call->Arguments = arguments->Dump ();
	}
	return ;
}


void
ChatStreamClass::Add_Detail (const AJson &detail)
{
	AJson *last = Details.Items.empty () ? NULL : &Details.Items.back ();
	if (last == NULL || last->Get_String ("type") != detail.Get_String ("type") || last->Get_Number ("index", -1) != detail.Get_Number ("index", -1) ||
		 detail.Get_String ("type") == "reasoning.encrypted") {
		Details.Add (detail);
		return ;
	}
	for (size_t index = 0; index < detail.Members.size (); index ++) {
		const std::string &key = detail.Members[index].first;
		const AJson &value = detail.Members[index].second;
		if (value.Type == AJson::JNULL) {
			continue;
		}
		if (key == "text" || key == "summary") {
			last->Set (key.c_str (), AJson::Make_String (last->Get_String (key.c_str ()) + value.String));
		} else {
			last->Set (key.c_str (), value);
		}
	}
	return ;
}


std::string
ChatStreamClass::Reply (void) const
{
	AJson message = AJson::Make_Object ();
	message.Set ("role", AJson::Make_String ("assistant"));
	message.Set ("content", AJson::Make_String (Text ()));
	if (!Reasoning.empty ()) {
		message.Set ("reasoning_content", AJson::Make_String (Reasoning));
	}
	if (!Details.Items.empty ()) {
		message.Set ("reasoning_details", Details);
	}
	AJson calls = AJson::Make_Array ();
	for (size_t index = 0; index < Calls.size (); index ++) {
		AJson arguments;
		std::string ignore;
		if (Finish == "length" && !AJson::Parse (Calls[index].Arguments, arguments, ignore)) {
			continue;
		}
		AJson function = AJson::Make_Object ();
		function.Set ("name", AJson::Make_String (Calls[index].Name));
		function.Set ("arguments", AJson::Make_String (Calls[index].Arguments));
		AJson call = AJson::Make_Object ();
		call.Set ("id", AJson::Make_String (Calls[index].Id));
		call.Set ("type", AJson::Make_String ("function"));
		call.Set ("function", function);
		calls.Add (call);
	}
	if (!calls.Items.empty ()) {
		message.Set ("tool_calls", calls);
	}
	AJson choice = AJson::Make_Object ();
	choice.Set ("index", AJson::Make_Number (0));
	choice.Set ("message", message);
	choice.Set ("finish_reason", AJson::Make_String (Finish));
	AJson choices = AJson::Make_Array ();
	choices.Add (choice);
	AJson reply = AJson::Make_Object ();
	reply.Set ("choices", choices);
	return reply.Dump ();
}
