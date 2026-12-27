// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#ifndef SETTINGSINSTANCES_H
#define SETTINGSINSTANCES_H

#include <stdlib.h>

template <class T>
class SettingsInstancesClass
{
public:

	static T * Add( T * object )
	{
		if ( Count == Size ) {
			int size = Size + 8;
			T ** list = (T **)::realloc( List, size * sizeof( T * ) );
			if ( list == NULL ) {
				return object;
			}
			List = list;
			Size = size;
		}
		List[Count ++] = object;
		return object;
	}

	static T * Remove( T * object )
	{
		int out = 0;
		for ( int index = 0; index < Count; index ++ ) {
			if ( List[index] != object ) {
				List[out ++] = List[index];
			}
		}
		Count = out;
		return ( Count > 0 ) ? List[Count - 1] : NULL;
	}

private:
	static T **		List;
	static int		Count;
	static int		Size;
};

template <class T> T **	SettingsInstancesClass<T>::List	= NULL;
template <class T> int	SettingsInstancesClass<T>::Count	= 0;
template <class T> int	SettingsInstancesClass<T>::Size	= 0;

#endif
