// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "AssistantImages.h"
#include <objbase.h>
#include <msopc.h>
#include <roapi.h>
#include <winstring.h>
#include <shcore.h>
#include <windows.data.pdf.h>
#include <map>
#include <stdio.h>

using namespace AssistantNet;

namespace WinPdf = ABI::Windows::Data::Pdf;
namespace WinStreams = ABI::Windows::Storage::Streams;
namespace WinFoundation = ABI::Windows::Foundation;

static const size_t	MAX_PDF_BYTES		= 12 * 1024 * 1024;
static const size_t	MAX_XML_BYTES		= 32 * 1024 * 1024;
static const size_t	MAX_MEDIA_BYTES	= 32 * 1024 * 1024;
static const int		MAX_PDF_PAGES		= 10;
static const int		MAX_DOC_PICTURES	= 5;
static const int		MIN_DOC_PICTURE	= 32;
static const UINT		PAGE_SIDE			= 1568;


template<class T> class ComRefClass
{
public:
	ComRefClass (void) : Ptr (NULL)	{}
	~ComRefClass (void)					{ if (Ptr != NULL) { Ptr->Release (); } }
	T **	Out (void)						{ return &Ptr; }
	T *	Get (void) const				{ return Ptr; }
	T *	operator-> (void) const		{ return Ptr; }

private:
	ComRefClass (const ComRefClass &);
	ComRefClass & operator= (const ComRefClass &);

	T *	Ptr;
};


static IStream *
Memory_Stream (const std::string &bytes)
{
	IStream *stream = NULL;
	if (FAILED (::CreateStreamOnHGlobal (NULL, TRUE, &stream))) {
		return NULL;
	}
	ULONG put = 0;
	LARGE_INTEGER start = { 0 };
	if (FAILED (stream->Write (bytes.data (), (ULONG)bytes.size (), &put)) || put != bytes.size () ||
		 FAILED (stream->Seek (start, STREAM_SEEK_SET, NULL))) {
		stream->Release ();
		return NULL;
	}
	return stream;
}


static bool
Read_Stream (IStream *stream, size_t limit, std::string &bytes)
{
	std::vector<char> buffer (65536);
	bytes.clear ();
	for (;;) {
		ULONG got = 0;
		HRESULT result = stream->Read (&buffer[0], (ULONG)buffer.size (), &got);
		if (FAILED (result)) {
			return false;
		}
		bytes.append (&buffer[0], got);
		if (bytes.size () > limit) {
			return false;
		}
		if (got == 0 || result == S_FALSE) {
			return true;
		}
	}
}


struct TagStruct
{
	std::string		Name;
	std::string		Attributes;
	bool				Closing;
	bool				Empty;
};

static std::string
Local_Name (const std::string &name)
{
	size_t colon = name.find (':');
	return (colon == std::string::npos) ? name : name.substr (colon + 1);
}


static std::string
Xml_Text (const std::string &xml, size_t from, size_t to)
{
	std::string text;
	while (from < to) {
		char ch = xml[from];
		if (ch != '&') {
			if (ch != '\r') {
				text += (ch == '\n') ? ' ' : ch;
			}
			from ++;
			continue;
		}
		size_t end = xml.find (';', from);
		if (end == std::string::npos || end >= to || end - from > 12) {
			text += ch;
			from ++;
			continue;
		}
		std::string name = xml.substr (from + 1, end - from - 1);
		if (name == "amp")			{ text += '&'; }
		else if (name == "lt")		{ text += '<'; }
		else if (name == "gt")		{ text += '>'; }
		else if (name == "quot")	{ text += '"'; }
		else if (name == "apos")	{ text += '\''; }
		else if (name.size () > 1 && name[0] == '#') {
			bool hex = name[1] == 'x' || name[1] == 'X';
			unsigned long code = ::strtoul (name.c_str () + (hex ? 2 : 1), NULL, hex ? 16 : 10);
			std::wstring wide;
			if (code >= 0x10000 && code <= 0x10FFFF) {
				wide += (wchar_t)(0xD800 + ((code - 0x10000) >> 10));
				wide += (wchar_t)(0xDC00 + ((code - 0x10000) & 0x3FF));
			} else if (code >= 32 && code < 0x10000) {
				wide += (wchar_t)code;
			}
			text += Wide_To_Utf8 (wide);
		}
		from = end + 1;
	}
	return text;
}


