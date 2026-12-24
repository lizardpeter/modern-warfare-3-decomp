// groupvoice/dsound.h: the PC voice chat's sound, played and recorded through DirectSound (no reference build has it:
// the original file and function names aren't known; the names here say what each does).
#pragma once

#include <windows.h>

struct IDirectSound8;
struct IDirectSoundBuffer8;
struct IDirectSoundCapture8;
struct IDirectSoundCaptureBuffer8;

struct WAVEFORMATEX
{
	unsigned short wFormatTag;
	unsigned short nChannels;
	unsigned int nSamplesPerSec;
	unsigned int nAvgBytesPerSec;
	unsigned short nBlockAlign;
	unsigned short wBitsPerSample;
	unsigned short cbSize;
};

struct DSBUFFERDESC
{
	unsigned int dwSize;
	unsigned int dwFlags;
	unsigned int dwBufferBytes;
	unsigned int dwReserved;
	WAVEFORMATEX *lpwfxFormat;
	GUID guid3DAlgorithm;
};
static_assert(sizeof(DSBUFFERDESC) == 0x28, "DSBUFFERDESC (x64)");

struct DSCBUFFERDESC
{
	unsigned int dwSize;
	unsigned int dwFlags;
	unsigned int dwBufferBytes;
	unsigned int dwReserved;
	WAVEFORMATEX *lpwfxFormat;
	unsigned int dwFXCount;
	void *lpDSCFXDesc;
};
static_assert(sizeof(DSCBUFFERDESC) == 0x28, "DSCBUFFERDESC (x64)");

// dsound.h's interfaces, by the slots called here.
struct IDirectSound8Vtbl
{
	void *methods0[2];
	unsigned long(__stdcall *Release)(IDirectSound8 *ds);
	long(__stdcall *CreateSoundBuffer)(IDirectSound8 *ds, const DSBUFFERDESC *desc, IDirectSoundBuffer8 **buffer, void *outer);  // 3
	void *methods4[2];
	long(__stdcall *SetCooperativeLevel)(IDirectSound8 *ds, HWND hwnd, unsigned int level);  // 6
};
struct IDirectSound8
{
	const IDirectSound8Vtbl *lpVtbl;
};
struct IDirectSoundBuffer8Vtbl
{
	void *methods0[2];
	unsigned long(__stdcall *Release)(IDirectSoundBuffer8 *buffer);
	void *GetCaps;  // 3
	long(__stdcall *GetCurrentPosition)(IDirectSoundBuffer8 *buffer, unsigned int *playCursor, unsigned int *writeCursor);  // 4
	void *methods5[6];
	long(__stdcall *Lock)(IDirectSoundBuffer8 *buffer, unsigned int offset, unsigned int bytes, void **data1, unsigned int *bytes1, void **data2, unsigned int *bytes2, unsigned int flags);  // 11
	long(__stdcall *Play)(IDirectSoundBuffer8 *buffer, unsigned int reserved, unsigned int priority, unsigned int flags);  // 12
	long(__stdcall *SetCurrentPosition)(IDirectSoundBuffer8 *buffer, unsigned int position);  // 13
	void *methods14[3];
	long(__stdcall *SetFrequency)(IDirectSoundBuffer8 *buffer, unsigned int frequency);  // 17
	long(__stdcall *Stop)(IDirectSoundBuffer8 *buffer);  // 18
	long(__stdcall *Unlock)(IDirectSoundBuffer8 *buffer, void *data1, unsigned int bytes1, void *data2, unsigned int bytes2);  // 19
};
struct IDirectSoundBuffer8
{
	const IDirectSoundBuffer8Vtbl *lpVtbl;
};
static_assert(__builtin_offsetof(IDirectSoundBuffer8Vtbl, Unlock) == 0x98, "IDirectSoundBuffer8::Unlock");
struct IDirectSoundCapture8Vtbl
{
	void *methods0[2];
	unsigned long(__stdcall *Release)(IDirectSoundCapture8 *capture);
	long(__stdcall *CreateCaptureBuffer)(IDirectSoundCapture8 *capture, const DSCBUFFERDESC *desc, IDirectSoundCaptureBuffer8 **buffer, void *outer);  // 3
};
struct IDirectSoundCapture8
{
	const IDirectSoundCapture8Vtbl *lpVtbl;
};
struct IDirectSoundCaptureBuffer8Vtbl
{
	void *methods0[2];
	unsigned long(__stdcall *Release)(IDirectSoundCaptureBuffer8 *buffer);
	void *GetCaps;  // 3
	long(__stdcall *GetCurrentPosition)(IDirectSoundCaptureBuffer8 *buffer, unsigned int *capturePosition, unsigned int *readPosition);  // 4
	void *methods5[3];
	long(__stdcall *Lock)(IDirectSoundCaptureBuffer8 *buffer, unsigned int offset, unsigned int bytes, void **data1, unsigned int *bytes1, void **data2, unsigned int *bytes2, unsigned int flags);  // 8
	long(__stdcall *Start)(IDirectSoundCaptureBuffer8 *buffer, unsigned int flags);  // 9
	long(__stdcall *Stop)(IDirectSoundCaptureBuffer8 *buffer);  // 10
	long(__stdcall *Unlock)(IDirectSoundCaptureBuffer8 *buffer, void *data1, unsigned int bytes1, void *data2, unsigned int bytes2);  // 11
};
struct IDirectSoundCaptureBuffer8
{
	const IDirectSoundCaptureBuffer8Vtbl *lpVtbl;
};
static_assert(__builtin_offsetof(IDirectSoundCaptureBuffer8Vtbl, Unlock) == 0x58, "IDirectSoundCaptureBuffer8::Unlock");

