// universal/dvar.cpp: the typed registrations the enhanced build adjusts (Store VAs, records/names.tsv). Each is
// Dvar_RegisterVariant inlined: the flags go into the thread's modified-flags word, then the dvar is re-registered
// when it exists (a config file or an earlier registration made it) or registered new.
#include "qcommon/dvar.h"

extern "C" unsigned int _tls_index;  // the exe's (records/names.tsv)

// The thread's dvar_modifiedFlags: +0x28 of the exe's TLS block.
static inline unsigned int *Dvar_ModifiedFlags()
{
	unsigned char **tlsArray;
	__asm__ volatile("movq %%gs:0x58, %0" : "=r"(tlsArray));
	return (unsigned int *)(tlsArray[_tls_index] + 0x28);
}

// Store 140313FB0
const dvar_t *Dvar_RegisterBool(const char *dvarName, bool value, unsigned int flags, const char *description)
{
	DvarValue dvarValue;
	dvarValue.integer = 0;
	dvarValue.enabled = value;
	*Dvar_ModifiedFlags() |= flags;
	dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	DvarLimits domain = {};
	if (!dvar)
		return Dvar_RegisterNew(dvarName, DVAR_TYPE_BOOL, flags, &dvarValue, &domain, description);
	Dvar_Reregister(dvar, dvarName, DVAR_TYPE_BOOL, flags, &dvarValue, &domain, description);
	return dvar;
}

// Store 140314390
const dvar_t *Dvar_RegisterFloat(const char *dvarName, float value, float min, float max, unsigned int flags,
                                 const char *description)
{
	DvarValue dvarValue;
	DvarLimits domain;
	*Dvar_ModifiedFlags() |= flags;
	domain.value.min = min;
	domain.value.max = max;
	dvarValue.value = value;
	dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	if (!dvar)
		return Dvar_RegisterNew(dvarName, DVAR_TYPE_FLOAT, flags, &dvarValue, &domain, description);
	Dvar_Reregister(dvar, dvarName, DVAR_TYPE_FLOAT, flags, &dvarValue, &domain, description);
	return dvar;
}

// Store 1403130D0  universal/dvar.cpp
void Dvar_ClearModified(const dvar_t *dvar)
{
	const_cast<dvar_t *>(dvar)->modified = false;
}