static bool
Next_Tag (const std::string &xml, size_t &position, size_t &text_end, TagStruct &tag)
{
	for (;;) {
		size_t open = xml.find ('<', position);
		if (open == std::string::npos) {
			return false;
		}
		if (xml.compare (open, 4, "<!--") == 0) {
			size_t end = xml.find ("-->", open);
			if (end == std::string::npos) {
				return false;
			}
			position = end + 3;
			continue;
		}
		size_t close = open + 1;
		char quote = 0;
		for (; close < xml.size () && (quote != 0 || xml[close] != '>'); close ++) {
			if (quote != 0) {
				quote = (xml[close] == quote) ? 0 : quote;
			} else if (xml[close] == '"' || xml[close] == '\'') {
				quote = xml[close];
			}
		}
		if (close >= xml.size ()) {
			return false;
		}
		text_end = open;
		position = close + 1;
		size_t start = open + 1;
		tag.Closing = start < close && xml[start] == '/';
		start += tag.Closing ? 1 : 0;
		tag.Empty = close > start && xml[close - 1] == '/';
		size_t name_end = xml.find_first_of (" \t\r\n/>", start);
		tag.Name = Local_Name (xml.substr (start, name_end - start));
		tag.Attributes = (name_end < close) ? xml.substr (name_end, close - name_end) : std::string ();
		return true;
	}
}


static std::string
Attribute (const std::string &attributes, const char *wanted)
{
	size_t position = 0;
	for (;;) {
		size_t start = attributes.find_first_not_of (" \t\r\n/", position);
		size_t equals = (start == std::string::npos) ? start : attributes.find ('=', start);
		size_t open = (equals == std::string::npos) ? equals : attributes.find_first_of ("\"'", equals);
		size_t close = (open == std::string::npos) ? open : attributes.find (attributes[open], open + 1);
		if (close == std::string::npos) {
			return std::string ();
		}
		std::string name = attributes.substr (start, equals - start);
		name.erase (name.find_last_not_of (" \t\r\n") + 1);
		if (Local_Name (name) == wanted) {
			return Xml_Text (attributes, open + 1, close);
		}
		position = close + 1;
	}
}


class WordReaderClass
{
public:
	WordReaderClass (IOpcFactory *factory, IOpcPartSet *parts, const std::string &name)
		: Factory (factory), Parts (parts), Name (name), LeftOut (0) {}

	bool Read (IOpcPart *part, const std::string &xml, std::string &text)
	{
		ComRefClass<IOpcRelationshipSet> links;
		part->GetRelationshipSet (links.Out ());

		int skip = 0;
		std::string skip_name;
		int cells = 0;
		int elements = 0;
		bool in_text = false;
		size_t position = 0;
		size_t text_end = 0;
		TagStruct tag;
		for (;;) {
			size_t before = position;
			if (!Next_Tag (xml, position, text_end, tag)) {
				break;
			}
			if (tag.Name.empty () || tag.Name[0] == '?' || tag.Name[0] == '!') {
				continue;
			}
			if (!tag.Empty) {
				elements += tag.Closing ? -1 : 1;
			}
			if (skip > 0) {
				if (tag.Name == skip_name && !tag.Empty) {
					skip += tag.Closing ? -1 : 1;
				}
				continue;
			}
			if (in_text) {
				text += Xml_Text (xml, before, text_end);
			}

			if (!tag.Closing) {
				if (!tag.Empty && (tag.Name == "Fallback" || tag.Name == "tabs" || tag.Name == "pPrChange" ||
					 tag.Name == "rPrChange" || tag.Name == "del" || tag.Name == "moveFrom")) {
					skip = 1;
					skip_name = tag.Name;
				} else if (tag.Name == "t") {
					in_text = !tag.Empty;
				} else if (tag.Name == "tab" || tag.Name == "ptab") {
					text += '\t';
				} else if (tag.Name == "br" || tag.Name == "cr") {
					text += (cells > 0) ? ' ' : '\n';
				} else if (tag.Name == "noBreakHyphen") {
					text += '-';
				} else if (tag.Name == "pStyle") {
					std::string style = Attribute (tag.Attributes, "val");
					if (style == "Title") {
						text += "# ";
					} else if (style.size () == 8 && style.compare (0, 7, "Heading") == 0 && style[7] >= '1' && style[7] <= '9') {
						text += std::string (style[7] - '0', '#') + " ";
					} else if (style.compare (0, 4, "List") == 0 && style != "ListParagraph") {
						Bullet (text);
					}
				} else if (tag.Name == "numPr") {
					Bullet (text);
				} else if (tag.Name == "tc") {
					cells += tag.Empty ? 0 : 1;
				} else if (tag.Name == "footnoteReference" || tag.Name == "endnoteReference") {
					text += "[note " + Attribute (tag.Attributes, "id") + "]";
				} else if (tag.Name == "footnote" || tag.Name == "endnote") {
					if (!Attribute (tag.Attributes, "type").empty ()) {
						if (!tag.Empty) {
							skip = 1;
							skip_name = tag.Name;
						}
					} else {
						text += "[note " + Attribute (tag.Attributes, "id") + "] ";
					}
				} else if (tag.Name == "blip") {
					Picture (links.Get (), Attribute (tag.Attributes, "embed"), text);
				} else if (tag.Name == "imagedata") {
					Picture (links.Get (), Attribute (tag.Attributes, "id"), text);
				}
			}
			if (tag.Closing || tag.Empty) {
				if (tag.Name == "t") {
					in_text = false;
				} else if (tag.Name == "p") {
					text += (cells > 0) ? ' ' : '\n';
				} else if (tag.Name == "tc" && tag.Closing) {
					cells -= (cells > 0) ? 1 : 0;
					text.erase (text.find_last_not_of (' ') + 1);
					text += " | ";
				} else if (tag.Name == "tr") {
					if (text.size () > 3 && text.compare (text.size () - 3, 3, " | ") == 0) {
						text.erase (text.size () - 3);
					}
					text += (cells > 0) ? ' ' : '\n';
				}
			}
		}
		return elements == 0;
	}

