// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_COLLAB_NET_H
#define __EDITOR_COLLAB_NET_H

#include <winsock2.h>
#include <string>

namespace CollabNet
{
	bool			Is_Website (const std::string &server);

	SOCKET		Connect (const std::string &server, bool &sign_in, std::string &error);

	void			Cancel (void);

	std::string	Account_Name (const std::string &server);

	bool			Sign_In_Start (const std::string &server, std::string &code, std::string &url, std::string &secret, std::string &error);

	bool			Sign_In_Wait (const std::string &server, const std::string &secret, bool &done, std::string &error);
	void			Sign_Out (const std::string &server);
}

#endif
