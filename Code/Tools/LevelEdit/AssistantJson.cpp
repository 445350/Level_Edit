// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#include "stdafx.h"
#include "AssistantJson.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>


AJson
AJson::Make_String (const std::string &text)
{
	AJson value;
	value.Type = JSTRING;
	value.String = text;
	return value;
}

AJson
AJson::Make_Number (double number)
{
	AJson value;
	value.Type = JNUMBER;
	value.Number = number;
	return value;
}

AJson
AJson::Make_Bool (bool flag)
{
	AJson value;
	value.Type = JBOOL;
	value.Bool = flag;
	return value;
}

AJson
AJson::Make_Array (void)
{
	AJson value;
	value.Type = JARRAY;
	return value;
}

AJson
AJson::Make_Object (void)
{
	AJson value;
	value.Type = JOBJECT;
	return value;
}


const AJson *
AJson::Get (const char *key) const
{
	if (Type != JOBJECT) {
		return NULL;
	}
	for (size_t index = 0; index < Members.size (); index ++) {
		if (Members[index].first == key) {
			return &Members[index].second;
		}
	}
	return NULL;
}

AJson *
AJson::Get (const char *key)
{
	return const_cast<AJson *> (static_cast<const AJson *> (this)->Get (key));
}

std::string
AJson::Get_String (const char *key, const char *def) const
{
	const AJson *value = Get (key);
	return (value != NULL && value->Type == JSTRING) ? value->String : std::string (def);
}

double
AJson::Get_Number (const char *key, double def) const
{
	const AJson *value = Get (key);
	return (value != NULL && value->Type == JNUMBER) ? value->Number : def;
}

bool
AJson::Get_Bool (const char *key, bool def) const
{
	const AJson *value = Get (key);
	return (value != NULL && value->Type == JBOOL) ? value->Bool : def;
}

bool
AJson::Is_Integer (void) const
{
	return Type == JNUMBER && ::floor (Number) == Number && ::fabs (Number) < 2147483647.0;
}

AJson &
AJson::Set (const char *key, const AJson &value)
{
	if (Type != JOBJECT) {
		Type = JOBJECT;
		Members.clear ();
	}
	for (size_t index = 0; index < Members.size (); index ++) {
		if (Members[index].first == key) {
			Members[index].second = value;
			return Members[index].second;
		}
	}
	Members.push_back (std::make_pair (std::string (key), value));
	return Members.back ().second;
}

AJson &
AJson::Add (const AJson &value)
{
	if (Type != JARRAY) {
		Type = JARRAY;
		Items.clear ();
	}
	Items.push_back (value);
	return Items.back ();
}


std::string
AJson::Quote (const std::string &text)
{
	std::string out;
	out.reserve (text.size () + 2);
	out += '"';
	for (size_t index = 0; index < text.size (); index ++) {
		unsigned char ch = (unsigned char)text[index];
		switch (ch) {
			case '"':	out += "\\\"";	break;
			case '\\':	out += "\\\\";	break;
			case '\n':	out += "\\n";	break;
			case '\r':	out += "\\r";	break;
			case '\t':	out += "\\t";	break;
			case '\b':	out += "\\b";	break;
			case '\f':	out += "\\f";	break;
			default:
				if (ch < 0x20) {
					char buffer[8];
					::sprintf (buffer, "\\u%04x", ch);
					out += buffer;
				} else {
					out += (char)ch;
				}
				break;
		}
	}
	out += '"';
	return out;
}

std::string
AJson::Dump (void) const
{
	std::string out;
	Dump_To (out);
	return out;
}