	int Left_Out (void) const	{ return LeftOut; }

	std::vector<AssistantPicture>	Pictures;

private:
	static void Bullet (std::string &text)
	{
		size_t line = text.find_last_of ('\n');
		if (line == std::string::npos ? text.empty () : line + 1 == text.size ()) {
			text += "- ";
		}
	}

	void Picture (IOpcRelationshipSet *links, const std::string &id, std::string &text)
	{
		if (links == NULL || id.empty ()) {
			return ;
		}
		ComRefClass<IOpcRelationship> link;
		OPC_URI_TARGET_MODE mode = OPC_URI_TARGET_MODE_EXTERNAL;
		ComRefClass<IUri> target;
		ComRefClass<IOpcUri> source;
		ComRefClass<IOpcPartUri> uri;
		ComRefClass<IOpcPart> part;
		if (FAILED (links->GetRelationship (Utf8_To_Wide (id).c_str (), link.Out ())) ||
			 FAILED (link->GetTargetMode (&mode)) || mode != OPC_URI_TARGET_MODE_INTERNAL ||
			 FAILED (link->GetTargetUri (target.Out ())) || FAILED (link->GetSourceUri (source.Out ())) ||
			 FAILED (source->CombinePartUri (target.Get (), uri.Out ())) ||
			 FAILED (Parts->GetPart (uri.Get (), part.Out ()))) {
			return ;
		}

		std::string path;
		BSTR absolute = NULL;
		if (SUCCEEDED (uri->GetRawUri (&absolute)) && absolute != NULL) {
			path = Wide_To_Utf8 (absolute);
			::SysFreeString (absolute);
		}
		std::map<std::string, std::string>::const_iterator known = Known.find (path);
		if (known != Known.end ()) {
			text += known->second;
			return ;
		}

		std::string marker;
		if ((int)Pictures.size () >= MAX_DOC_PICTURES) {
			LeftOut ++;
			marker = "[a picture that is not included]";
		} else {
			ComRefClass<IStream> stream;
			std::string bytes;
			AssistantAttachment picture;
			if (SUCCEEDED (part->GetContentStream (stream.Out ())) && Read_Stream (stream.Get (), MAX_MEDIA_BYTES, bytes) &&
				 Assistant_Convert_Picture (bytes, picture, NULL)) {
				if (picture.SourceWidth >= MIN_DOC_PICTURE && picture.SourceHeight >= MIN_DOC_PICTURE) {
					char number[32];
					::sprintf (number, " picture %d", (int)Pictures.size () + 1);
					AssistantPicture add;
					add.Name = Name + number;
					add.MediaType = picture.MediaType;
					add.Base64 = picture.Base64;
					Pictures.push_back (add);
					marker = "[" + add.Name + "]";
				}
			} else {
				LeftOut ++;
				marker = "[a picture that could not be read]";
			}
		}
		Known[path] = marker;
		text += marker;
	}

