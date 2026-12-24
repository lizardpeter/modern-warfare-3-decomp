// win32/win_voice.h: the PC voice layer's mixer handling, as far as the reconstruction needs it. No reference build has
// it (the Xbox 360 has no win32/): names and layouts are black-ops-2-decomp's (its server PDB), which the Store build's
// accesses match.
#pragma once

struct WaveInLineInfo
{
	int isValid;
	unsigned int mixerID;
	unsigned int dstWaveInLineID;
	int oldRecLevel;   // -1 if it couldn't be read
	int oldMuteState;  // 0 if it couldn't be read
};
static_assert(sizeof(WaveInLineInfo) == 20, "WaveInLineInfo (Store s_waveInLineInfo 148A8D620: 8 x 20 bytes)");

enum
{
	MAX_WAVEIN_LINES = 8,
};

extern WaveInLineInfo s_waveInLineInfo[MAX_WAVEIN_LINES];

struct dvar_t;
extern const dvar_t *winvoice_mic_mute;  // registered by Voice_Init (14033E7B0); null before

extern const dvar_t *winvoice_save_voice;

void Mixer_InitWaveInLineInfo();
int Voice_IncomingVoiceData(void *session, int talker, unsigned char *data, int packetDataSize);
