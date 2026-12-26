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

#define DVAR_INVALID_ENUM (-1337)
#define DVAR_EXTERNAL 0x100
#define DVAR_ARCHIVE 0x1  // saved in the config (seta)
#define DVAR_CHEAT 0x4    // only set with sv_cheats; Dvar_Reregister puts a config file's value back to the default

// The typed registrations' flags are a full 32 bits in the Store build (Dvar_RegisterBool ORs R8D, Dvar_RegisterFloat
// the dword on the stack), so they are unsigned int here: an unsigned short leaves the upper half undefined.

enum dvarType_t : unsigned char
{
	DVAR_TYPE_BOOL = 0,
	DVAR_TYPE_FLOAT = 1,
	DVAR_TYPE_FLOAT_2 = 2,
	DVAR_TYPE_FLOAT_3 = 3,
	DVAR_TYPE_FLOAT_4 = 4,
	DVAR_TYPE_INT = 5,
	DVAR_TYPE_ENUM = 6,
	DVAR_TYPE_STRING = 7,
	DVAR_TYPE_COLOR = 8,
	DVAR_TYPE_FLOAT_3_COLOR = 9,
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

// The Store build's layout, from its accesses: the current value at +0x10 (the Xbox reference has a description
// pointer before the flags, and its current value at +0x0C). Only the fields the reconstruction reads are named.
struct dvar_t
{
	const char *name;
	unsigned int flags;
	unsigned char type;
	bool modified;
	DvarValue current;
	DvarValue latched;
	DvarValue reset;
	DvarLimits domain;
	bool (*domainFunc)(const dvar_t *, DvarValue);
	dvar_t *hashNext;
};
static_assert(__builtin_offsetof(dvar_t, current) == 0x10, "dvar_t::current (Store layout)");

static_assert(__builtin_offsetof(dvar_t, latched) == 0x20, "dvar_t::latched");
static_assert(__builtin_offsetof(dvar_t, reset) == 0x30, "dvar_t::reset");
static_assert(__builtin_offsetof(dvar_t, domain) == 0x40, "dvar_t::domain");
static_assert(__builtin_offsetof(dvar_t, hashNext) == 0x58, "dvar_t::hashNext");

enum DvarSetSource
{
	DVAR_SOURCE_INTERNAL,
	DVAR_SOURCE_EXTERNAL,
	DVAR_SOURCE_SCRIPT,
	DVAR_SOURCE_DEVGUI,
};

static_assert(sizeof(dvar_t) == 0x60, "Store dvar pool stride");
struct MemoryFile;
void Dvar_Sort();
void Dvar_ForEach(void (*callback)(const dvar_t *, void *), void *userData);
void Dvar_ErrorCleanup();
void Dvar_SetInAutoExec(bool inAutoExec);
void Dvar_Shutdown();
void Dvar_Init();
void Dvar_ResetScriptInfo();
void Dvar_SaveDvars(MemoryFile *file, unsigned int filter);
void Dvar_LoadDvarsAddFlags(MemoryFile *file, unsigned short flags);
void Dvar_LoadDvars(MemoryFile *file);
void Dvar_LoadScriptInfo(MemoryFile *file);
void Dvar_ResetDvars(unsigned int filter, DvarSetSource source);

bool Dvar_CompareNames(const dvar_t *a, const dvar_t *b);
bool Dvar_IsValidName(const char *name);
const char *Dvar_EnumToString(const dvar_t *dvar);
const char *Dvar_IndexStringToEnumString(const dvar_t *dvar, const char *indexString);
const char *Dvar_ValueToString(const dvar_t *dvar, DvarValue value);
void Dvar_ValueToStringBuffer(const dvar_t *dvar, DvarValue value, char *buffer, int length);
int Dvar_StringToEnum(const DvarLimits *domain, const char *string);
DvarValue Dvar_StringToValue(unsigned char type, DvarLimits domain, const char *string);
void Dvar_StringToColor(const char *string, unsigned char *color);
const char *Dvar_DisplayableValue(const dvar_t *dvar);
const char *Dvar_DisplayableLatchedValue(const dvar_t *dvar);
void Dvar_AssignCurrentStringValue(dvar_t *dvar, DvarValue *dest, const char *string);
void Dvar_AssignResetStringValue(dvar_t *dvar, DvarValue *dest, const char *string);
bool Dvar_ValueInDomain(unsigned char type, DvarValue value, DvarLimits domain);
int Dvar_ValuesEqual(unsigned char type, DvarValue a, DvarValue b);
void Dvar_SetLatchedValue(dvar_t *dvar, DvarValue value);
void Dvar_UpdateResetValue(dvar_t *dvar, DvarValue value);
void Dvar_SetCommand(const char *name, const char *string);
void Dvar_SetVariant(dvar_t *dvar, DvarValue value, DvarSetSource source);
const dvar_t *Dvar_FindVar(const char *dvarName);
void Dvar_SetModified(const dvar_t *dvar);
bool Dvar_GetBool(const char *dvarName);
int Dvar_GetInt(const char *dvarName);
__int64 Dvar_GetInt64(const char *dvarName);
float Dvar_GetFloat(const char *dvarName);
const char *Dvar_GetString(const char *dvarName);
const char *Dvar_GetVariantString(const char *dvarName);
void Dvar_GetVariantStringToBuffer(const char *dvarName, char *buffer, int length);
const char *Dvar_GetVariantStringWithDefault(const char *dvarName, const char *defaultValue);
void Dvar_GetUnpackedColor(const dvar_t *dvar, float *color);
void Dvar_GetUnpackedColorByName(const char *dvarName, float *color);
void Dvar_Reset(const dvar_t *dvar, DvarSetSource source);

dvar_t *Dvar_FindMalleableVar(const char *dvarName);
void Dvar_MakeExplicitType(dvar_t *dvar, const char *name, dvarType_t type, unsigned int flags,
                           DvarValue reset, DvarLimits domain);
void Dvar_Reregister(dvar_t *dvar, const char *dvarName, dvarType_t type, unsigned int flags, const DvarValue *value,
                     const DvarLimits *domain, const char *description);
dvar_t *Dvar_RegisterNew(const char *dvarName, dvarType_t type, unsigned int flags, const DvarValue *value,
                         const DvarLimits *domain, const char *description);

const dvar_t *Dvar_RegisterBool(const char *dvarName, bool value, unsigned int flags, const char *description);
const dvar_t *Dvar_RegisterInt(const char *dvarName, int value, int min, int max, unsigned int flags,
                               const char *description);
const dvar_t *Dvar_RegisterFloat(const char *dvarName, float value, float min, float max, unsigned int flags,
                                 const char *description);
const dvar_t *Dvar_RegisterVec2(const char *name, float x, float y, float min, float max, unsigned int flags,
                                const char *description);
const dvar_t *Dvar_RegisterVec3(const char *name, float x, float y, float z, float min, float max, unsigned int flags,
                                const char *description);
const dvar_t *Dvar_RegisterVec3Color(const char *name, float r, float g, float b, float max, unsigned int flags,
                                     const char *description);
const dvar_t *Dvar_RegisterVec4(const char *name, float x, float y, float z, float w, float min, float max,
                                unsigned int flags, const char *description);
const dvar_t *Dvar_RegisterString(const char *name, const char *string, unsigned int flags, const char *description);
const dvar_t *Dvar_RegisterEnum(const char *name, const char **strings, int defaultIndex, unsigned int flags,
                                const char *description);
const dvar_t *Dvar_RegisterColor(const char *name, float r, float g, float b, float a, unsigned int flags,
                                 const char *description);
void Dvar_SetBoolFromSource(const dvar_t *dvar, bool enabled, DvarSetSource source);
void Dvar_SetIntFromSource(const dvar_t *dvar, int integer, DvarSetSource source);
void Dvar_SetFloatFromSource(const dvar_t *dvar, float number, DvarSetSource source);
void Dvar_SetBool(const dvar_t *dvar, bool enabled);
void Dvar_SetInt(const dvar_t *dvar, int integer);
void Dvar_SetFloat(const dvar_t *dvar, float number);
void Dvar_SetVec3(const dvar_t *dvar, float x, float y, float z);
void Dvar_SetString(const dvar_t *dvar, const char *string);
void Dvar_SetColor(const dvar_t *dvar, float r, float g, float b, float a);
void Dvar_SetFromStringFromSource(const dvar_t *dvar, const char *string, DvarSetSource source);
void Dvar_SetFromString(const dvar_t *dvar, const char *string);
void Dvar_SetBoolByName(const char *name, bool enabled);
void Dvar_SetIntByName(const char *name, int integer);
void Dvar_SetFloatByName(const char *name, float number);
void Dvar_SetStringByName(const char *name, const char *string);
const dvar_t *Dvar_SetFromStringByNameFromSource(const char *name, const char *string, DvarSetSource source);
void Dvar_SetFromStringByName(const char *name, const char *string);

void Dvar_ChangeResetValue(const dvar_t *dvar, DvarValue value);
void Dvar_AddFlags(const dvar_t *dvar, int flags);
bool Dvar_AnyLatchedValues();
DvarValue Dvar_ClampValueToDomain(unsigned char type, DvarValue value, DvarValue reset, DvarLimits domain);
void Dvar_ClearModified(const dvar_t *dvar);