	IOpcFactory *			Factory;
	IOpcPartSet *			Parts;
	std::string				Name;
	int						LeftOut;
	std::map<std::string, std::string>	Known;
};


static bool
Find_Part (IOpcFactory *factory, IOpcPartSet *parts, const wchar_t *name, IOpcPart **part)
{
	ComRefClass<IOpcPartUri> uri;
	BOOL exists = FALSE;
	return SUCCEEDED (factory->CreatePartUri (name, uri.Out ())) &&
			 SUCCEEDED (parts->PartExists (uri.Get (), &exists)) && exists &&
			 SUCCEEDED (parts->GetPart (uri.Get (), part));
}


static bool
Read_Docx (const std::string &file, AssistantAttachment &attachment, std::string &error)
{
	ComRefClass<IOpcFactory> factory;
	if (FAILED (::CoCreateInstance (__uuidof (OpcFactory), NULL, CLSCTX_INPROC_SERVER, __uuidof (IOpcFactory),
			(void **)factory.Out ()))) {
		error = "Windows' document support could not be started";
		return false;
	}
	ComRefClass<IStream> stream;
	*stream.Out () = Memory_Stream (file);
	ComRefClass<IOpcPackage> package;
	ComRefClass<IOpcPartSet> parts;
	if (stream.Get () == NULL ||
		 FAILED (factory->ReadPackageFromStream (stream.Get (), OPC_READ_DEFAULT, package.Out ())) ||
		 FAILED (package->GetPartSet (parts.Out ()))) {
		error = "the file is damaged, or is not a Word document";
		return false;
	}
	ComRefClass<IOpcPart> document;
	if (!Find_Part (factory.Get (), parts.Get (), L"/word/document.xml", document.Out ())) {
		error = "it is not a Word document";
		return false;
	}

	WordReaderClass reader (factory.Get (), parts.Get (), attachment.Name);
	ComRefClass<IStream> content;
	std::string xml;
	if (FAILED (document->GetContentStream (content.Out ())) || !Read_Stream (content.Get (), MAX_XML_BYTES, xml)) {
		error = "the Word document is damaged or too large";
		return false;
	}
	if (!reader.Read (document.Get (), xml, attachment.Text)) {
		error = "the Word document is damaged";
		return false;
	}

	static const wchar_t *notes[] = { L"/word/footnotes.xml", L"/word/endnotes.xml" };
	for (int index = 0; index < 2; index ++) {
		ComRefClass<IOpcPart> part;
		ComRefClass<IStream> part_stream;
		std::string text;
		if (Find_Part (factory.Get (), parts.Get (), notes[index], part.Out ()) &&
			 SUCCEEDED (part->GetContentStream (part_stream.Out ())) &&
			 Read_Stream (part_stream.Get (), MAX_XML_BYTES, xml) && reader.Read (part.Get (), xml, text) && !text.empty ()) {
			attachment.Text += (index == 0) ? "\nFootnotes:\n" : "\nEndnotes:\n";
			attachment.Text += text;
		}
	}
	attachment.Pictures.swap (reader.Pictures);
	attachment.PicturesLeftOut = reader.Left_Out ();
	return true;
}


static bool
Read_Storage_Stream (IStorage *storage, const wchar_t *name, std::string &bytes)
{
	ComRefClass<IStream> stream;
	return SUCCEEDED (storage->OpenStream (name, NULL, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, stream.Out ())) &&
			 Read_Stream (stream.Get (), 100 * 1024 * 1024, bytes);
}

static unsigned long
Number_At (const std::string &data, size_t offset, int bytes)
{
	unsigned long value = 0;
	if (offset + bytes <= data.size ()) {
		for (int index = bytes - 1; index >= 0; index --) {
			value = (value << 8) | (BYTE)data[offset + index];
		}
	}
	return value;
}


struct DocRunStruct
{
	unsigned long	End;
	bool				Deleted;
	bool				RowEnd;
	int				Heading;
};
typedef std::map<unsigned long, DocRunStruct>	DocRunMap;

static const DocRunStruct *
Find_Run (const DocRunMap &runs, unsigned long offset)
{
	DocRunMap::const_iterator found = runs.upper_bound (offset);
	if (found == runs.begin ()) {
		return NULL;
	}
	-- found;
	return (offset < found->second.End) ? &found->second : NULL;
}


