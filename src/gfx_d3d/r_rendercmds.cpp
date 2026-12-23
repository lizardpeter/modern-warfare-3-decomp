// gfx_d3d/r_rendercmds.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/rb_backend.h"

static inline void R_ShutdownMesh(GfxMeshData *mesh)
{
	sub_14030D600(mesh->indices);
	if (mesh->vbBuffer)
		R_ReleaseAndClear(mesh->vbBuffer);
}

// Store 1401F52B0  gfx_d3d/r_rendercmds.cpp (IW4 PC: R_ShutdownRenderBuffers)
// Frees the meshes R_InitRenderBuffers makes: both frames' and the front end's. The pointers to the freed indices stay.
void R_ShutdownRenderBuffers()
{
	for (int i = 0; i < 2; ++i)
	{
		GfxBackEndData *data = &data_144440C00[i];
		data->endFence = nullptr;
		data->preTessIb = nullptr;
		R_ShutdownMesh(&data->mesh[1]);
		R_ShutdownMesh(&data->mesh[0]);
		R_ShutdownMesh(&data->mesh[2]);
		R_ShutdownMesh(&data->mesh[3]);
		R_ShutdownMesh(&data->mesh[4]);
	}
	dx.swapFence = nullptr;
	for (int i = 0; i < 4; ++i)
		R_ShutdownMesh(&data_1444361E0[i].mesh);
	for (int i = 0; i < 4; ++i)
		R_ShutdownMesh(&data_1444362E0[i]);
	for (int i = 0; i < 2; ++i)
		R_ShutdownMesh(&data_1444363A0[i]);
	sub_1401C2B80(data_14419D0E0);
}
