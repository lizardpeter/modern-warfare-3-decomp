// client_mp/cl_voice.h, as far as the reconstruction needs it: the local voice packets waiting to be sent.
#pragma once

// The PC layout (the Store build's accesses): the Xbox 360 reference's packets are 10 bytes of XHV data, the PC's
// up to 256 bytes from the voice encoder.
struct ClientVoicePacket_t
{
	unsigned char data[256];
	int dataSize;
};
static_assert(sizeof(ClientVoicePacket_t) == 0x104, "ClientVoicePacket_t (Store)");

struct voiceCommunication_t
{
	ClientVoicePacket_t voicePackets[10];
	int voicePacketCount;
	int voicePacketLastTransmit;
	int packetsPerSec;
	int packetsPerSecStart;
};
static_assert(__builtin_offsetof(voiceCommunication_t, voicePacketCount) == 0xA28, "voicePacketCount (1411D1E28)");

extern voiceCommunication_t cl_voiceCommunication[1];

int Client_SendVoiceData(int dataLen, const unsigned char *data);
