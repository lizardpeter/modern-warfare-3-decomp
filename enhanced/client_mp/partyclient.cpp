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

// -- The member index in a party state part (P0039; B0033) ------------------------------------------------------------
//
// The member list parse (Store 1400DA500, the reference's PartyClient_ParseMemberListFromPacket) reads each member's
// index with MSG_ReadByte (0..255) and only checks that it's greater than the last one parsed: nothing keeps it under
// the 18 member slots, so the host's data for an index past them, and the clearing of every slot it skips over, land
// past the member array. Its call at 1400DA5B7 points here (a call hook): an index that isn't a member slot comes back
// as -1, what MSG_ReadByte returns past the end of a message. The read record's last index starts at -1
// (PartyClient_ParsePartyStateMsg 1400DB340) and only takes member slots, so -1 always takes the parse's own
// "index <= last parsed" exit, which stops reading the part. Every index under 18 is the original's.
#define MAX_PARTY_MEMBERS 18

extern "C" int Enhanced_ReadPartyMemberIndex(msg_t *msg)
{
	int memberIndex = MSG_ReadByte(msg);
	if (memberIndex < 0 || memberIndex >= MAX_PARTY_MEMBERS)
		return -1;
	return memberIndex;
}
