// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_LIBRARY_SHARE_H
#define __EDITOR_LIBRARY_SHARE_H

#include <string>
#include <vector>
#include "bittype.h"

class AJson;

class LibraryShareClass
{
public:
	LibraryShareClass (void) : Begun (false) {}
	~LibraryShareClass (void);

	bool				Begin (const std::string &library, const std::string &id, std::string &error);

	void				Finish (const char *what, const std::vector<uint32> &presets, const std::vector<std::string> &files, AJson &result);

private:
	bool				Begun;
	std::string		Library;
	std::string		Id;
	std::string		Path;
	std::string		Before;
};

bool				EditorLibraryShare_Is_Allowed (std::string &error);

std::string		EditorLibraryShare_Question (void);

bool				EditorLibraryShare_Is_Note (const std::string &path);
void				EditorLibraryShare_Clean (void);
void				EditorLibraryShare_Start (void);
void				EditorLibraryShare_Joined (void);
void				EditorLibraryShare_Take (const std::vector<std::string> &paths);

#endif
