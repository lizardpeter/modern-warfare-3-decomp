// gfx_d3d/rb_sky.cpp: the Store build's code, as far as it is reconstructed.
#include <windows.h>

#include <string.h>

#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_state.h"
#include "gfx_d3d/rb_backend.h"

// Store 1401B72B0  gfx_d3d (IW4 PC's RB_CalcSunSpriteSamples)
// How many samples the device counts for a 16 by 16 pixel square, by drawing one into a cleared depth buffer inside
// the first occlusion query: the scale for the sun's visible samples. 0 without the query, 256 if it fails.
unsigned int RB_CalcSunSpriteSamples()
{
	IDirect3DQuery9 *query = occlusionQueryArray[0].query[0];
	if (!query)
		return 0;
	if (data_14418F0CC)
		RB_EndTessSurface();
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->BeginScene(device);
	R_ClearScreen(gfxCmdBufState.prim.device, 2, colorWhite, 1.0f, 0, nullptr);  // D3DCLEAR_ZBUFFER
	++gfxCmdBufSourceState.constVersions[0x2A];
	memcpy(gfxCmdBufSourceState.consts[0x2A], colorWhite, sizeof(gfxCmdBufSourceState.consts[0x2A]));
	query->lpVtbl->Issue(query, 2);  // D3DISSUE_BEGIN
	R_Set2D(&gfxCmdBufSourceState);
	RB_DrawStretchPic(data_144431AE8, 0.0f, 0.0f, 16.0f, 16.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFF, 9);
	RB_EndTessSurface();
	query->lpVtbl->Issue(query, 1);  // D3DISSUE_END
	device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->EndScene(device);
	unsigned int samples;
	long hr;
	while ((hr = query->lpVtbl->GetData(query, &samples, sizeof(samples), 1)) == 1)  // D3DGETDATA_FLUSH; S_FALSE
		Sleep(1);
	return hr ? 0x100 : samples;
}
