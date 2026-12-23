// gfx_d3d/r_model_lighting.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_model_lighting.h"
#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_init.h"

bool Dvar_GetBool(const char *dvarName);

// Store 1401B54D0  gfx_d3d (PC only)
// The pitches the light grid's colours are written with.
void sub_1401B54D0(int rowPitch, int slicePitch)
{
	data_1441904C8 = rowPitch;
	data_1441904CC = slicePitch - 3 * rowPitch;
}

// Store 1401E8E20  gfx_d3d/r_model_lighting.cpp (IW4 PC's RB_PatchModelLighting)
// Writes the frame's new model lighting into the volume texture, a 4 x 4 x 4 box of texels per model, 64 models
// across: one colour, or the light grid's (sub_1401B2930). With r_altModelLightingUpdate a system memory copy is
// written, with each box marked dirty, and uploaded afterwards.
void RB_PatchModelLighting(const GfxModelLightingPatch *patchList, unsigned int patchCount)
{
	if (!patchCount)
		return;
	bool altUpdate = Dvar_GetBool("r_altModelLightingUpdate");
	D3DBOX box;
	GfxImage *const *image;
	unsigned int lockFlags;
	if (altUpdate)
	{
		image = &data_1444406A0;
		lockFlags = 0x8000;  // D3DLOCK_NO_DIRTY_UPDATE
		box.Front = 0;
		box.Back = 4;
	}
	else
	{
		image = &data_144440698;
		lockFlags = 0;
	}
	GfxImage *locked = *image;
	(*(IDirect3DVolumeTexture9Vtbl **)locked->texture)->LockBox(locked->texture, 0, &data_144440728, nullptr, lockFlags);
	int texel = 0;
	for (int z = 0; z < 4; ++z)
	{
		for (int y = 0; y < 4; ++y)
		{
			for (int x = 0; x < 4; ++x)
				data_144436490[texel++] = z * data_144440728.SlicePitch + y * data_144440728.RowPitch + x * 4;
		}
	}
	sub_1401B54D0(data_144440728.RowPitch, data_144440728.SlicePitch);
	for (unsigned int i = 0; i < patchCount; ++i)
	{
		const GfxModelLightingPatch *patch = &patchList[i];
		unsigned int left = (patch->modelLightingIndex & 0x3F) * 4;
		unsigned int top = (patch->modelLightingIndex >> 6) * 4;
		if (altUpdate)
		{
			box.Left = left;
			box.Top = top;
			box.Right = left + 4;
			box.Bottom = top + 4;
			(*(IDirect3DVolumeTexture9Vtbl **)locked->texture)->AddDirtyBox(locked->texture, &box);
		}
		unsigned char *texels = (unsigned char *)data_144440728.pBits + (data_144440728.RowPitch * top + left * 4);
		if (patch->colorsCount)
		{
			sub_1401B2930(patch, texels);
		}
		else
		{
			for (int j = 0; j < 64; ++j)
				*(unsigned int *)(texels + data_144436490[j]) = patch->groundLighting;
		}
	}
	(*(IDirect3DVolumeTexture9Vtbl **)locked->texture)->UnlockBox(locked->texture, 0);
	data_144440728.pBits = nullptr;
	if (altUpdate)
	{
		IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
		device->lpVtbl->UpdateTexture(device, locked->texture, data_144440698->texture);
	}
}

// Store 1401E9E40  gfx_d3d/r_model_lighting.cpp:1459 (the PC version)
// The model lighting's volume texture, 256 x height x 4 texels: a dynamic one, or with r_altModelLightingUpdate one in
// the default pool with a system memory copy.
void R_InitModelLightingImage()
{
	bool altUpdate = Dvar_GetBool("r_altModelLightingUpdate");
	data_144440698 = Image_AllocProg(10, 4, 1);  // $model_lighting
	if (altUpdate)
	{
		Image_Setup(data_144440698, 0x100, data_144440690, 4, 0x1020002, 0x15, "<model lighting>");  // D3DFMT_A8R8G8B8
		data_1444406A0 = Image_AllocProg(11, 4, 1);  // $model_lighting1
		Image_Setup(data_1444406A0, 0x100, data_144440690, 4, 0x4020002, 0x15, "<model lighting>");
	}
	else
	{
		Image_Setup(data_144440698, 0x100, data_144440690, 4, 0x20002, 0x15, "<model lighting>");
		data_1444406A0 = nullptr;
	}
	data_1444406A8 = data_144440698;
}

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
