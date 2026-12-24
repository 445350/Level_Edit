// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_FIND_H
#define __EDITOR_FIND_H

#include <map>
#include <string>
#include <vector>

class NodeClass;
class PresetClass;

class EditorFindClass
{
public:
	enum WHERE { NAMES = 0, SCRIPTS, MODELS, COMMENTS, EVERYTHING, WHERE_COUNT };

	EditorFindClass (const char *text, int where);

	bool					Matches (NodeClass *node, std::string &why);
	bool					Matches (PresetClass *preset, std::string &why);

	static const char *	Get_Title (int where);
	static bool				Parse (const std::string &name, int &where);

private:
	bool					Contains (const char *text) const;
	bool					Script_Matches (const char *name, const char *params, std::string &why) const;
	bool					Comment_Matches (const char *comment, std::string &why) const;
	bool					Search_Preset (PresetClass *preset, std::string &why) const;

	std::string			Text;
	int					Where;
	std::map<PresetClass *, std::pair<bool, std::string> >	Presets;
};

bool	Editor_Find_Take_Where (const std::vector<std::string> &tokens, size_t &argc, int &where, std::string &error);
void	Editor_Find_Reasons_Json (class JsonWriterClass &json, const std::vector<std::pair<unsigned long, std::string> > &reasons);

#endif
