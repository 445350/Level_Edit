// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#ifndef NATIVE_LIGHT_CAPACITY_H
#define NATIVE_LIGHT_CAPACITY_H

#ifndef RENEGADE_NATIVE_LIGHT_CAPACITY
#define RENEGADE_NATIVE_LIGHT_CAPACITY 4
#endif
#if RENEGADE_NATIVE_LIGHT_CAPACITY != 4 && RENEGADE_NATIVE_LIGHT_CAPACITY != 8
#error Native light capacity must be four or eight
#endif

#endif
