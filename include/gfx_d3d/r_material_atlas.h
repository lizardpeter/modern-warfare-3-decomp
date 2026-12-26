// gfx_d3d/r_material.cpp: animated 2D texture atlases.
#pragma once

struct Material;

void Material_Process2DTextureCoordsForAtlasing(const Material *material, float *s0, float *s1, float *t0, float *t1);
void Material_GetDefault2DTextureCoordsForAtlasing(const Material *material, float *s0, float *s1, float *t0, float *t1);
void Material_SetTextureAtlasTime(unsigned int time);
