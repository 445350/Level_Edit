// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "CinematicFiles.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <float.h>

namespace
{

typedef unsigned char	Byte;
typedef unsigned int		UInt;



void
Put_Int (std::string &data, UInt value)
{
	for (int shift = 0; shift < 32; shift += 8) {
		data += (char)((value >> shift) & 0xFF);
	}
	return ;
}


void
Put_Float (std::string &data, float value)
{
	UInt bits = 0;
	::memcpy (&bits, &value, sizeof (bits));
	Put_Int (data, bits);
	return ;
}


void
Put_Name (std::string &data, const std::string &name, size_t size)
{
	std::string field = name.substr (0, size - 1);
	field.resize (size, '\0');
	data += field;
	return ;
}


std::string
Chunk (UInt id, const std::string &data, bool holds_chunks = false)
{
	std::string chunk;
	Put_Int (chunk, id);
	Put_Int (chunk, (UInt)data.size () | (holds_chunks ? 0x80000000 : 0));
	return chunk + data;
}


void
Put_Pivot (std::string &data, const char *name, UInt parent, const float quaternion[4])
{
	Put_Name (data, name, 16);
	Put_Int (data, parent);
	for (int index = 0; index < 6; index ++) {
		Put_Float (data, 0);
	}
	for (int index = 0; index < 4; index ++) {
		Put_Float (data, quaternion[index]);
	}
	return ;
}



UInt
Get_Int (const std::string &data, size_t at, int bytes)
{
	UInt value = 0;
	for (int index = bytes - 1; index >= 0; index --) {
		value = (value << 8) | (Byte)data[at + index];
	}
	return value;
}


bool
Mp3_Frame (const std::string &data, size_t at, size_t &size, double &seconds, UInt &format)
{
	static const int rates_1[16] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 };
	static const int rates_2[16] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 };
	static const int samples[4] = { 44100, 48000, 32000, 0 };
	if (at + 4 > data.size () || (Byte)data[at] != 0xFF || ((Byte)data[at + 1] & 0xE0) != 0xE0) {
		return false;
	}
	int version = ((Byte)data[at + 1] >> 3) & 3;
	int layer = ((Byte)data[at + 1] >> 1) & 3;
	int rate = ((version == 3) ? rates_1 : rates_2)[(Byte)data[at + 2] >> 4];
	int frequency = samples[((Byte)data[at + 2] >> 2) & 3];
	if (version == 1 || layer != 1 || rate == 0 || frequency == 0) {
		return false;
	}
	frequency = (version == 3) ? frequency : (version == 2) ? frequency / 2 : frequency / 4;
	int count = (version == 3) ? 1152 : 576;
	size = (size_t)(count / 8 * rate * 1000 / frequency) + (((Byte)data[at + 2] >> 1) & 1);
	seconds = (double)count / frequency;
	format = (UInt)(version << 20) | (UInt)frequency;
	return at + size <= data.size ();
}


bool
Cut_Mp3 (const std::string &music, double from, double to, double tail, std::string &part, double &length)
{
	size_t at = 0;
	if (music.size () > 10 && music.compare (0, 3, "ID3") == 0) {
		at = 10 + (((Byte)music[6] & 0x7F) << 21 | ((Byte)music[7] & 0x7F) << 14 | ((Byte)music[8] & 0x7F) << 7 | ((Byte)music[9] & 0x7F)) +
			(((Byte)music[5] & 0x10) ? 10 : 0);
	}
	size_t size = 0;
	double seconds = 0;
	UInt format = 0;
	UInt first_format = 0;
	bool in_step = false;
	bool first = true;
	length = 0;
	part.erase ();
	while (at + 4 <= music.size ()) {
		bool good = Mp3_Frame (music, at, size, seconds, format) && (first || format == first_format);
		if (good && !in_step) {
			size_t next_size = 0;
			double next_seconds = 0;
			UInt next_format = 0;
			good = at + size >= music.size () || (Mp3_Frame (music, at + size, next_size, next_seconds, next_format) && next_format == format);
		}
		if (!good) {
			in_step = false;
			at ++;
			continue;
		}
		in_step = true;
		if (first) {
			first = false;
			first_format = format;
			std::string frame = music.substr (at, size);
			size_t tag = frame.find ("Xing");
			tag = (tag == std::string::npos) ? frame.find ("Info") : tag;
			tag = (tag == std::string::npos) ? frame.find ("VBRI") : tag;
			if (tag != std::string::npos && tag <= 36) {
				at += size;
				continue;
			}
		}
		double middle = length + seconds / 2;
		if (middle >= from && middle < to + tail) {
			part.append (music, at, size);
		}
		length += seconds;
		at += size;
	}
	return !first;
}


