// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#ifndef __DIALOG_TEMPLATE_H
#define __DIALOG_TEMPLATE_H

#include <vector>

class DialogTemplateClass
{
public:
	DialogTemplateClass (std::vector<BYTE> &data, DWORD style, int cx, int cy, const wchar_t *title)
		:	Data (data),
			Count (0)
	{
		Data.clear ();
		DLGTEMPLATE header = { 0 };
		header.style = style | DS_SETFONT;
		header.cx = (short)cx;
		header.cy = (short)cy;
		Put (&header, sizeof (header));
		Word (0);
		Word (0);
		String (title);
		Word (8);
		String (L"MS Shell Dlg");
	}

	void Add (WORD class_atom, DWORD style, int x, int y, int cx, int cy, int id, const wchar_t *text)
	{
		Align ();
		DLGITEMTEMPLATE item = { 0 };
		item.style = style | WS_CHILD | WS_VISIBLE;
		item.x = (short)x;
		item.y = (short)y;
		item.cx = (short)cx;
		item.cy = (short)cy;
		item.id = (WORD)id;
		Put (&item, sizeof (item));
		Word (0xFFFF);
		Word (class_atom);
		String (text);
		Word (0);
		Count ++;
		((DLGTEMPLATE *)&Data[0])->cdit = (WORD)Count;
	}

	enum { BUTTON = 0x0080, EDIT = 0x0081, STATIC = 0x0082, LISTBOX = 0x0083, COMBO = 0x0085 };

private:
	void Put (const void *bytes, size_t size)	{ Data.insert (Data.end (), (const BYTE *)bytes, (const BYTE *)bytes + size); }
	void Word (WORD value)								{ Put (&value, sizeof (value)); }
	void String (const wchar_t *text)				{ Put (text, (::wcslen (text) + 1) * sizeof (wchar_t)); }
	void Align (void)										{ while (Data.size () % 4 != 0) { Data.push_back (0); } }

	std::vector<BYTE> &	Data;
	int						Count;
};

#endif
