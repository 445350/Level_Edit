// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "texturecompress.h"
#include <math.h>
#include <string.h>

namespace
{

typedef unsigned char	Byte;

struct ImageStruct
{
	int						Width;
	int						Height;
	std::vector<Byte>		Pixels;
};

int
Clamp (int value, int low, int high)
{
	return (value < low) ? low : ((value > high) ? high : value);
}


bool
Is_Power_Of_Two (int value)
{
	return value > 0 && (value & (value - 1)) == 0;
}

bool
Read_Tga (const std::vector<Byte> &tga, ImageStruct &image, bool &has_alpha, std::string &reason)
{
	if (tga.size () < 18) {
		reason = "it is not a complete .tga file";
		return false;
	}
	int type = tga[2];
	int depth = tga[16];
	image.Width = tga[12] | (tga[13] << 8);
	image.Height = tga[14] | (tga[15] << 8);
	if ((type != 2 && type != 10) || (depth != 24 && depth != 32)) {
		reason = "it is not a 24 or 32 bit picture";
		return false;
	}
	if (!Is_Power_Of_Two (image.Width) || !Is_Power_Of_Two (image.Height)) {
		reason = "its sides are not a power of two";
		return false;
	}
	if (image.Width < 4 || image.Height < 4) {
		reason = "it is smaller than 4 pixels";
		return false;
	}
	if (image.Width > image.Height * 8 || image.Height > image.Width * 8) {
		reason = "it is more than 8 times as long as it is wide";
		return false;
	}

	size_t offset = 18 + tga[0];
	if (tga[1] != 0) {
		offset += (size_t)(tga[5] | (tga[6] << 8)) * ((tga[7] + 7) / 8);
	}

	int bytes = depth / 8;
	size_t count = (size_t)image.Width * image.Height;
	std::vector<Byte> raw (count * 4, 255);
	size_t pixel = 0;
	if (type == 2) {
		if (offset + count * bytes > tga.size ()) {
			reason = "it is not a complete .tga file";
			return false;
		}
		for (; pixel < count; pixel ++, offset += bytes) {
			::memcpy (&raw[pixel * 4], &tga[offset], bytes);
		}
	} else {
		while (pixel < count) {
			if (offset >= tga.size ()) {
				reason = "it is not a complete .tga file";
				return false;
			}
			int packet = tga[offset ++];
			size_t run = (packet & 127) + 1;
			bool repeat = (packet & 128) != 0;
			if (pixel + run > count || offset + (repeat ? 1 : run) * bytes > tga.size ()) {
				reason = "it is not a complete .tga file";
				return false;
			}
			for (size_t index = 0; index < run; index ++, pixel ++) {
				::memcpy (&raw[pixel * 4], &tga[offset], bytes);
				if (!repeat) {
					offset += bytes;
				}
			}
			if (repeat) {
				offset += bytes;
			}
		}
	}

	bool top_first = (tga[17] & 0x20) != 0;
	bool from_right = (tga[17] & 0x10) != 0;
	image.Pixels.resize (raw.size ());
	has_alpha = false;
	for (int y = 0; y < image.Height; y ++) {
		int from_y = top_first ? y : image.Height - 1 - y;
		for (int x = 0; x < image.Width; x ++) {
			int from_x = from_right ? image.Width - 1 - x : x;
			const Byte *from = &raw[((size_t)from_y * image.Width + from_x) * 4];
			::memcpy (&image.Pixels[((size_t)y * image.Width + x) * 4], from, 4);
			has_alpha = has_alpha || (from[3] != 255);
		}
	}
	return true;
}


void
Halve (const ImageStruct &image, ImageStruct &half)
{
	half.Width = (image.Width > 1) ? image.Width / 2 : 1;
	half.Height = (image.Height > 1) ? image.Height / 2 : 1;
	half.Pixels.resize ((size_t)half.Width * half.Height * 4);
	int step_x = (image.Width > 1) ? 1 : 0;
	int step_y = (image.Height > 1) ? 1 : 0;
	for (int y = 0; y < half.Height; y ++) {
		for (int x = 0; x < half.Width; x ++) {
			const Byte *first = &image.Pixels[((size_t)(y << step_y) * image.Width + (x << step_x)) * 4];
			const Byte *second = first + (size_t)step_y * image.Width * 4;
			Byte *to = &half.Pixels[((size_t)y * half.Width + x) * 4];
			for (int channel = 0; channel < 4; channel ++) {
				to[channel] = (Byte)((first[channel] + first[channel + step_x * 4] +
					second[channel] + second[channel + step_x * 4] + 2) / 4);
			}
		}
	}
	return ;
}



struct SingleTableStruct
{
	Byte	Ends[256][2];

