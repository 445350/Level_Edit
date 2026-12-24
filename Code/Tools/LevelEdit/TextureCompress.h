// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __TEXTURE_COMPRESS_H
#define __TEXTURE_COMPRESS_H

#include <string>
#include <vector>

bool	Compress_Texture (const std::vector<unsigned char> &tga, std::vector<unsigned char> &dds, std::string &reason);

#endif
