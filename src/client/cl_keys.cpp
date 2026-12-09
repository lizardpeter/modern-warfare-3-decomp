// client/cl_keys.cpp: key names and bindings, in progress.
#include "client/keys.h"

#include <string.h>

#include "universal/q_shared.h"

// Store 1400AFAC0. A key's number from its name: a single character is its own number, "0x" and two lower-case hex
// digits a number up to 0xFF, else a name in keynames (any case); -1 for none. The single character is a signed
// char, so one from 0x80 up comes back negative (B0022): bind, bind_swap and unbind then index the bindings with it.
int Key_StringToKeynum(const char *str)
{
	if (!str || !str[0])
		return -1;
	if (!str[1])
		return str[0];  // B0022: sign-extended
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
