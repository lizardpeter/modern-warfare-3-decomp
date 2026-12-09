// enhanced/ui/ui_shared.cpp: directives bounded to their buffer (P0036; B0030).
//
// UI_ReplaceDirective (src/ui/ui_shared.cpp) gathers a [{directive}]'s characters into a 256-byte stack buffer with no
// bound. HUD element text (set by the server's scripts, CG_TranslateHudElemMessage) and the objective text (the
// server-settable cg_objectiveText) both come through it, so a server could write past the buffer on the client's
// stack: the remote code execution the community clients close (Ghosts' S7). Here a directive is at most 255
// characters, so it always ends in its terminator; a longer one is dropped whole (nothing is written for it) rather
// than cut, so a truncated name can't expand to something else. Everything else is the original's.
#include <string.h>

#include "ui/ui_shared.h"
#include "universal/q_shared.h"

// Store 1402F2B10
void UI_ReplaceDirective(int localClientNum, const char *srcString, char *destString, int destSize)
{
	char directive[256];
	char result[256];
	char *end = destString + destSize;
	char *out = destString;
	char *dir = directive;
	bool inDirective = false;
	bool tooLong = false;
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
			tooLong = false;
			memset(directive, 0, sizeof(directive));
		}
		else if (c == '}' && srcString[1] == ']')
		{
			++srcString;
			inDirective = false;
			if (dir != directive && !tooLong)
			{
				ProcessStringDirective(localClientNum, directive, result, sizeof(result));
				I_strncpyz(out, result, (int)(destString - out) + destSize);
				while (*out)
					++out;
			}
		}
		else if (inDirective)
		{
			if (dir < directive + sizeof(directive) - 1)
				*dir++ = c;
			else
				tooLong = true;
		}
		else
			*out++ = c;
		c = *++srcString;
	}
}
