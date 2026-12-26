#include "universal/textureatlas.h"

// 82613028  universal/textureatlas.cpp:13  (inlined in the Store build)
static inline void TextureAtlasGetCoords(float row, float column, unsigned tilesWide, unsigned tilesHigh,
                                         float &s, float &width, float &t, float &height)
{
	width = 1.0f / (float)tilesWide;
	height = 1.0f / (float)tilesHigh;
	s = column * width;
	t = row * height;
}

// 82613088  universal/textureatlas.cpp:22  Store 14031D480
void TextureAtlas_GetCoords_ByIndex_Pow2Bits(unsigned tileIndex, unsigned tilesWidePow2Bits, unsigned tilesHighPow2Bits,
                                            float &s, float &width, float &t, float &height)
{
	// x64 SHL and SHR on a dword take only the low five bits of the shift count.
	unsigned tilesWide = 1u << (tilesWidePow2Bits & 31);
	unsigned tilesHigh = 1u << (tilesHighPow2Bits & 31);
	unsigned column = tileIndex & (tilesWide - 1);
	unsigned row = tileIndex >> (tilesWidePow2Bits & 31);
	TextureAtlasGetCoords((float)row, (float)column, tilesWide, tilesHigh, s, width, t, height);
}

// 82613318  universal/textureatlas.cpp:52  Store 14031D400
void TextureAtlas_GetCoords_ByIndex(unsigned tileIndex, unsigned tilesWide, unsigned tilesHigh,
                                   float &s, float &width, float &t, float &height)
{
	unsigned column = tileIndex % tilesWide;
	unsigned row = tileIndex / tilesWide;
	TextureAtlasGetCoords((float)row, (float)column, tilesWide, tilesHigh, s, width, t, height);
}
