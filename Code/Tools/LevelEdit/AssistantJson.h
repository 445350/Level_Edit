// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __ASSISTANT_JSON_H
#define __ASSISTANT_JSON_H

#include <string>
#include <vector>
#include <utility>


class AJson
{
public:
	enum TYPE { JNULL = 0, JBOOL, JNUMBER, JSTRING, JARRAY, JOBJECT };

	AJson (void) : Type (JNULL), Bool (false), Number (0), RawBegin (0), RawEnd (0) {}

	static AJson			Make_String (const std::string &text);
	static AJson			Make_Number (double value);
	static AJson			Make_Bool (bool value);
	static AJson			Make_Array (void);
	static AJson			Make_Object (void);

	static bool				Parse (const std::string &text, AJson &value, std::string &error);

	std::string				Dump (void) const;
	static std::string	Quote (const std::string &utf8);

	const AJson *			Get (const char *key) const;
	AJson *					Get (const char *key);
	std::string				Get_String (const char *key, const char *def = "") const;
	double					Get_Number (const char *key, double def = 0) const;
	bool						Get_Bool (const char *key, bool def = false) const;
	bool						Has (const char *key) const	{ return Get (key) != NULL; }

	AJson &					Set (const char *key, const AJson &value);
	AJson &					Add (const AJson &value);

	bool						Is_String (void) const	{ return Type == JSTRING; }
	bool						Is_Number (void) const	{ return Type == JNUMBER; }
	bool						Is_Integer (void) const;
	bool						Is_Array (void) const	{ return Type == JARRAY; }
	bool						Is_Object (void) const	{ return Type == JOBJECT; }

	std::string				Raw (const std::string &source) const	{ return source.substr (RawBegin, RawEnd - RawBegin); }

	TYPE														Type;
	bool														Bool;
	double													Number;
	std::string												String;
	std::vector<AJson>									Items;
	std::vector<std::pair<std::string, AJson> >	Members;
	size_t													RawBegin;
	size_t													RawEnd;

private:
	void						Dump_To (std::string &out) const;
};


#endif
