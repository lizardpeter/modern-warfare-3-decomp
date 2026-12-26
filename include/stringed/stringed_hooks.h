// stringed/stringed_hooks.h, the Store's language and text functions.
#pragma once

struct dvar_t;
extern const dvar_t *loc_language;
extern const dvar_t *loc_forceEnglish;
extern const dvar_t *loc_translate;
extern int g_currentAsian;

int SEH_GetCurrentLanguage();
void SEH_InitLanguage();
int SEH_VerifyLanguageSelection(int language);
const char *SEH_StringEd_GetString(const char *reference);
const char *SEH_SafeTranslateString(const char *reference);
enum msgLocErrType_t
{
	LOCMSG_SAFE,
	LOCMSG_NOERR,
};
const char *SEH_LocalizeTextMessage(const char *message, const char *messageType, msgLocErrType_t errorType);
unsigned int SEH_DecodeLetter(unsigned int firstChar, unsigned int secondChar, int *usedCount, int *isTrailingPunctuation);
unsigned int SEH_ReadCharFromStringModCase(const char **text, int *isTrailingPunctuation, int modCase);
unsigned int SEH_ReadCharFromString(const char **text, int *isTrailingPunctuation);
int SEH_PrintStrlen(const char *string);
const char *SEH_GetLanguageName(int language);
int SEH_GetLanguageIndexForName(const char *name, int *index);

int sub_1402CA370(const unsigned char *text, int *usedCount);
const char *sub_1402CA3B0();
int sub_1402CA3E0(const char *locale, int *index);
