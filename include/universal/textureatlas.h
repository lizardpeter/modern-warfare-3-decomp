#pragma once

void TextureAtlas_GetCoords_ByIndex(unsigned tileIndex, unsigned tilesWide, unsigned tilesHigh,
                                   float &s, float &width, float &t, float &height);
void TextureAtlas_GetCoords_ByIndex_Pow2Bits(unsigned tileIndex, unsigned tilesWidePow2Bits, unsigned tilesHighPow2Bits,
                                            float &s, float &width, float &t, float &height);
