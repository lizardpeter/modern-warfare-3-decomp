// groupvoice/dsound_play.cpp: the Store build's code, as far as it is reconstructed (the original file's name isn't
// known): other players' voices, each in a looping DirectSound buffer.
#include "groupvoice/dsound.h"

#include <string.h>

// Store 14020B6A0  groupvoice (PC)
int DSound_Init(int unused, HWND hwnd)
{
	(void)unused;
	if (data_14489A828)
		return 1;
	if (DirectSoundCreate8(nullptr, &data_14489A820, nullptr) < 0)
		return 0;
	if (data_14489A820->lpVtbl->SetCooperativeLevel(data_14489A820, hwnd, 2) < 0)  // DSSCL_PRIORITY
		return 0;
	data_14489A828 = true;
	return 1;
}

// Store 14020B700  groupvoice (PC)
// A talker's buffer. When DirectSound can't make it, the original releases it all the same (bugs.tsv B0039).
dsound_sample_t *DSound_NewSample()
{
	if (!data_14489A828)
		return nullptr;
	dsound_sample_t *sample = sub_14020C180();
	if (!sample)
		return nullptr;
	sample->bufferSize = data_140560150;
	WAVEFORMATEX format;
	format.wFormatTag = 1;  // WAVE_FORMAT_PCM
	format.nChannels = (unsigned short)sample->channels;
	format.nSamplesPerSec = sample->frequency;
	format.nBlockAlign = format.nChannels * 2;
	format.nAvgBytesPerSec = format.nBlockAlign * format.nSamplesPerSec;
	format.wBitsPerSample = 16;
	format.cbSize = 0;
	DSBUFFERDESC desc;
	memset(&desc, 0, sizeof(desc));
	desc.dwSize = sizeof(desc);
	desc.dwFlags = 0x80E8;  // GLOBALFOCUS | CTRLVOLUME | CTRLFREQUENCY | CTRLPAN | LOCSOFTWARE
	desc.dwBufferBytes = sample->bufferSize;
	desc.lpwfxFormat = &format;
	if (data_14489A820->lpVtbl->CreateSoundBuffer(data_14489A820, &desc, &sample->buffer, nullptr) < 0)
	{
		sample->buffer->lpVtbl->Release(sample->buffer);
		sample->buffer = nullptr;
		return nullptr;
	}
	return sample;
}

// Store 14020BA50  groupvoice (PC)
bool DSound_StopSample(dsound_sample_t *sample)
{
	if (!data_14489A828 || !sample->isPlaying)
		return false;
	if (sample->buffer)
		sample->buffer->lpVtbl->Stop(sample->buffer);
	sample->stopPosition = -1;
	sample->unknown48 = -1;
	sample->isPlaying = false;
	sample->buffer->lpVtbl->SetCurrentPosition(sample->buffer, 0);
	return true;
}

// Store 14020B800  groupvoice (PC)
// A talker's frame: starts to play once enough is queued, plays a little faster or slower to keep about that much, and
// stops at the stop position or when everything queued has been played.
void DSound_PlayFrame(dsound_sample_t *sample)
{
	int queued = sample->queuedBytes;
	if (!sample->isPlaying)
	{
		if (queued < data_14056015C)
			return;
		if (sample->buffer->lpVtbl->Play(sample->buffer, 0, 0, 1) < 0)  // DSBPLAY_LOOPING
			return;
		sample->buffer->lpVtbl->SetCurrentPosition(sample->buffer, sample->lastPlayPosition);
		sample->isPlaying = true;
		sample->speed = 2;
	}
	unsigned int playPosition;
	unsigned int writePosition;
	sample->buffer->lpVtbl->GetCurrentPosition(sample->buffer, &playPosition, &writePosition);
	bool ended = false;
	int stop = sample->stopPosition;
	if (stop >= 0)
	{
		int last = (int)sample->lastPlayPosition;
		bool passed;
		if (sample->lastPlayPosition <= playPosition)
			passed = last < stop && (int)playPosition >= stop;
		else  // the play position went round the buffer's end
			passed = stop >= last || stop <= (int)playPosition;
		if (passed)
		{
			DSound_StopSample(sample);
			return;
		}
	}
	else if (sample->queuedBytes <= 0)
	{
		ended = true;
	}
	if (!ended)
	{
		if (queued < data_140560154)
			sample->speed = 1;
		else if (queued > data_140560158)
			sample->speed = 0;
		else if ((sample->speed == 0 && queued <= data_14056015C) || (sample->speed == 1 && queued >= data_14056015C))
			sample->speed = 2;
		unsigned int frequency;
		if (sample->speed == 0)
			frequency = (unsigned int)(long long)((float)sample->frequency * data_140560164 + (float)sample->frequency);
		else if (sample->speed == 1)
			frequency = (unsigned int)(long long)((float)sample->frequency - (float)sample->frequency * data_140560160);
		else
			frequency = sample->frequency;
		sample->buffer->lpVtbl->SetFrequency(sample->buffer, frequency);
		int played = playPosition - sample->lastPlayPosition;
		if (played < 0)
			played = sample->filledSize - sample->lastPlayPosition + playPosition;
		sample->queuedBytes -= played;
		if (sample->queuedBytes > 0)
		{
			sample->lastPlayPosition = playPosition;
			return;
		}
	}
	sample->buffer->lpVtbl->Stop(sample->buffer);
	sample->lastPlayPosition = 0;
	sample->writePosition = 0;
	sample->lastWritePosition = 0;
	sample->filledSize = 0;
	sample->buffer->lpVtbl->SetCurrentPosition(sample->buffer, 0);
	sample->lastWritePosition = sample->writePosition;
	sample->isPlaying = false;
	sample->queuedBytes = 0;
}

// Store 14020BA20  groupvoice (PC)
void DSound_Shutdown()
{
	if (!data_14489A828)
		return;
	data_14489A820->lpVtbl->Release(data_14489A820);
	data_14489A828 = false;
}

// Store 14020BAB0  groupvoice (PC)
// Queues samples to play, as many as there is room for; how many bytes that was, or -1.
int DSound_AddSamples(dsound_sample_t *sample, const void *data, int size)
{
	if (!data_14489A828)
		return -1;
	if (!size)
		return 0;
	int room = sample->bufferSize - sample->queuedBytes;
	if (size >= room)
		size = room;
	if (!size)
		return 0;
	void *data1;
	void *data2;
	unsigned int bytes1;
	unsigned int bytes2;
	if (sample->buffer->lpVtbl->Lock(sample->buffer, sample->writePosition, size, &data1, &bytes1, &data2, &bytes2, 0) < 0)
		return -1;
	int copied = 0;
	if (data1)
	{
		memcpy(data1, data, bytes1);
		copied = bytes1;
	}
	if (data2)
	{
		memcpy(data2, (const char *)data + copied, bytes2);
		copied += bytes2;
	}
	if (sample->buffer->lpVtbl->Unlock(sample->buffer, data1, bytes1, data2, bytes2) < 0)
		return -1;
	unsigned int bufferSize = sample->bufferSize;
	if (sample->filledSize < bufferSize)
	{
		unsigned int filled = sample->filledSize + copied;
		sample->filledSize = filled > bufferSize ? bufferSize : filled;
	}
	sample->queuedBytes += copied;
	if (sample->isPlaying)
		sample->lastWritePosition = sample->writePosition;
	sample->writePosition = (sample->writePosition + copied) % bufferSize;
	return bytes1 + bytes2;
}