	SingleTableStruct (int bits)
	{
		int count = 1 << bits;
		for (int value = 0; value < 256; value ++) {
			int best = 1 << 30;
			for (int first = 0; first < count; first ++) {
				for (int second = 0; second < count; second ++) {
					int a = Expand (first, bits);
					int b = Expand (second, bits);

					int error = abs (2 * a + b - 3 * value) * 100 + abs (a - b);
					if (error < best) {
						best = error;
						Ends[value][0] = (Byte)first;
						Ends[value][1] = (Byte)second;
					}
				}
			}
		}
	}

	static int	Expand (int value, int bits)
	{
		return (value << (8 - bits)) | (value >> (2 * bits - 8));
	}
};

const SingleTableStruct	Single5 (5);
const SingleTableStruct	Single6 (6);

struct ColourBlockStruct
{
	unsigned		Ends[2];
	unsigned		Choices;
	int			Error;
};

unsigned
Pack_565 (const float *colour)
{
	int blue = Clamp ((int)(colour[0] * (31.0f / 255.0f) + 0.5f), 0, 31);
	int green = Clamp ((int)(colour[1] * (63.0f / 255.0f) + 0.5f), 0, 63);
	int red = Clamp ((int)(colour[2] * (31.0f / 255.0f) + 0.5f), 0, 31);
	return (red << 11) | (green << 5) | blue;
}

void
Unpack_565 (unsigned packed, int *colour)
{
	colour[0] = SingleTableStruct::Expand (packed & 31, 5);
	colour[1] = SingleTableStruct::Expand ((packed >> 5) & 63, 6);
	colour[2] = SingleTableStruct::Expand (packed >> 11, 5);
	return ;
}

void
Choose (const Byte *block, unsigned first, unsigned second, ColourBlockStruct &result)
{
	if (first < second) {
		unsigned swap = first;
		first = second;
		second = swap;
	}
	int palette[4][3];
	Unpack_565 (first, palette[0]);
	Unpack_565 (second, palette[1]);
	for (int channel = 0; channel < 3; channel ++) {
		palette[2][channel] = (2 * palette[0][channel] + palette[1][channel] + 1) / 3;
		palette[3][channel] = (palette[0][channel] + 2 * palette[1][channel] + 1) / 3;
	}
	int colours = (first == second) ? 1 : 4;

	result.Ends[0] = first;
	result.Ends[1] = second;
	result.Choices = 0;
	result.Error = 0;
	for (int pixel = 0; pixel < 16; pixel ++) {
		const Byte *from = block + pixel * 4;
		int best = 1 << 30;
		int choice = 0;
		for (int index = 0; index < colours; index ++) {
			int blue = from[0] - palette[index][0];
			int green = from[1] - palette[index][1];
			int red = from[2] - palette[index][2];
			int error = blue * blue + green * green + red * red;
			if (error < best) {
				best = error;
				choice = index;
			}
		}
		result.Choices |= (unsigned)choice << (pixel * 2);
		result.Error += best;
	}
	return ;
}

bool
Solve_Ends (const Byte *block, unsigned choices, unsigned &first, unsigned &second)
{
	static const float weights[4] = { 1.0f, 0.0f, 2.0f / 3.0f, 1.0f / 3.0f };
	float aa = 0;
	float bb = 0;
	float ab = 0;
	float a_sum[3] = { 0, 0, 0 };
	float b_sum[3] = { 0, 0, 0 };
	for (int pixel = 0; pixel < 16; pixel ++) {
		float a = weights[(choices >> (pixel * 2)) & 3];
		float b = 1.0f - a;
		aa += a * a;
		bb += b * b;
		ab += a * b;
		for (int channel = 0; channel < 3; channel ++) {
			a_sum[channel] += a * block[pixel * 4 + channel];
			b_sum[channel] += b * block[pixel * 4 + channel];
		}
	}
	float determinant = aa * bb - ab * ab;
	if (::fabs (determinant) < 0.001f) {
		return false;
	}
	float ends[2][3];
	for (int channel = 0; channel < 3; channel ++) {
		ends[0][channel] = (a_sum[channel] * bb - b_sum[channel] * ab) / determinant;
		ends[1][channel] = (b_sum[channel] * aa - a_sum[channel] * ab) / determinant;
	}
	first = Pack_565 (ends[0]);
	second = Pack_565 (ends[1]);
	return true;
}

bool
Improve (const Byte *block, unsigned first, unsigned second, ColourBlockStruct &best)
{
	ColourBlockStruct candidate;
	Choose (block, first, second, candidate);
	if (candidate.Error >= best.Error) {
		return false;
	}
	best = candidate;
	return true;
}

void
Compress_Colour (const Byte *block, Byte *out)
{
	float mean[3] = { 0, 0, 0 };
	int low[3] = { 255, 255, 255 };
	int high[3] = { 0, 0, 0 };
	for (int pixel = 0; pixel < 16; pixel ++) {
		for (int channel = 0; channel < 3; channel ++) {
			int value = block[pixel * 4 + channel];
			mean[channel] += value / 16.0f;
			low[channel] = (value < low[channel]) ? value : low[channel];
			high[channel] = (value > high[channel]) ? value : high[channel];
		}
	}

	ColourBlockStruct best;
	best.Error = 1 << 30;
	unsigned single[2] = { 0, 0 };
	Byte middle[3];
	for (int channel = 0; channel < 3; channel ++) {
		middle[channel] = (Byte)Clamp ((int)(mean[channel] + 0.5f), 0, 255);
	}
	for (int end = 0; end < 2; end ++) {
		single[end] = (Single5.Ends[middle[2]][end] << 11) | (Single6.Ends[middle[1]][end] << 5) | Single5.Ends[middle[0]][end];
	}
	Improve (block, single[0], single[1], best);

	if (low[0] != high[0] || low[1] != high[1] || low[2] != high[2]) {

		float spread[6] = { 0, 0, 0, 0, 0, 0 };
		for (int pixel = 0; pixel < 16; pixel ++) {
			float blue = block[pixel * 4] - mean[0];
			float green = block[pixel * 4 + 1] - mean[1];
			float red = block[pixel * 4 + 2] - mean[2];
			spread[0] += blue * blue;
			spread[1] += blue * green;
			spread[2] += blue * red;
			spread[3] += green * green;
			spread[4] += green * red;
			spread[5] += red * red;
		}
		float axis[3] = { spread[0], spread[1], spread[2] };
		if (spread[3] >= spread[0] && spread[3] >= spread[5]) {
			axis[0] = spread[1];
			axis[1] = spread[3];
			axis[2] = spread[4];
		} else if (spread[5] >= spread[0]) {
			axis[0] = spread[2];
			axis[1] = spread[4];
			axis[2] = spread[5];
		}
		for (int step = 0; step < 6; step ++) {
			float next[3];
			next[0] = spread[0] * axis[0] + spread[1] * axis[1] + spread[2] * axis[2];
			next[1] = spread[1] * axis[0] + spread[3] * axis[1] + spread[4] * axis[2];
			next[2] = spread[2] * axis[0] + spread[4] * axis[1] + spread[5] * axis[2];
			float length = (float)::sqrt (next[0] * next[0] + next[1] * next[1] + next[2] * next[2]);
			if (length < 0.0001f) {
				break;
			}
			axis[0] = next[0] / length;
			axis[1] = next[1] / length;
			axis[2] = next[2] / length;
		}
		float length = (float)::sqrt (axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
		if (length > 0.0001f) {
			float from = 1.0e9f;
			float to = -1.0e9f;
			for (int pixel = 0; pixel < 16; pixel ++) {
				float along = 0;
				for (int channel = 0; channel < 3; channel ++) {
					along += (block[pixel * 4 + channel] - mean[channel]) * axis[channel] / length;
				}
				from = (along < from) ? along : from;
				to = (along > to) ? along : to;
			}

			for (int start = 0; start < 2; start ++) {
				float inset = start * (to - from) / 16.0f;
				float ends[2][3];
				for (int channel = 0; channel < 3; channel ++) {
					ends[0][channel] = mean[channel] + axis[channel] / length * (to - inset);
					ends[1][channel] = mean[channel] + axis[channel] / length * (from + inset);
				}
				ColourBlockStruct tried;
				Choose (block, Pack_565 (ends[0]), Pack_565 (ends[1]), tried);
				for (int step = 0; step < 4; step ++) {
					unsigned first = 0;
					unsigned second = 0;
					if (!Solve_Ends (block, tried.Choices, first, second) || !Improve (block, first, second, tried)) {
						break;
					}
				}
				if (tried.Error < best.Error) {
					best = tried;
				}
			}

			static const int steps[3] = { 1, 1 << 5, 1 << 11 };
			static const int masks[3] = { 31, 63 << 5, 31 << 11 };
			for (int pass = 0; pass < 2 && best.Error > 0; pass ++) {
				bool better = false;
				for (int end = 0; end < 2; end ++) {
					for (int channel = 0; channel < 3; channel ++) {
						for (int way = -1; way <= 1; way += 2) {
							unsigned ends[2] = { best.Ends[0], best.Ends[1] };
							int part = (int)(ends[end] & masks[channel]) + way * steps[channel];
							if (part >= 0 && part <= masks[channel]) {
								ends[end] = (ends[end] & ~masks[channel]) | part;
								better = Improve (block, ends[0], ends[1], best) || better;
							}
						}
					}
				}
				if (!better) {
					break;
				}
			}
		}
	}

	out[0] = (Byte)best.Ends[0];
	out[1] = (Byte)(best.Ends[0] >> 8);
	out[2] = (Byte)best.Ends[1];
	out[3] = (Byte)(best.Ends[1] >> 8);
	for (int index = 0; index < 4; index ++) {
		out[4 + index] = (Byte)(best.Choices >> (index * 8));
	}
	return ;
}



int
Choose_Alpha (const Byte *block, int first, int second, Byte *choices)
{
	int palette[8];
	palette[0] = first;
	palette[1] = second;
	if (first > second) {
		for (int index = 1; index < 7; index ++) {
			palette[index + 1] = ((7 - index) * first + index * second + 3) / 7;
		}
	} else {
		for (int index = 1; index < 5; index ++) {
			palette[index + 1] = ((5 - index) * first + index * second + 2) / 5;
		}
		palette[6] = 0;
		palette[7] = 255;
	}
	int total = 0;
	for (int pixel = 0; pixel < 16; pixel ++) {
		int best = 1 << 30;
		for (int index = 0; index < 8; index ++) {
			int error = block[pixel * 4 + 3] - palette[index];
			error *= error;
			if (error < best) {
				best = error;
				choices[pixel] = (Byte)index;
			}
		}
		total += best;
	}
	return total;
}

void
Compress_Alpha (const Byte *block, Byte *out)
{
	int low = 255;
	int high = 0;
	int inner_low = 255;
	int inner_high = 0;
	for (int pixel = 0; pixel < 16; pixel ++) {
		int value = block[pixel * 4 + 3];
		low = (value < low) ? value : low;
		high = (value > high) ? value : high;
		if (value != 0 && value != 255) {
			inner_low = (value < inner_low) ? value : inner_low;
			inner_high = (value > inner_high) ? value : inner_high;
		}
	}
	if (inner_low > inner_high) {
		inner_low = inner_high = (low + high) / 2;
	}

	int first = high;
	int second = low;
	Byte choices[16];
	int error = Choose_Alpha (block, first, second, choices);
	if (error > 0) {
		Byte others[16];
		int other = Choose_Alpha (block, inner_low, inner_high, others);
		if (other < error) {
			error = other;
			first = inner_low;
			second = inner_high;
			::memcpy (choices, others, sizeof (choices));
		}
	}
	if (error > 0) {

		for (int in_first = 0; in_first < 4; in_first ++) {
			for (int in_second = 0; in_second < 4; in_second ++) {
				int try_first = high - in_first * (high - low) / 28;
				int try_second = low + in_second * (high - low) / 28;
				Byte others[16];
				if (try_first > try_second) {
					int other = Choose_Alpha (block, try_first, try_second, others);
					if (other < error) {
						error = other;
						first = try_first;
						second = try_second;
						::memcpy (choices, others, sizeof (choices));
					}
				}
			}
		}
	}

	out[0] = (Byte)first;
	out[1] = (Byte)second;
	for (int half = 0; half < 2; half ++) {
		unsigned bits = 0;
		for (int pixel = 0; pixel < 8; pixel ++) {
			bits |= (unsigned)choices[half * 8 + pixel] << (pixel * 3);
		}
		for (int index = 0; index < 3; index ++) {
			out[2 + half * 3 + index] = (Byte)(bits >> (index * 8));
		}
	}
	return ;
}


void
Put (std::vector<Byte> &out, size_t offset, unsigned value)
{
	for (int index = 0; index < 4; index ++) {
		out[offset + index] = (Byte)(value >> (index * 8));
	}
	return ;
}

void
Add_Level (const ImageStruct &image, bool alpha, std::vector<Byte> &dds)
{
	size_t block_size = alpha ? 16 : 8;
	int across = (image.Width + 3) / 4;
	int down = (image.Height + 3) / 4;
	size_t offset = dds.size ();
	dds.resize (offset + block_size * across * down);
	for (int block_y = 0; block_y < down; block_y ++) {
		for (int block_x = 0; block_x < across; block_x ++, offset += block_size) {
			Byte block[64];
			for (int pixel = 0; pixel < 16; pixel ++) {

				int x = Clamp (block_x * 4 + (pixel & 3), 0, image.Width - 1);
				int y = Clamp (block_y * 4 + (pixel >> 2), 0, image.Height - 1);
				::memcpy (block + pixel * 4, &image.Pixels[((size_t)y * image.Width + x) * 4], 4);
			}
			if (alpha) {
				Compress_Alpha (block, &dds[offset]);
			}
			Compress_Colour (block, &dds[offset + block_size - 8]);
		}
	}
	return ;
}

}


bool
Compress_Texture (const std::vector<unsigned char> &tga, std::vector<unsigned char> &dds, std::string &reason)
{
	ImageStruct image;
	bool alpha = false;
	if (!Read_Tga (tga, image, alpha, reason)) {
		return false;
	}
	int levels = 1;
	for (int side = (image.Width > image.Height) ? image.Width : image.Height; side > 1; side /= 2) {
		levels ++;
	}

	size_t top_size = (size_t)(image.Width / 4) * (image.Height / 4) * (alpha ? 16 : 8);
	dds.assign (128, 0);
	::memcpy (&dds[0], "DDS ", 4);
	Put (dds, 4, 124);
	Put (dds, 8, 0x000A1007);
	Put (dds, 12, image.Height);
	Put (dds, 16, image.Width);
	Put (dds, 20, (unsigned)top_size);
	Put (dds, 28, levels);
	Put (dds, 76, 32);
	Put (dds, 80, 4);
	::memcpy (&dds[84], alpha ? "DXT5" : "DXT1", 4);
	Put (dds, 108, 0x00401008);
	dds.reserve (128 + top_size * 3 / 2 + 64);

	for (int level = 0; level < levels; level ++) {
		if (level > 0) {
			ImageStruct half;
			Halve (image, half);
			image.Width = half.Width;
			image.Height = half.Height;
			image.Pixels.swap (half.Pixels);
		}
		Add_Level (image, alpha, dds);
	}
	return true;
}
