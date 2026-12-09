// enhanced/universal/q_shared.cpp: I_stricmpwild without recursion (P0030; B0023).
//
// The original (src/universal/q_shared.cpp) matches a '*' by calling itself for every character it could absorb: a
// pattern with several stars against a long string takes time exponential in the number of stars, and one level of
// stack per character absorbed (B0023). Its '?' also matches a string's terminating zero and goes on reading past it.
// Here the same patterns match the same strings (a '*' any run of characters, '?' any one character, everything else
// itself in either case for A-Z) with the usual single backtrack to the last star: time at most the product of the
// two lengths, no recursion, and nothing read past either terminator ('?' needs a character). Every caller tests only
// for 0 (a match): Con_InitGameMsgChannels' channel filters and Sys_ListFiles' file filter. A mismatch returns 1.
#include "universal/q_shared.h"

static char I_WildLower(char c)
{
	return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

// Store 14031AB10
int I_stricmpwild(const char *wild, const char *s)
{
	const char *starWild = nullptr;  // the pattern just after the last '*'
	const char *starS = nullptr;     // where that star's run ends so far
	while (*s)
	{
		if (*wild == '*')
		{
			starWild = ++wild;
			starS = s;
			if (!*wild)
				return 0;  // a trailing '*' matches the rest
			continue;
		}
		if (*wild && (*wild == '?' || I_WildLower(*wild) == I_WildLower(*s)))
		{
			++wild;
			++s;
			continue;
		}
		if (!starWild)
			return 1;
		wild = starWild;  // the last star takes one more character
		s = ++starS;
	}
	while (*wild == '*')
		++wild;
	return *wild ? 1 : 0;
}
