// enhanced/client_mp/cl_voice.cpp: the local player's voice packets on their way out, and other players' checked (P0021, P0043).
#include <string.h>

#include "client_mp/cl_voice.h"
#include "enhanced/voice.h"
#include "qcommon/dvar.h"
#include "qcommon/msg.h"
#include "win32/win_net.h"
#include "win32/win_voice.h"

extern unsigned int Sys_Milliseconds();
void CL_WriteVoicePacket(int localClientNum);

void CL_SendQueuedVoice()
{
	voiceCommunication_t *vc = &cl_voiceCommunication[0];
	if (vc->voicePacketCount <= 0)
		return;
	CL_WriteVoicePacket(0);
	vc->voicePacketCount = 0;
	vc->voicePacketLastTransmit = Sys_Milliseconds();
}

// Store 1400D7350
// Queues one encoded frame. Record_QueueAudioDataForEncoding, the only caller, sends the queue when it is done with a block.
//
// P0021 (B0006): winvoice_mic_mute mutes the game's own microphone. The original mutes the Windows recording device instead
// (Voice_Init, 14033E7B0), which the enhanced build no longer touches (enhanced/win32/win_voice.cpp). While it is set nothing
// is queued, so nothing reaches the other players even with +talk held.
//
// P0043 (B0044): the original sent the queue only when it held ten packets or the last send was 200 ms ago. CL_WriteVoicePacket
// cuts off what doesn't fit its message, so a queue the next packet doesn't fit behind goes out first.
int Client_SendVoiceData(int dataLen, const unsigned char *data)
{
	if (winvoice_mic_mute && winvoice_mic_mute->current.enabled)
		return dataLen;
	voiceCommunication_t *vc = &cl_voiceCommunication[0];
	if (dataLen <= 0)
		return dataLen;
	if (dataLen > VOICE_MAX_PACKET)
		return 0;  // more than a listener takes
	int bytes = VOICE_MESSAGE_HEADER + dataLen + 1;
	for (int i = 0; i < vc->voicePacketCount; ++i)
		bytes += vc->voicePackets[i].dataSize + 1;
	if (bytes > VOICE_MESSAGE_BYTES || vc->voicePacketCount >= VOICE_MESSAGE_PACKETS)
		CL_SendQueuedVoice();
	ClientVoicePacket_t *packet = &vc->voicePackets[vc->voicePacketCount++];
	memcpy(packet->data, data, dataLen);
	packet->dataSize = dataLen;
	return dataLen;
}

// CL_VoicePacket's read of the packet count (a call hook at 1400D6A25), P0043 (B0046).
//
// A voice message is from another player, straight or passed on by a third. CL_VoicePacket plays and passes on each packet as
// it reads it, and looks for the message's end only when it reads the next size: a last packet cut short was filled out,
// played and passed on, longer than it came. Here the whole message is looked at first. One with a packet that isn't 1 to 254
// bytes, or isn't all there, or that is too long to pass on in one datagram, has no packets: CL_VoicePacket drops it.
extern "C" int Enhanced_ReadVoicePacketCount(msg_t *msg)
{
	const int count = MSG_ReadByte(msg);
	const int end = msg->cursize + msg->splitSize;
	if (msg->overflowed || end - msg->readcount > NET_MAX_MESSAGE - VOICE_MESSAGE_HEADER)
		return 0;
	msg_t ahead = *msg;
	for (int i = 0; i < count; ++i)
	{
		const int size = MSG_ReadByte(&ahead);
		if (size < 1 || size > VOICE_MAX_PACKET || size > end - ahead.readcount)
			return 0;
		ahead.readcount += size;
	}
	return count;
}

// The registration of maxVoicePacketsPerSec and maxVoicePacketsPerSecForServer (call hooks at 14033829D and 1403382CC), P0043.
// They limit the voice messages sent a second, each listener's counted (100, and 20 for the host), and the rest are dropped
// without a word. A talker's voice took 5 a second to each listener, and takes one for each frame now: the limits let the
// same number of voices through.
extern "C" const dvar_t *Enhanced_RegisterVoicePacketLimit(const char *dvarName, int value, int min, int max,
                                                           unsigned int flags, const char *description)
{
	return Dvar_RegisterInt(dvarName, value * VOICE_MESSAGES_PER_SECOND / VOICE_ORIGINAL_MESSAGES_PER_SECOND, min, max, flags,
	                        description);
}
