// gfx_d3d/r_cinematic.h, as far as the reconstruction needs it.
#pragma once

#include "gfx_d3d/r_state.h"

extern void *data_1443DD728;                      // the movie being played (Bink's HBINK)
extern int data_1443DD798;                        // its luminance and alpha planes' height
extern int data_1443DD7A0;                        // its two chrominance planes' height
extern IDirect3DBaseTexture9 *data_1443DD878;     // the planes' textures: Y
extern IDirect3DBaseTexture9 *data_1443DD880;     // cR
extern IDirect3DBaseTexture9 *data_1443DD888;     // cB
extern IDirect3DBaseTexture9 *data_1443DD890;     // alpha, for a movie that has one
extern int data_1443DD8AC;                        // the playback's state, put aside in data_1443DD8B4 by
extern int data_1443DD8B4;                        // R_Cinematic_BeginLostDevice
void R_Cinematic_InitBinkTextures();
void R_Cinematic_EndLostDevice();
