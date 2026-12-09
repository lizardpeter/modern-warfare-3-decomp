// ui/ui_shared.cpp: the Store build's code, as far as it is reconstructed.
#include <string.h>

#include "ui/ui_shared.h"
#include "universal/q_shared.h"

// Store 1402F2B10  ui/ui_shared.cpp
// Copies srcString to destString (at most destSize - 1 characters), replacing each [{directive}] with what
// ProcessStringDirective makes of it. The directive's characters go into a 256-byte buffer with no bound (B0030):
// a longer directive writes past it on the stack. The reference's asserts and its error prints for an empty or
// unterminated directive aren't in the Store build.
void UI_ReplaceDirective(int localClientNum, const char *srcString, char *destString, int destSize)
{
	char directive[256];
	char result[256];
	char *end = destString + destSize;
	char *out = destString;
	char *dir = directive;
	bool inDirective = false;
	end[-1] = 0;
	char c = *srcString;
	for (;;)
	{
		if (!c || out >= end - 1)
		{
			if (out < end)
				*out = 0;
			return;
		}
		if (c == '[' && srcString[1] == '{')
		{
			++srcString;
			dir = directive;
			inDirective = true;
			memset(directive, 0, sizeof(directive));
		}
		else if (c == '}' && srcString[1] == ']')
		{
			++srcString;
			inDirective = false;
			if (dir != directive)
			{
				ProcessStringDirective(localClientNum, directive, result, sizeof(result));
				I_strncpyz(out, result, (int)(destString - out) + destSize);
				while (*out)
					++out;
			}
		}
		else if (inDirective)
			*dir++ = c;
		else
			*out++ = c;
		c = *++srcString;
	}
}
