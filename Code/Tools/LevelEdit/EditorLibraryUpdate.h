// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_LIBRARY_UPDATE_H
#define __EDITOR_LIBRARY_UPDATE_H

#include <string>
#include <vector>
#include "AssetLibrary.h"

class AJson;
class CWnd;

struct LibraryUpdateFetchStruct
{
	LibraryUpdateFetchStruct (void) : From (0), HasOld (false) {}

	AssetLibrary::PlanStruct	New;
	AssetLibrary::FetchStruct	NewFiles;
	int								From;
	bool								HasOld;
	AssetLibrary::PlanStruct	Old;
	AssetLibrary::FetchStruct	OldFiles;
};

bool	EditorLibraryUpdate_Is_Allowed (std::string &error);

bool	EditorLibraryUpdate_Fetch (const std::string &id, LibraryUpdateFetchStruct &fetch, std::string &error, const volatile long *stop = NULL);

bool	EditorLibraryUpdate_Plan (const LibraryUpdateFetchStruct &fetch, AJson &result, std::string &error);

bool	EditorLibraryUpdate_Apply (const std::string &plan, const std::vector<std::string> &take, const std::vector<std::string> &keep, bool rest_keep,
			bool sure, std::string &question, AJson &result, std::string &error);

bool	EditorLibraryUpdate_Undo (bool sure, std::string &question, AJson &result, std::string &error);

bool	EditorLibraryUpdate_Undo_Step (const std::string &backup, std::string &result, std::string &error);

bool	EditorLibraryUpdate_Note (const AssetLibrary::PlanStruct &plan, const AssetLibrary::FetchStruct &fetch, bool whole, const AJson &import, std::string &error);

void	EditorLibraryUpdate_Show (CWnd *parent);

#endif
