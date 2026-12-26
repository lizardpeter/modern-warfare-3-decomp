#include "gfx_d3d/r_material_atlas.h"
#include "gfx_d3d/r_state.h"
#include "qcommon/dvar.h"
#include "universal/textureatlas.h"

extern const dvar_t *r_atlasAnimFPS;
extern unsigned int data_14443261C;  // rg.textureAtlasTime

// 82754A90  gfx_d3d/r_material.cpp:1879  Store 1401E6760
void Material_Process2DTextureCoordsForAtlasing(const Material *material, float *s0, float *s1, float *t0, float *t1)
{
	if (!material)
		return;

	unsigned columns = material->textureAtlasColumnCount;
	unsigned rows = material->textureAtlasRowCount;
	if ((columns == 1 && rows == 1) || !columns || !rows)
		return;

	int fps = r_atlasAnimFPS->current.integer;
	if (fps < 1)
		return;

	// The period is truncated to whole milliseconds before the time wraps.
	unsigned period = columns * rows * 1000 / fps;
	unsigned tile = (data_14443261C % period) * fps / 1000;
	float s, width, t, height;
	TextureAtlas_GetCoords_ByIndex(tile, columns, rows, s, width, t, height);
	*s0 = width * *s0 + s;
	*s1 = width * *s1 + s;
	*t0 = height * *t0 + t;
	*t1 = height * *t1 + t;
}

// 82754D50  gfx_d3d/r_material.cpp:1938  Store 1401E6560
void Material_GetDefault2DTextureCoordsForAtlasing(const Material *material, float *s0, float *s1, float *t0, float *t1)
{
	*s0 = 0.0f;
	*s1 = 1.0f;
	*t0 = 0.0f;
	*t1 = 1.0f;
	Material_Process2DTextureCoordsForAtlasing(material, s0, s1, t0, t1);
}

// 82754D78  gfx_d3d/r_material.cpp:1948  Store 1401E6D00
void Material_SetTextureAtlasTime(unsigned int time)
{
	data_14443261C = time;
}
