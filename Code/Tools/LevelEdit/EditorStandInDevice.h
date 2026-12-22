// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef __EDITOR_STAND_IN_DEVICE_H
#define __EDITOR_STAND_IN_DEVICE_H


class EditorStandInDeviceClass
{
public:

	static void		Allow (void);
	static bool		Is_Waiting (void);
	static bool		Try_Real_Device (void);
};


#endif
