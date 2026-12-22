// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.

#include "stdafx.h"
#include "AssistantImages.h"
#include "editorpresetcommands.h"
#include <objbase.h>
#include <wincodec.h>
#include <stdio.h>

#pragma comment (lib, "windowscodecs.lib")

using namespace AssistantNet;


static const UINT		MAX_SIDE			= 2000;
static const size_t	MAX_PNG_BYTES	= 1000000;
static const size_t	MAX_FILE_BYTES	= 100 * 1024 * 1024;
static const size_t	MAX_TEXT_BYTES	= 200 * 1024;


template<class T> class ComPtrClass
{
public:
	ComPtrClass (void) : Ptr (NULL)	{}
	~ComPtrClass (void)					{ if (Ptr != NULL) { Ptr->Release (); } }
	T **	Out (void)						{ return &Ptr; }
	T *	Get (void) const				{ return Ptr; }
	T *	operator-> (void) const		{ return Ptr; }

private:
	ComPtrClass (const ComPtrClass &);
	ComPtrClass & operator= (const ComPtrClass &);

	T *	Ptr;
};

class ComInitClass
{
public:
	ComInitClass (void)	{ Result = ::CoInitializeEx (NULL, COINIT_APARTMENTTHREADED); }
	~ComInitClass (void)	{ if (SUCCEEDED (Result)) { ::CoUninitialize (); } }

private:
	HRESULT	Result;
};

struct PixelsStruct
{
	UINT						Width;
	UINT						Height;
	std::vector<BYTE>		Data;
};


static bool
Create_Factory (IWICImagingFactory **factory)
{
	return SUCCEEDED (::CoCreateInstance (CLSID_WICImagingFactory1, NULL, CLSCTX_INPROC_SERVER,
		__uuidof (IWICImagingFactory), (void **)factory));
}


static std::string
File_Name_Of (const std::wstring &path)
{
	size_t slash = path.find_last_of (L"\\/");
	return Wide_To_Utf8 ((slash == std::wstring::npos) ? path : path.substr (slash + 1));
}


static bool
Has_Extension (const std::wstring &path, const wchar_t *extension)
{
	size_t length = ::wcslen (extension);
	return path.size () > length && ::_wcsicmp (path.c_str () + path.size () - length, extension) == 0;
}


static bool
Targa_Pixel (const BYTE *source, int bits, bool gray, bool has_alpha, BYTE *out)
{
	out[3] = 255;
	if (gray) {
		out[0] = out[1] = out[2] = source[0];
	} else if (bits == 15 || bits == 16) {
		unsigned value = source[0] | (source[1] << 8);
		out[0] = (BYTE)((value & 31) * 255 / 31);
		out[1] = (BYTE)(((value >> 5) & 31) * 255 / 31);
		out[2] = (BYTE)(((value >> 10) & 31) * 255 / 31);
	} else if (bits == 24 || bits == 32) {
		out[0] = source[0];
		out[1] = source[1];
		out[2] = source[2];
		if (bits == 32 && has_alpha) {
			out[3] = source[3];
		}
	} else {
		return false;
	}
	return true;
}