void
AJson::Dump_To (std::string &out) const
{
	switch (Type) {
		case JNULL:
			out += "null";
			break;

		case JBOOL:
			out += Bool ? "true" : "false";
			break;

		case JNUMBER:
		{
			char buffer[64];
			if (Is_Integer ()) {
				::sprintf (buffer, "%d", (int)Number);
			} else if (_finite (Number)) {
				::sprintf (buffer, "%.17g", Number);
			} else {
				::strcpy (buffer, "0");
			}
			out += buffer;
			break;
		}

		case JSTRING:
			out += Quote (String);
			break;

		case JARRAY:
			out += '[';
			for (size_t index = 0; index < Items.size (); index ++) {
				if (index > 0) {
					out += ',';
				}
				Items[index].Dump_To (out);
			}
			out += ']';
			break;

		case JOBJECT:
			out += '{';
			for (size_t index = 0; index < Members.size (); index ++) {
				if (index > 0) {
					out += ',';
				}
				out += Quote (Members[index].first);
				out += ':';
				Members[index].second.Dump_To (out);
			}
			out += '}';
			break;
	}
	return ;
}


namespace
{
	class JsonParserClass
	{
	public:
		JsonParserClass (const std::string &text) : Text (text), Pos (0), Depth (0) {}

		bool Parse_Value (AJson &value);
		void Skip_Space (void)
		{
			while (Pos < Text.size () && (Text[Pos] == ' ' || Text[Pos] == '\t' || Text[Pos] == '\r' || Text[Pos] == '\n')) {
				Pos ++;
			}
		}
		bool Fail (const char *what)
		{
			if (Error.empty ()) {
				char buffer[160];
				::sprintf (buffer, "%s at character %u", what, (unsigned)Pos);
				Error = buffer;
			}
			return false;
		}

		const std::string &	Text;
		size_t					Pos;
		int						Depth;
		std::string				Error;

	private:
		bool Parse_String (std::string &out);
		static void Append_Utf8 (std::string &out, unsigned long code);
		bool Read_Hex4 (unsigned long &code);
	};


	void
	JsonParserClass::Append_Utf8 (std::string &out, unsigned long code)
	{
		if (code < 0x80) {
			out += (char)code;
		} else if (code < 0x800) {
			out += (char)(0xC0 | (code >> 6));
			out += (char)(0x80 | (code & 0x3F));
		} else if (code < 0x10000) {
			out += (char)(0xE0 | (code >> 12));
			out += (char)(0x80 | ((code >> 6) & 0x3F));
			out += (char)(0x80 | (code & 0x3F));
		} else {
			out += (char)(0xF0 | (code >> 18));
			out += (char)(0x80 | ((code >> 12) & 0x3F));
			out += (char)(0x80 | ((code >> 6) & 0x3F));
			out += (char)(0x80 | (code & 0x3F));
		}
		return ;
	}


	bool
	JsonParserClass::Read_Hex4 (unsigned long &code)
	{
		if (Pos + 4 > Text.size ()) {
			return Fail ("short \\u escape");
		}
		code = 0;
		for (int index = 0; index < 4; index ++) {
			char ch = Text[Pos ++];
			code <<= 4;
			if (ch >= '0' && ch <= '9') {
				code |= (ch - '0');
			} else if (ch >= 'a' && ch <= 'f') {
				code |= (ch - 'a' + 10);
			} else if (ch >= 'A' && ch <= 'F') {
				code |= (ch - 'A' + 10);
			} else {
				return Fail ("bad \\u escape");
			}
		}
		return true;
	}


	bool
	JsonParserClass::Parse_String (std::string &out)
	{
		Pos ++;
		for (;;) {
			if (Pos >= Text.size ()) {
				return Fail ("unterminated string");
			}
			char ch = Text[Pos ++];
			if (ch == '"') {
				return true;
			}
			if (ch != '\\') {
				out += ch;
				continue;
			}
			if (Pos >= Text.size ()) {
				return Fail ("unterminated string");
			}
			char esc = Text[Pos ++];
			switch (esc) {
				case '"':	out += '"';		break;
				case '\\':	out += '\\';	break;
				case '/':	out += '/';		break;
				case 'b':	out += '\b';	break;
				case 'f':	out += '\f';	break;
				case 'n':	out += '\n';	break;
				case 'r':	out += '\r';	break;
				case 't':	out += '\t';	break;
				case 'u':
				{
					unsigned long code = 0;
					if (!Read_Hex4 (code)) {
						return false;
					}
					if (code >= 0xD800 && code <= 0xDBFF && Pos + 1 < Text.size () && Text[Pos] == '\\' && Text[Pos + 1] == 'u') {
						size_t save = Pos;
						Pos += 2;
						unsigned long low = 0;
						if (Read_Hex4 (low) && low >= 0xDC00 && low <= 0xDFFF) {
							code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
						} else {
							Error.clear ();
							Pos = save;
						}
					}
					Append_Utf8 (out, code);
					break;
				}
				default:
					return Fail ("bad escape");
			}
		}
	}


