// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __ASSISTANT_IMAGES_H
#define __ASSISTANT_IMAGES_H

#include "AssistantAgent.h"

enum
{
	ASSISTANT_MAX_ATTACHMENTS	= 10,
	ASSISTANT_THUMB_SIZE			= 26
};

bool	Assistant_Load_Attachment (const std::wstring &path, AssistantAttachment &attachment, HBITMAP &thumbnail,
										  std::string &error);

bool	Assistant_Attach_Bitmap (HBITMAP bitmap, const std::string &name, AssistantAttachment &attachment,
										HBITMAP &thumbnail, std::string &error);

bool	Assistant_Convert_Picture (std::string &file, AssistantAttachment &attachment, HBITMAP *thumbnail);

bool	Assistant_Is_Document (const std::string &file);
bool	Assistant_Load_Document (const std::string &file, AssistantAttachment &attachment, std::string &error);

#endif