static void
Read_Runs (const std::string &main, const std::string &table, size_t list, size_t list_size, bool paragraphs, DocRunMap &runs)
{
	if (list > table.size () || list_size > table.size () - list || list_size < 12) {
		return ;
	}
	size_t pages = (list_size - 4) / 8;
	for (size_t index = 0; index < pages; index ++) {
		size_t page = (size_t)(Number_At (table, list + (pages + 1) * 4 + index * 4, 4) & 0x3FFFFF) * 512;
		if (page > main.size () || main.size () - page < 512) {
			continue;
		}
		size_t count = (BYTE)main[page + 511];
		size_t entry = paragraphs ? 13 : 1;
		if ((count + 1) * 4 + count * entry > 511) {
			continue;
		}
		for (size_t run = 0; run < count; run ++) {
			DocRunStruct found = { Number_At (main, page + run * 4 + 4, 4), false, false, 0 };
			size_t position = (size_t)(BYTE)main[page + (count + 1) * 4 + run * entry] * 2;
			if (position == 0) {
				continue;
			}
			size_t size = (BYTE)main[page + position];
			position ++;
			if (paragraphs) {
				if (size == 0 && position < 511) {
					size = (size_t)(BYTE)main[page + position] * 2;
					position ++;
				} else {
					size = size * 2 - 1;
				}
			}
			size_t end = position + size;
			if (end > 511) {
				continue;
			}
			if (paragraphs && size >= 2) {
				unsigned long style = Number_At (main, page + position, 2);
				found.Heading = (style >= 1 && style <= 9) ? (int)style : 0;
				position += 2;
			}
			while (position + 3 <= end) {
				unsigned long code = Number_At (main, page + position, 2);
				position += 2;
				bool on = main[page + position] != 0;
				if (code == 0x0800) {
					found.Deleted = on;
				} else if (code == 0x2417) {
					found.RowEnd = on;
				}
				static const int sizes[] = { 1, 1, 2, 4, 2, 2, 0, 3 };
				int kind = (int)(code >> 13);
				if (kind != 6) {
					position += sizes[kind];
				} else if (code == 0xD608) {
					position += Number_At (main, page + position, 2) + 1;
				} else {
					position += (size_t)(BYTE)main[page + position] + 1;
				}
			}
			runs[Number_At (main, page + run * 4, 4)] = found;
		}
	}
	return ;
}


