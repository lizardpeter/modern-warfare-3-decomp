// client_mp/cl_voice.cpp: the PC's local voice packets (the Xbox 360 reference sends XHV data instead).
#include <string.h>

#include "client_mp/cl_voice.h"

extern unsigned int sub_14033CFE0();  // Sys_Milliseconds
void CL_WriteVoicePacket(int localClientNum);

// Store 1400D7350
// Queues one encoded voice frame from Record_QueueAudioDataForEncoding (14020BC80) and sends the queue when it has
// ten packets or the last send was 200 ms ago (CL_VoiceTransmit for the first local client, inlined).
int Client_SendVoiceData(int dataLen, const unsigned char *data)
{
	if (dataLen > 0)
	{
		voiceCommunication_t *vc = &cl_voiceCommunication[0];
		memcpy(vc->voicePackets[vc->voicePacketCount].data, data, dataLen);
		vc->voicePackets[vc->voicePacketCount].dataSize = dataLen;
		++vc->voicePacketCount;
		if (((int)(sub_14033CFE0() - vc->voicePacketLastTransmit) > 199 || vc->voicePacketCount > 9)
		    && vc->voicePacketCount > 0)
		{
			CL_WriteVoicePacket(0);
			vc->voicePacketCount = 0;
			vc->voicePacketLastTransmit = sub_14033CFE0();
		}
	}
	return dataLen;
}
