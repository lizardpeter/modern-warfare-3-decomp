// groupvoice/dsound_record.cpp: the Store build's code, as far as it is reconstructed (the original file's name isn't
// known): the microphone, recorded into a looping DirectSound capture buffer.
#include "groupvoice/dsound.h"

#include <string.h>

// Store 14020BF10  groupvoice (PC)
int DSoundRecord_DestroySample(dsound_sample_t *sample)
{
	if (!data_14489BD40)
		return 0;
	if (sample->buffer)
	{
		sample->buffer->lpVtbl->Release(sample->buffer);
		sample->buffer = nullptr;
	}
	return 1;
}

// Hands a piece of the buffer on.
static inline void DSoundRecord_Send(audioSample_t *info, const void *data, unsigned int bytes, unsigned int frameSize)
{
	if (!data)
		return;
	info->data = data;
	info->bytes = bytes;
	info->samples = bytes / frameSize;
	data_14489BD48(info);
}

// Store 14020BF50  groupvoice (PC)
// Hands on what was recorded since the last frame, in one piece or two (over the buffer's end). A recording device that
// is gone (DSERR_NODRIVER) ends the recording.
void DSoundRecord_Frame()
{
	if (!data_14489BD40 || !data_14489BD41 || !data_14489C350)
		return;
	dsound_sample_t *sample = data_14489C350;
	unsigned int capturePosition;
	unsigned int readPosition;
	long hr = sample->captureBuffer->lpVtbl->GetCurrentPosition(sample->captureBuffer, &capturePosition, &readPosition);
	if (hr < 0 && hr == (long)0x88780078)  // DSERR_NODRIVER
	{
		if (data_14489C348)
			data_14489C348->lpVtbl->Release(data_14489C348);
		data_14489C348 = nullptr;
		data_14489BD40 = false;
		return;
	}
	int size;
	if (readPosition < sample->lastReadPosition)
		size = sample->bufferSize - sample->lastReadPosition + readPosition;
	else
		size = readPosition - sample->lastReadPosition;
	size -= size % 4;
	if (!size)
		return;
	void *data1;
	void *data2;
	unsigned int bytes1;
	unsigned int bytes2;
	if (sample->captureBuffer->lpVtbl->Lock(sample->captureBuffer, sample->lastReadPosition, size, &data1, &bytes1, &data2,
		&bytes2, 0) < 0)
		return;
	unsigned int recorded = bytes1 + bytes2;
	unsigned int frameSize = data_140560174 > 1 ? 4 : 2;
	audioSample_t info;
	info.bytesPerSample = 2;
	info.frequency = data_14056016C;
	info.isStereo = data_140560174 > 1;
	info.channels = data_140560174;
	info.unknown20 = 0;
	DSoundRecord_Send(&info, data1, bytes1, frameSize);
	DSoundRecord_Send(&info, data2, bytes2, frameSize);
	sample->lastReadPosition = (sample->lastReadPosition + recorded) % sample->bufferSize;
	sample->captureBuffer->lpVtbl->Unlock(sample->captureBuffer, data1, bytes1, data2, bytes2);
}

// Store 14020C1F0  groupvoice (PC)
void DSoundRecord_Shutdown()
{
	if (data_14489C348)
		data_14489C348->lpVtbl->Release(data_14489C348);
	data_14489BD40 = false;
	data_14489C348 = nullptr;
}

// Store 14020C220  groupvoice (PC)
// Records into a sample from now on, making its capture buffer the first time. Start's result, or -1.
int DSoundRecord_Start(dsound_sample_t *sample)
{
	if (!data_14489BD40 || !sample)
		return -1;
	WAVEFORMATEX format;
	format.wFormatTag = 1;  // WAVE_FORMAT_PCM
	format.nChannels = (unsigned short)data_140560174;
	format.nSamplesPerSec = data_14056016C;
	format.nAvgBytesPerSec = data_14056016C * data_140560174 * 2;
	format.nBlockAlign = format.nChannels * 2;
	format.wBitsPerSample = 16;
	format.cbSize = 0;
	DSCBUFFERDESC desc;
	desc.dwSize = sizeof(desc);
	desc.dwFlags = 0;
	desc.dwBufferBytes = data_140560168;
	desc.dwReserved = 0;
	desc.lpwfxFormat = &format;
	desc.dwFXCount = 0;
	desc.lpDSCFXDesc = nullptr;
	if (!sample->captureBuffer
		&& data_14489C348->lpVtbl->CreateCaptureBuffer(data_14489C348, &desc, &sample->captureBuffer, nullptr) < 0)
		return -1;
	sample->lastReadPosition = 0;
	sample->bufferSize = desc.dwBufferBytes;
	long hr = sample->captureBuffer->lpVtbl->Start(sample->captureBuffer, 1);  // DSCBSTART_LOOPING
	if (hr < 0)
		return -1;
	data_14489C350 = sample;
	data_14489BD41 = true;
	return hr;
}

// Store 14020C320  groupvoice (PC)
// Ends the recording and releases the capture buffer. Release's result, or -1.
int DSoundRecord_Stop(dsound_sample_t *sample)
{
	if (!data_14489BD40 || !sample->captureBuffer)
		return -1;
	if (sample->captureBuffer->lpVtbl->Stop(sample->captureBuffer) >= 0)
	{
		data_14489C350 = nullptr;
		data_14489BD41 = false;
	}
	int references = (int)sample->captureBuffer->lpVtbl->Release(sample->captureBuffer);
	if (references >= 0)
		sample->captureBuffer = nullptr;
	return references;
}