static bool
Read_Doc (const std::string &file, AssistantAttachment &attachment, std::string &error)
{
	static const char SAVE_AS[] = "its text could not be read. Open it in Word, save it as .docx, and attach that";
	HGLOBAL memory = ::GlobalAlloc (GMEM_MOVEABLE, file.size ());
	if (memory == NULL) {
		error = SAVE_AS;
		return false;
	}
	::memcpy (::GlobalLock (memory), file.data (), file.size ());
	::GlobalUnlock (memory);
	ComRefClass<ILockBytes> bytes;
	if (FAILED (::CreateILockBytesOnHGlobal (memory, TRUE, bytes.Out ()))) {
		::GlobalFree (memory);
		error = SAVE_AS;
		return false;
	}
	ComRefClass<IStorage> storage;
	if (FAILED (::StgOpenStorageOnILockBytes (bytes.Get (), NULL, STGM_READ | STGM_SHARE_EXCLUSIVE, NULL, 0, storage.Out ()))) {
		error = SAVE_AS;
		return false;
	}

	std::string main;
	std::string table;
	ComRefClass<IStream> encrypted;
	if (SUCCEEDED (storage->OpenStream (L"EncryptedPackage", NULL, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, encrypted.Out ()))) {
		error = "it is protected with a password. Save a copy without the password, and attach that";
		return false;
	}
	if (!Read_Storage_Stream (storage.Get (), L"WordDocument", main) || Number_At (main, 0, 2) != 0xA5EC) {
		error = "it is not a Word document, picture, PDF or text file that can be read";
		return false;
	}
	unsigned long flags = Number_At (main, 0x0A, 2);
	if (flags & 0x0100) {
		error = "it is protected with a password. Save a copy without the password, and attach that";
		return false;
	}
	unsigned long clx = Number_At (main, 0x01A2, 4);
	unsigned long clx_size = Number_At (main, 0x01A6, 4);
	unsigned long length = Number_At (main, 0x004C, 4);
	if (Number_At (main, 2, 2) < 0x00C1 ||
		 !Read_Storage_Stream (storage.Get (), (flags & 0x0200) ? L"1Table" : L"0Table", table) ||
		 clx > table.size () || clx_size > table.size () - clx) {
		error = SAVE_AS;
		return false;
	}

	size_t position = clx;
	size_t end = clx + clx_size;
	while (position + 3 <= end && table[position] == 1) {
		position += 3 + Number_At (table, position + 1, 2);
	}
	size_t list_size = (position + 5 <= end && table[position] == 2) ? Number_At (table, position + 1, 4) : 0;
	position += 5;
	if (list_size < 16 || position > end || list_size > end - position) {
		error = SAVE_AS;
		return false;
	}

	DocRunMap characters;
	DocRunMap paragraphs;
	Read_Runs (main, table, Number_At (main, 0x00FA, 4), Number_At (main, 0x00FE, 4), false, characters);
	Read_Runs (main, table, Number_At (main, 0x0102, 4), Number_At (main, 0x0106, 4), true, paragraphs);

	std::wstring text;
	std::vector<unsigned long> offsets;
	size_t pieces = (list_size - 4) / 12;
	for (size_t index = 0; index < pieces && text.size () < length; index ++) {
		unsigned long first = Number_At (table, position + index * 4, 4);
		unsigned long last = Number_At (table, position + index * 4 + 4, 4);
		unsigned long offset = Number_At (table, position + (pieces + 1) * 4 + index * 8 + 2, 4);
		bool narrow = (offset & 0x40000000) != 0;
		offset &= 0x3FFFFFFF;
		offset = narrow ? offset / 2 : offset;
		size_t count = (last > first) ? last - first : 0;
		count = (count > length - text.size ()) ? length - text.size () : count;
		if (offset > main.size () || count > (main.size () - offset) / (narrow ? 1 : 2)) {
			error = SAVE_AS;
			return false;
		}
		if (count == 0) {
			continue;
		}
		std::wstring wide (count, L'\0');
		if (narrow) {
			::MultiByteToWideChar (1252, 0, main.data () + offset, (int)count, &wide[0], (int)count);
		} else {
			::memcpy (&wide[0], main.data () + offset, count * 2);
		}
		text += wide;
		for (size_t at = 0; at < count; at ++) {
			offsets.push_back (offset + (unsigned long)(narrow ? at : at * 2));
		}
	}

	std::wstring clean;
	std::vector<bool> fields;
	int hidden = 0;
	for (size_t index = 0; index < text.size (); index ++) {
		wchar_t ch = text[index];
		const DocRunStruct *run = Find_Run (characters, offsets[index]);
		if (run != NULL && run->Deleted) {
			continue;
		}
		const DocRunStruct *paragraph = Find_Run (paragraphs, offsets[index]);
		if (paragraph != NULL && paragraph->Heading > 0 && ch >= 0x20 && (clean.empty () || clean[clean.size () - 1] == L'\n')) {
			clean += std::wstring (paragraph->Heading, L'#') + L" ";
		}
		if (ch == 0x13) {
			fields.push_back (true);
			hidden ++;
		} else if (ch == 0x14 || ch == 0x15) {
			if (!fields.empty () && fields.back ()) {
				fields.back () = false;
				hidden --;
			}
			if (ch == 0x15 && !fields.empty ()) {
				fields.pop_back ();
			}
		} else if (hidden > 0) {
			continue;
		} else if (ch == 0x07) {
			if (paragraph != NULL && paragraph->RowEnd) {
				if (clean.size () > 3 && clean.compare (clean.size () - 3, 3, L" | ") == 0) {
					clean.erase (clean.size () - 3);
				}
				clean += L'\n';
			} else {
				clean += L" | ";
			}
		} else if (ch == 0x0D || ch == 0x0B || ch == 0x0C || ch == 0x0E) {
			clean += L'\n';
		} else if (ch == 0x01 || ch == 0x08) {
			clean += L"[a picture that is not included]";
			attachment.PicturesLeftOut ++;
		} else if (ch == 0x1E) {
			clean += L'-';
		} else if (ch == L'\t' || ch >= 0x20) {
			clean += ch;
		}
	}
	attachment.Text = Wide_To_Utf8 (clean);
	return true;
}


