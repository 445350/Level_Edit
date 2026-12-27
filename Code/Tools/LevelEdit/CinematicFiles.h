// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#if defined(_MSC_VER)
#pragma once
#endif
#ifndef __CINEMATIC_FILES_H
#define __CINEMATIC_FILES_H

#include <string>
#include <vector>

namespace CinematicFiles
{
	std::string	Camera_Model (const std::string &model, float tilt_deg);

	bool	Cut_Music (const std::string &music, double from, double to, double tail, std::string &part, std::string &ending,
					double &length, std::string &error);

	bool	Parse_Time (const std::string &text, double &seconds);

	std::string	Get_Block (const std::string &text, const std::string &title);
	std::string	Remove_Block (const std::string &text, const std::string &title);
	std::string	Set_Block (const std::string &text, const std::string &title, const std::string &lines);

	int			Frame (double seconds);
	std::string	Line (int frame, const std::string &command);
}

#endif
