// gfx_d3d/r_font.cpp. Code page translation, glyph metrics and text measurement.
#include "gfx_d3d/r_font.h"
#include "database/db_asset.h"
#include "stringed/stringed_hooks.h"
#include "universal/com_math.h"
#include "universal/q_shared.h"
#include <ctype.h>

struct UnicodeToCodePage
{
	unsigned char val;
	unsigned short unicode;
};
struct UnicodeToAsianCodePage
{
	unsigned short val;
	unsigned short unicode;
};
static_assert(sizeof(UnicodeToCodePage) == 4 && sizeof(UnicodeToAsianCodePage) == 4, "Store code page tables");

extern UnicodeToCodePage unicodeToDefault[256];
extern UnicodeToCodePage unicodeToRussian[256];
extern UnicodeToCodePage unicodeToPolish[256];
extern UnicodeToAsianCodePage unicodeToJapanese[0x1EEB];

// 8273EAB8  gfx_d3d/r_font.cpp:9526  Store 1401D9CF0
const Glyph *R_GetCharacterGlyph(Font_s *font, unsigned int letter)
{
	if (letter >= 32 && letter < 128)
		return &font->glyphs[letter - 32];

	int low = 96;
	int high = font->glyphCount - 1;
	while (low <= high)
	{
		int mid = (low + high) / 2;
		const Glyph *glyph = &font->glyphs[mid];
		if (glyph->letter == letter)
			return glyph;
		if (glyph->letter < letter)
			low = mid + 1;
		else
			high = mid - 1;
	}
	return &font->glyphs['.' - 32];
}

// Inlined searches in MakeUTF8NameSafeForAllLanguages. The single-byte
// table can map to zero, distinct from not finding the glyph.
template <class Entry>
static int FindCodePageValue(const Entry *table, int count, int glyph)
{
	int low = 0;
	int high = count - 1;
	while (low <= high)
	{
		int mid = (low + high) / 2;
		if (table[mid].unicode == glyph)
			return table[mid].val;
		if (table[mid].unicode < glyph)
			low = mid + 1;
		else
			high = mid - 1;
	}
	return -1;
}

// 8273EC78  gfx_d3d/r_font.cpp:9623  Store 1401D97C0
// Keep the original ORs with unmasked middle bytes and the last byte's
// seven-bit mask. The Store routine does not validate continuation prefixes.
int GetGlyphFromUTF8(const unsigned char *text, int *usedCount)
{
	*usedCount = 0;
	int lead = text[0];
	if (lead < 0x80)
	{
		*usedCount = 1;
		return lead;
	}
	if ((lead & 0xE0) == 0xC0)
	{
		int glyph = ((lead & 0x1F) << 6) | (text[1] & 0x7F);
		if (glyph >= 0x80)
		{
			*usedCount = 2;
			return glyph;
		}
	}
	else if ((lead & 0xF0) == 0xE0)
	{
		int glyph = ((lead & 0xF) << 12) | (text[1] << 6) | (text[2] & 0x7F);
		if (glyph >= 0x800 && (glyph < 0xD800 || glyph >= 0xE000))
		{
			*usedCount = 3;
			return glyph;
		}
	}
	else if ((lead & 0xF8) == 0xF0)
	{
		int glyph = ((lead & 0xF) << 18) | (text[1] << 12) | (text[2] << 6) | (text[3] & 0x7F);
		if (glyph >= 0x10000 && glyph < 0x10FFFF)
		{
			*usedCount = 4;
			return glyph;
		}
	}
	return -1;
}

// 8273EE18  gfx_d3d/r_font.cpp:9666  Store 1401D98B0
bool MakeUTF8NameSafeForAllLanguages(char *name, int nameSize)
{
	const int language = SEH_GetCurrentLanguage();
	const UnicodeToCodePage *table = language == 6 ? unicodeToRussian : language == 7 ? unicodeToPolish : unicodeToDefault;
	char converted[1024];
	bool hasLetter = false;
	int written = 0;
	const unsigned char *text = (const unsigned char *)name;
	while (*text && written < nameSize - 1)
	{
		int usedCount;
		int glyph = GetGlyphFromUTF8(text, &usedCount);
		if (glyph == -1)
			break;
		text += usedCount;
		int value = language == 10 ? FindCodePageValue(unicodeToJapanese, 0x1EEB, glyph)
		                           : FindCodePageValue(table, 256, glyph);
		if (value < 0 || (language == 10 && value == 0))
			value = '_';
		if (value != '_' && value != '.' && value != ' ')
			hasLetter = true;
		if (value > 0x100)
		{
			converted[written++] = (char)(value >> 8);
			if (written >= nameSize - 1)
				break;
		}
		converted[written++] = (char)value;
	}
	converted[written] = '\0';
	if (hasLetter)
		I_strncpyz(name, converted, nameSize);
	return hasLetter;
}

