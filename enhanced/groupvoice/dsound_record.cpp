// enhanced/groupvoice/dsound_record.cpp: the microphone at 48 kHz (P0043; B0044), and voices heard without one (B0045).
#include "enhanced/voice.h"
#include "groupvoice/dsound.h"

// Store 14020C130
// Finds the recording device, for Voice_Init, before it makes the talkers' samples. The original returned 0 without one, and
// Voice_Init then switched off all of voice chat: a player with no microphone heard nobody. Without one here nothing is
// recorded (data_14489BD40 is what the rest of the recording looks at), and the others are heard.
//
// It also sets the exe's settings for the recording and the playing, which the functions that stay the exe's work to.
int DSoundRecord_Init(HWND)
{
	data_14056016C = VOICE_SAMPLE_RATE;
	data_140560174 = 1;
	data_140560168 = VOICE_BUFFER_BYTES;
	data_140560150 = VOICE_BUFFER_BYTES;
	data_14056015C = VOICE_START_BYTES;
	data_140560154 = VOICE_LOW_BYTES;
	data_140560158 = VOICE_HIGH_BYTES;
	data_140560160 = 0.01f;
	data_140560164 = 0.02f;  // twice the original's: less waits in the first place, and it is sooner back to that

	data_14489C340 = data_14489BD50;
	data_14489BD40 = DirectSoundCaptureCreate(nullptr, &data_14489C348, nullptr) >= 0;
	return 1;
}
