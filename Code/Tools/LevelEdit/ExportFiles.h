// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EXPORT_FILES_H
#define __EXPORT_FILES_H

#include <string>
#include <vector>

class EditorMixFileCreator;
class ExportReportClass;


void	Export_Find_Files (EditorMixFileCreator &files, const std::vector<std::string> &also_needed,
			LPCTSTR export_path, LPCTSTR temp_folder, ExportReportClass &report);

void	Export_Compress_Textures (EditorMixFileCreator &files, LPCTSTR temp_folder, ExportReportClass &report, bool lightmaps_only);

bool	Export_Game_Has (const std::string &name);

#endif