static bool
Read_Targa (const std::string &file, PixelsStruct &pixels)
{
	if (file.size () < 18) {
		return false;
	}
	const BYTE *data = (const BYTE *)file.data ();
	int type			= data[2];
	int base_type	= type & 7;
	bool packed		= (type & 8) != 0;
	int map_count	= data[5] | (data[6] << 8);
	int map_first	= data[3] | (data[4] << 8);
	int map_bits	= data[7];
	UINT width		= data[12] | (data[13] << 8);
	UINT height		= data[14] | (data[15] << 8);
	int bits			= data[16];
	bool from_right	= (data[17] & 0x10) != 0;
	bool from_top		= (data[17] & 0x20) != 0;
	bool has_alpha		= (data[17] & 0x0F) != 0;
	bool mapped			= (base_type == 1);
	if ((type & ~8) < 1 || (type & ~8) > 3 || width == 0 || height == 0 || width > 16384 || height > 16384) {
		return false;
	}
	if ((mapped || base_type == 3) && bits != 8) {
		return false;
	}

	size_t position = 18 + data[0];
	size_t map_start = position;
	size_t map_step = (map_bits + 7) / 8;
	if (data[1] == 1) {
		position += map_count * map_step;
	}
	if (position > file.size () || (mapped && data[1] != 1)) {
		return false;
	}

	size_t step = (bits + 7) / 8;
	size_t total = (size_t)width * height;
	pixels.Width = width;
	pixels.Height = height;
	pixels.Data.assign (total * 4, 0);

	size_t done = 0;
	while (done < total) {
		size_t run = total;
		bool repeat = false;
		if (packed) {
			if (position >= file.size ()) {
				return false;
			}
			BYTE head = data[position ++];
			repeat = (head & 0x80) != 0;
			run = (head & 0x7F) + 1;
		}
		for (size_t index = 0; index < run && done < total; index ++, done ++) {
			if (position + step > file.size ()) {
				return false;
			}
			UINT x = (UINT)(done % width);
			UINT y = (UINT)(done / width);
			BYTE *out = &pixels.Data[((size_t)(from_top ? y : height - 1 - y) * width + (from_right ? width - 1 - x : x)) * 4];
			bool ok = false;
			if (mapped) {
				int entry = data[position] - map_first;
				ok = entry >= 0 && entry < map_count &&
					  Targa_Pixel (data + map_start + entry * map_step, map_bits, false, map_bits == 32, out);
			} else {
				ok = Targa_Pixel (data + position, bits, base_type == 3, has_alpha, out);
			}
			if (!ok) {
				return false;
			}
			if (!repeat) {
				position += step;
			}
		}
		if (repeat) {
			position += step;
		}
	}
	return true;
}


static bool
Read_Source (IWICImagingFactory *factory, IWICBitmapSource *source, UINT max_side, PixelsStruct &pixels)
{
	UINT width = 0;
	UINT height = 0;
	if (FAILED (source->GetSize (&width, &height)) || width == 0 || height == 0) {
		return false;
	}

	ComPtrClass<IWICFormatConverter> converter;
	if (FAILED (factory->CreateFormatConverter (converter.Out ())) ||
		 FAILED (converter->Initialize (source, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0.0,
			WICBitmapPaletteTypeCustom))) {
		return false;
	}

	IWICBitmapSource *final_source = converter.Get ();
	ComPtrClass<IWICBitmapScaler> scaler;
	UINT longest = (width > height) ? width : height;
	if (longest > max_side) {
		width		= (UINT)(((unsigned __int64)width * max_side + longest / 2) / longest);
		height	= (UINT)(((unsigned __int64)height * max_side + longest / 2) / longest);
		width		= (width < 1) ? 1 : width;
		height	= (height < 1) ? 1 : height;
		if (FAILED (factory->CreateBitmapScaler (scaler.Out ())) ||
			 FAILED (scaler->Initialize (converter.Get (), width, height, WICBitmapInterpolationModeFant))) {
			return false;
		}
		final_source = scaler.Get ();
	}

	pixels.Width = width;
	pixels.Height = height;
	pixels.Data.resize ((size_t)width * height * 4);
	return SUCCEEDED (final_source->CopyPixels (NULL, width * 4, (UINT)pixels.Data.size (), &pixels.Data[0]));
}


static bool
Pixels_Source (IWICImagingFactory *factory, PixelsStruct &pixels, IWICBitmap **bitmap)
{
	return SUCCEEDED (factory->CreateBitmapFromMemory (pixels.Width, pixels.Height, GUID_WICPixelFormat32bppBGRA,
		pixels.Width * 4, (UINT)pixels.Data.size (), &pixels.Data[0], bitmap));
}


static int
Quarter_Turns (IWICBitmapFrameDecode *frame)
{
	int turns = 0;
	ComPtrClass<IWICMetadataQueryReader> reader;
	if (SUCCEEDED (frame->GetMetadataQueryReader (reader.Out ()))) {
		PROPVARIANT value;
		::PropVariantInit (&value);
		if (SUCCEEDED (reader->GetMetadataByName (L"/app1/ifd/{ushort=274}", &value)) && value.vt == VT_UI2) {
			switch (value.uiVal) {
				case 3:	turns = 2;	break;
				case 6:	turns = 1;	break;
				case 8:	turns = 3;	break;
			}
		}
		::PropVariantClear (&value);
	}
	return turns;
}