// A looping buffer of 16-bit samples: a talker's voice being played, or the microphone's being recorded.
struct dsound_sample_t
{
	IDirectSoundCaptureBuffer8 *captureBuffer;
	IDirectSoundBuffer8 *buffer;
	unsigned int bufferSize;
	unsigned int lastReadPosition;   // recording: up to where the samples were taken
	unsigned int writePosition;      // playing: where the next samples go
	unsigned int lastWritePosition;
	unsigned int filledSize;         // how much of the buffer has ever been written
	int stopPosition;                // play stops here; -1: when the samples run out
	unsigned int lastPlayPosition;
	int queuedBytes;                 // written and not yet played
	char unknown30[4];
	int frequency;
	int unknown38;
	int unknown3C;
	int channels;
	bool isPlaying;
	int unknown48;
	unsigned char speed;             // 0 faster (much is queued), 1 slower (little is), 2 as recorded
};
static_assert(__builtin_offsetof(dsound_sample_t, stopPosition) == 0x24, "dsound_sample_t::stopPosition (Store)");
static_assert(__builtin_offsetof(dsound_sample_t, frequency) == 0x34, "dsound_sample_t::frequency (Store)");
static_assert(__builtin_offsetof(dsound_sample_t, isPlaying) == 0x44, "dsound_sample_t::isPlaying (Store)");
static_assert(sizeof(dsound_sample_t) == 0x50, "dsound_sample_t (Store)");

// What the recorder hands on (Record_QueueAudioDataForEncoding's argument).
struct audioSample_t
{
	const void *data;
	unsigned int bytes;
	unsigned int samples;
	int bytesPerSample;
	int frequency;
	bool isStereo;
	int channels;
	int unknown20;
};
static_assert(sizeof(audioSample_t) == 0x28, "audioSample_t (Store)");

extern IDirectSound8 *data_14489A820;
extern dsound_sample_t data_14489BD50[19];  // every sample there is: one for each of the 18 talkers, and the recording's
extern dsound_sample_t *data_14489C340;    // the next free one
extern bool data_14489A828;                // playing is set up
extern IDirectSoundCapture8 *data_14489C348;
extern bool data_14489BD40;                // recording is set up
extern bool data_14489BD41;                // and going on, into data_14489C350
extern dsound_sample_t *data_14489C350;
extern void (*data_14489BD48)(audioSample_t *sample);  // gets what was recorded (Record_QueueAudioDataForEncoding)
extern unsigned int data_140560150;        // a playing buffer's size, 51200 bytes
extern int data_140560154;                 // fewer bytes queued than this: slower (320)
extern int data_140560158;                 // more than this: faster (10000)
extern int data_14056015C;                 // how many to start with, and to settle at (6000)
extern float data_140560160;               // how much slower (0.01)
extern float data_140560164;               // how much faster (0.01)
extern unsigned int data_140560168;        // the recording buffer's size
extern int data_14056016C;                 // samples a second (8192)
extern int data_140560174;                 // channels (1)
extern "C" long __stdcall DirectSoundCreate8(const GUID *device, IDirectSound8 **ds, void *outer);
extern "C" long __stdcall DirectSoundCaptureCreate(const GUID *device, IDirectSoundCapture8 **capture, void *outer);

dsound_sample_t *sub_14020C180();          // the next free sample, cleared to the defaults
int DSound_Init(int unused, HWND hwnd);
dsound_sample_t *DSound_NewSample();
void DSound_PlayFrame(dsound_sample_t *sample);
void DSound_Shutdown();
bool DSound_StopSample(dsound_sample_t *sample);
int DSound_AddSamples(dsound_sample_t *sample, const void *data, int size);
int DSoundRecord_Init(HWND hwnd);
int DSoundRecord_DestroySample(dsound_sample_t *sample);
void DSoundRecord_Frame();
void DSoundRecord_Shutdown();
int DSoundRecord_Start(dsound_sample_t *sample);
int DSoundRecord_Stop(dsound_sample_t *sample);