// 8273F270  gfx_d3d/r_font.cpp:9834  Store 1401D9CB0
unsigned int R_FontGetRandomLetter(Font_s *, int seed)
{
	return "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz1234567890"[(unsigned int)RandWithSeed(&seed) % 62];
}

// 8273F2E8  gfx_d3d/r_font.cpp:9897  Store 1401D9DB0
Font_s *R_RegisterFont(const char *fontName, int)
{
	return DB_FindXAssetHeader(ASSET_TYPE_FONT, fontName, 1).font;
}

// 8273F2F8  gfx_d3d/r_font.cpp:9919  Store 1401D9D90
float R_NormalizedTextScale(Font_s *font, float scale)
{
	return scale * 48.0f / font->pixelHeight;
}

// 8273F3D0  gfx_d3d/r_font.cpp:9933  Store 1401DA200
int R_TextWidthModCase(const char *text, int maxChars, Font_s *font, int modCase)
{
	if (maxChars <= 0)
		maxChars = 0x7FFFFFFF;
	int width = 0;
	int widest = 0;
	int count = 0;
	while (*text && count < maxChars)
	{
		unsigned int letter = SEH_ReadCharFromStringModCase(&text, nullptr, modCase);
		if (letter == '\r' || letter == '\n')
			width = 0;
		else if (letter == '^' && *text >= '0' && *text <= ';')
			++text;
		else
		{
			width += R_GetCharacterGlyph(font, letter)->dx;
			++count;
			if (width > widest)
				widest = width;
		}
	}
	return widest;
}

// 8273F5D8  gfx_d3d/r_font.cpp:9975  Store 1401DA130
int R_TextWidth(const char *text, int maxChars, Font_s *font)
{
	return R_TextWidthModCase(text, maxChars, font, 0);
}

// 8273F5E0  gfx_d3d/r_font.cpp:9981  Store 1401D9DD0
int R_TextHeight(Font_s *font)
{
	return font->pixelHeight;
}

static int InlineIconWidth(char size, Font_s *font)
{
	return ((size - 16) * font->pixelHeight + 16) / 32;
}

// 8273F678  gfx_d3d/r_font.cpp:9994  Store 1401D9F90
// The wrap limit counts source bytes, including color and icon escapes.
// At an exact fit the terminating zero still needs a byte.
const char *R_TextLineWrapPositionModCase(const char *text, int maxChars, int width, Font_s *font, float scale, int modCase)
{
	if (maxChars <= 0)
		maxChars = 0x7FFFFFFF;
	const char *start = text;
	const char *previous = nullptr;
	const char *split = nullptr;
	int pixels = 0;
	while (*text)
	{
		previous = text;
		unsigned int letter = SEH_ReadCharFromStringModCase(&text, nullptr, modCase);
		if (letter == '\r')
		{
			pixels = 0;
			continue;
		}
		if (letter == '\n')
			return text;
		if (letter == '^' && *text >= '0' && *text <= ';')
			++text;
		else if (letter == '^' && (*text == 1 || *text == 2))
		{
			if (font)
				pixels += InlineIconWidth(text[1], font);
			text += 4 + text[3];
			if (previous != start)
				split = previous;
		}
		else
		{
			if (font)
				pixels += R_GetCharacterGlyph(font, letter)->dx;
			if (previous != start && letter < 256 && isspace(letter))
				split = previous;
		}
		if (split && pixels * scale > width)
			return split;
		if (text - start > maxChars)
			return split ? split : previous;
	}
	if (text - start == maxChars)
		return split ? split : previous;
	return text;
}

// 8273F8E0  gfx_d3d/r_font.cpp:10061  Store 1401D9DE0
const char *R_TextLineWrapPosition(const char *text, int maxChars, int width, Font_s *font, float scale)
{
	return R_TextLineWrapPositionModCase(text, maxChars, width, font, scale, 0);
}

// 8273FB00  gfx_d3d/r_font.cpp:10122  Store 1401D9BB0
int R_ConsoleTextWidth(const char *buffer, int bufferSize, int firstChar, int charCount, Font_s *font)
{
	int mask = bufferSize - 1;
	int end = (firstChar + charCount) & mask;
	int width = 0;
	int pos = firstChar;
	while (pos != end)
	{
		int usedCount;
		unsigned int letter = SEH_DecodeLetter(buffer[pos], buffer[(pos + 1) & mask], &usedCount, nullptr);
		pos = (pos + usedCount) & mask;
		if (letter == '^' && buffer[pos] >= '0' && buffer[pos] <= ';')
			pos = (pos + 1) & mask;
		else if (letter == '^' && (buffer[pos] == 1 || buffer[pos] == 2))
		{
			width += InlineIconWidth(buffer[(pos + 1) & mask], font);
			pos = (pos + 4 + buffer[(pos + 3) & mask]) & mask;
		}
		else
			width += R_GetCharacterGlyph(font, letter)->dx;
	}
	return width;
}