static void
Turn_Pixels (PixelsStruct &pixels, int turns)
{
	for (; turns > 0; turns --) {
		PixelsStruct turned;
		turned.Width = pixels.Height;
		turned.Height = pixels.Width;
		turned.Data.resize (pixels.Data.size ());
		for (UINT y = 0; y < pixels.Height; y ++) {
			for (UINT x = 0; x < pixels.Width; x ++) {
				::memcpy (&turned.Data[((size_t)x * turned.Width + (pixels.Height - 1 - y)) * 4],
					&pixels.Data[((size_t)y * pixels.Width + x) * 4], 4);
			}
		}
		pixels.Width = turned.Width;
		pixels.Height = turned.Height;
		pixels.Data.swap (turned.Data);
	}
	return ;
}


static bool
Decode_Picture (IWICImagingFactory *factory, std::string &file, PixelsStruct &pixels, UINT &source_width, UINT &source_height)
{
	ComPtrClass<IWICStream> stream;
	ComPtrClass<IWICBitmapDecoder> decoder;
	ComPtrClass<IWICBitmapFrameDecode> frame;
	if (FAILED (factory->CreateStream (stream.Out ())) ||
		 FAILED (stream->InitializeFromMemory ((BYTE *)&file[0], (DWORD)file.size ())) ||
		 FAILED (factory->CreateDecoderFromStream (stream.Get (), NULL, WICDecodeMetadataCacheOnDemand, decoder.Out ())) ||
		 FAILED (decoder->GetFrame (0, frame.Out ())) ||
		 FAILED (frame->GetSize (&source_width, &source_height)) ||
		 !Read_Source (factory, frame.Get (), MAX_SIDE, pixels)) {
		return false;
	}
	int turns = Quarter_Turns (frame.Get ());
	Turn_Pixels (pixels, turns);
	if (turns & 1) {
		UINT swap = source_width;
		source_width = source_height;
		source_height = swap;
	}
	return true;
}


static bool
Encode_Picture (IWICImagingFactory *factory, const PixelsStruct &pixels, bool jpeg, bool alpha, std::string &out)
{
	bool keep_alpha = alpha && !jpeg;
	UINT step = keep_alpha ? 4 : 3;
	UINT stride = (pixels.Width * step + 3) & ~3;
	std::vector<BYTE> rows ((size_t)stride * pixels.Height);
	for (UINT y = 0; y < pixels.Height; y ++) {
		const BYTE *from = &pixels.Data[(size_t)y * pixels.Width * 4];
		BYTE *to = &rows[(size_t)y * stride];
		for (UINT x = 0; x < pixels.Width; x ++, from += 4, to += step) {
			if (keep_alpha) {
				::memcpy (to, from, 4);
			} else {
				for (int channel = 0; channel < 3; channel ++) {
					to[channel] = (BYTE)((from[channel] * from[3] + 255 * (255 - from[3]) + 127) / 255);
				}
			}
		}
	}

	ComPtrClass<IStream> stream;
	ComPtrClass<IWICBitmapEncoder> encoder;
	ComPtrClass<IWICBitmapFrameEncode> frame;
	ComPtrClass<IPropertyBag2> options;
	if (FAILED (::CreateStreamOnHGlobal (NULL, TRUE, stream.Out ())) ||
		 FAILED (factory->CreateEncoder (jpeg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng, NULL, encoder.Out ())) ||
		 FAILED (encoder->Initialize (stream.Get (), WICBitmapEncoderNoCache)) ||
		 FAILED (encoder->CreateNewFrame (frame.Out (), options.Out ()))) {
		return false;
	}
	if (jpeg) {
		PROPBAG2 option = { 0 };
		option.pstrName = (LPOLESTR)L"ImageQuality";
		VARIANT quality;
		::VariantInit (&quality);
		quality.vt = VT_R4;
		quality.fltVal = 0.87f;
		options->Write (1, &option, &quality);
	}
	WICPixelFormatGUID wanted = keep_alpha ? GUID_WICPixelFormat32bppBGRA : GUID_WICPixelFormat24bppBGR;
	WICPixelFormatGUID format = wanted;
	if (FAILED (frame->Initialize (options.Get ())) ||
		 FAILED (frame->SetSize (pixels.Width, pixels.Height)) ||
		 FAILED (frame->SetPixelFormat (&format)) || !::IsEqualGUID (format, wanted) ||
		 FAILED (frame->WritePixels (pixels.Height, stride, (UINT)rows.size (), &rows[0])) ||
		 FAILED (frame->Commit ()) || FAILED (encoder->Commit ())) {
		return false;
	}

	STATSTG stat;
	HGLOBAL memory = NULL;
	if (FAILED (stream->Stat (&stat, STATFLAG_NONAME)) || FAILED (::GetHGlobalFromStream (stream.Get (), &memory))) {
		return false;
	}
	const char *bytes = (const char *)::GlobalLock (memory);
	if (bytes == NULL) {
		return false;
	}
	out.assign (bytes, (size_t)stat.cbSize.QuadPart);
	::GlobalUnlock (memory);
	return !out.empty ();
}


