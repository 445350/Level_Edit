// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_MIX_PARTS_H
#define __EDITOR_MIX_PARTS_H

#include <set>
#include <string>
#include <vector>

class EditorMixPartsClass
{
public:
	EditorMixPartsClass (const std::string &map_path);

	bool		Find_Next (const std::set<std::string> &needed, const std::set<std::string> &have, std::string &path, std::string &label);

private:
	struct CandidateStruct
	{
		std::string					Path;
		std::string					Label;
		std::string					Name;
		std::vector<std::string>	Models;
		int							Distance;
		int							Order;
	};

	void		Add (const std::string &path, const std::string &name, const std::string &label, int distance);
	bool		Is_Available (const std::string &model);

	std::vector<CandidateStruct>				Candidates;
	std::set<std::string>						Available;
	std::set<std::string>						Unavailable;
};

bool			EditorMixParts_Is_Loose_Map (const std::string &path);

bool			EditorMixParts_Pack (const std::string &path, std::string &mix_path, std::vector<std::string> &missing, std::string &error);

#endif