bool
Cut_Wav (const std::string &music, double from, double to, double tail, std::string &part, double &length)
{
	std::string format;
	size_t data_at = 0;
	size_t data_size = 0;
	for (size_t at = 12; at + 8 <= music.size (); ) {
		size_t size = Get_Int (music, at + 4, 4);
		size_t left = music.size () - at - 8;
		size = (size > left) ? left : size;
		if (music.compare (at, 4, "fmt ") == 0) {
			format = music.substr (at + 8, size);
		} else if (music.compare (at, 4, "data") == 0 && data_at == 0) {
			data_at = at + 8;
			data_size = size;
		}
		at += 8 + size + (size & 1);
	}
	if (format.size () < 16 || data_at == 0) {
		return false;
	}
	UInt kind = Get_Int (format, 0, 2);
	UInt rate = Get_Int (format, 4, 4);
	UInt block = Get_Int (format, 12, 2);
	bool adpcm = (kind == 2 || kind == 17) && format.size () >= 20;
	if ((kind != 1 && !adpcm) || rate == 0 || block == 0) {
		return false;
	}
	UInt samples = adpcm ? Get_Int (format, 18, 2) : 1;
	double block_time = (double)samples / rate;
	size_t blocks = data_size / block;
	length = blocks * block_time;
	size_t start = (size_t)(from / block_time + 0.5);
	size_t stop = (size_t)((to + tail) / block_time + 0.5);
	stop = (stop > blocks) ? blocks : stop;
	start = (start > stop) ? stop : start;
	std::string sound = music.substr (data_at + start * block, (stop - start) * block);

	std::string body = "WAVE";
	body += "fmt ";
	Put_Int (body, (UInt)format.size ());
	body += format;
	body.append (format.size () & 1, '\0');
	if (adpcm) {
		body += "fact";
		Put_Int (body, 4);
		Put_Int (body, (UInt)(stop - start) * samples);
	}
	body += "data";
	Put_Int (body, (UInt)sound.size ());
	body += sound;
	body.append (sound.size () & 1, '\0');
	part = "RIFF";
	Put_Int (part, (UInt)body.size ());
	part += body;
	return stop > start;
}


size_t
Find_Line (const std::string &text, const std::string &wanted, size_t from, size_t &after)
{
	for (size_t start = from; start < text.size (); start = after) {
		size_t end = text.find ('\n', start);
		after = (end == std::string::npos) ? text.size () : end + 1;
		std::string line = text.substr (start, after - start);
		line.erase (line.find_last_not_of (" \t\r\n") + 1);
		if (line == wanted) {
			return start;
		}
	}
	return std::string::npos;
}


bool
Find_Block (const std::string &text, const std::string &title, size_t &first, size_t &inside, size_t &inside_end, size_t &last)
{
	first = Find_Line (text, "; " + title + ": begin", 0, inside);
	if (first == std::string::npos) {
		return false;
	}
	inside_end = Find_Line (text, "; " + title + ": end", inside, last);
	return inside_end != std::string::npos;
}

}