static HBITMAP
Make_Thumbnail (IWICImagingFactory *factory, PixelsStruct &pixels)
{
	ComPtrClass<IWICBitmap> bitmap;
	PixelsStruct little;
	if (!Pixels_Source (factory, pixels, bitmap.Out ()) || !Read_Source (factory, bitmap.Get (), ASSISTANT_THUMB_SIZE, little)) {
		return NULL;
	}
	BITMAPINFO info = { 0 };
	info.bmiHeader.biSize = sizeof (info.bmiHeader);
	info.bmiHeader.biWidth = little.Width;
	info.bmiHeader.biHeight = -(LONG)little.Height;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;
	void *bits = NULL;
	HBITMAP thumbnail = ::CreateDIBSection (NULL, &info, DIB_RGB_COLORS, &bits, NULL, 0);
	if (thumbnail == NULL) {
		return NULL;
	}
	BYTE *to = (BYTE *)bits;
	for (size_t index = 0; index < little.Data.size (); index += 4) {
		BYTE alpha = little.Data[index + 3];
		for (int channel = 0; channel < 3; channel ++) {
			to[index + channel] = (BYTE)((little.Data[index + channel] * alpha + 255 * (255 - alpha) + 127) / 255);
		}
		to[index + 3] = 255;
	}
	return thumbnail;
}


static bool
Finish_Picture (IWICImagingFactory *factory, PixelsStruct &pixels, bool prefer_jpeg, AssistantAttachment &attachment,
					 HBITMAP *thumbnail, std::string &error)
{
	bool alpha = false;
	for (size_t index = 3; index < pixels.Data.size () && !alpha; index += 4) {
		alpha = pixels.Data[index] != 255;
	}

	std::string bytes;
	bool jpeg = prefer_jpeg;
	bool ok = Encode_Picture (factory, pixels, jpeg, alpha, bytes);
	if (!jpeg && (!ok || bytes.size () > MAX_PNG_BYTES)) {
		jpeg = true;
		ok = Encode_Picture (factory, pixels, jpeg, alpha, bytes);
	}
	if (!ok) {
		error = "the picture could not be converted";
		return false;
	}

	attachment.IsImage = true;
	attachment.MediaType = jpeg ? "image/jpeg" : "image/png";
	attachment.Base64 = Base64 (bytes);
	attachment.Width = (int)pixels.Width;
	attachment.Height = (int)pixels.Height;
	if (thumbnail != NULL) {
		*thumbnail = Make_Thumbnail (factory, pixels);
	}
	return true;
}


