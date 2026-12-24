// enhanced/groupvoice/voice_codec.cpp: voice chat is Opus 1.6.1 in place of Speex (P0043; B0044), as black-ops-2-decomp's
// P0102.
//
// The original records 8192 samples a second for Speex's narrowband mode and decodes every talker with one decoder. A decoder
// carries on from the last frame it saw, so two players talking at once spoiled each other's sound. Here each talker has one,
// and the sound is 48 kHz from the microphone to the speakers.
//
// A packet is a sequence number (a byte, counting the talker's frames) and one 20 ms Opus frame. The number tells the listener
// which frames were lost: the last one is rebuilt from the rough copy of it Opus puts in the next packet, the ones before are
// concealed. Every player runs this build, so nothing here reads Speex.
//
// Encode_Init and Decode_Init leave the exe's Speex pointers (14489A798, 14489A7E8) null, so Voice_Shutdown, which stays the
// exe's, has nothing of Speex's to free. The codec's memory is allocated once and set up again by each Voice_Init.
//
// The exe's Speex decoder also follows each voice's level, for a request (900) that returns it as a percentage: later
// Speex's SPEEX_GET_ACTIVITY. Only Decode_Init calls speex_decoder_ctl, with other requests, so nothing uses it and there is
// nothing here in its place. The talking icon goes by when a packet last came, and the options menu's meter by the recording.
#include "groupvoice/groupvoice.h"

#include <stdlib.h>

#include "../../external/opus-1.6.1/include/opus.h"
#include "enhanced/voice.h"

namespace
{
enum
{
	DEFAULT_QUALITY = 3,
	QUIET_MS = 300,  // after this long the talker may be another player, or have started again: the sequence starts anew
};

struct Talker
{
	OpusDecoder *decoder;
	unsigned char next;  // the sequence number expected
	bool heard;
};

OpusEncoder *s_encoder;
unsigned char s_sequence;
int s_quality;
Talker s_talkers[VOICE_MAX_CLIENTS];
}  // namespace

void VoiceCodec_SetQuality(int quality)
{
	quality = quality < 0 ? 0 : quality > 9 ? 9 : quality;
	if (!s_encoder || quality == s_quality)
		return;
	s_quality = quality;
	opus_encoder_ctl(s_encoder, OPUS_SET_BITRATE(quality <= 3 ? 40000 + quality * 8000 : 64000 + (quality - 3) * 4000));
}

// Store 14020B430
bool Encode_Init(int)
{
	if (!s_encoder)
		s_encoder = static_cast<OpusEncoder *>(malloc(opus_encoder_get_size(1)));
	if (!s_encoder || opus_encoder_init(s_encoder, VOICE_SAMPLE_RATE, 1, OPUS_APPLICATION_VOIP) != OPUS_OK)
	{
		free(s_encoder);
		s_encoder = nullptr;
		return false;
	}
	opus_encoder_ctl(s_encoder, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
	opus_encoder_ctl(s_encoder, OPUS_SET_INBAND_FEC(1));
	opus_encoder_ctl(s_encoder, OPUS_SET_PACKET_LOSS_PERC(5));
	s_quality = -1;
	VoiceCodec_SetQuality(DEFAULT_QUALITY);
	return true;
}

// Store 14020B260
bool Decode_Init(int)
{
	bool ready = true;
	for (Talker &talker : s_talkers)
	{
		if (!talker.decoder)
			talker.decoder = static_cast<OpusDecoder *>(malloc(opus_decoder_get_size(1)));
		if (!talker.decoder || opus_decoder_init(talker.decoder, VOICE_SAMPLE_RATE, 1) != OPUS_OK)
		{
			free(talker.decoder);
			talker.decoder = nullptr;
			ready = false;
		}
		talker.heard = false;
	}
	return ready;
}

void VoiceCodec_StartTalking()
{
	if (s_encoder)
		opus_encoder_ctl(s_encoder, OPUS_RESET_STATE);
}

int VoiceCodec_Encode(const short *samples, unsigned char *packet)
{
	if (!s_encoder)
		return 0;
	const int bytes = opus_encode(s_encoder, samples, VOICE_FRAME_SAMPLES, packet + 1, VOICE_MAX_PACKET - 1);
	if (bytes <= 0)
		return 0;
	packet[0] = s_sequence++;
	return bytes + 1;
}

int VoiceCodec_Decode(int index, const unsigned char *packet, int size, int quietMs, short *out)
{
	if (index < 0 || index >= VOICE_MAX_CLIENTS || size < 2 || size > VOICE_MAX_PACKET)
		return 0;
	Talker &talker = s_talkers[index];
	if (!talker.decoder)
		return 0;
	const unsigned char *const data = packet + 1;
	const int bytes = size - 1;
	// exactly one frame of the length everyone sends: anything else is not from this build
	if (opus_packet_get_nb_samples(data, bytes, VOICE_SAMPLE_RATE) != VOICE_FRAME_SAMPLES)
		return 0;

	int lost = static_cast<unsigned char>(packet[0] - talker.next);
	if (!talker.heard || (lost != 0 && quietMs > QUIET_MS))
	{
		opus_decoder_ctl(talker.decoder, OPUS_RESET_STATE);
		lost = 0;
	}
	else if (lost >= 128)
		return 0;  // late or repeated: its place has been played
	if (lost > VOICE_MAX_CONCEALED)
		lost = VOICE_MAX_CONCEALED;
	talker.heard = true;
	talker.next = static_cast<unsigned char>(packet[0] + 1);

	int samples = 0;
	for (; lost > 0; --lost)
	{
		// the frame just before this one is in this packet (or concealed, if the talker's encoder left it out)
		const int made = lost == 1 ? opus_decode(talker.decoder, data, bytes, out + samples, VOICE_FRAME_SAMPLES, 1)
		                           : opus_decode(talker.decoder, nullptr, 0, out + samples, VOICE_FRAME_SAMPLES, 0);
		if (made > 0)
			samples += made;
	}
	const int made = opus_decode(talker.decoder, data, bytes, out + samples, VOICE_FRAME_SAMPLES, 0);
	return made > 0 ? samples + made : samples;
}
