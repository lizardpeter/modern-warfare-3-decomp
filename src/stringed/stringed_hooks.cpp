// stringed/stringed_hooks.cpp. The Store build retains the reference's 15
// languages and legacy code pages, with fewer localization dvars.
#include "stringed/stringed_hooks.h"
#include "database/db_asset.h"
#include "gfx_d3d/r_font.h"
#include "qcommon/dvar.h"
#include "universal/q_shared.h"
#include <ctype.h>
#include <string.h>

char *va(const char *format, ...);

struct languageInfo_t
{
	const char *pszName;
	int bPresent;
};
static_assert(sizeof(languageInfo_t) == 16, "Store language table stride");

struct LanguageAlias
{
	const char *prefix;
	const char *name;
};
extern LanguageAlias data_1405690B0[5];
extern languageInfo_t g_languages[15];
extern int data_14881D690;
extern char data_14881D6C0[1024];
extern int data_14881DAC0;
extern char data_14881DAD0[10][1024];

// 8258B0C0  stringed/stringed_hooks.cpp:132  Store 1402CA3A0
int SEH_GetCurrentLanguage()
{
	return loc_language->current.integer;
}

// 8258B120  stringed/stringed_hooks.cpp:144  Store 1402CA550
void SEH_InitLanguage()
{
	loc_language = Dvar_RegisterInt("loc_language", data_14881D690, 0, 14, 0x2000, "Language");
	loc_forceEnglish = Dvar_RegisterBool("loc_forceEnglish", false, 3, "Force english localized strings");
	loc_translate = Dvar_RegisterBool("loc_translate", true, 2, "Enable translations");
	int language = SEH_GetCurrentLanguage();
	g_currentAsian = language >= 8 && language <= 12;
}

// 8258B220  stringed/stringed_hooks.cpp:224  Store 1402CB240
int SEH_VerifyLanguageSelection(int language)
{
	if (g_languages[language].bPresent)
		return language;
	for (int i = 0; i < 15; ++i)
	{
		int candidate = (language + i) % 15;
		if (g_languages[candidate].bPresent)
			return candidate;
	}
	return 0;
}

// 8258B340  stringed/stringed_hooks.cpp:322  Store 1402CB1F0
const char *SEH_StringEd_GetString(const char *reference)
{
	if (!loc_translate || !loc_translate->current.enabled || !reference[0] || !reference[1])
		return reference;
	LocalizeEntry *entry = DB_FindXAssetHeader(ASSET_TYPE_LOCALIZE_ENTRY, reference, 0).localize;
	return entry ? entry->value : nullptr;
}

// 8258B380  stringed/stringed_hooks.cpp:344  Store 1402CB170
const char *SEH_SafeTranslateString(const char *reference)
{
	const char *translation = SEH_StringEd_GetString(reference);
	if (translation)
		return translation;
	I_strncpyz(data_14881D6C0, reference, 1024);
	return data_14881D6C0;
}

// Store copy of SEH_GetLocalizedTokenReference is inlined in the message loop.
// A missing key formats its fallback even when LOCMSG_NOERR then returns null.
static bool LocalizeToken(char *token, msgLocErrType_t errorType)
{
	const char *localized = SEH_StringEd_GetString(token);
	if (!localized)
	{
		localized = va("%s", token);
		if (errorType == LOCMSG_NOERR)
			return false;
	}
	strcpy(token, localized);
	return true;
}

static bool IsMessageArgument(const char *text)
{
	return !strncmp(text, "&&", 2) && isdigit(text[2]);
}