static bool
Read_Text (const std::string &file, std::string &text, std::string &error)
{
	if (file.size () >= 2 && (BYTE)file[0] == 0xFF && (BYTE)file[1] == 0xFE) {
		std::wstring wide ((file.size () - 2) / 2, L'\0');
		if (!wide.empty ()) {
			::memcpy (&wide[0], file.data () + 2, wide.size () * 2);
		}
		text = Wide_To_Utf8 (wide);
	} else if (file.find ('\0') != std::string::npos) {
		error = "it is not a picture, Word, PDF or text file that can be read";
		return false;
	} else if (file.compare (0, 3, "\xEF\xBB\xBF") == 0) {
		text = file.substr (3);
	} else if (file.empty () || ::MultiByteToWideChar (CP_UTF8, MB_ERR_INVALID_CHARS, file.data (), (int)file.size (), NULL, 0) > 0) {
		text = file;
	} else {
		text = Ansi_To_Utf8 (file);
	}
	if (text.size () > MAX_TEXT_BYTES) {
		error = "the text is too long (the limit is 200 KB)";
		return false;
	}
	return true;
}


static std::string
File_Size_Text (size_t bytes)
{
	char text[64];
	::sprintf (text, "%u bytes", (unsigned)bytes);
	return text;
}


static std::string
Wave_Text (const std::string &file)
{
	if (file.size () < 12 || file.compare (0, 4, "RIFF") != 0 || file.compare (8, 4, "WAVE") != 0) {
		return std::string ();
	}
	std::string text;
	DWORD bytes_per_second = 0;
	for (size_t offset = 12; offset + 8 <= file.size (); ) {
		DWORD size = 0;
		::memcpy (&size, file.data () + offset + 4, 4);
		if (file.compare (offset, 4, "fmt ") == 0 && size >= 16 && offset + 24 <= file.size ()) {
			WORD format[8];
			::memcpy (format, file.data () + offset + 8, 16);
			DWORD rate = 0;
			::memcpy (&rate, file.data () + offset + 12, 4);
			::memcpy (&bytes_per_second, file.data () + offset + 16, 4);
			char line[160];
			::sprintf (line, "\n%s, %u Hz, %u bit, %s", (format[1] == 1) ? "mono" : ((format[1] == 2) ? "stereo" : "several channels"),
				(unsigned)rate, (unsigned)format[7], (format[0] == 1) ? "PCM" : ((format[0] == 2 || format[0] == 17) ? "ADPCM" : "compressed"));
			text = line;
		} else if (file.compare (offset, 4, "data") == 0 && bytes_per_second > 0) {
			char line[64];
			::sprintf (line, ", %.1f seconds", (double)size / bytes_per_second);
			return text + line;
		}
		if (size > file.size () - offset - 8) {
			break;
		}
		offset += 8 + size + (size & 1);
	}
	return text;
}


static bool
Load_Game_File (bool model, const std::string &file, AssistantAttachment &attachment, std::string &error)
{
	if (file.empty ()) {
		error = "it is empty";
		return false;
	}
	attachment.GameFile = model ? "model" : "sound";
	attachment.Text = File_Size_Text (file.size ());
	if (model) {
		std::string summary;
		if (!Preset_W3d_Summary (Utf8_To_Ansi (attachment.Path), Utf8_To_Ansi (attachment.Name), summary, error)) {
			return false;
		}
		attachment.Text += "\n" + Ansi_To_Utf8 (summary);
	} else {
		attachment.Text += Wave_Text (file);
	}
	return true;
}


