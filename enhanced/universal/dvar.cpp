// enhanced/universal/dvar.cpp: registrations with the enhanced build's settings (P0023; B0011, B0012), as
// black-ops-2-decomp's P0018 and P0020.
//
// The rules below adjust a registration's flags and default before the original's body (src/universal/dvar.cpp)
// runs, so a dvar re-registered (each map load) gets them again:
// - The field of view (cg_fov, cg_fovScale) is registered without DVAR_CHEAT, so it can be set without sv_cheats and
//   isn't put back to its default, and archived, so config_mp.cfg keeps it: Dvar_Reregister (140314DE0) puts a value
//   a config file set back to the default when the registration is a cheat or isn't archived (B0011).
// - Different defaults (B0012): r_vsync off (the original's on ties the frame rate to the display), cg_fovScale 1.6
//   (a wider view; the original's is 1, range 0.2 to 2). A default is the dvar's reset value and its value until the
//   player or a config file sets it; a value already set is kept.
// A rule applies only to its own name (compared without case, as the game's lookup is) and type.
//
// Two things in the game set these dvars after registration, and are kept from undoing the rules (P0026;
// enhanced/universal/dvar_hooks.cpp):
// - default_mp.cfg runs default_mp_gamesettings.cfg, whose "set cg_fovscale 1" is the original default written out:
//   Com_ExecStartupConfigs runs it at startup and at every profile load, before the player's config_mp.cfg. Right
//   after it, the enhanced defaults are set again (Dvar_EnhancedDefaultCommands), so the player's config still wins
//   and a player without one gets the enhanced defaults (B0016).
// - The server may set cg_fov and cg_fovScale on the client (both are on the client's list of dvars a server can set):
//   the match's end sets cg_fovScale for every player (maps/mp/gametypes/_gamelogic's end of game). They're the
//   player's own settings here, so the client keeps them (Dvar_IsPlayerOnlySetting; B0017).
#include "qcommon/dvar.h"

extern "C" unsigned int _tls_index;

namespace
{
const char *const s_unlockedFovDvars[] = {"cg_fov", "cg_fovScale"};

struct EnhancedDefault
{
	const char *name;
	dvarType_t type;
	float value;       // DVAR_TYPE_BOOL: zero for false
	const char *text;  // the same value, as a "set" command gives it
};
const EnhancedDefault s_enhancedDefaults[] = {
	{"r_vsync", DVAR_TYPE_BOOL, 0.0f, "0"},
	{"cg_fovScale", DVAR_TYPE_FLOAT, 1.6f, "1.6"},
};

bool SameDvarName(const char *a, const char *b)
{
	for (;; ++a, ++b)
	{
		const char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
		const char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
		if (ca != cb)
			return false;
		if (!ca)
			return true;
	}
}

void Dvar_EnhancedRegistration(const char *dvarName, dvarType_t type, unsigned int *flags, DvarValue *value)
{
	if (!dvarName)
		return;
	if (type == DVAR_TYPE_FLOAT)
	{
		for (const char *name : s_unlockedFovDvars)
		{
			if (SameDvarName(dvarName, name))
				*flags = (*flags & ~DVAR_CHEAT) | DVAR_ARCHIVE;
		}
	}
	for (const EnhancedDefault &d : s_enhancedDefaults)
	{
		if (d.type != type || !SameDvarName(dvarName, d.name))
			continue;
		if (type == DVAR_TYPE_BOOL)
			value->enabled = d.value != 0.0f;
		else
			value->value = d.value;
	}
}

}  // namespace

// "set <name> <value>\n" for each enhanced default.
const char *Dvar_EnhancedDefaultCommands()
{
	static char commands[256];
	if (!commands[0])
	{
		int n = 0;
		for (const EnhancedDefault &d : s_enhancedDefaults)
		{
			const char *parts[] = {"set ", d.name, " ", d.text, "\n"};
			for (const char *part : parts)
				for (; *part && n < (int)sizeof(commands) - 1; ++part)
					commands[n++] = *part;
		}
		commands[n] = 0;
	}
	return commands;
}

// The field of view: the player's own (P0023), not the server's to set.
bool Dvar_IsPlayerOnlySetting(const char *dvarName)
{
	if (!dvarName)
		return false;
	for (const char *name : s_unlockedFovDvars)
		if (SameDvarName(dvarName, name))
			return true;
	return false;
}

namespace
{
unsigned int *Dvar_ModifiedFlags()
{
	unsigned char **tlsArray;
	__asm__ volatile("movq %%gs:0x58, %0" : "=r"(tlsArray));
	return (unsigned int *)(tlsArray[_tls_index] + 0x28);
}
}  // namespace

// Store 140313FB0 (faithful: src/universal/dvar.cpp)
const dvar_t *Dvar_RegisterBool(const char *dvarName, bool value, unsigned int flags, const char *description)
{
	DvarValue dvarValue;
	dvarValue.integer = 0;
	dvarValue.enabled = value;
	Dvar_EnhancedRegistration(dvarName, DVAR_TYPE_BOOL, &flags, &dvarValue);
	*Dvar_ModifiedFlags() |= flags;
	dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	DvarLimits domain = {};
	if (!dvar)
		return Dvar_RegisterNew(dvarName, DVAR_TYPE_BOOL, flags, &dvarValue, &domain, description);
	Dvar_Reregister(dvar, dvarName, DVAR_TYPE_BOOL, flags, &dvarValue, &domain, description);
	return dvar;
}

// Store 140314390 (faithful: src/universal/dvar.cpp)
const dvar_t *Dvar_RegisterFloat(const char *dvarName, float value, float min, float max, unsigned int flags,
                                 const char *description)
{
	DvarValue dvarValue;
	DvarLimits domain;
	dvarValue.value = value;
	Dvar_EnhancedRegistration(dvarName, DVAR_TYPE_FLOAT, &flags, &dvarValue);
	*Dvar_ModifiedFlags() |= flags;
	domain.value.min = min;
	domain.value.max = max;
	dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	if (!dvar)
		return Dvar_RegisterNew(dvarName, DVAR_TYPE_FLOAT, flags, &dvarValue, &domain, description);
	Dvar_Reregister(dvar, dvarName, DVAR_TYPE_FLOAT, flags, &dvarValue, &domain, description);
	return dvar;
}
