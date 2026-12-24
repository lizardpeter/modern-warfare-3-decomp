// enhanced/groupvoice/record.cpp: what the microphone recorded, encoded by Opus and sent at once (P0043; B0044).
#include <string.h>

#include "client_mp/cl_voice.h"
#include "enhanced/voice.h"
#include "groupvoice/dsound.h"
#include "groupvoice/groupvoice.h"
#include "qcommon/dvar.h"
#include "win32/win_voice.h"

extern const dvar_t *sv_voiceQuality;  // the host's, sent to every player
bool Voice_SendVoiceData();            // cl_voice on, a rate of 5000 or more, and the talk key held (or packets waiting)
bool IN_IsTalkKeyHeld();

namespace
{
short s_partial[VOICE_FRAME_SAMPLES];  // the start of the next frame, from the block before
int s_partialSamples;
bool s_talking;
}  // namespace

// Store 14020BC80
// Scales the block by winvoice_mic_scaler and takes its average level, then, with the talk key held, encodes and sends it, a
// frame at a time; what doesn't fill a frame waits for the next block. Returns the bytes encoded.
//
// The original's, except: a scaled sample is clipped, where the original's wrapped round to the opposite sign (a gain up to
// 1.5 is allowed); with winvoice_mic_mute (P0021) it is as if the talk key were up; the packets go out with the block they
// were in, where the original kept them until it had ten or 200 ms had passed; and what was left of a frame when the talk key
// came up isn't put before the next words.
int Record_QueueAudioDataForEncoding(audioSample_t *sample)
{
	short *const samples = static_cast<short *>(const_cast<void *>(sample->data));
	const int count = static_cast<int>(sample->samples);
	voice_current_voicelevel = 0.0f;
	if (sample->bytesPerSample != 2 || count <= 0)
		return 0;
	float level = 0.0f;
	for (int i = 0; i < count; ++i)
	{
		const float scaled = static_cast<float>(samples[i]) * voice_current_scaler;
		samples[i] = static_cast<short>(scaled > 32767.0f ? 32767.0f : scaled < -32768.0f ? -32768.0f : scaled);
		level += static_cast<float>(samples[i] < 0 ? -samples[i] : samples[i]);
	}
	voice_current_voicelevel = level / static_cast<float>(count);

	const bool muted = winvoice_mic_mute && winvoice_mic_mute->current.enabled;
	if (muted || !Voice_SendVoiceData() || !IN_IsTalkKeyHeld())
	{
		s_talking = false;
		return 0;
	}
	if (!s_talking)
	{
		s_talking = true;
		s_partialSamples = 0;
		VoiceCodec_StartTalking();
	}
	if (sv_voiceQuality)
		VoiceCodec_SetQuality(sv_voiceQuality->current.integer);

	int encoded = 0;
	for (int at = 0; at < count;)
	{
		int copied = VOICE_FRAME_SAMPLES - s_partialSamples;
		if (copied > count - at)
			copied = count - at;
		memcpy(s_partial + s_partialSamples, samples + at, copied * sizeof(short));
		at += copied;
		s_partialSamples += copied;
		if (s_partialSamples < VOICE_FRAME_SAMPLES)
			break;
		s_partialSamples = 0;
		unsigned char packet[VOICE_MAX_PACKET];
		const int bytes = VoiceCodec_Encode(s_partial, packet);
		Client_SendVoiceData(bytes, packet);
		encoded += bytes;
	}
	CL_SendQueuedVoice();
	return encoded;
}