// 8258B5F8  stringed/stringed_hooks.cpp:421  Store 1402CA610
const char *SEH_LocalizeTextMessage(const char *message, const char *, msgLocErrType_t errorType)
{
	data_14881DAC0 = (data_14881DAC0 + 1) % 10;
	char *result = data_14881DAD0[data_14881DAC0];
	memset(result, 0, 1024);
	char token[1024];
	char tail[1024];
	int length = 0;
	int pending = 0;
	int argument = 1;
	bool translate = true;
	bool allowArguments = true;
	bool restoreEscapes = false;
	while (*message)
	{
		const char *end = message;
		while (*end && (*end < 0x14 || *end > 0x16))
			++end;
		if (end != message)
		{
			int size = (int)(end - message);
			I_strncpyz(token, message, size + 1);
			if (translate)
			{
				if (!LocalizeToken(token, errorType))
					return nullptr;
				size = (int)strlen(token);
			}
			for (int i = 0; i < size - 2; ++i)
			{
				if (IsMessageArgument(token + i))
				{
					if (allowArguments)
						++pending;
					else
					{
						token[i] = 0x16;
						restoreEscapes = true;
					}
				}
			}
			if (pending > 0 && length > 0)
			{
				for (int i = 0; i < length - 2; ++i)
				{
					if (IsMessageArgument(result + i) && result[i + 2] - '0' == argument)
					{
						strcpy(tail, result + i + 3);
						result[i] = 0;
						strcpy(result + i, token);
						strcpy(result + i + size, tail);
						--pending;
						length += size - 3;
						break;
					}
				}
				++argument;
			}
			else
			{
				strcpy(result + length, token);
				length += size;
			}
		}
		message = end;
		if (*message == 0x14 || *message == 0x15)
		{
			translate = *message == 0x14;
			++message;
		}
		allowArguments = *message != 0x16;
		if (!allowArguments)
			++message;
	}
	if (restoreEscapes)
	{
		for (int i = 0; i < length; ++i)
			if (result[i] == 0x16)
				result[i] = '%';
	}
	return result;
}

// 8258BFF8  stringed/stringed_hooks.cpp:824  Store 1402CA1B0
unsigned int SEH_DecodeLetter(unsigned int firstChar, unsigned int secondChar, int *usedCount, int *isTrailingPunctuation)
{
	unsigned int lead = (unsigned char)firstChar;
	unsigned int trail = (unsigned char)secondChar;
	if (g_currentAsian)
	{
		unsigned int code = (lead << 8) | trail;
		bool valid = false;
		bool punctuation = false;
		switch (SEH_GetCurrentLanguage())
		{
		case 8: // Korean, KSC5601 Hangul
			valid = lead >= 0xB0 && lead <= 0xC8 && trail >= 0xA1 && trail <= 0xFE;
			break;
		case 9: // Taiwanese, Big5
			valid = ((lead >= 0xA1 && lead <= 0xC6) || (lead >= 0xC9 && lead <= 0xF9)) &&
			        ((trail >= 0x40 && trail <= 0x7E) || (trail >= 0xA1 && trail <= 0xFE));
			punctuation = code >= 0xA140 && code <= 0xA153;
			break;
		case 10: // Japanese, Shift JIS
			valid = ((lead >= 0x81 && lead <= 0x9F) || (lead >= 0xE0 && lead <= 0xEF)) &&
			        ((trail >= 0x40 && trail <= 0x7E) || (trail >= 0x80 && trail <= 0xFC));
			punctuation = code >= 0x8140 && code <= 0x8151;
			break;
		case 11: // Chinese, GB
			valid = lead >= 0x81 && lead <= 0xFE && trail >= 0x41 && trail <= 0xFE;
			punctuation = code >= 0x8141 && code <= 0x814D;
			break;
		}
		if (valid)
		{
			*usedCount = 2;
			if (isTrailingPunctuation)
				*isTrailingPunctuation = punctuation;
			return code;
		}
	}

	*usedCount = 1;
	if (isTrailingPunctuation)
		*isTrailingPunctuation = lead == '!' || lead == ',' || lead == '.' || lead == ':' || lead == ';' || lead == '?';
	return lead;
}

// The Store byte conversions are not inverses. Preserve the exceptional pairs,
// the unconverted English high bytes, and even the Russian 0xBE -> 0xBD in both directions.
static unsigned int UppercaseByte(unsigned int c, int language)
{
	switch (language)
	{
	case 0:
		return c;
	case 6: // Russian
		switch (c)
		{
		case 0x83: return 0x81;
		case 0x9A: case 0x9C: case 0x9D: case 0x9E: case 0x9F:
		case 0xB8: case 0xBA: case 0xBF: return c - 0x10;
		case 0xA2: case 0xB3: case 0xBE: return c - 1;
		case 0xB4: return 0xA5;
		case 0xBC: return 0xA3;
		default: return c >= 0xE0 ? c - 0x20 : c;
		}
	case 7: // Polish
		switch (c)
		{
		case 0x9A: case 0x9C: case 0x9D: case 0x9E: case 0x9F:
		case 0xB3: case 0xBA: case 0xBF: return c - 0x10;
		case 0xB9: return 0xA5;
		default: return (c >= 0xE0 && c <= 0xFE && c != 0xF7) ? c - 0x20 : c;
		}
	default:
		if (c == 0x8A || c == 0x8C || c == 0x8D)
			return c + 0x10;
		if (c == 0xFF)
			return 0x9F;
		return c >= 0xE0 && c <= 0xFD ? c - 0x20 : c;
	}
}

