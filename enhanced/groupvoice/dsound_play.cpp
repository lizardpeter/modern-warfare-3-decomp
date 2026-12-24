// enhanced/groupvoice/dsound_play.cpp: the talkers' sound at 48 kHz, starting sooner (P0043; B0044, B0045).
//
// The rest of the playing (DSound_PlayFrame, DSound_StopSample: src/groupvoice/dsound_play.cpp) stays the exe's: the rate and
// the amounts it works to are settings, which DSoundRecord_Init (dsound_record.cpp) sets.
#include <string.h>

#include "enhanced/voice.h"
#include "groupvoice/dsound.h"

// Store 14020B700
// A talker's buffer. The original takes a sample only when a recording device was found (B0045), and when DirectSound can't
// make the buffer it calls through a null pointer (B0039).
dsound_sample_t *DSound_NewSample()
{
	if (!data_14489A828 || data_14489C340 >= data_14489BD50 + 19)
		return nullptr;
	dsound_sample_t *sample = data_14489C340++;
	memset(sample, 0, sizeof(*sample));  // as 14020C180 sets it
	sample->stopPosition = -1;
	sample->frequency = VOICE_SAMPLE_RATE;
	sample->unknown38 = 255;
	sample->unknown3C = 128;
	sample->channels = 1;
	sample->speed = 2;
	sample->bufferSize = VOICE_BUFFER_BYTES;

	WAVEFORMATEX format;
	format.wFormatTag = 1;  // WAVE_FORMAT_PCM
	format.nChannels = 1;
	format.nSamplesPerSec = VOICE_SAMPLE_RATE;
	format.nAvgBytesPerSec = VOICE_SAMPLE_RATE * 2;
	format.nBlockAlign = 2;
	format.wBitsPerSample = 16;
	format.cbSize = 0;
	DSBUFFERDESC desc;
	memset(&desc, 0, sizeof(desc));
	desc.dwSize = sizeof(desc);
	desc.dwFlags = 0x80E8;  // GLOBALFOCUS | CTRLVOLUME | CTRLFREQUENCY | CTRLPAN | LOCSOFTWARE
	desc.dwBufferBytes = VOICE_BUFFER_BYTES;
	desc.lpwfxFormat = &format;
	if (data_14489A820->lpVtbl->CreateSoundBuffer(data_14489A820, &desc, &sample->buffer, nullptr) < 0)
	{
		sample->buffer = nullptr;
		return nullptr;
	}
	return sample;
}

// Copies into the looping buffer at `offset`; null data is silence. The bytes written, or -1.
static int WriteBuffer(IDirectSoundBuffer8 *buffer, unsigned int offset, const char *data, unsigned int size)
{
	void *part[2] = {};
	unsigned int bytes[2] = {};
	if (buffer->lpVtbl->Lock(buffer, offset, size, &part[0], &bytes[0], &part[1], &bytes[1], 0) < 0)
		return -1;
	int done = 0;
	for (int i = 0; i < 2; ++i)
	{
		if (!part[i])
			continue;
		if (data)
			memcpy(part[i], data + done, bytes[i]);
		else
			memset(part[i], 0, bytes[i]);
		done += bytes[i];
	}
	if (buffer->lpVtbl->Unlock(buffer, part[0], bytes[0], part[1], bytes[1]) < 0)
		return -1;
	return done;
}

// Store 14020BAB0
// Queues samples to play. How many bytes, or -1.
//
// The buffer loops, and the game looks at it once a frame: a talker whose sound ran out was heard repeating what the original's
// buffer held from seconds before, until that look. Here silence always follows the newest sound. Sound that would wait longer
// than VOICE_MOST_BYTES is dropped, so after a hitch a talker is soon back to the usual delay; what waits is first brought up to
// date (DSound_PlayFrame), as in a hitch the buffer played on while nothing looked.
int DSound_AddSamples(dsound_sample_t *sample, const void *data, int size)
{
	if (!data_14489A828)
		return -1;
	if (size <= 0)
		return 0;
	if (sample->queuedBytes + size > VOICE_MOST_BYTES)
	{
		DSound_PlayFrame(sample);
		if (sample->queuedBytes + size > VOICE_MOST_BYTES)
			return 0;
	}
	const int copied = WriteBuffer(sample->buffer, sample->writePosition, static_cast<const char *>(data), size);
	if (copied < 0)
		return -1;
	const unsigned int bufferSize = sample->bufferSize;
	if (sample->filledSize < bufferSize)
	{
		const unsigned int filled = sample->filledSize + copied;
		sample->filledSize = filled > bufferSize ? bufferSize : filled;
	}
	sample->queuedBytes += copied;
	if (sample->isPlaying)
		sample->lastWritePosition = sample->writePosition;
	sample->writePosition = (sample->writePosition + copied) % bufferSize;
	WriteBuffer(sample->buffer, sample->writePosition, nullptr, VOICE_SILENCE_BYTES);
	return copied;
}
