// A CPU interpreter of Direct3D 9 shader models 2 and 3: what the converted shaders are compared with. Written from
// the instructions' documentation and sharing no code with the converter, so a rule one of them has wrong shows up as
// a difference. It runs four pixels (a 2x2 quad, for gradients) or four vertices together.
#pragma once

#include <stdint.h>

enum { SM3_LANES = 4 };

struct Sm3Textures
{
	// Samples s<slot>: coord is the instruction's coordinate (already divided by w for texldp), per lane.
	//	mode 0: the level from the quad's gradients plus bias; 1: the level in lod; 2: from the gradients given
	virtual void Sample(uint32_t slot, uint32_t kind, const float coord[SM3_LANES][4], int mode, const float *lod,
		const float ddx[SM3_LANES][4], const float ddy[SM3_LANES][4], float out[SM3_LANES][4]) = 0;
};

struct Sm3Run
{
	// what the program is given
	const uint32_t *tokens;
	uint32_t count;
	const float (*c)[4];
	const int (*i)[4];
	uint32_t b;
	float in[14][16][SM3_LANES][4];     // by usage and index
	float position[SM3_LANES][2];       // vPos
	float face;
	Sm3Textures *textures;

	// Errors of the inexact instructions: with a seed, each such result is moved by a random part of the error a GPU
	// may make in it (0: none). Runs with several seeds show how far a program's result can then move.
	uint32_t seed;

	// what it gives
	float out[14][16][SM3_LANES][4];    // vertex: by usage and index
	float color[4][SM3_LANES][4];
	float depth[SM3_LANES];
	bool killed[SM3_LANES];
	// The lane did what neither API defines: read a texture at NaN, or took a gradient in a branch the whole quad
	// isn't in. There is nothing to compare.
	bool undefined[SM3_LANES];
	const char *error;                  // a program the interpreter doesn't understand
};

bool Sm3_Interpret(Sm3Run *run);