static unsigned int LowercaseByte(unsigned int c, int language)
{
	switch (language)
	{
	case 0:
		return c;
	case 6:
		switch (c)
		{
		case 0x81: return 0x83;
		case 0x8A: case 0x8C: case 0x8D: case 0x8E: case 0x8F:
		case 0xA8: case 0xAA: case 0xAF: return c + 0x10;
		case 0xA1: case 0xB2: return c + 1;
		case 0xA3: return 0xBC;
		case 0xA5: return 0xB4;
		case 0xBE: return 0xBD;
		default: return c >= 0xC0 && c <= 0xDF ? c + 0x20 : c;
		}
	case 7:
		switch (c)
		{
		case 0x8A: case 0x8C: case 0x8D: case 0x8E: case 0x8F:
		case 0xA3: case 0xAA: case 0xAF: return c + 0x10;
		case 0xA5: return 0xB9;
		case 0xBC: return 0xB3;
		default: return (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? c + 0x20 : c;
		}
	default:
		if (c == 0x9A || c == 0x9C || c == 0x9D)
			return c - 0x10;
		if (c == 0x9F)
			return 0xFF;
		return c >= 0xC0 && c <= 0xDD ? c + 0x20 : c;
	}
}

// 8258C238  stringed/stringed_hooks.cpp:914  Store 1402CAB80
unsigned int SEH_ReadCharFromStringModCase(const char **text, int *isTrailingPunctuation, int modCase)
{
	unsigned int c = SEH_ReadCharFromString(text, isTrailingPunctuation);
	if (g_currentAsian)
		return c;
	if (modCase == 1)
		return c < 128 ? toupper(c) : UppercaseByte(c, SEH_GetCurrentLanguage());
	if (modCase == 2)
		return c < 128 ? tolower(c) : LowercaseByte(c, SEH_GetCurrentLanguage());
	return c;
}

// 8258C6A0  stringed/stringed_hooks.cpp:1126  Store 1402CAB50
unsigned int SEH_ReadCharFromString(const char **text, int *isTrailingPunctuation)
{
	int usedCount;
	unsigned int c = SEH_DecodeLetter((*text)[0], (*text)[1], &usedCount, isTrailingPunctuation);
	*text += usedCount;
	return c;
}

// 8258C6F0  stringed/stringed_hooks.cpp:1155  Store 1402CA9F0
int SEH_PrintStrlen(const char *string)
{
	int length = 0;
	if (string)
	{
		while (*string)
		{
			unsigned int c = SEH_ReadCharFromString(&string, nullptr);
			if (c == '^' && *string >= '0' && *string <= ';')
				++string;
			else if (c != '\r' && c != '\n')
				++length;
		}
	}
	return length;
}

// 8258BF58  stringed/stringed_hooks.cpp:1200  Store 1402CA530
const char *SEH_GetLanguageName(int language)
{
	return g_languages[(unsigned int)language < 15 ? language : 0].pszName;
}

// 8258BF88  stringed/stringed_hooks.cpp:1217  Store 1402CA4B0
int SEH_GetLanguageIndexForName(const char *name, int *index)
{
	for (int i = 0; i < 15; ++i)
	{
		if (!I_stricmp(name, g_languages[i].pszName))
		{
			*index = i;
			return 1;
		}
	}
	*index = 0;
	return 0;
}

// Store 1402CA370  stringed/stringed_hooks.cpp. The caller advances even on an invalid glyph.
int sub_1402CA370(const unsigned char *text, int *usedCount)
{
	int glyph = GetGlyphFromUTF8(text, usedCount);
	if (glyph != -1)
		return glyph;
	*usedCount = 1;
	return 0;
}

// Store 1402CA3B0  stringed/stringed_hooks.cpp. Used by the cinematic path.
const char *sub_1402CA3B0()
{
	return SEH_GetLanguageName(SEH_GetCurrentLanguage());
}

// Store 1402CA3E0  stringed/stringed_hooks.cpp. Matches only the two-byte locale prefix.
int sub_1402CA3E0(const char *locale, int *index)
{
	char prefix[3];
	I_strncpyz(prefix, locale, sizeof(prefix));
	for (const LanguageAlias &alias : data_1405690B0)
	{
		if (!I_stricmp(prefix, alias.prefix))
			return SEH_GetLanguageIndexForName(alias.name, index);
	}
	*index = 0;
	return 0;
}
