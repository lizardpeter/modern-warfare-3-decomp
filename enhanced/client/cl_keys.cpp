// enhanced/client/cl_keys.cpp: key names from 0x80 up aren't keys (P0029; B0022).
//
// The original Key_StringToKeynum (src/client/cl_keys.cpp) gives a single character as its signed char value, so
// "bind <byte 0x80-0xFE> ..." (or bind_swap, unbind) indexes the 256-entry bindings table (Key_SetBinding, 1400AF9A0:
// 12 bytes a key at 1407F60BC) with -128 to -2, writing up to 1.5 KB before it. Here a single character from 0x80 up
// is no key (-1), as a name the table doesn't have: the commands do nothing. Every other name is the original's.
#include "client/keys.h"

#include <string.h>

#include "universal/q_shared.h"

// Store 1400AFAC0
int Key_StringToKeynum(const char *str)
{
	if (!str || !str[0])
		return -1;
	if (!str[1])
		return (unsigned char)str[0] < 0x80 ? str[0] : -1;
	if (str[0] == '0' && str[1] == 'x' && strlen(str) == 4)
	{
		int n1 = str[2];
		if (I_isdigit(n1))
			n1 = (n1 - '0') * 16;
		else if ((unsigned int)(n1 - 'a') < 6)
			n1 = (n1 - 'a' + 10) * 16;
		else
			n1 = 0;
		int n2 = str[3];
		if (I_isdigit(n2))
			return n1 + n2 - '0';
		if ((unsigned int)(n2 - 'a') < 6)
			return n1 + n2 - 'a' + 10;
		return n1;
	}
	for (keyname_t *kn = keynames; kn->name; ++kn)
		if (!I_stricmp(str, kn->name))
			return kn->keynum;
	return -1;
}
