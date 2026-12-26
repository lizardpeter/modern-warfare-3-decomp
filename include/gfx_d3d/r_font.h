// gfx_d3d/r_font.h. The glyph layout is unchanged from the reference. The Store's
// four pointers in Font_s are eight bytes each.
#pragma once

struct Material;
struct Glyph
{
	unsigned short letter;
	char x0, y0;
	unsigned char dx, pixelWidth, pixelHeight;
	float s0, t0, s1, t1;
};

struct Font_s
{
	const char *fontName;
	int pixelHeight, glyphCount;
	Material *material;
	Material *glowMaterial;
	Glyph *glyphs;
};
static_assert(sizeof(Glyph) == 0x18 && __builtin_offsetof(Glyph, dx) == 4, "Store glyph stride and advance");
static_assert(sizeof(Font_s) == 0x28 && __builtin_offsetof(Font_s, glyphs) == 0x20, "Store font");

const Glyph *R_GetCharacterGlyph(Font_s *font, unsigned int letter);
int GetGlyphFromUTF8(const unsigned char *text, int *usedCount);
bool MakeUTF8NameSafeForAllLanguages(char *name, int nameSize);
unsigned int R_FontGetRandomLetter(Font_s *font, int seed);
Font_s *R_RegisterFont(const char *fontName, int imageTrack);
float R_NormalizedTextScale(Font_s *font, float scale);
int R_TextWidthModCase(const char *text, int maxChars, Font_s *font, int modCase);
int R_TextWidth(const char *text, int maxChars, Font_s *font);
int R_TextHeight(Font_s *font);
const char *R_TextLineWrapPositionModCase(const char *text, int maxChars, int width, Font_s *font, float scale, int modCase);
const char *R_TextLineWrapPosition(const char *text, int maxChars, int width, Font_s *font, float scale);
int R_ConsoleTextWidth(const char *buffer, int bufferSize, int firstChar, int charCount, Font_s *font);