bool
Assistant_Load_Attachment (const std::wstring &path, AssistantAttachment &attachment, HBITMAP &thumbnail, std::string &error)
{
	attachment = AssistantAttachment ();
	attachment.Name = File_Name_Of (path);
	attachment.Path = Wide_To_Utf8 (path);
	thumbnail = NULL;

	FILE *input = ::_wfopen (path.c_str (), L"rb");
	if (input == NULL) {
		error = "it could not be opened";
		return false;
	}
	std::string file;
	std::vector<char> buffer (65536);
	size_t read = 0;
	while ((read = ::fread (&buffer[0], 1, buffer.size (), input)) > 0 && file.size () <= MAX_FILE_BYTES) {
		file.append (&buffer[0], read);
	}
	::fclose (input);
	if (file.size () > MAX_FILE_BYTES) {
		error = "it is larger than 100 MB";
		return false;
	}

	bool model = Has_Extension (path, L".w3d");
	if (model || Has_Extension (path, L".wav") || Has_Extension (path, L".mp3")) {
		return Load_Game_File (model, file, attachment, error);
	}

	if (!file.empty ()) {
		ComInitClass com;
		if (Assistant_Is_Document (file)) {
			if (!Assistant_Load_Document (file, attachment, error)) {
				return false;
			}
			if (attachment.IsWord && attachment.Text.find_first_not_of (" \t\n") == std::string::npos && attachment.Pictures.empty ()) {
				error = "no text was found in it";
				return false;
			}
			if (attachment.Text.size () > MAX_TEXT_BYTES) {
				error = "the text is too long (the limit is 200 KB)";
				return false;
			}
			return true;
		}

		ComPtrClass<IWICImagingFactory> factory;
		if (!Create_Factory (factory.Out ())) {
			error = "Windows' picture support could not be started";
			return false;
		}

		PixelsStruct pixels;
		UINT source_width = 0;
		UINT source_height = 0;
		bool decoded = false;
		if (Has_Extension (path, L".tga")) {
			PixelsStruct full;
			ComPtrClass<IWICBitmap> bitmap;
			decoded = Read_Targa (file, full) && Pixels_Source (factory.Get (), full, bitmap.Out ()) &&
						 Read_Source (factory.Get (), bitmap.Get (), MAX_SIDE, pixels);
			source_width = full.Width;
			source_height = full.Height;
			if (!decoded) {
				error = "the Targa picture is damaged or of an unknown kind";
				return false;
			}
		} else {
			decoded = Decode_Picture (factory.Get (), file, pixels, source_width, source_height);
		}
		if (decoded) {
			attachment.SourceWidth = (int)source_width;
			attachment.SourceHeight = (int)source_height;
			bool jpeg = file.size () > 2 && (BYTE)file[0] == 0xFF && (BYTE)file[1] == 0xD8;
			return Finish_Picture (factory.Get (), pixels, jpeg, attachment, &thumbnail, error);
		}
		if (file.compare (0, 4, "DDS ") == 0) {
			attachment.GameFile = "texture";
			attachment.Text = File_Size_Text (file.size ()) + ". Windows cannot show this kind of DDS picture, so it is not attached as one.";
			return true;
		}
	}

	attachment.IsImage = false;
	return Read_Text (file, attachment.Text, error);
}


bool
Assistant_Convert_Picture (std::string &file, AssistantAttachment &attachment, HBITMAP *thumbnail)
{
	ComPtrClass<IWICImagingFactory> factory;
	PixelsStruct pixels;
	UINT source_width = 0;
	UINT source_height = 0;
	std::string error;
	if (file.empty () || !Create_Factory (factory.Out ()) ||
		 !Decode_Picture (factory.Get (), file, pixels, source_width, source_height)) {
		return false;
	}
	attachment.SourceWidth = (int)source_width;
	attachment.SourceHeight = (int)source_height;
	bool jpeg = file.size () > 2 && (BYTE)file[0] == 0xFF && (BYTE)file[1] == 0xD8;
	return Finish_Picture (factory.Get (), pixels, jpeg, attachment, thumbnail, error);
}


bool
Assistant_Attach_Bitmap (HBITMAP bitmap, const std::string &name, AssistantAttachment &attachment, HBITMAP &thumbnail,
								 std::string &error)
{
	attachment = AssistantAttachment ();
	attachment.Name = name;
	thumbnail = NULL;

	ComInitClass com;
	ComPtrClass<IWICImagingFactory> factory;
	ComPtrClass<IWICBitmap> source;
	PixelsStruct pixels;
	UINT width = 0;
	UINT height = 0;
	if (!Create_Factory (factory.Out ()) ||
		 FAILED (factory->CreateBitmapFromHBITMAP (bitmap, NULL, WICBitmapIgnoreAlpha, source.Out ())) ||
		 FAILED (source->GetSize (&width, &height)) ||
		 !Read_Source (factory.Get (), source.Get (), MAX_SIDE, pixels)) {
		error = "the picture on the clipboard could not be read";
		return false;
	}
	attachment.SourceWidth = (int)width;
	attachment.SourceHeight = (int)height;
	return Finish_Picture (factory.Get (), pixels, false, attachment, &thumbnail, error);
}
