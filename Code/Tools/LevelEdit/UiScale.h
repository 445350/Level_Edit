// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#ifndef __UI_SCALE_H
#define __UI_SCALE_H

extern bool Is_Hidden_Run (void);

inline int
Ui_Dpi (void)
{
	static int dpi = 0;
	if (dpi == 0) {
		HDC dc = ::GetDC (NULL);
		dpi = ::GetDeviceCaps (dc, LOGPIXELSX);
		::ReleaseDC (NULL, dc);

		char value[16] = { 0 };
		if (Is_Hidden_Run () && ::GetEnvironmentVariableA ("LEVELEDIT_TEST_DPI", value, sizeof (value)) > 0) {
			dpi = ::atoi (value);
		}
		if (dpi < 96 || dpi > 960) {
			dpi = 96;
		}
	}
	return dpi;
}

inline int
Ui_Scale (int pixels)
{
	return ::MulDiv (pixels, Ui_Dpi (), 96);
}


inline HBITMAP
Ui_Scale_Bitmap (HBITMAP bitmap, int new_width, int new_height)
{
	BITMAP info = { 0 };
	if (bitmap == NULL || ::GetObject (bitmap, sizeof (info), &info) == 0) {
		return bitmap;
	}

	HDC screen = ::GetDC (NULL);
	HDC from = ::CreateCompatibleDC (screen);
	HDC to = ::CreateCompatibleDC (screen);
	HBITMAP scaled = ::CreateCompatibleBitmap (screen, new_width, new_height);
	::ReleaseDC (NULL, screen);

	HGDIOBJ old_from = ::SelectObject (from, bitmap);
	HGDIOBJ old_to = ::SelectObject (to, scaled);
	::SetStretchBltMode (to, COLORONCOLOR);
	::StretchBlt (to, 0, 0, new_width, new_height, from, 0, 0, info.bmWidth, info.bmHeight, SRCCOPY);
	::SelectObject (from, old_from);
	::SelectObject (to, old_to);
	::DeleteDC (from);
	::DeleteDC (to);
	::DeleteObject (bitmap);
	return scaled;
}


inline BOOL
Ui_Load_Toolbar (CToolBar &toolbar, UINT id, int image_width, int image_height)
{
	if (!toolbar.LoadToolBar (id)) {
		return FALSE;
	}
	if (Ui_Dpi () == 96) {
		return TRUE;
	}

	HINSTANCE instance = ::AfxFindResourceHandle (MAKEINTRESOURCE (id), RT_BITMAP);
	HRSRC resource = ::FindResource (instance, MAKEINTRESOURCE (id), RT_BITMAP);
	HBITMAP bitmap = (resource != NULL) ? ::AfxLoadSysColorBitmap (instance, resource) : NULL;
	BITMAP info = { 0 };
	if (bitmap == NULL || ::GetObject (bitmap, sizeof (info), &info) == 0) {
		return TRUE;
	}

	SIZE image = { Ui_Scale (image_width), Ui_Scale (image_height) };
	SIZE button = { image.cx + Ui_Scale (7), image.cy + Ui_Scale (7) };
	int count = info.bmWidth / image_width;
	bitmap = Ui_Scale_Bitmap (bitmap, count * image.cx, image.cy);
	toolbar.SetSizes (button, image);
	toolbar.SetBitmap (bitmap);
	return TRUE;
}


inline BOOL
Ui_Create_Image_List (CImageList &list, UINT id, int width, COLORREF mask)
{
	if (Ui_Dpi () == 96) {
		return list.Create (MAKEINTRESOURCE (id), width, 0, mask);
	}

	HBITMAP bitmap = ::LoadBitmap (::AfxGetResourceHandle (), MAKEINTRESOURCE (id));
	BITMAP info = { 0 };
	if (bitmap == NULL || ::GetObject (bitmap, sizeof (info), &info) == 0) {
		return FALSE;
	}
	int new_width = Ui_Scale (width);
	int new_height = Ui_Scale (info.bmHeight);
	int count = info.bmWidth / width;
	bitmap = Ui_Scale_Bitmap (bitmap, count * new_width, new_height);

	BOOL created = list.Create (new_width, new_height, ILC_COLOR24 | ILC_MASK, count, 1);
	if (created) {
		CBitmap strip;
		strip.Attach (bitmap);
		list.Add (&strip, mask);
		strip.DeleteObject ();
	} else {
		::DeleteObject (bitmap);
	}
	return created;
}


inline void
Ui_Scale_Columns (CListCtrl &list, int columns)
{
	if (Ui_Dpi () != 96) {
		for (int index = 0; index < columns; index ++) {
			list.SetColumnWidth (index, Ui_Scale (list.GetColumnWidth (index)));
		}
	}
	return ;
}

#endif
