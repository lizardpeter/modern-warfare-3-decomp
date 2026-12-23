// gfx_d3d/r_cinematic.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_cinematic.h"

#include <string.h>

// Fills a movie plane's texture with one value.
static inline void R_Cinematic_ClearPlane(IDirect3DBaseTexture9 *texture, int height, int value)
{
	D3DLOCKED_RECT locked;
	if ((*(IDirect3DTexture9Vtbl **)texture)->LockRect(texture, 0, &locked, nullptr, 0x2000) < 0)  // D3DLOCK_DISCARD
		return;
	memset(locked.pBits, value, (long long)(locked.Pitch * height));
	(*(IDirect3DTexture9Vtbl **)texture)->UnlockRect(texture, 0);
}

// Store 1401C3980  gfx_d3d/r_cinematic.cpp (IW4 PC: R_Cinematic_EndLostDevice)
// After a device reset, a movie that is playing gets its textures again, black until its next frame, and goes on.
void R_Cinematic_EndLostDevice()
{
	Sys_EnterCriticalSection(0x18);
	if (data_1443DD728)
	{
		R_Cinematic_InitBinkTextures();
		R_Cinematic_ClearPlane(data_1443DD878, data_1443DD798, 0);
		R_Cinematic_ClearPlane(data_1443DD880, data_1443DD7A0, 0x80);
		R_Cinematic_ClearPlane(data_1443DD888, data_1443DD7A0, 0x80);
		if (data_1443DD890)
			R_Cinematic_ClearPlane(data_1443DD890, data_1443DD798, 0);
		data_1443DD8AC = data_1443DD8B4;
	}
	Sys_LeaveCriticalSection(0x18);
}