	bool
	JsonParserClass::Parse_Value (AJson &value)
	{
		Skip_Space ();
		if (Pos >= Text.size ()) {
			return Fail ("unexpected end");
		}
		if (++ Depth > 200) {
			return Fail ("nested too deeply");
		}

		value.RawBegin = Pos;
		char ch = Text[Pos];
		bool ok = true;

		if (ch == '{') {
			value.Type = AJson::JOBJECT;
			Pos ++;
			Skip_Space ();
			if (Pos < Text.size () && Text[Pos] == '}') {
				Pos ++;
			} else {
				for (;;) {
					Skip_Space ();
					if (Pos >= Text.size () || Text[Pos] != '"') {
						ok = Fail ("expected a key");
						break;
					}
					std::string key;
					if (!Parse_String (key)) {
						ok = false;
						break;
					}
					Skip_Space ();
					if (Pos >= Text.size () || Text[Pos] != ':') {
						ok = Fail ("expected ':'");
						break;
					}
					Pos ++;
					value.Members.push_back (std::make_pair (key, AJson ()));
					if (!Parse_Value (value.Members.back ().second)) {
						ok = false;
						break;
					}
					Skip_Space ();
					if (Pos < Text.size () && Text[Pos] == ',') {
						Pos ++;
						continue;
					}
					if (Pos < Text.size () && Text[Pos] == '}') {
						Pos ++;
						break;
					}
					ok = Fail ("expected ',' or '}'");
					break;
				}
			}
		} else if (ch == '[') {
			value.Type = AJson::JARRAY;
			Pos ++;
			Skip_Space ();
			if (Pos < Text.size () && Text[Pos] == ']') {
				Pos ++;
			} else {
				for (;;) {
					value.Items.push_back (AJson ());
					if (!Parse_Value (value.Items.back ())) {
						ok = false;
						break;
					}
					Skip_Space ();
					if (Pos < Text.size () && Text[Pos] == ',') {
						Pos ++;
						continue;
					}
					if (Pos < Text.size () && Text[Pos] == ']') {
						Pos ++;
						break;
					}
					ok = Fail ("expected ',' or ']'");
					break;
				}
			}
		} else if (ch == '"') {
			value.Type = AJson::JSTRING;
			ok = Parse_String (value.String);
		} else if (Text.compare (Pos, 4, "true") == 0) {
			value.Type = AJson::JBOOL;
			value.Bool = true;
			Pos += 4;
		} else if (Text.compare (Pos, 5, "false") == 0) {
			value.Type = AJson::JBOOL;
			value.Bool = false;
			Pos += 5;
		} else if (Text.compare (Pos, 4, "null") == 0) {
			value.Type = AJson::JNULL;
			Pos += 4;
		} else if (ch == '-' || (ch >= '0' && ch <= '9')) {
			size_t start = Pos;
			Pos ++;
			while (Pos < Text.size () && (::strchr ("0123456789.eE+-", Text[Pos]) != NULL)) {
				Pos ++;
			}
			value.Type = AJson::JNUMBER;
			value.Number = ::strtod (Text.substr (start, Pos - start).c_str (), NULL);
		} else {
			ok = Fail ("unexpected character");
		}

		value.RawEnd = Pos;
		Depth --;
		return ok;
	}
}


bool
AJson::Parse (const std::string &text, AJson &value, std::string &error)
{
	JsonParserClass parser (text);
	value = AJson ();
	if (!parser.Parse_Value (value)) {
		error = parser.Error;
		return false;
	}
	parser.Skip_Space ();
	if (parser.Pos != text.size ()) {
		parser.Fail ("text after the value");
		error = parser.Error;
		return false;
	}
	return true;
}
