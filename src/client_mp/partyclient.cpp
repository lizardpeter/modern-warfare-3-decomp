// client_mp/partyclient.cpp: the Store build's code, as far as it is reconstructed.
#include <string.h>

#include "client_mp/client_mp.h"

// Store 1400DB5E0  client_mp/partyclient.cpp
// Keeps one part of a host's party state: its server time, the part count, and a copy of the message (cut to the
// part's buffer). The part index is the message's 3 bits, 0..7, and isn't checked against the 7 parts (B0032); the
// reference only asserted it, and its asserts aren't in ship builds.
void PartyClient_PreParsePartyState(PartyStateData *partyStateData, msg_t *msg)
{
	int serverTime = MSG_ReadLong(msg);
	int part = MSG_ReadBits(msg, 3);
	int packetCount = MSG_ReadBits(msg, 3);
	partyStateData->unfinishedPartServerTimes[part] = serverTime;
	partyStateData->packetCount = packetCount;
	int size = msg->cursize;
	if (size > PARTYSTATE_PART_SIZE - 1)
		size = PARTYSTATE_PART_SIZE;
	unsigned char *buf = partyStateData->partMsgBufs[part];
	memcpy(buf, msg->data, size);
	partyStateData->partMsgs[part] = *msg;
	partyStateData->partMsgs[part].data = buf;
	partyStateData->partMsgs[part].maxsize = PARTYSTATE_PART_SIZE;
}
