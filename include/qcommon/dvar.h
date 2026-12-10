// qcommon/dvar.h, as far as the reconstruction needs it.
#pragma once

union DvarValue
{
	bool enabled;
	int integer;
	unsigned int unsignedInt;
	float value;
	float vector[4];
	const char *string;
	unsigned char color[4];
};

// The Store build's layout, from its accesses: the current value at +0x10 (the Xbox reference has a description
// pointer before the flags, and its current value at +0x0C). Only the fields the reconstruction reads are named.
struct dvar_t
{
	const char *name;
	unsigned int flags;
	unsigned char type;
	bool modified;
	DvarValue current;
};
static_assert(__builtin_offsetof(dvar_t, current) == 0x10, "dvar_t::current (Store layout)");

#define DVAR_ARCHIVE 0x1  // saved in the config (seta)
#define DVAR_CHEAT 0x4    // only set with sv_cheats; Dvar_Reregister puts a config file's value back to the default

// The typed registrations' flags are a full 32 bits in the Store build (Dvar_RegisterBool ORs R8D, Dvar_RegisterFloat
// the dword on the stack), so they are unsigned int here: an unsigned short leaves the upper half undefined.

enum dvarType_t : unsigned char
{
	DVAR_TYPE_BOOL = 0,
	DVAR_TYPE_FLOAT = 1,
};

// 16 bytes in the Store build: a float range (or int, or an enum's count and strings)
union DvarLimits
{
	struct
	{
		float min;
		float max;
	} value;
	struct
	{
		int min;
		int max;
	} integer;
	struct
	{
		int stringCount;
		const char **strings;
	} enumeration;
};
static_assert(sizeof(DvarLimits) == 16, "DvarLimits (Store)");

dvar_t *Dvar_FindMalleableVar(const char *dvarName);
void Dvar_Reregister(dvar_t *dvar, const char *dvarName, dvarType_t type, unsigned int flags, const DvarValue *value,
                     const DvarLimits *domain, const char *description);
dvar_t *Dvar_RegisterNew(const char *dvarName, dvarType_t type, unsigned int flags, const DvarValue *value,
                         const DvarLimits *domain, const char *description);

const dvar_t *Dvar_RegisterFloat(const char *dvarName, float value, float min, float max, unsigned int flags,
                                 const char *description);
const dvar_t *Dvar_RegisterBool(const char *dvarName, bool value, unsigned int flags, const char *description);
const dvar_t *Dvar_RegisterInt(const char *dvarName, int value, int min, int max, unsigned int flags,
                               const char *description);
const dvar_t *Dvar_RegisterString(const char *dvarName, const char *value, unsigned int flags,
                                  const char *description);
const dvar_t *Dvar_RegisterEnum(const char *dvarName, const char **valueList, int defaultIndex, unsigned int flags,
                                const char *description);
void Dvar_SetFloat(const dvar_t *dvar, float value);

void Dvar_ClearModified(const dvar_t *dvar);