struct PdfJobStruct
{
	const std::string *	File;
	int						Pages;
	bool						Password;
	bool						Damaged;
	std::vector<std::string>	Pictures;
};

typedef HRESULT (WINAPI *GetFactoryType) (HSTRING, REFIID, void **);
typedef HRESULT (WINAPI *ActivateType) (HSTRING, IInspectable **);
typedef HRESULT (WINAPI *InitializeType) (RO_INIT_TYPE);
typedef void (WINAPI *UninitializeType) (void);
typedef HRESULT (WINAPI *MakeStringType) (PCWSTR, UINT32, HSTRING_HEADER *, HSTRING *);
typedef HRESULT (WINAPI *StreamOverType) (IStream *, BSOS_OPTIONS, REFIID, void **);


static HRESULT
Wait_For (IUnknown *operation)
{
	ComRefClass<IAsyncInfo> info;
	HRESULT result = operation->QueryInterface (__uuidof (IAsyncInfo), (void **)info.Out ());
	if (FAILED (result)) {
		return result;
	}
	DWORD started = ::GetTickCount ();
	for (;;) {
		AsyncStatus status = AsyncStatus::Started;
		result = info->get_Status (&status);
		if (FAILED (result)) {
			return result;
		}
		if (status == AsyncStatus::Completed) {
			return S_OK;
		}
		if (status == AsyncStatus::Error) {
			HRESULT code = E_FAIL;
			info->get_ErrorCode (&code);
			return FAILED (code) ? code : E_FAIL;
		}
		if (status == AsyncStatus::Canceled || ::GetTickCount () - started > 20000) {
			info->Cancel ();
			return E_ABORT;
		}
		::Sleep (2);
	}
}


static void
Draw_Pdf (PdfJobStruct &job, HMODULE combase, HMODULE shcore)
{
	GetFactoryType get_factory = (GetFactoryType)::GetProcAddress (combase, "RoGetActivationFactory");
	ActivateType activate = (ActivateType)::GetProcAddress (combase, "RoActivateInstance");
	MakeStringType make_string = (MakeStringType)::GetProcAddress (combase, "WindowsCreateStringReference");
	StreamOverType stream_over = (StreamOverType)::GetProcAddress (shcore, "CreateRandomAccessStreamOverStream");
	if (get_factory == NULL || activate == NULL || make_string == NULL || stream_over == NULL) {
		return ;
	}

	static const wchar_t document_name[] = L"Windows.Data.Pdf.PdfDocument";
	static const wchar_t options_name[] = L"Windows.Data.Pdf.PdfPageRenderOptions";
	HSTRING_HEADER header;
	HSTRING text = NULL;
	ComRefClass<WinPdf::IPdfDocumentStatics> statics;
	ComRefClass<IStream> stream;
	*stream.Out () = Memory_Stream (*job.File);
	ComRefClass<WinStreams::IRandomAccessStream> input;
	ComRefClass<WinFoundation::IAsyncOperation<WinPdf::PdfDocument *> > loading;
	if (FAILED (make_string (document_name, (UINT32)::wcslen (document_name), &header, &text)) ||
		 FAILED (get_factory (text, __uuidof (WinPdf::IPdfDocumentStatics), (void **)statics.Out ())) || stream.Get () == NULL ||
		 FAILED (stream_over (stream.Get (), BSOS_DEFAULT, __uuidof (WinStreams::IRandomAccessStream), (void **)input.Out ())) ||
		 FAILED (statics->LoadFromStreamAsync (input.Get (), loading.Out ()))) {
		return ;
	}
	HRESULT result = Wait_For (loading.Get ());
	ComRefClass<WinPdf::IPdfDocument> document;
	if (FAILED (result) || FAILED (loading->GetResults (document.Out ())) || document.Get () == NULL) {
		job.Password = (result == HRESULT_FROM_WIN32 (ERROR_WRONG_PASSWORD));
		job.Damaged = !job.Password;
		return ;
	}

	UINT32 pages = 0;
	document->get_PageCount (&pages);
	job.Pages = (int)pages;
	for (UINT32 index = 0; index < pages && index < (UINT32)MAX_PDF_PAGES; index ++) {
		ComRefClass<WinPdf::IPdfPage> page;
		WinFoundation::Size size = { 0 };
		ComRefClass<IInspectable> made;
		ComRefClass<WinPdf::IPdfPageRenderOptions> options;
		ComRefClass<IStream> drawn;
		ComRefClass<WinStreams::IRandomAccessStream> output;
		ComRefClass<WinFoundation::IAsyncAction> drawing;
		LARGE_INTEGER start = { 0 };
		std::string bytes;
		if (FAILED (document->GetPage (index, page.Out ())) || FAILED (page->get_Size (&size)) ||
			 FAILED (make_string (options_name, (UINT32)::wcslen (options_name), &header, &text)) ||
			 FAILED (activate (text, made.Out ())) ||
			 FAILED (made->QueryInterface (__uuidof (WinPdf::IPdfPageRenderOptions), (void **)options.Out ())) ||
			 FAILED ((size.Width > size.Height) ? options->put_DestinationWidth (PAGE_SIDE) : options->put_DestinationHeight (PAGE_SIDE)) ||
			 FAILED (::CreateStreamOnHGlobal (NULL, TRUE, drawn.Out ())) ||
			 FAILED (stream_over (drawn.Get (), BSOS_DEFAULT, __uuidof (WinStreams::IRandomAccessStream), (void **)output.Out ())) ||
			 FAILED (page->RenderWithOptionsToStreamAsync (output.Get (), options.Get (), drawing.Out ())) ||
			 FAILED (Wait_For (drawing.Get ())) || FAILED (drawing->GetResults ()) ||
			 FAILED (drawn->Seek (start, STREAM_SEEK_SET, NULL)) || !Read_Stream (drawn.Get (), 100 * 1024 * 1024, bytes)) {
			break;
		}
		job.Pictures.push_back (bytes);
	}
	return ;
}


