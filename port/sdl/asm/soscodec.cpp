// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include <stdint.h>
#include <string.h>
#include "soscomp.h"
#include "vqalib/cmp.h"
#include "sos_tables.h"

namespace {

// Decodes 16-bit HMI ADPCM, low nybble first, through the token tables; the step state is
// the step index times 32 as the tables hold it.
void Decode16(int32_t & predicted, uint16_t & index, uint8_t const * src, uint8_t * dst, uint32_t dst_step, uint32_t samples)
{
	uint32_t state = index;
	int32_t value = predicted;
	for (uint32_t n = 0; n < samples; n++) {
		uint8_t byte = src[n >> 1];
		uint32_t token = (n & 1) ? (uint32_t)(byte >> 4) : (uint32_t)(byte & 0x0F);
		uint32_t entry = state | (token * 2);
		int32_t diff;
		uint16_t next;
		memcpy(&diff, (uint8_t const *)SosDiffTable + entry * 2, sizeof(diff));
		memcpy(&next, (uint8_t const *)SosIndexTable + entry, sizeof(next));
		value = (int32_t)((uint32_t)value + (uint32_t)diff);
		state = next;
		if (value > 0x7FFF) {
			value = 0x7FFF;
		} else if (value < -0x8000) {
			value = -0x8000;
		}
		uint16_t sample = (uint16_t)value;
		memcpy(dst, &sample, sizeof(sample));
		dst += dst_step;
	}
	predicted = value;
	index = (uint16_t)state;
}

const int16_t CodecIndexTab[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

const uint16_t CodecStepTab[89] = {
	7, 8, 9, 10, 11, 12, 13, 14,
	16, 17, 19, 21, 23, 25, 28, 31,
	34, 37, 41, 45, 50, 55, 60, 66,
	73, 80, 88, 97, 107, 118, 130, 143,
	157, 173, 190, 209, 230, 253, 279, 307,
	337, 371, 408, 449, 494, 544, 598, 658,
	724, 796, 876, 963, 1060, 1166, 1282, 1411,
	1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
	3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
	7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
	15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
	32767
};

// One channel's state of the general IMA decoder.
struct GeneralChannel {
	uint32_t SampleIndex;
	int32_t Predicted;
	int32_t Difference;
	uint16_t CodeBuf;
	uint16_t Code;
	uint16_t Step;
	uint16_t Index;
};

// Decodes one sample, taking a new source byte on even samples.
inline void General_Sample(GeneralChannel & ch, uint8_t const * & src, uint32_t src_step, uint8_t * & dst, uint32_t dst_step, bool sixteen)
{
	uint32_t code;
	if (ch.SampleIndex & 1) {
		code = ((uint32_t)ch.CodeBuf >> 4) & 0x0F;
	} else {
		ch.CodeBuf = *src;
		src += src_step;
		code = ch.CodeBuf & 0x0F;
	}
	ch.Code = (uint16_t)code;

	uint32_t step = ch.Step;
	uint32_t diff = 0;
	if (code & 4) diff += step;
	if (code & 2) diff += step >> 1;
	if (code & 1) diff += step >> 2;
	diff += step >> 3;
	if (code & 8) diff = 0u - diff;
	ch.Difference = (int32_t)diff;

	int32_t value = (int32_t)((uint32_t)ch.Predicted + diff);
	if (value >= 0x7FFF) value = 0x7FFF;
	if (value <= -0x8000) value = -0x8000;
	ch.Predicted = value;

	if (sixteen) {
		uint16_t sample = (uint16_t)value;
		memcpy(dst, &sample, sizeof(sample));
	} else {
		*dst = (uint8_t)((value >> 8) ^ 0x80);
	}
	dst += dst_step;

	ch.Index = (uint16_t)(ch.Index + (uint16_t)CodecIndexTab[ch.Code]);
	if (ch.Index >= 0x8000) {
		ch.Index = 0;
	} else if (ch.Index > 88) {
		ch.Index = 88;
	}
	ch.SampleIndex++;
	ch.Step = CodecStepTab[ch.Index];
}

inline void Load(GeneralChannel & ch, unsigned long sample_index, long predicted, long difference, short codebuf, short code, short step, short index)
{
	ch.SampleIndex = (uint32_t)sample_index;
	ch.Predicted = (int32_t)predicted;
	ch.Difference = (int32_t)difference;
	ch.CodeBuf = (uint16_t)codebuf;
	ch.Code = (uint16_t)code;
	ch.Step = (uint16_t)step;
	ch.Index = (uint16_t)index;
}

}

extern "C" {

void __cdecl sosCODECInitStream(_SOS_COMPRESS_INFO * info)
{
	info->wIndex = 0;
	info->dwPredicted = 0;
	info->wIndex2 = 0;
	info->dwPredicted2 = 0;
}

// Decodes 16-bit mono data only, returning the byte count; other formats are left alone
// and return 0.
unsigned long __cdecl sosCODECDecompressData(_SOS_COMPRESS_INFO * info, unsigned long bytes)
{
	if ((unsigned short)info->wBitSize != 16 || (unsigned short)info->wChannels != 1) return 0;
	int32_t predicted = (int32_t)info->dwPredicted;
	uint16_t index = (uint16_t)info->wIndex;
	Decode16(predicted, index, (uint8_t const *)info->lpSource, (uint8_t *)info->lpDest, 2, (uint32_t)bytes >> 1);
	info->dwPredicted = predicted;
	info->wIndex = (short)index;
	return (uint32_t)bytes;
}

void __cdecl VQA_sosCODECInitStream(_VQA_SOS_COMPRESS_INFO * info)
{
	info->wIndex = 0;
	info->dwPredicted = 0;
	info->wIndex2 = 0;
	info->dwPredicted2 = 0;
}

// Decodes 16-bit mono, or 16-bit stereo held as the left channel's data then the right's;
// other formats are left alone.
void __cdecl VQA_sosCODECDecompressData(void * src, void * dst, unsigned short wBitSize, unsigned short wChannels, unsigned long dwUnCompSize, _VQA_SOS_COMPRESS_INFO * info)
{
	if (wBitSize != 16) return;
	uint32_t bytes = (uint32_t)dwUnCompSize;
	int32_t predicted = (int32_t)info->dwPredicted;
	uint16_t index = (uint16_t)info->wIndex;
	if (wChannels == 2) {
		Decode16(predicted, index, (uint8_t const *)src, (uint8_t *)dst, 4, (bytes >> 1) >> 1);
		info->dwPredicted = predicted;
		info->wIndex = (short)index;
		predicted = (int32_t)info->dwPredicted2;
		index = (uint16_t)info->wIndex2;
		Decode16(predicted, index, (uint8_t const *)src + (bytes >> 3), (uint8_t *)dst + 2, 4, (bytes >> 1) >> 1);
		info->dwPredicted2 = predicted;
		info->wIndex2 = (short)index;
	} else if (wChannels == 1) {
		Decode16(predicted, index, (uint8_t const *)src, (uint8_t *)dst, 2, bytes >> 1);
		info->dwPredicted = predicted;
		info->wIndex = (short)index;
	}
}

void __cdecl General_sosCODECInitStream(_SOS_COMPRESS_INFO * info)
{
	info->wIndex = 0;
	info->wStep = 7;
	info->dwPredicted = 0;
	info->dwSampleIndex = 0;
	info->wIndex2 = 0;
	info->wStep2 = 7;
	info->dwPredicted2 = 0;
	info->dwSampleIndex2 = 0;
}

// Decodes IMA ADPCM to 8 or 16 bits; stereo takes alternate source bytes and fills
// alternate output samples for each channel.
unsigned long __cdecl General_sosCODECDecompressData(_SOS_COMPRESS_INFO * info, unsigned long bytes)
{
	bool sixteen = (unsigned short)info->wBitSize == 16;
	uint32_t count = (uint32_t)bytes;
	if (sixteen) count >>= 1;

	GeneralChannel left;
	Load(left, 0, info->dwPredicted, info->dwDifference, info->wCodeBuf, info->wCode, info->wStep, info->wIndex);
	uint8_t const * src = (uint8_t const *)info->lpSource;
	uint8_t * dst = (uint8_t *)info->lpDest;

	if ((unsigned short)info->wChannels != 2) {
		info->dwSampleIndex2 = 0;
		do {
			General_Sample(left, src, 1, dst, sixteen ? 2 : 1, sixteen);
		} while (--count != 0);
	} else {
		do {
			General_Sample(left, src, 2, dst, sixteen ? 4 : 2, sixteen);
			count -= 2;
		} while (count != 0);

		GeneralChannel right;
		Load(right, 0, info->dwPredicted2, info->dwDifference2, info->wCodeBuf2, info->wCode2, info->wStep2, info->wIndex2);
		src = (uint8_t const *)info->lpSource + 1;
		dst = (uint8_t *)info->lpDest + 1;
		count = (uint32_t)bytes;
		if (sixteen) {
			count >>= 1;
			dst++;
		}
		do {
			General_Sample(right, src, 2, dst, sixteen ? 4 : 2, sixteen);
			count -= 2;
		} while (count != 0);

		info->dwSampleIndex2 = right.SampleIndex;
		info->dwPredicted2 = right.Predicted;
		info->dwDifference2 = right.Difference;
		info->wCodeBuf2 = (short)right.CodeBuf;
		info->wCode2 = (short)right.Code;
		info->wStep2 = (short)right.Step;
		info->wIndex2 = (short)right.Index;
	}

	info->dwSampleIndex = left.SampleIndex;
	info->dwPredicted = left.Predicted;
	info->dwDifference = left.Difference;
	info->wCodeBuf = (short)left.CodeBuf;
	info->wCode = (short)left.Code;
	info->wStep = (short)left.Step;
	info->wIndex = (short)left.Index;
	return (uint32_t)bytes;
}

}
