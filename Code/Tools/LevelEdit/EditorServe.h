// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_SERVE_H
#define __EDITOR_SERVE_H

#include <string>
#include <vector>


class EditorServeClass
{
public:

	static bool			Parse_Command_Line (void);
	static bool			Is_Serving (void);

	static void			Start (void);
	static void			On_Idle (void);
	static void			Shutdown (void);

	enum CloseType { CLOSE_ASK, CLOSE_SAVE, CLOSE_DROP };
	static CloseType	Take_Close_Type (void);

	static void			Forward_Event (const std::string &json_object);

	static bool			Run_Extra_Command (const std::vector<std::string> &tokens, std::string &result, std::string &error, bool &handled);
};


#endif
