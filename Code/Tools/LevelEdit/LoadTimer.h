// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#ifndef LOADTIMER_H
#define LOADTIMER_H

#include <windows.h>
#include <string.h>
#include <stdio.h>
#include <string>

namespace LoadTimer
{
	struct SlotStruct
	{
		const char *	Name;
		double			Inclusive;
		double			Exclusive;
		long				Count;
		int				Active;
	};

	enum { MAX_SLOTS = 128 };

	inline bool &Enabled (void) { static bool enabled = false; return enabled; }
	inline SlotStruct *Slots (void) { static SlotStruct slots[MAX_SLOTS]; return slots; }
	inline int &Slot_Count (void) { static int count = 0; return count; }
	inline double &Child_Ms (void) { static double child = 0; return child; }
	inline double Ticks_To_Ms (void)
	{
		static double scale = 0;
		if (scale == 0) {
			LARGE_INTEGER frequency;
			::QueryPerformanceFrequency (&frequency);
			scale = 1000.0 / (double)frequency.QuadPart;
		}
		return scale;
	}

	inline int Find_Slot (const char *name)
	{
		SlotStruct *slots = Slots ();
		int &count = Slot_Count ();
		for (int index = 0; index < count; index ++) {
			if (slots[index].Name == name) {
				return index;
			}
		}
		for (int index = 0; index < count; index ++) {
			if (::strcmp (slots[index].Name, name) == 0) {
				return index;
			}
		}
		if (count >= MAX_SLOTS) {
			return -1;
		}
		::memset (&slots[count], 0, sizeof (SlotStruct));
		slots[count].Name = name;
		return count ++;
	}

	inline void Reset (void)
	{
		SlotStruct *slots = Slots ();
		for (int index = 0; index < Slot_Count (); index ++) {
			slots[index].Inclusive = slots[index].Exclusive = 0;
			slots[index].Count = 0;
			slots[index].Active = 0;
		}
		Child_Ms () = 0;
	}

	inline std::string Report (void)
	{
		std::string text;
		SlotStruct *slots = Slots ();
		for (int index = 0; index < Slot_Count (); index ++) {
			if (slots[index].Count == 0) {
				continue;
			}
			char line[200];
			::sprintf (line, "%-34s incl %8.1f  excl %8.1f  calls %6ld\r\n", slots[index].Name,
				slots[index].Inclusive, slots[index].Exclusive, slots[index].Count);
			text += line;
		}
		return text;
	}

	class Scope
	{
	public:
		explicit Scope (const char *name)
			:	Slot (-1)
		{
			if (Enabled ()) {
				Begin (Find_Slot (name));
			}
		}

		Scope (const char *name, int &cached_slot)
			:	Slot (-1)
		{
			if (Enabled ()) {
				if (cached_slot < 0) {
					cached_slot = Find_Slot (name);
				}
				Begin (cached_slot);
			}
		}

		void Begin (int slot)
		{
			{
				Slot = slot;
				if (Slot >= 0) {
					Slots ()[Slot].Active ++;
					SavedChild = Child_Ms ();
					Child_Ms () = 0;
					::QueryPerformanceCounter (&Start);
				}
			}
		}

		~Scope (void) { End (); }

		void End (void)
		{
			if (Slot >= 0) {
				LARGE_INTEGER end;
				::QueryPerformanceCounter (&end);
				double ms = (double)(end.QuadPart - Start.QuadPart) * Ticks_To_Ms ();
				SlotStruct &slot = Slots ()[Slot];
				slot.Active --;
				if (slot.Active == 0) {
					slot.Inclusive += ms;
				}
				slot.Exclusive += ms - Child_Ms ();
				slot.Count ++;
				Child_Ms () = SavedChild + ms;
				Slot = -1;
			}
		}

	private:
		int				Slot;
		double			SavedChild;
		LARGE_INTEGER	Start;
	};
}

#define LOAD_TIMER_CAT2(a, b) a##b
#define LOAD_TIMER_CAT(a, b) LOAD_TIMER_CAT2(a, b)
#define LOAD_TIMER(name) static int LOAD_TIMER_CAT(_load_timer_slot_, __LINE__) = -1; \
	LoadTimer::Scope LOAD_TIMER_CAT(_load_timer_, __LINE__) (name, LOAD_TIMER_CAT(_load_timer_slot_, __LINE__))

#endif
