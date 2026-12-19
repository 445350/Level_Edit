// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#include "stdafx.h"
#include "TGAToDXT.h"

TGAToDXTClass _TGAToDXTConverter;

TGAToDXTClass::TGAToDXTClass () :
	WriteTimePtr (NULL),
	Buffer (NULL),
	BufferSize (0),
	BufferCount (0)
{
}

TGAToDXTClass::~TGAToDXTClass ()
{
	delete [] Buffer;
}

bool
TGAToDXTClass::Convert
(
	const char *,
	const char *,
	FILETIME *,
	bool &redundant_alpha
)
{
	redundant_alpha = false;
	return false;
}

void
TGAToDXTClass::Write (const char *)
{
}
