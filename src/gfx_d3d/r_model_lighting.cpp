// gfx_d3d/r_model_lighting.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_model_lighting.h"

// Store 1401EA350  gfx_d3d/r_model_lighting.cpp (PC)
// A model's ground lighting (a GfxColor) as code constant 0x43: the colour doubled and squared, its alpha a quarter.
void sub_1401EA350(const unsigned int *groundLighting, GfxCmdBufSourceState *source)
{
	const unsigned char *color = (const unsigned char *)groundLighting;
	for (int i = 0; i < 3; ++i)
	{
		float scaled = (float)color[i] * (2.0f / 255.0f);
		source->consts[0x43][i] = scaled * scaled;
	}
	source->consts[0x43][3] = (float)color[3] * (1.0f / 1020.0f);
	++source->constVersions[0x43];
}

// Store 1401EA3C0  gfx_d3d/r_model_lighting.cpp:1008
// Where a lighting handle's 4 x 4 block is in the lighting texture (64 to a row, handles from 1): code constant 0x42.
void R_SetModelLightingCoordsForSource(unsigned int lightingHandle, GfxCmdBufSourceState *source)
{
	unsigned int entry = lightingHandle - 1;
	source->consts[0x42][0] = ((float)((entry & 0x3F) * 4) + 2.0f) * (1.0f / 256.0f);
	source->consts[0x42][1] = ((float)((entry >> 6) * 4) + 2.0f) * data_144440680;
	source->consts[0x42][2] = 0.5f;
	source->consts[0x42][3] = 1.0f;
	++source->constVersions[0x42];
}
