// universal/dvar.cpp. The Store keeps the current, latched and reset values in separate 16-byte unions.
// The typed registrations inline Dvar_RegisterVariant, marking the thread's flags before the lookup.
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "universal/q_shared.h"
#include "qcommon/dvar.h"
#include "qcommon/threads.h"
#include "win32/win_threads.h"

int Com_sprintf(char *dest, int size, const char *format, ...);
char *va(const char *format, ...);

extern "C" unsigned int _tls_index;  // the exe's (records/names.tsv)

// The thread's dvar_modifiedFlags: +0x28 of the exe's TLS block.
static inline unsigned int *Dvar_ModifiedFlags()
{
	unsigned char **tlsArray;
	__asm__ volatile("movq %%gs:0x58, %0" : "=r"(tlsArray));
	return (unsigned int *)(tlsArray[_tls_index] + 0x28);
}

// Store: 4096 entries at a 0x60 stride, indexed by the case-insensitive 1024-bucket table.
// The lock holds one saved priority for its sole writer.
struct DvarCriticalSection
{
	int readers;
	int writers;
	Sys_TempPriority priority;
};

extern DvarCriticalSection g_dvarCritSect;
extern dvar_t dvarPool[4096];
extern dvar_t *dvarHashTable[1024];
extern const dvar_t *sortedDvars[4096];
extern int dvarCount;
extern int isSortingDvars;
extern bool areDvarsSorted;
extern bool isDvarSystemActive;
extern bool isLoadingAutoExecGlobalFlag;

void Dvar_AddCommands();
void MemFile_ReadData(MemoryFile *file, unsigned long long count, void *data);
void MemFile_WriteData(MemoryFile *file, int count, const void *data);
void FreeString(const char *s);
void sub_140129020(const dvar_t **first, const dvar_t **last, long long count,
                   bool (*compare)(const dvar_t *, const dvar_t *));

static void Dvar_LockRead()
{
	__atomic_fetch_add(&g_dvarCritSect.readers, 1, __ATOMIC_SEQ_CST);
	while (__atomic_load_n(&g_dvarCritSect.writers, __ATOMIC_RELAXED))
		Sys_Sleep(0);
}

static void Dvar_UnlockRead()
{
	__atomic_fetch_sub(&g_dvarCritSect.readers, 1, __ATOMIC_SEQ_CST);
}

static void Dvar_LockWrite()
{
	Sys_TempPriority priority;
	Sys_TempPriorityAtLeastNormalBegin(&priority);
	for (;;)
	{
		if (!__atomic_load_n(&g_dvarCritSect.readers, __ATOMIC_RELAXED))
		{
			if (__atomic_fetch_add(&g_dvarCritSect.writers, 1, __ATOMIC_SEQ_CST) == 0 &&
			    !__atomic_load_n(&g_dvarCritSect.readers, __ATOMIC_RELAXED))
				break;
			__atomic_fetch_sub(&g_dvarCritSect.writers, 1, __ATOMIC_SEQ_CST);
		}
		Sys_Sleep(0);
	}
	g_dvarCritSect.priority = priority;
}

static void Dvar_UnlockWrite()
{
	__atomic_fetch_sub(&g_dvarCritSect.writers, 1, __ATOMIC_SEQ_CST);
	Sys_TempPriorityAtLeastNormalEnd(&g_dvarCritSect.priority);
}

// 825FAB28  universal/dvar.cpp:102  Store 1403130E0
bool Dvar_CompareNames(const dvar_t *a, const dvar_t *b)
{
	return I_stricmp(a->name, b->name) < 0;
}

