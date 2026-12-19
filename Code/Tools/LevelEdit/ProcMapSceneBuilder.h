// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#ifndef PROCMAPSCENEBUILDER_H
#define PROCMAPSCENEBUILDER_H

#include <cstdint>

bool Build_ProcMap_Scene (std::uint64_t seed, LPCTSTR biome, LPCTSTR module_pack_path, LPCTSTR options_path,
	CString &summary, CString &metadata, CString &error);
bool Finalize_ProcMap_Boundary_Asset (LPCTSTR biome, CString &error);

#endif
