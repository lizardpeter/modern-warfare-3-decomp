// enhanced/client_mp/cl_voice.cpp: winvoice_mic_mute mutes the game's own microphone (P0021, B0006).
//
// The original mutes the Windows recording device instead (Voice_Init, 14033E7B0), which the enhanced build no longer
// touches (enhanced/win32/win_voice.cpp). Here, while winvoice_mic_mute is set, no encoded voice frame is queued, so
// nothing reaches the other players even while +talk is held. Otherwise Client_SendVoiceData is the original's.
#include <string.h>

#include "client_mp/cl_voice.h"
#include "qcommon/dvar.h"
#include "win32/win_voice.h"

extern unsigned int sub_14033CFE0();  // Sys_Milliseconds
void CL_WriteVoicePacket(int localClientNum);

// Store 1400D7350
int Client_SendVoiceData(int dataLen, const unsigned char *data)
{
	if (winvoice_mic_mute && winvoice_mic_mute->current.enabled)
		return dataLen;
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
