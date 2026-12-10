// qcommon/msg.h, as far as the reconstruction needs it (x64 layout of the reference's msg_t).
#pragma once

struct msg_t
{
	int overflowed;
	int readOnly;
	unsigned char *data;
	unsigned char *splitData;
	int maxsize;
	int cursize;
	int splitSize;
	int readcount;
	int bit;
	int lastEntityRef;
	int targetLocalNetID;
};
static_assert(sizeof(msg_t) == 0x38, "msg_t");
static_assert(__builtin_offsetof(msg_t, cursize) == 0x1C, "msg_t::cursize");

int MSG_ReadLong(msg_t *msg);
int MSG_ReadBits(msg_t *msg, unsigned int numBits);
int MSG_ReadByte(msg_t *msg);