// 82602198  universal/dvar.cpp:108  Store 140316380
void Dvar_Sort()
{
	int expected = 0;
	if (__atomic_compare_exchange_n(&isSortingDvars, &expected, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
	{
		sub_140129020(sortedDvars, sortedDvars + dvarCount, dvarCount, Dvar_CompareNames);
		areDvarsSorted = true;
		__atomic_store_n(&isSortingDvars, 0, __ATOMIC_RELEASE);
	}
	else
	{
		while (__atomic_load_n(&isSortingDvars, __ATOMIC_ACQUIRE))
			Sys_Sleep(1);
	}
}

// 82602270  universal/dvar.cpp:129  Store 1403132B0
void Dvar_ForEach(void (*callback)(const dvar_t *, void *), void *userData)
{
	Dvar_LockRead();
	if (!areDvarsSorted)
		Dvar_Sort();
	for (int i = 0; i < dvarCount; ++i)
		callback(sortedDvars[i], userData);
	Dvar_UnlockRead();
}

// 825FAB78  universal/dvar.cpp:197  Store 140313160
void Dvar_ErrorCleanup()
{
	while (__atomic_load_n(&g_dvarCritSect.readers, __ATOMIC_RELAXED) > 0)
		Dvar_UnlockRead();
	while (__atomic_load_n(&g_dvarCritSect.writers, __ATOMIC_RELAXED) > 0)
		__atomic_fetch_sub(&g_dvarCritSect.writers, 1, __ATOMIC_SEQ_CST);
}

// 825FABF8  universal/dvar.cpp:212  Store 140315A30
void Dvar_SetInAutoExec(bool inAutoExec)
{
	isLoadingAutoExecGlobalFlag = inAutoExec;
}

static unsigned int generateHashValue(const char *name)
{
	if (!name)
		Com_Error(ERR_DROP, "\x15null name in generateHashValue");

	unsigned int hash = 0;
	for (unsigned int i = 0; name[i]; ++i)
		hash += tolower(name[i]) * (119u + i);
	return hash & 1023;
}

// 825FAC88  universal/dvar.cpp:272  Store 1403137B0
bool Dvar_IsValidName(const char *name)
{
	if (!name)
		return false;
	for (; *name; ++name)
		if (!isalnum(*name) && *name != '_')
			return false;
	return true;  // includes the empty string
}

const char *CopyString(const char *string);

static const char *Dvar_ShareString(const char *string, const char *first, const char *second)
{
	if (first && (first == string || !strcmp(first, string)))
		return first;
	if (second && (second == string || !strcmp(second, string)))
		return second;
	return CopyString(string);
}

// 825FAEE8  universal/dvar.cpp:341  Store 140312C70
void Dvar_AssignCurrentStringValue(dvar_t *dvar, DvarValue *dest, const char *string)
{
	dest->string = Dvar_ShareString(string, dvar->latched.string, dvar->reset.string);
}

// 825FB0D8  universal/dvar.cpp:365  Store 140312D20
void Dvar_AssignResetStringValue(dvar_t *dvar, DvarValue *dest, const char *string)
{
	dest->string = Dvar_ShareString(string, dvar->current.string, dvar->latched.string);
}

// 825FB1D0  universal/dvar.cpp:377  Store 140313140
const char *Dvar_EnumToString(const dvar_t *dvar)
{
	if (!dvar->domain.enumeration.stringCount)
		return "";
	return dvar->domain.enumeration.strings[dvar->current.integer];
}

// 825FB310  universal/dvar.cpp:390  Store 140313660
const char *Dvar_IndexStringToEnumString(const dvar_t *dvar, const char *indexString)
{
	const auto &domain = dvar->domain.enumeration;
	if (!domain.stringCount)
		return "";
	int length = (int)strlen(indexString);
	for (int i = 0; i < length; ++i)
		if (!isdigit(indexString[i]))
			return "";
	int index = atoi(indexString);  // the empty string selects entry zero
	return index >= 0 && index < domain.stringCount ? domain.strings[index] : "";
}

// 82601FE0  universal/dvar.cpp:431  Store 1403133D0
__int64 Dvar_GetInt64(const char *dvarName)
{
	const dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	if (!dvar)
		return 0;
	switch (dvar->type)
	{
	case DVAR_TYPE_INT:
	case DVAR_TYPE_ENUM:
		return dvar->current.integer;
	case DVAR_TYPE_BOOL:
		return dvar->current.enabled ? 1 : 0;
	case DVAR_TYPE_FLOAT:
		// cvttss2si eax followed by cdqe, even though the return type is 64 bits.
		return __builtin_ia32_cvttss2si((float __attribute__((vector_size(16)))){dvar->current.value});
	default:
		return _atoi64(dvar->current.string);
	}
}

// 825FB500  universal/dvar.cpp:463  Store 1403169F0
const char *Dvar_ValueToString(const dvar_t *dvar, DvarValue value)
{
	const float *v = value.vector;
	const unsigned char *c = value.color;
	const float scale = 1.0f / 255.0f;
	switch (dvar->type)
	{
	case DVAR_TYPE_BOOL:
		return value.color[0] ? "1" : "0";
	case DVAR_TYPE_INT:
		return va("%i", value.integer);
	case DVAR_TYPE_FLOAT:
		return va("%g", value.value);
	case DVAR_TYPE_FLOAT_2:
		return va("%g %g", v[0], v[1]);
	case DVAR_TYPE_FLOAT_3:
	case DVAR_TYPE_FLOAT_3_COLOR:
		return va("%g %g %g", v[0], v[1], v[2]);
	case DVAR_TYPE_FLOAT_4:
		return va("%g %g %g %g", v[0], v[1], v[2], v[3]);
	case DVAR_TYPE_COLOR:
		return va("%g %g %g %g", c[0] * scale, c[1] * scale, c[2] * scale, c[3] * scale);
	case DVAR_TYPE_ENUM:
		return dvar->domain.enumeration.stringCount ? dvar->domain.enumeration.strings[value.integer] : "";
	case DVAR_TYPE_STRING:
		return va("%s", value.string);
	default:
		return "";
	}
}

// 825FB800  universal/dvar.cpp:507  Store 140316BC0
void Dvar_ValueToStringBuffer(const dvar_t *dvar, DvarValue value, char *buffer, int length)
{
	const float *v = value.vector;
	const unsigned char *c = value.color;
	const float scale = 1.0f / 255.0f;
	switch (dvar->type)
	{
	case DVAR_TYPE_BOOL:
		Com_sprintf(buffer, length, "%i", value.color[0]);
		break;
	case DVAR_TYPE_INT:
		Com_sprintf(buffer, length, "%i", value.integer);
		break;
	case DVAR_TYPE_FLOAT:
		Com_sprintf(buffer, length, "%g", value.value);
		break;
	case DVAR_TYPE_FLOAT_2:
		Com_sprintf(buffer, length, "%g %g", v[0], v[1]);
		break;
	case DVAR_TYPE_FLOAT_3:
	case DVAR_TYPE_FLOAT_3_COLOR:
		Com_sprintf(buffer, length, "%g %g %g", v[0], v[1], v[2]);
		break;
	case DVAR_TYPE_FLOAT_4:
		Com_sprintf(buffer, length, "%g %g %g %g", v[0], v[1], v[2], v[3]);
		break;
	case DVAR_TYPE_COLOR:
		Com_sprintf(buffer, length, "%g %g %g %g", c[0] * scale, c[1] * scale, c[2] * scale, c[3] * scale);
		break;
	case DVAR_TYPE_ENUM:
		if (dvar->domain.enumeration.stringCount)
			I_strncpyz(buffer, dvar->domain.enumeration.strings[value.integer], length);
		else
			*buffer = 0;
		break;
	case DVAR_TYPE_STRING:
		I_strncpyz(buffer, value.string, length);
		break;
	default:
		*buffer = 0;
		break;
	}
}

// 825FBE80  universal/dvar.cpp:616  Store 140316520
int Dvar_StringToEnum(const DvarLimits *domain, const char *string)
{
	const auto &list = domain->enumeration;
	for (int i = 0; i < list.stringCount; ++i)
		if (!I_stricmp(string, list.strings[i]))
			return i;

	// The Store accumulates modulo 2^32. Only an out-of-range numeric index
	// reaches the final prefix search. A non-digit fails immediately.
	unsigned int index = 0;
	for (const char *p = string; *p; ++p)
	{
		if (*p < '0' || *p > '9')
			return DVAR_INVALID_ENUM;
		index = index * 10 + (*p - '0');
	}
	if ((int)index >= 0 && (int)index < list.stringCount)
		return (int)index;
	int length = (int)strlen(string);
	for (int i = 0; i < list.stringCount; ++i)
		if (!I_strnicmp(string, list.strings[i], length))
			return i;
	return DVAR_INVALID_ENUM;
}

// MINSS and MAXSS take a NaN from the second operand. After floor the Store's
// CVTTSD2SI yields a low byte of zero for that input. Only registration biases
// the scaled value by an extra 0.001 before rounding.
static unsigned char Dvar_PackColorChannel(float channel, float bias = 0.0f)
{
	float limited = channel > 1.0f ? 1.0f : channel;
	limited = limited < 0.0f ? 0.0f : limited;
	double rounded = floor(limited * 255.0f + bias + 0.5f);
	return rounded == rounded ? (unsigned char)rounded : 0;
}

// 825FC000  universal/dvar.cpp:651  Store 1403163F0
void Dvar_StringToColor(const char *string, unsigned char *color)
{
	float channels[4] = {};
	sscanf(string, "%g %g %g %g", &channels[0], &channels[1], &channels[2], &channels[3]);
	for (int i = 0; i < 4; ++i)
		color[i] = Dvar_PackColorChannel(channels[i]);
}

// 825FC148  universal/dvar.cpp:664  Store 140316620
DvarValue Dvar_StringToValue(unsigned char type, DvarLimits domain, const char *string)
{
	DvarValue value;
	switch (type)
	{
	case DVAR_TYPE_BOOL:
		value.enabled = atoi(string) != 0;
		break;
	case DVAR_TYPE_INT:
		value.integer = atoi(string);
		break;
	case DVAR_TYPE_FLOAT:
		value.value = (float)atof(string);
		break;
	case DVAR_TYPE_FLOAT_2:
		value.vector[0] = value.vector[1] = 0.0f;
		sscanf(string, "%g %g", &value.vector[0], &value.vector[1]);
		break;
	case DVAR_TYPE_FLOAT_3:
	case DVAR_TYPE_FLOAT_3_COLOR:
		value.vector[0] = value.vector[1] = value.vector[2] = 0.0f;
		sscanf(string, *string == '(' ? "( %g, %g, %g )" : "%g %g %g",
		       &value.vector[0], &value.vector[1], &value.vector[2]);
		break;
	case DVAR_TYPE_FLOAT_4:
		value.vector[0] = value.vector[1] = value.vector[2] = value.vector[3] = 0.0f;
		sscanf(string, "%g %g %g %g", &value.vector[0], &value.vector[1], &value.vector[2], &value.vector[3]);
		break;
	case DVAR_TYPE_ENUM:
		value.integer = Dvar_StringToEnum(&domain, string);
		break;
	case DVAR_TYPE_STRING:
		value.string = string;
		break;
	case DVAR_TYPE_COLOR:
		Dvar_StringToColor(string, value.color);
		break;
	default:
		value.integer = 0;
		break;
	}
	return value;
}

// 825FC2F8  universal/dvar.cpp:720  Store 140313120
const char *Dvar_DisplayableValue(const dvar_t *dvar)
{
	return Dvar_ValueToString(dvar, dvar->current);
}

// 825FC3C8  universal/dvar.cpp:736  Store 140313100
const char *Dvar_DisplayableLatchedValue(const dvar_t *dvar)
{
	return Dvar_ValueToString(dvar, dvar->latched);
}

static int Dvar_VectorLength(unsigned char type)
{
	if (type == DVAR_TYPE_FLOAT_3_COLOR)
		return 3;
	if (type >= DVAR_TYPE_FLOAT_2 && type <= DVAR_TYPE_FLOAT_4)
		return type;
	return 0;
}

// 825FC4B8  universal/dvar.cpp:773  Store 140312DF0
DvarValue Dvar_ClampValueToDomain(unsigned char type, DvarValue value, DvarValue reset, DvarLimits domain)
{
	switch (type)
	{
	case DVAR_TYPE_BOOL:
		value.color[0] = value.color[0] != 0;
		break;
	case DVAR_TYPE_INT:
		if (value.integer < domain.integer.min)
			value.integer = domain.integer.min;
		else if (value.integer > domain.integer.max)
			value.integer = domain.integer.max;
		break;
	case DVAR_TYPE_ENUM:
		if (value.integer < 0 || value.integer >= domain.enumeration.stringCount)
			value.integer = reset.integer;
		break;
	default:
	{
		const int length = type == DVAR_TYPE_FLOAT ? 1 : Dvar_VectorLength(type);
		if (!length)
			break;
		// RGB clamps to [0,1] here even when ValueInDomain uses a different maximum.
		const float min = type == DVAR_TYPE_FLOAT_3_COLOR ? 0.0f : domain.value.min;
		const float max = type == DVAR_TYPE_FLOAT_3_COLOR ? 1.0f : domain.value.max;
		for (int i = 0; i < length; ++i)
		{
			if (value.vector[i] < min)
				value.vector[i] = min;
			else if (value.vector[i] > max)
				value.vector[i] = max;
		}
		break;
	}
	}
	return value;
}

// 825FC788  universal/dvar.cpp:838  Store 1403168B0
bool Dvar_ValueInDomain(unsigned char type, DvarValue value, DvarLimits domain)
{
	switch (type)
	{
	case DVAR_TYPE_BOOL:
	case DVAR_TYPE_STRING:
	case DVAR_TYPE_COLOR:
		return true;
	case DVAR_TYPE_INT:
		return value.integer >= domain.integer.min && value.integer <= domain.integer.max;
	case DVAR_TYPE_ENUM:
		return value.integer == 0 || (value.integer > 0 && value.integer < domain.enumeration.stringCount);
	case DVAR_TYPE_FLOAT:
		return !(value.value < domain.value.min || value.value > domain.value.max);
	default:
	{
		const int length = Dvar_VectorLength(type);
		if (!length)
			return false;
		const float min = type == DVAR_TYPE_FLOAT_3_COLOR ? 0.0f : domain.value.min;
		for (int i = 0; i < length; ++i)
			if (value.vector[i] < min || value.vector[i] > domain.value.max)
				return false;
		return true;
	}
	}
}

// 825FD028  universal/dvar.cpp:1039  Store 140316E10
int Dvar_ValuesEqual(unsigned char type, DvarValue a, DvarValue b)
{
	switch (type)
	{
	case DVAR_TYPE_BOOL:
		return a.color[0] == b.color[0];  // compare the raw bytes
	case DVAR_TYPE_INT:
	case DVAR_TYPE_ENUM:
	case DVAR_TYPE_COLOR:
		return a.unsignedInt == b.unsignedInt;
	case DVAR_TYPE_STRING:
		return !strcmp(a.string, b.string);
	case DVAR_TYPE_FLOAT:
		return a.value == b.value;
	default:
	{
		const int length = Dvar_VectorLength(type);
		for (int i = 0; i < length; ++i)
			if (a.vector[i] != b.vector[i])
				return false;
		return length != 0;
	}
	}
}

// The Store only touches the active lanes for vectors. Scalars copy the whole union.
static void Dvar_CopyNumericValue(unsigned char type, DvarValue *dest, const DvarValue &value)
{
	const int length = Dvar_VectorLength(type);
	if (length)
	{
		for (int i = 0; i < length; ++i)
			dest->vector[i] = value.vector[i];
	}
	else
		*dest = value;
}

// 825FD248  universal/dvar.cpp:1081  Store 140315C70
void Dvar_SetLatchedValue(dvar_t *dvar, DvarValue value)
{
	if (dvar->type != DVAR_TYPE_STRING)
	{
		Dvar_CopyNumericValue(dvar->type, &dvar->latched, value);
		return;
	}
	const char *old = dvar->latched.string;
	if (old == value.string)
		return;
	bool release = old && old != dvar->current.string && old != dvar->reset.string;
	dvar->latched.string = Dvar_ShareString(value.string, dvar->current.string, dvar->reset.string);
	if (release)
		FreeString(old);
}

static void Dvar_SetCurrentAndLatched(dvar_t *dvar, const DvarValue &value)
{
	if (dvar->type == DVAR_TYPE_STRING)
	{
		const char *old = dvar->current.string;
		if (old == value.string)
			return;
		bool release = old && old != dvar->latched.string && old != dvar->reset.string;
		DvarValue current;
		Dvar_AssignCurrentStringValue(dvar, &current, value.string);
		dvar->current.string = current.string;
		const char *latched = dvar->latched.string;
		if (latched && latched != current.string && latched != dvar->reset.string)
			FreeString(latched);
		dvar->latched.string = dvar->current.string;
		if (release)
			FreeString(old);
	}
	else
	{
		Dvar_CopyNumericValue(dvar->type, &dvar->current, value);
		Dvar_CopyNumericValue(dvar->type, &dvar->latched, value);
	}
}

bool Com_LogFileOpen();
bool Sys_IsMainThread();
void SV_WaitServer();
void Com_CheckError();
extern bool data_14056B160;
extern unsigned int *data_148956320;

// 825FD3E8  universal/dvar.cpp:1136  Store 140315EE0
void Dvar_SetVariant(dvar_t *dvar, DvarValue value, DvarSetSource source)
{
	Com_LogFileOpen();  // the call remains even though the Store omits the logging
	if (!Dvar_ValueInDomain(dvar->type, value, dvar->domain))
	{
		if (dvar->type != DVAR_TYPE_ENUM)
			return;
		value = dvar->reset;
	}
	if (dvar->domainFunc && !dvar->domainFunc(dvar, value))
		return;
	if (source == DVAR_SOURCE_EXTERNAL || source == DVAR_SOURCE_SCRIPT)
	{
		if (dvar->flags & 0x2800)
			return;
		if (source == DVAR_SOURCE_EXTERNAL && (dvar->flags & DVAR_CHEAT) && !data_14056B160)
			return;
		if (dvar->flags & 2)
		{
			Dvar_SetLatchedValue(dvar, value);
			return;
		}
	}

	unsigned int *modified = Dvar_ModifiedFlags();
	if (dvar->flags & ~modified[1])
	{
		if (!Sys_IsMainThread() || (dvar->flags & 0x1200))
			return;
		SV_WaitServer();
		Com_CheckError();
		*data_148956320 |= dvar->flags;
	}
	else
		*modified |= dvar->flags;

	if (Dvar_ValuesEqual(dvar->type, dvar->current, value))
	{
		Dvar_SetLatchedValue(dvar, dvar->current);
		return;
	}
	Dvar_SetCurrentAndLatched(dvar, value);
	dvar->modified = true;
}

// 825FDA80  universal/dvar.cpp:1335  Store 1403131B0
dvar_t *Dvar_FindMalleableVar(const char *dvarName)
{
	Dvar_LockRead();
	dvar_t *dvar = dvarHashTable[generateHashValue(dvarName)];
	while (dvar && I_stricmp(dvarName, dvar->name))
		dvar = dvar->hashNext;
	Dvar_UnlockRead();
	return dvar;
}

// 825FDB00  universal/dvar.cpp:1363  Store 1403132A0
const dvar_t *Dvar_FindVar(const char *dvarName)
{
	return Dvar_FindMalleableVar(dvarName);
}

// 825FDB08  universal/dvar.cpp:1369  Store 1403130D0
void Dvar_ClearModified(const dvar_t *dvar)
{
	const_cast<dvar_t *>(dvar)->modified = false;
}

// 825FDB80  universal/dvar.cpp:1376  Store 140315DD0
void Dvar_SetModified(const dvar_t *dvar)
{
	const_cast<dvar_t *>(dvar)->modified = true;
}

// 825FDDF0  universal/dvar.cpp:1406  Store 140313350
bool Dvar_GetBool(const char *dvarName)
{
	const dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	if (!dvar)
		return false;
	if (dvar->type == DVAR_TYPE_BOOL)
		return dvar->current.enabled;
	return atoi(dvar->current.string) != 0;
}

// 825FDEB0  universal/dvar.cpp:1422  Store 140313430
int Dvar_GetInt(const char *dvarName)
{
	const dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	if (!dvar)
		return 0;
	if (dvar->type == DVAR_TYPE_INT || dvar->type == DVAR_TYPE_ENUM)
		return dvar->current.integer;
	return atoi(dvar->current.string);
}

// 825FDF80  universal/dvar.cpp:1438  Store 140313390
float Dvar_GetFloat(const char *dvarName)
{
	const dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	if (!dvar)
		return 0.0f;
	if (dvar->type == DVAR_TYPE_FLOAT)
		return dvar->current.value;
	return (float)atof(dvar->current.string);
}

// 825FE100  universal/dvar.cpp:1472  Store 140313470
const char *Dvar_GetString(const char *dvarName)
{
	const dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	if (!dvar)
		return "";
	if (dvar->type == DVAR_TYPE_ENUM)
		return Dvar_EnumToString(dvar);
	return dvar->current.string;
}

// 825FE1B8  universal/dvar.cpp:1487  Store 140313590
const char *Dvar_GetVariantString(const char *dvarName)
{
	const dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	return dvar ? Dvar_ValueToString(dvar, dvar->current) : "";
}

// 825FE208  universal/dvar.cpp:1499  Store 1403135D0
void Dvar_GetVariantStringToBuffer(const char *dvarName, char *buffer, int length)
{
	const dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	if (!dvar)
		buffer[0] = 0;
	else
		Dvar_ValueToStringBuffer(dvar, dvar->current, buffer, length);
}

// 825FE2B8  universal/dvar.cpp:1517  Store 140313620
const char *Dvar_GetVariantStringWithDefault(const char *dvarName, const char *defaultValue)
{
	const dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	return dvar ? Dvar_ValueToString(dvar, dvar->current) : defaultValue;
}

// 825FE310  universal/dvar.cpp:1530  Store 1403134B0
void Dvar_GetUnpackedColor(const dvar_t *dvar, float *color)
{
	unsigned char bytes[4];
	if (dvar->type == DVAR_TYPE_COLOR)
	{
		for (int i = 0; i < 4; ++i)
			bytes[i] = dvar->current.color[i];
	}
	else
		Dvar_StringToColor(dvar->current.string, bytes);

	for (int i = 0; i < 4; ++i)
		color[i] = bytes[i] * (1.0f / 255.0f);
}

// 825FE440  universal/dvar.cpp:1548  Store 140313500
void Dvar_GetUnpackedColorByName(const char *dvarName, float *color)
{
	const dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	if (dvar)
		Dvar_GetUnpackedColor(dvar, color);
	else
		for (int i = 0; i < 4; ++i)
			color[i] = 1.0f;
}

// 825FE4B8  universal/dvar.cpp:1560  Store 140316230
void Dvar_Shutdown()
{
	Dvar_LockWrite();
	for (int i = 0; i < dvarCount; ++i)
	{
		dvar_t *dvar = &dvarPool[i];
		if (dvar->type == DVAR_TYPE_STRING)
		{
			// Values can share storage. Release each distinct allocation once, in Store order.
			if (dvar->current.string && dvar->current.string != dvar->latched.string &&
			    dvar->current.string != dvar->reset.string)
				FreeString(dvar->current.string);
			dvar->current.string = nullptr;
			if (dvar->reset.string && dvar->reset.string != dvar->latched.string)
				FreeString(dvar->reset.string);
			dvar->reset.string = nullptr;
			if (dvar->latched.string)
				FreeString(dvar->latched.string);
			dvar->latched.string = nullptr;
		}
		if (dvar->flags & DVAR_EXTERNAL)
			FreeString(dvar->name);
	}
	dvarCount = 0;
	isDvarSystemActive = false;
	*Dvar_ModifiedFlags() = 0;
	memset(dvarHashTable, 0, sizeof(dvarHashTable));
	Dvar_UnlockWrite();
}

// 825FE7B0  universal/dvar.cpp:1647  Store 1403167B0
void Dvar_UpdateResetValue(dvar_t *dvar, DvarValue value)
{
	if (dvar->type != DVAR_TYPE_STRING)
	{
		Dvar_CopyNumericValue(dvar->type, &dvar->reset, value);
		return;
	}
	const char *old = dvar->reset.string;
	if (old == value.string)
		return;
	bool release = old && old != dvar->current.string && old != dvar->latched.string;
	DvarValue reset;
	Dvar_AssignResetStringValue(dvar, &reset, value.string);
	dvar->reset.string = reset.string;
	if (release)
		FreeString(old);
}

// 825FE940  universal/dvar.cpp:1691  Store 140312DD0
void Dvar_ChangeResetValue(const dvar_t *dvar, DvarValue value)
{
	Dvar_UpdateResetValue(const_cast<dvar_t *>(dvar), value);
}

// 825FEC38  universal/dvar.cpp:1755  Store 140313C50
void Dvar_MakeExplicitType(dvar_t *dvar, const char *name, dvarType_t type, unsigned int flags,
                           DvarValue reset, DvarLimits domain)
{
	dvar->type = type;
	dvar->domain = domain;
	DvarValue value;
	if (flags & 0x2000)
		value = reset;
	else
	{
		value = Dvar_StringToValue(type, domain, dvar->current.string);
		value = Dvar_ClampValueToDomain(type, value, reset, domain);
	}

	// Hold a reference across destruction of the old latched and reset strings.
	bool temporary = dvar->type == DVAR_TYPE_STRING && value.string;
	if (temporary)
		value.string = CopyString(value.string);
	if (dvar->type != DVAR_TYPE_STRING && dvar->current.string &&
	    dvar->current.string != dvar->latched.string && dvar->current.string != dvar->reset.string)
		FreeString(dvar->current.string);
	dvar->current.string = nullptr;
	if (dvar->latched.string && dvar->latched.string != dvar->reset.string)
		FreeString(dvar->latched.string);
	dvar->latched.string = nullptr;
	if (dvar->reset.string)
		FreeString(dvar->reset.string);
	dvar->reset.string = nullptr;

	Dvar_UpdateResetValue(dvar, reset);
	Dvar_SetCurrentAndLatched(dvar, value);
	*Dvar_ModifiedFlags() |= flags;
	if (temporary)
		FreeString(value.string);
}

// 825FF000  universal/dvar.cpp:1869  Store 140314DE0
void Dvar_Reregister(dvar_t *dvar, const char *name, dvarType_t type, unsigned int flags, const DvarValue *value,
                     const DvarLimits *domain, const char *description)
{
	bool reset = false;
	if ((dvar->flags & DVAR_EXTERNAL) && !(flags & DVAR_EXTERNAL))
	{
		reset = (dvar->flags & DVAR_ARCHIVE) && ((flags & DVAR_CHEAT) || !(flags & DVAR_ARCHIVE));
		if (dvar->type != DVAR_TYPE_STRING)
		{
			// Store formats the latched value before releasing the old fields.
			dvar->current.string = CopyString(Dvar_ValueToString(dvar, dvar->latched));
			const char *latched = dvar->latched.string;
			if (latched && latched != dvar->current.string && latched != dvar->reset.string)
				FreeString(latched);
			dvar->latched.string = dvar->current.string;
			if (dvar->reset.string && dvar->reset.string != dvar->current.string)
				FreeString(dvar->reset.string);
			dvar->reset.string = nullptr;
			Dvar_AssignResetStringValue(dvar, &dvar->reset, Dvar_ValueToString(dvar, dvar->reset));
			dvar->type = DVAR_TYPE_STRING;
		}
		FreeString(dvar->name);
		dvar->flags &= ~DVAR_EXTERNAL;
		dvar->name = name;
		Dvar_MakeExplicitType(dvar, name, type, flags, *value, *domain);
	}
	if ((dvar->flags & DVAR_EXTERNAL) && dvar->type != type)
		Dvar_MakeExplicitType(dvar, name, type, flags, *value, *domain);

	if (reset)
	{
		dvar->flags = flags;
		Dvar_SetVariant(dvar, dvar->reset, DVAR_SOURCE_INTERNAL);
		Dvar_SetLatchedValue(dvar, dvar->reset);
	}
	else
		dvar->flags |= flags;
	if (dvar->flags & 2)
		Dvar_SetVariant(dvar, dvar->latched, DVAR_SOURCE_INTERNAL);
}

// 825FF288  universal/dvar.cpp:1939  Store 1403145B0
dvar_t *Dvar_RegisterNew(const char *name, dvarType_t type, unsigned int flags, const DvarValue *value,
                         const DvarLimits *domain, const char *description)
{
	Dvar_LockWrite();
	if (dvarCount >= 4096)
	{
		Dvar_UnlockWrite();
		Com_Error(ERR_FATAL, "Can't create dvar '%s': %i dvars already exist", name, 4096);
	}
	dvar_t *dvar = &dvarPool[dvarCount];
	sortedDvars[dvarCount++] = dvar;
	areDvarsSorted = false;
	dvar->type = type;
	dvar->name = (flags & DVAR_EXTERNAL) ? CopyString(name) : name;
	if (type == DVAR_TYPE_STRING)
	{
		const char *copy = CopyString(value->string);
		dvar->current.string = copy;
		dvar->latched.string = copy;
		dvar->reset.string = copy;
	}
	else
	{
		Dvar_CopyNumericValue(type, &dvar->current, *value);
		Dvar_CopyNumericValue(type, &dvar->latched, *value);
		Dvar_CopyNumericValue(type, &dvar->reset, *value);
	}
	dvar->modified = false;
	dvar->domainFunc = nullptr;
	dvar->flags = flags;
	dvar->domain = *domain;
	unsigned int hash = generateHashValue(name);
	dvar->hashNext = dvarHashTable[hash];
	dvarHashTable[hash] = dvar;
	Dvar_UnlockWrite();
	return dvar;
}

// 825FF590  universal/dvar.cpp:2036  Inlined into the Store's typed registrations.
static inline const dvar_t *Dvar_RegisterVariant(const char *name, dvarType_t type, unsigned int flags,
                                                const DvarValue &value, const DvarLimits &domain, const char *description)
{
	*Dvar_ModifiedFlags() |= flags;
	dvar_t *dvar = Dvar_FindMalleableVar(name);
	if (!dvar)
		return Dvar_RegisterNew(name, type, flags, &value, &domain, description);
	Dvar_Reregister(dvar, name, type, flags, &value, &domain, description);
	return dvar;
}

// 825FF6B8  universal/dvar.cpp:2062  Store 140313FB0
const dvar_t *Dvar_RegisterBool(const char *dvarName, bool value, unsigned int flags, const char *description)
{
	DvarValue dvarValue;
	dvarValue.integer = 0;
	dvarValue.enabled = value;
	DvarLimits domain;
	memset(&domain, 0, sizeof(domain));
	return Dvar_RegisterVariant(dvarName, DVAR_TYPE_BOOL, flags, dvarValue, domain, description);
}

// 825FF700  universal/dvar.cpp:2074  Store 1403144C0
const dvar_t *Dvar_RegisterInt(const char *dvarName, int value, int min, int max, unsigned int flags,
                               const char *description)
{
	DvarValue dvarValue;
	dvarValue.integer = value;
	DvarLimits domain;
	domain.integer = {min, max};
	return Dvar_RegisterVariant(dvarName, DVAR_TYPE_INT, flags, dvarValue, domain, description);
}

// 825FF790  universal/dvar.cpp:2087  Store 140314390
const dvar_t *Dvar_RegisterFloat(const char *dvarName, float value, float min, float max, unsigned int flags,
                                 const char *description)
{
	DvarValue dvarValue;
	dvarValue.value = value;
	DvarLimits domain;
	domain.value = {min, max};
	return Dvar_RegisterVariant(dvarName, DVAR_TYPE_FLOAT, flags, dvarValue, domain, description);
}

// 825FF838  universal/dvar.cpp:2100  Store 140314930
const dvar_t *Dvar_RegisterVec2(const char *name, float x, float y, float min, float max, unsigned int flags,
                                const char *description)
{
	DvarValue value;
	value.vector[0] = x;
	value.vector[1] = y;
	DvarLimits domain;
	domain.value = {min, max};
	return Dvar_RegisterVariant(name, DVAR_TYPE_FLOAT_2, flags, value, domain, description);
}

// 825FF8E0  universal/dvar.cpp:2114  Store 140314A50
const dvar_t *Dvar_RegisterVec3(const char *name, float x, float y, float z, float min, float max, unsigned int flags,
                                const char *description)
{
	DvarValue value;
	value.vector[0] = x;
	value.vector[1] = y;
	value.vector[2] = z;
	DvarLimits domain;
	domain.value = {min, max};
	return Dvar_RegisterVariant(name, DVAR_TYPE_FLOAT_3, flags, value, domain, description);
}

// 825FF9F0  universal/dvar.cpp:2130  Store 140314B80
const dvar_t *Dvar_RegisterVec3Color(const char *name, float r, float g, float b, float max, unsigned int flags,
                                     const char *description)
{
	DvarValue value;
	value.vector[0] = r;
	value.vector[1] = g;
	value.vector[2] = b;
	DvarLimits domain;
	domain.value = {0.0f, max};
	return Dvar_RegisterVariant(name, DVAR_TYPE_FLOAT_3_COLOR, flags, value, domain, description);
}

// 825FFB28  universal/dvar.cpp:2147  Store 140314CA0
const dvar_t *Dvar_RegisterVec4(const char *name, float x, float y, float z, float w, float min, float max,
                                unsigned int flags, const char *description)
{
	DvarValue value;
	value.vector[0] = x;
	value.vector[1] = y;
	value.vector[2] = z;
	value.vector[3] = w;
	DvarLimits domain;
	domain.value = {min, max};
	return Dvar_RegisterVariant(name, DVAR_TYPE_FLOAT_4, flags, value, domain, description);
}

// 825FFCF8  universal/dvar.cpp:2171  Store 140314860
const dvar_t *Dvar_RegisterString(const char *name, const char *string, unsigned int flags, const char *description)
{
	DvarValue value;
	value.string = string;
	DvarLimits domain;
	memset(&domain, 0, sizeof(domain));
	return Dvar_RegisterVariant(name, DVAR_TYPE_STRING, flags, value, domain, description);
}

// 825FFE18  universal/dvar.cpp:2190  Store 140314290
const dvar_t *Dvar_RegisterEnum(const char *name, const char **strings, int defaultIndex, unsigned int flags,
                                const char *description)
{
	DvarValue value;
	value.integer = defaultIndex;
	DvarLimits domain;
	domain.enumeration = {0, strings};
	while (strings[domain.enumeration.stringCount])
		++domain.enumeration.stringCount;
	return Dvar_RegisterVariant(name, DVAR_TYPE_ENUM, flags, value, domain, description);
}

// 825FFF28  universal/dvar.cpp:2207  Store 140314090
const dvar_t *Dvar_RegisterColor(const char *name, float r, float g, float b, float a, unsigned int flags,
                                 const char *description)
{
	DvarValue value;
	value.color[0] = Dvar_PackColorChannel(r, 0.001f);
	value.color[1] = Dvar_PackColorChannel(g, 0.001f);
	value.color[2] = Dvar_PackColorChannel(b, 0.001f);
	value.color[3] = Dvar_PackColorChannel(a, 0.001f);
	DvarLimits domain;
	memset(&domain, 0, sizeof(domain));
	return Dvar_RegisterVariant(name, DVAR_TYPE_COLOR, flags, value, domain, description);
}

// 82600060  universal/dvar.cpp:2223  Store 140315400
void Dvar_SetBoolFromSource(const dvar_t *dvar, bool enabled, DvarSetSource source)
{
	DvarValue value;
	if (dvar->type == DVAR_TYPE_BOOL)
		value.enabled = enabled;
	else
		value.string = enabled ? "1" : "0";
	Dvar_SetVariant(const_cast<dvar_t *>(dvar), value, source);
}

// 82600170  universal/dvar.cpp:2240  Store 140315C00
void Dvar_SetIntFromSource(const dvar_t *dvar, int integer, DvarSetSource source)
{
	DvarValue value;
	char buffer[32];
	if (dvar->type == DVAR_TYPE_INT || dvar->type == DVAR_TYPE_ENUM)
		value.integer = integer;
	else
	{
		Com_sprintf(buffer, sizeof(buffer), "%i", integer);
		value.string = buffer;
	}
	Dvar_SetVariant(const_cast<dvar_t *>(dvar), value, source);
}

// 82600290  universal/dvar.cpp:2263  Store 140315840
void Dvar_SetFloatFromSource(const dvar_t *dvar, float number, DvarSetSource source)
{
	DvarValue value;
	char buffer[32];
	if (dvar->type == DVAR_TYPE_FLOAT)
		value.value = number;
	else
	{
		Com_sprintf(buffer, sizeof(buffer), "%g", number);
		value.string = buffer;
	}
	Dvar_SetVariant(const_cast<dvar_t *>(dvar), value, source);
}

// 82600B30  universal/dvar.cpp:2407  Store 140315310
void Dvar_SetBool(const dvar_t *dvar, bool enabled)
{
	Dvar_SetBoolFromSource(dvar, enabled, DVAR_SOURCE_INTERNAL);
}

// 82600B38  universal/dvar.cpp:2413  Store 140315A40
void Dvar_SetInt(const dvar_t *dvar, int integer)
{
	Dvar_SetIntFromSource(dvar, integer, DVAR_SOURCE_INTERNAL);
}

// 82600B40  universal/dvar.cpp:2419  Store 140315700
void Dvar_SetFloat(const dvar_t *dvar, float number)
{
	Dvar_SetFloatFromSource(dvar, number, DVAR_SOURCE_INTERNAL);
}

// 82600B50  universal/dvar.cpp:2431  Store 140316190
void Dvar_SetVec3(const dvar_t *dvar, float x, float y, float z)
{
	DvarValue value;
	char buffer[96];
	if (dvar->type == DVAR_TYPE_FLOAT_3 || dvar->type == DVAR_TYPE_FLOAT_3_COLOR)
	{
		value.vector[0] = x;
		value.vector[1] = y;
		value.vector[2] = z;
	}
	else
	{
		Com_sprintf(buffer, sizeof(buffer), "%g %g %g", x, y, z);
		value.string = buffer;
	}
	Dvar_SetVariant(const_cast<dvar_t *>(dvar), value, DVAR_SOURCE_INTERNAL);
}

// 82600B60  universal/dvar.cpp:2443  Store 140315DE0
void Dvar_SetString(const dvar_t *dvar, const char *string)
{
	DvarValue value;
	char buffer[1024];
	if (dvar->type == DVAR_TYPE_STRING)
	{
		I_strncpyz(buffer, string, sizeof(buffer));
		value.string = buffer;
	}
	else
		value.integer = Dvar_StringToEnum(&dvar->domain, string);
	Dvar_SetVariant(const_cast<dvar_t *>(dvar), value, DVAR_SOURCE_INTERNAL);
}

// 82600B68  universal/dvar.cpp:2449  Store 140315450
void Dvar_SetColor(const dvar_t *dvar, float r, float g, float b, float a)
{
	DvarValue value;
	char buffer[128];
	if (dvar->type == DVAR_TYPE_COLOR)
	{
		value.color[0] = Dvar_PackColorChannel(r);
		value.color[1] = Dvar_PackColorChannel(g);
		value.color[2] = Dvar_PackColorChannel(b);
		value.color[3] = Dvar_PackColorChannel(a);
	}
	else
	{
		Com_sprintf(buffer, sizeof(buffer), "%g %g %g %g", r, g, b, a);
		value.string = buffer;
	}
	Dvar_SetVariant(const_cast<dvar_t *>(dvar), value, DVAR_SOURCE_INTERNAL);
}

// 82600B70  universal/dvar.cpp:2455  Store 1403159A0
void Dvar_SetFromStringFromSource(const dvar_t *dvar, const char *string, DvarSetSource source)
{
	char buffer[1024];
	I_strncpyz(buffer, string, sizeof(buffer));
	DvarValue value = Dvar_StringToValue(dvar->type, dvar->domain, buffer);
	if (dvar->type == DVAR_TYPE_ENUM && value.integer == DVAR_INVALID_ENUM)
		value = dvar->reset;
	Dvar_SetVariant(const_cast<dvar_t *>(dvar), value, source);
}

// 82600C80  universal/dvar.cpp:2473  Store 1403158C0
void Dvar_SetFromString(const dvar_t *dvar, const char *string)
{
	Dvar_SetFromStringFromSource(dvar, string, DVAR_SOURCE_INTERNAL);
}

// 82600C88  universal/dvar.cpp:2479  Store 140315360
void Dvar_SetBoolByName(const char *name, bool enabled)
{
	if (const dvar_t *dvar = Dvar_FindMalleableVar(name))
		Dvar_SetBool(dvar, enabled);
	else
		Dvar_RegisterString(name, enabled ? "1" : "0", DVAR_EXTERNAL, "External Dvar");
}

// 82600D10  universal/dvar.cpp:2491  Store 140315AA0
void Dvar_SetIntByName(const char *name, int integer)
{
	if (const dvar_t *dvar = Dvar_FindMalleableVar(name))
		Dvar_SetInt(dvar, integer);
	else
	{
		char buffer[32];
		Com_sprintf(buffer, sizeof(buffer), "%i", integer);
		Dvar_RegisterString(name, buffer, DVAR_EXTERNAL, "External Dvar");
	}
}

// 82600D90  universal/dvar.cpp:2509  Store 140315770
void Dvar_SetFloatByName(const char *name, float number)
{
	if (const dvar_t *dvar = Dvar_FindMalleableVar(name))
		Dvar_SetFloat(dvar, number);
	else
		Dvar_RegisterString(name, va("%g", number), DVAR_EXTERNAL, "External Dvar");
}

// 82600F68  universal/dvar.cpp:2558  Store 140315E40
void Dvar_SetStringByName(const char *name, const char *string)
{
	if (const dvar_t *dvar = Dvar_FindMalleableVar(name))
		Dvar_SetString(dvar, string);
	else
		Dvar_RegisterString(name, string, DVAR_EXTERNAL, "External Dvar");
}

// 82601160  universal/dvar.cpp:2582  Store 140315930
const dvar_t *Dvar_SetFromStringByNameFromSource(const char *name, const char *string, DvarSetSource source)
{
	const dvar_t *dvar = Dvar_FindMalleableVar(name);
	if (!dvar)
		return Dvar_RegisterString(name, string, DVAR_EXTERNAL, "External Dvar");
	Dvar_SetFromStringFromSource(dvar, string, source);
	return dvar;
}

// 826011C0  universal/dvar.cpp:2597  Store 1403158D0
void Dvar_SetFromStringByName(const char *name, const char *string)
{
	Dvar_SetFromStringByNameFromSource(name, string, DVAR_SOURCE_INTERNAL);
}

// 82602108  universal/dvar.cpp:2608  Store 140315600
void Dvar_SetCommand(const char *name, const char *string)
{
	const dvar_t *dvar = Dvar_SetFromStringByNameFromSource(name, string, DVAR_SOURCE_EXTERNAL);
	if (dvar && isLoadingAutoExecGlobalFlag)
	{
		dvar_t *var = const_cast<dvar_t *>(dvar);
		*Dvar_ModifiedFlags() |= 0x8000;
		var->flags |= 0x8000;
		Dvar_UpdateResetValue(var, var->current);
	}
}

// 82601228  universal/dvar.cpp:2643  Store 140312BA0
void Dvar_AddFlags(const dvar_t *dvar, int flags)
{
	*Dvar_ModifiedFlags() |= flags;
	const_cast<dvar_t *>(dvar)->flags |= flags;
}

// 826012C0  universal/dvar.cpp:2653  Store 140315080
void Dvar_Reset(const dvar_t *dvar, DvarSetSource source)
{
	Dvar_SetVariant(const_cast<dvar_t *>(dvar), dvar->reset, source);
}

// 826015B0  universal/dvar.cpp:2718  Store 140313700
void Dvar_Init()
{
	isDvarSystemActive = true;
	// The allowed-flags word follows modifiedFlags in the Store TLS block.
	Dvar_ModifiedFlags()[1] = ~0u;
	Dvar_AddCommands();
}

// 826015D0  universal/dvar.cpp:2741  Store 140315140
void Dvar_ResetScriptInfo()
{
	Dvar_LockRead();
	for (int i = 0; i < dvarCount; ++i)
		dvarPool[i].flags &= ~0x10u;
	Dvar_UnlockRead();
}

// 82601638  universal/dvar.cpp:2759  Store 140312BD0
bool Dvar_AnyLatchedValues()
{
	Dvar_LockRead();
	const int count = dvarCount;
	for (int i = 0; i < count; ++i)
	{
		dvar_t *dvar = &dvarPool[i];
		if (!Dvar_ValuesEqual(dvar->type, dvar->current, dvar->latched))
		{
			Dvar_UnlockRead();
			return true;
		}
	}
	Dvar_UnlockRead();
	return false;
}

static void Dvar_SaveString(MemoryFile *file, const char *s)
{
	int length = (int)strlen(s);
	if (length >= 1024)
		length = 1023;
	MemFile_WriteData(file, 4, &length);
	MemFile_WriteData(file, length, s);
}

// 826016C8  universal/dvar.cpp:2789  Store 1403151A0
void Dvar_SaveDvars(MemoryFile *file, unsigned int filter)
{
	Dvar_LockRead();
	for (dvar_t *head : dvarHashTable)
	{
		for (dvar_t *dvar = head; dvar; dvar = dvar->hashNext)
		{
			if (dvar->flags & filter)
			{
				Dvar_SaveString(file, dvar->name);
				Dvar_SaveString(file, Dvar_ValueToString(dvar, dvar->current));
			}
		}
	}
	int end = -1;
	MemFile_WriteData(file, sizeof(end), &end);
	Dvar_UnlockRead();
}

// 82601B38  universal/dvar.cpp:2910  Store 1403150A0
void Dvar_ResetDvars(unsigned int filter, DvarSetSource source)
{
	Dvar_LockRead();
	for (int i = 0; i < dvarCount; ++i)
		if (dvarPool[i].flags & filter)
			Dvar_Reset(&dvarPool[i], source);
	Dvar_UnlockRead();
}

// Store 1403156B0. A new validation callback can invalidate the existing setting.
void sub_1403156B0(dvar_t *dvar, bool (*validate)(const dvar_t *, DvarValue))
{
	dvar->domainFunc = validate;
	if (validate && !validate(dvar, dvar->current))
		Dvar_SetVariant(dvar, dvar->reset, DVAR_SOURCE_INTERNAL);
}

// Store 140313FA0. The outer command processor brackets execution with this switch.
void sub_140313FA0(bool enabled)
{
	data_14056B160 = enabled;
}

extern const unsigned int data_14056B170[29];
unsigned int sub_14001CAD0(const char *data, unsigned long long length, unsigned int initial);

// Store 140313730. Compare against the Store's original list of accepted codinfo names.
bool sub_140313730(const char *dvarName)
{
	char name[64];
	I_strncpyz(name, dvarName, sizeof(name));
	I_strlwr(name);
	const unsigned int crc = sub_14001CAD0(name, (int)strlen(name), 0);
	for (unsigned int accepted : data_14056B170)
		if (crc == accepted)
			return true;
	return false;
}

// 826018A8  universal/dvar.cpp:2838  Store 140313820
void Dvar_LoadDvarsAddFlags(MemoryFile *file, unsigned short flags)
{
	char name[1024], string[1024];
	for (;;)
	{
		int nameLength, valueLength;
		MemFile_ReadData(file, sizeof(nameLength), &nameLength);
		if (nameLength < 0)
			break;
		if (nameLength >= (int)sizeof(name))
			Com_Error(ERR_DROP, "SAVE_STRING_MAX_SIZE exceeded in save game");
		MemFile_ReadData(file, nameLength, name);
		name[nameLength] = 0;
		MemFile_ReadData(file, sizeof(valueLength), &valueLength);
		if (valueLength >= (int)sizeof(string))
			Com_Error(ERR_DROP, "SAVE_STRING_MAX_SIZE exceeded in save game");
		MemFile_ReadData(file, valueLength, string);
		string[valueLength] = 0;

		dvar_t *dvar = Dvar_FindMalleableVar(name);
		if ((flags & 0x10) && !(dvar && (dvar->flags & 0x10)) && !sub_140313730(name))
			continue;
		if (dvar)
		{
			DvarValue value = Dvar_StringToValue(dvar->type, dvar->domain, string);
			Dvar_SetVariant(dvar, value, DVAR_SOURCE_INTERNAL);
			Dvar_AddFlags(dvar, flags);
		}
		else
			Dvar_RegisterString(name, string, flags | DVAR_EXTERNAL, "External Dvar");
	}
}

// 82601A78  universal/dvar.cpp:2887  Store 140313810
void Dvar_LoadDvars(MemoryFile *file)
{
	Dvar_LoadDvarsAddFlags(file, 0);
}

// 82601AD8  universal/dvar.cpp:2895  Store 140313C40
void Dvar_LoadScriptInfo(MemoryFile *file)
{
	Dvar_LoadDvarsAddFlags(file, 0x10);
}
