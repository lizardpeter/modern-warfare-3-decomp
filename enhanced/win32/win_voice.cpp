// enhanced/win32/win_voice.cpp: voice chat leaves the Windows recording devices alone (P0021, B0006, B0007), as
// black-ops-2-decomp's P0001 does in its Store build.
//
// The original sets every recording device's level to winvoice_mic_reclevel (100% by default) and its mute state to
// winvoice_mic_mute when voice starts, sets the level again whenever the dvar changes, and restores both only on a
// clean Voice_Shutdown: after a crash or a forced exit the microphone stays at 100% for every other program. Every
// one of those loops (Voice_Init 14033E7B0, the voice frame 14033E9E0, Voice_Shutdown 14033EA50) walks only the lines
// this function saves, so here it saves none and no device is ever changed, whatever the dvars say. That also ends
// the write past the table with more than eight devices (B0007).
//
// winvoice_mic_mute mutes the game's own capture instead (Client_SendVoiceData, enhanced/client_mp/cl_voice.cpp).
// winvoice_mic_reclevel no longer does anything: the game's capture gain is winvoice_mic_scaler (0.5 to 1.5).
#include <string.h>

#include "win32/win_voice.h"

// Store 14033DDB0
void Mixer_InitWaveInLineInfo()
{
	memset(s_waveInLineInfo, 0, sizeof(s_waveInLineInfo));
}

// -- Other players' voices (P0043; B0044) ------------------------------------------------------------------------------

#include <stdio.h>

#include "enhanced/voice.h"
#include "groupvoice/dsound.h"
#include "qcommon/dvar.h"

unsigned int Sys_Milliseconds();
extern dsound_sample_t *s_clientSamples[VOICE_MAX_CLIENTS];
extern int s_clientTalkTime[VOICE_MAX_CLIENTS];  // when each was last heard: they show as talking for 300 ms

// Store 14033E660
// One packet of a talker's, for CL_VoicePacket (and CL_WriteVoicePacket, with winvoice_loopback): one Opus frame, decoded by the
// talker's own decoder, with any lost before it made up for. The original cut a packet into Speex frames and decoded every
// talker's with one decoder. Here a packet that can't be played doesn't show the player as talking.
int Voice_IncomingVoiceData(void *, int talker, unsigned char *data, int packetDataSize)
{
	if (talker < 0 || talker >= VOICE_MAX_CLIENTS || !s_clientSamples[talker])
		return 0;
	short decoded[VOICE_FRAME_SAMPLES * (VOICE_MAX_CONCEALED + 1)];
	const int now = Sys_Milliseconds();
	const int samples = VoiceCodec_Decode(talker, data, packetDataSize, now - s_clientTalkTime[talker], decoded);
	if (samples <= 0)
		return packetDataSize;
	s_clientTalkTime[talker] = now;
	DSound_AddSamples(s_clientSamples[talker], decoded, samples * sizeof(short));
	if (winvoice_save_voice->current.enabled)
	{
		FILE *file = fopen("voice.wav", "ab");
		if (file)
		{
			fwrite(decoded, samples * sizeof(short), 1, file);
			fclose(file);
		}
	}
	return packetDataSize;
}