std::string
CinematicFiles::Camera_Model (const std::string &model, float tilt_deg)
{
	double half = tilt_deg * 3.14159265358979323846 / 360.0;
	double sum = 0.5 * (::cos (half) - ::sin (half));
	double difference = 0.5 * (::cos (half) + ::sin (half));
	const float camera[4] = { (float)sum, (float)-sum, (float)-difference, (float)difference };
	const float none[4] = { 0, 0, 0, 1 };

	std::string header;
	Put_Int (header, 0x00040001);
	Put_Name (header, model, 16);
	Put_Int (header, 2);
	Put_Float (header, 0);
	Put_Float (header, 0);
	Put_Float (header, 0);
	std::string pivots;
	Put_Pivot (pivots, "ROOTTRANSFORM", 0xFFFFFFFF, none);
	Put_Pivot (pivots, "CAMERA", 0, camera);
	std::string fixups;
	for (int index = 0; index < 24; index ++) {
		Put_Float (fixups, (index % 12 == 0 || index % 12 == 4 || index % 12 == 8) ? 1.0F : 0.0F);
	}

	std::string box_name = model + ".BOUNDINGBOX";
	std::string box;
	Put_Int (box, 0x00010000);
	Put_Int (box, 1);
	Put_Name (box, box_name, 32);
	Put_Int (box, 0x00866E08);
	for (int index = 0; index < 6; index ++) {
		Put_Float (box, (index < 3) ? 0.0F : 0.05F);
	}

	std::string lod_header;
	Put_Int (lod_header, 0x00010000);
	Put_Int (lod_header, 1);
	Put_Name (lod_header, model, 16);
	Put_Name (lod_header, model, 16);
	std::string array_header;
	Put_Int (array_header, 1);
	Put_Float (array_header, FLT_MAX);
	std::string sub_object;
	Put_Int (sub_object, 1);
	Put_Name (sub_object, box_name, 32);

	return Chunk (0x100, Chunk (0x101, header) + Chunk (0x102, pivots) + Chunk (0x103, fixups), true) + Chunk (0x740, box) +
		Chunk (0x700, Chunk (0x701, lod_header) + Chunk (0x702, Chunk (0x703, array_header) + Chunk (0x704, sub_object), true), true);
}


bool
CinematicFiles::Cut_Music (const std::string &music, double from, double to, double tail, std::string &part, std::string &ending,
	double &length, std::string &error)
{
	bool wav = music.size () > 12 && music.compare (0, 4, "RIFF") == 0 && music.compare (8, 4, "WAVE") == 0;
	ending = wav ? ".wav" : ".mp3";
	length = 0;
	if (from < 0 || to <= from) {
		error = "the end of a part of the music has to be after its start";
		return false;
	}
	bool ok = wav ? Cut_Wav (music, from, to, tail, part, length) : Cut_Mp3 (music, from, to, tail, part, length);
	if (length <= 0) {
		error = "the music is not an .mp3 or .wav file that can be cut";
		return false;
	}
	if (from >= length || to > length + 0.05) {
		char text[128];
		::sprintf (text, "the music is only %d:%05.2f long", (int)length / 60, length - 60 * ((int)length / 60));
		error = text;
		return false;
	}
	if (!ok || part.empty ()) {
		error = "this part of the music is too short";
		return false;
	}
	return true;
}


bool
CinematicFiles::Parse_Time (const std::string &text, double &seconds)
{
	seconds = 0;
	size_t start = 0;
	int count = 0;
	while (count < 3) {
		size_t colon = text.find (':', start);
		std::string piece = text.substr (start, (colon == std::string::npos) ? colon : colon - start);
		if (piece.empty () || piece.find_first_not_of ("0123456789.") != std::string::npos) {
			return false;
		}
		char *end = NULL;
		double value = ::strtod (piece.c_str (), &end);
		if (*end != 0 || (count > 0 && value >= 60)) {
			return false;
		}
		seconds = seconds * 60 + value;
		count ++;
		if (colon == std::string::npos) {
			return true;
		}
		start = colon + 1;
	}
	return false;
}


std::string
CinematicFiles::Get_Block (const std::string &text, const std::string &title)
{
	size_t first, inside, inside_end, last;
	return Find_Block (text, title, first, inside, inside_end, last) ? text.substr (inside, inside_end - inside) : std::string ();
}


std::string
CinematicFiles::Remove_Block (const std::string &text, const std::string &title)
{
	size_t first, inside, inside_end, last;
	return Find_Block (text, title, first, inside, inside_end, last) ? text.substr (0, first) + text.substr (last) : text;
}


std::string
CinematicFiles::Set_Block (const std::string &text, const std::string &title, const std::string &lines)
{
	std::string block = "; " + title + ": begin\n" + lines + "; " + title + ": end\n";
	size_t first, inside, inside_end, last;
	if (Find_Block (text, title, first, inside, inside_end, last)) {
		return text.substr (0, first) + block + text.substr (last);
	}
	bool open = !text.empty () && text[text.size () - 1] != '\n';
	return text + (open ? "\n" : "") + block;
}


int
CinematicFiles::Frame (double seconds)
{
	int frame = (int)(seconds * 30 + 0.5);
	return (frame < 1) ? 1 : frame;
}


std::string
CinematicFiles::Line (int frame, const std::string &command)
{
	char number[32];
	::sprintf (number, "-%d", frame);
	std::string line = number;
	line.append ((line.size () < 8) ? 8 - line.size () : 1, ' ');
	return line + command + "\n";
}