static DWORD WINAPI
Pdf_Proc (LPVOID param)
{
	HMODULE combase = ::LoadLibraryExW (L"combase.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
	HMODULE shcore = ::LoadLibraryExW (L"shcore.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (combase != NULL && shcore != NULL) {
		InitializeType initialize = (InitializeType)::GetProcAddress (combase, "RoInitialize");
		UninitializeType uninitialize = (UninitializeType)::GetProcAddress (combase, "RoUninitialize");
		if (initialize != NULL && uninitialize != NULL && SUCCEEDED (initialize (RO_INIT_MULTITHREADED))) {
			Draw_Pdf (*(PdfJobStruct *)param, combase, shcore);
			uninitialize ();
		}
	}
	return 0;
}


static bool
Read_Pdf (const std::string &file, AssistantAttachment &attachment, std::string &error)
{
	if (file.size () > MAX_PDF_BYTES) {
		error = "the PDF is larger than 12 MB";
		return false;
	}
	PdfJobStruct job;
	job.File = &file;
	job.Pages = 0;
	job.Password = false;
	job.Damaged = false;
	HANDLE thread = ::CreateThread (NULL, 0, Pdf_Proc, &job, 0, NULL);
	if (thread != NULL) {
		::WaitForSingleObject (thread, INFINITE);
		::CloseHandle (thread);
	}
	if (job.Password) {
		error = "the PDF is protected with a password. Save a copy without the password, and attach that";
		return false;
	}
	if (job.Damaged) {
		error = "the PDF is damaged, or is not a PDF";
		return false;
	}

	attachment.IsPdf = true;
	attachment.MediaType = "application/pdf";
	attachment.Base64 = Base64 (file);
	attachment.Pages = job.Pages;
	for (size_t index = 0; index < job.Pictures.size (); index ++) {
		AssistantAttachment page;
		if (!Assistant_Convert_Picture (job.Pictures[index], page, NULL)) {
			break;
		}
		char number[32];
		::sprintf (number, " page %d", (int)index + 1);
		AssistantPicture add;
		add.Name = attachment.Name + number;
		add.MediaType = page.MediaType;
		add.Base64 = page.Base64;
		attachment.Pictures.push_back (add);
	}
	return true;
}


bool
Assistant_Is_Document (const std::string &file)
{
	return file.compare (0, 4, "PK\x03\x04") == 0 || file.compare (0, 8, "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1") == 0 ||
			 file.compare (0, 5, "%PDF-") == 0;
}


bool
Assistant_Load_Document (const std::string &file, AssistantAttachment &attachment, std::string &error)
{
	if (file[0] == '%') {
		return Read_Pdf (file, attachment, error);
	}
	attachment.IsWord = true;
	return (file[0] == 'P') ? Read_Docx (file, attachment, error) : Read_Doc (file, attachment, error);
}
