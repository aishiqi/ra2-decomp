// SPDX-License-Identifier: MIT
// The sound device of the SDL build: a callback mixes every playing voice, each a looping or
// one-shot ring of 8- or 16-bit PCM, resampled to the device rate with gain and pan.

#include "ra2_sdl.h"
#include <stdio.h>
#include "media/sdl_media.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct RA2Voice {
	RA2Voice * Next;
	unsigned char * Data;
	int Bytes;
	int Rate;
	int Bits;
	int Channels;
	int BlockAlign;
	int Frames;
	double Position;
	bool Playing;
	bool Looping;
	float GainLeft;
	float GainRight;
	int Attenuation;
	int Pan;
};

namespace {

SDL_AudioDeviceID Device = 0;
int DeviceRate = 44100;
RA2Voice * Voices = NULL;
SDL_mutex * VoiceLock = NULL;
int * MixBuffer = NULL;
int MixFrames = 0;

void Lock(void)
{
	if (VoiceLock == NULL) VoiceLock = SDL_CreateMutex();
	SDL_LockMutex(VoiceLock);
}

void Unlock(void)
{
	SDL_UnlockMutex(VoiceLock);
}

float Decibels_To_Gain(int hundredths)
{
	if (hundredths <= -10000) return 0.0f;
	if (hundredths >= 0) return 1.0f;
	return (float)pow(10.0, hundredths / 2000.0);
}

void Update_Gains(RA2Voice * voice)
{
	float gain = Decibels_To_Gain(voice->Attenuation);
	float left = 1.0f;
	float right = 1.0f;
	if (voice->Pan < 0) right = Decibels_To_Gain(voice->Pan);
	if (voice->Pan > 0) left = Decibels_To_Gain(-voice->Pan);
	voice->GainLeft = gain * left;
	voice->GainRight = gain * right;
}

inline int Sample_At(RA2Voice const * voice, int frame, int channel)
{
	unsigned char const * p = voice->Data + frame * voice->BlockAlign;
	if (voice->Bits == 16) {
		short s;
		memcpy(&s, p + channel * 2, sizeof(s));
		return s;
	}
	return ((int)p[channel] - 128) << 8;
}

void Mix_Voice(RA2Voice * voice, int * mix, int frames)
{
	if (voice->Frames <= 0 || voice->Rate <= 0) return;
	double step = (double)voice->Rate / DeviceRate;
	double pos = voice->Position;
	int right_channel = voice->Channels > 1 ? 1 : 0;

	for (int i = 0; i < frames; i++) {
		if (pos >= voice->Frames) {
			if (!voice->Looping) {
				voice->Playing = false;
				pos = voice->Frames;
				break;
			}
			pos = fmod(pos, (double)voice->Frames);
		}
		int frame = (int)pos;
		mix[i * 2] += (int)(Sample_At(voice, frame, 0) * voice->GainLeft);
		mix[i * 2 + 1] += (int)(Sample_At(voice, frame, right_channel) * voice->GainRight);
		pos += step;
	}
	if (voice->Playing && pos >= voice->Frames) {
		pos = voice->Looping ? fmod(pos, (double)voice->Frames) : voice->Frames;
		if (!voice->Looping) voice->Playing = false;
	}
	voice->Position = pos;
}

void SDLCALL Audio_Callback(void *, Uint8 * stream, int len)
{
	int frames = len / 4;
	if (frames > MixFrames) {
		free(MixBuffer);
		MixBuffer = (int *)malloc(frames * 2 * sizeof(int));
		MixFrames = MixBuffer != NULL ? frames : 0;
	}
	if (MixBuffer == NULL) {
		memset(stream, 0, len);
		return;
	}
	memset(MixBuffer, 0, frames * 2 * sizeof(int));

	Lock();
	for (RA2Voice * voice = Voices; voice != NULL; voice = voice->Next) {
		if (voice->Playing) Mix_Voice(voice, MixBuffer, frames);
	}
	Unlock();

	short * out = (short *)stream;
	for (int i = 0; i < frames * 2; i++) {
		int s = MixBuffer[i];
		if (s > 32767) s = 32767;
		if (s < -32768) s = -32768;
		out[i] = (short)s;
	}
}

}

