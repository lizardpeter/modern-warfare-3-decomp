// enhanced/client_mp/partyclient.cpp: a party state part's index checked (P0038; B0032).
//
// PartyClient_PreParsePartyState (src/client_mp/partyclient.cpp) stores a host's party state part at the index the
// message gives in 3 bits (0..7), but the Store build holds 7 parts (0..6). The reference only asserted the index, and
// ship builds have no asserts. Here a part outside the 7 is dropped: nothing is stored, so the state waits for valid
// parts as it does for a lost packet. Everything else is the original's.
#include <string.h>

#include "client_mp/client_mp.h"

// Store 1400DB5E0
void PartyClient_PreParsePartyState(PartyStateData *partyStateData, msg_t *msg)
{
	int serverTime = MSG_ReadLong(msg);
	int part = MSG_ReadBits(msg, 3);
	int packetCount = MSG_ReadBits(msg, 3);
	if (part < 0 || part >= PARTYSTATE_MAX_PARTS)
		return;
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
