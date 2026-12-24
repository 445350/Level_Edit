// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "EditorTextures.h"
#include "textureloader.h"
#include "Utils.h"
#include <ctype.h>
#include <set>

static std::set<std::string>	Said;


static std::string
Name_Of (const std::string &path)
{
	size_t slash = path.find_last_of ("\\/:");
	std::string name = (slash == std::string::npos) ? path : path.substr (slash + 1);
	for (size_t index = 0; index < name.size (); index ++) {
		name[index] = (char)::tolower ((unsigned char)name[index]);
	}
	return name;
}


static std::string
Key_Of (const std::string &path)
{
	std::string name = Name_Of (path);
	return name.substr (0, name.find_last_of ('.'));
}


static std::string
Warning_Text (const std::string &path, const char *problem)
{
	return "The texture " + Name_Of (path) + " cannot be used: " + problem;
}


static void
Texture_Problem (const char *filename, const char *problem)
{
	if (Said.insert (Key_Of (filename)).second) {
		::Output_Message ((Warning_Text (filename, problem) + ". The \"missing texture\" picture is shown in its place.\r\n").c_str ());
	}
	return ;
}


void
EditorTextures_Start (void)
{
	TextureLoader::Set_Problem_Handler (Texture_Problem);
	return ;
}


void
EditorTextures_Stop (void)
{
	TextureLoader::Set_Problem_Handler (NULL);
	return ;
}


void
EditorTextures_Forget (const std::string &file_name)
{
	Said.erase (Key_Of (file_name));
	return ;
}


bool
EditorTextures_Check (const std::string &path, std::string &warning)
{
	const char *problem = TextureLoader::Find_Problem (path.c_str ());
	if (problem != NULL) {
		warning = Warning_Text (path, problem);
	}
	return problem == NULL;
}
