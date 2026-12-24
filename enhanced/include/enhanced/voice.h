// The enhanced build's voice chat (P0043): Opus at 48 kHz, a decoder for each talker.
#pragma once

enum
{
	VOICE_SAMPLE_RATE = 48000,  // recording, codec and playing
	VOICE_FRAME_MS = 20,
	VOICE_FRAME_SAMPLES = VOICE_SAMPLE_RATE / 1000 * VOICE_FRAME_MS,
	VOICE_MAX_CLIENTS = 18,
	VOICE_MAX_PACKET = 254,   // CL_VoicePacket (1400D68D0) takes 1 to 254: the size is sent as a byte
	VOICE_MAX_CONCEALED = 60 / VOICE_FRAME_MS,  // lost frames made up for before a packet, at most

	// CL_WriteVoicePacket (1400D6FF0) puts "v", the talker, the relay list and the packet count (8 bytes) before the packets,
	// each of which takes a byte more than its size.
	VOICE_MESSAGE_HEADER = 8,
	VOICE_MESSAGE_BYTES = 1200,  // with the header: fits a datagram on any link
	VOICE_MESSAGE_PACKETS = 10,  // cl_voiceCommunication's

	// Messages a second to each listener: one for each frame. The original sent one every 200 ms (maxVoicePacketsPerSec).
	VOICE_MESSAGES_PER_SECOND = 1000 / VOICE_FRAME_MS,
	VOICE_ORIGINAL_MESSAGES_PER_SECOND = 5,

	VOICE_BYTES_PER_MS = VOICE_SAMPLE_RATE / 1000 * 2,
	VOICE_BUFFER_BYTES = 1000 * VOICE_BYTES_PER_MS,  // the recording's, and each talker's
	// How much of a talker's sound waits to be played. The original's, at its 8192 samples a second: 366, 20 and 610 ms.
	VOICE_START_BYTES = 80 * VOICE_BYTES_PER_MS,   // playing starts, and what is aimed for
	VOICE_LOW_BYTES = 40 * VOICE_BYTES_PER_MS,     // played slower below this
	VOICE_HIGH_BYTES = 160 * VOICE_BYTES_PER_MS,   // and faster above this
	VOICE_MOST_BYTES = 240 * VOICE_BYTES_PER_MS,   // sound that would wait longer is dropped (after a hitch, say)
	VOICE_SILENCE_BYTES = 100 * VOICE_BYTES_PER_MS,  // kept after the newest sound: more than a game frame
};

// Before the first words after a pause: what was said before is forgotten.
void VoiceCodec_StartTalking();

// sv_voiceQuality, 0 to 9: 40 to 88 kbit/s, 64 at the default, 3
void VoiceCodec_SetQuality(int quality);

// One frame of VOICE_FRAME_SAMPLES into a packet of at most VOICE_MAX_PACKET bytes. Returns its size, 0 on failure.
int VoiceCodec_Encode(const short *samples, unsigned char *packet);

// One packet from a talker, with any frames lost just before it made up for. quietMs is the time since the talker's last
// packet. out holds VOICE_FRAME_SAMPLES * (VOICE_MAX_CONCEALED + 1) samples. Returns the samples written, 0 for a packet
// that is late, repeated or damaged.
int VoiceCodec_Decode(int talker, const unsigned char *packet, int size, int quietMs, short *out);

// Sends the packets Client_SendVoiceData queued.
void CL_SendQueuedVoice();