bool RA2_Audio_Open(int rate, int, int)
{
	if (Device != 0) return true;
	if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
		fprintf(stderr, "[audio] no audio: %s\n", SDL_GetError());
		return false;
	}

	SDL_AudioSpec want, have;
	SDL_zero(want);
	want.freq = rate > 0 ? rate : 44100;
	if (want.freq < 22050) want.freq = 22050;
	want.format = AUDIO_S16SYS;
	want.channels = 2;
	want.samples = 1024;
	want.callback = Audio_Callback;
	Device = SDL_OpenAudioDevice(NULL, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
	if (Device == 0) {
		fprintf(stderr, "[audio] the audio device did not open: %s\n", SDL_GetError());
		return false;
	}
	DeviceRate = have.freq;
	fprintf(stderr, "[audio] %s at %d Hz\n", SDL_GetCurrentAudioDriver(), have.freq);
	SDL_PauseAudioDevice(Device, 0);
	return true;
}

void RA2_Audio_Close(void)
{
	if (Device != 0) {
		SDL_CloseAudioDevice(Device);
		Device = 0;
	}
}

bool RA2_Audio_Is_Open(void)
{
	return Device != 0;
}

void RA2_Audio_Pause(bool pause)
{
	if (Device != 0) SDL_PauseAudioDevice(Device, pause ? 1 : 0);
}

RA2Voice * RA2_Voice_Create(int rate, int bits, int channels, int bytes)
{
	if (bytes <= 0 || (bits != 8 && bits != 16) || channels < 1 || channels > 2) return NULL;
	RA2Voice * voice = (RA2Voice *)calloc(1, sizeof(RA2Voice));
	if (voice == NULL) return NULL;
	voice->Data = (unsigned char *)malloc(bytes);
	if (voice->Data == NULL) {
		free(voice);
		return NULL;
	}
	memset(voice->Data, bits == 8 ? 0x80 : 0, bytes);
	voice->Bytes = bytes;
	voice->Rate = rate;
	voice->Bits = bits;
	voice->Channels = channels;
	voice->BlockAlign = bits / 8 * channels;
	voice->Frames = bytes / voice->BlockAlign;
	Update_Gains(voice);

	Lock();
	voice->Next = Voices;
	Voices = voice;
	Unlock();
	return voice;
}

void RA2_Voice_Destroy(RA2Voice * voice)
{
	if (voice == NULL) return;
	Lock();
	for (RA2Voice ** link = &Voices; *link != NULL; link = &(*link)->Next) {
		if (*link == voice) {
			*link = voice->Next;
			break;
		}
	}
	Unlock();
	free(voice->Data);
	free(voice);
}

unsigned char * RA2_Voice_Buffer(RA2Voice * voice)
{
	return voice != NULL ? voice->Data : NULL;
}

int RA2_Voice_Size(RA2Voice * voice)
{
	return voice != NULL ? voice->Bytes : 0;
}

unsigned RA2_Voice_Get_Position(RA2Voice * voice)
{
	if (voice == NULL) return 0;
	Lock();
	int frame = (int)voice->Position;
	Unlock();
	if (frame >= voice->Frames) frame = voice->Looping ? 0 : voice->Frames;
	unsigned position = (unsigned)(frame * voice->BlockAlign);
	if (position >= (unsigned)voice->Bytes) position = 0;
	return position;
}

void RA2_Voice_Set_Position(RA2Voice * voice, unsigned position)
{
	if (voice == NULL) return;
	Lock();
	voice->Position = (double)(position / voice->BlockAlign);
	if (voice->Position >= voice->Frames) voice->Position = 0;
	Unlock();
}

void RA2_Voice_Play(RA2Voice * voice, bool loop)
{
	if (voice == NULL) return;
	Lock();
	voice->Looping = loop;
	if (voice->Position >= voice->Frames) voice->Position = 0;
	voice->Playing = true;
	Unlock();
}

void RA2_Voice_Stop(RA2Voice * voice)
{
	if (voice == NULL) return;
	Lock();
	voice->Playing = false;
	Unlock();
}

bool RA2_Voice_Is_Playing(RA2Voice * voice)
{
	return voice != NULL && voice->Playing;
}

bool RA2_Voice_Is_Looping(RA2Voice * voice)
{
	return voice != NULL && voice->Playing && voice->Looping;
}

void RA2_Voice_Set_Volume(RA2Voice * voice, int attenuation)
{
	if (voice == NULL) return;
	Lock();
	voice->Attenuation = attenuation;
	Update_Gains(voice);
	Unlock();
}

void RA2_Voice_Set_Pan(RA2Voice * voice, int pan)
{
	if (voice == NULL) return;
	Lock();
	voice->Pan = pan;
	Update_Gains(voice);
	Unlock();
}

void RA2_Voice_Set_Frequency(RA2Voice * voice, int rate)
{
	if (voice == NULL || rate <= 0) return;
	Lock();
	voice->Rate = rate;
	Unlock();
}

int RA2_Voice_Get_Frequency(RA2Voice * voice)
{
	return voice != NULL ? voice->Rate : 0;
}
