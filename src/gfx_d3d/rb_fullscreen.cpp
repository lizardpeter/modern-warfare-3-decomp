#include "gfx_d3d/rb_ssao.h"

// 8277F500  gfx_d3d/r_state.cpp:1927  Store 140200870
void R_SetRenderSourceSize(GfxCmdBufSourceState *source, const GfxRenderTarget *target)
{
	float width = (float)target->width;
	float height = (float)target->height;
	source->consts[28][0] = width;
	source->consts[28][1] = height;
	source->consts[28][2] = 1.0f / width;
	source->consts[28][3] = 1.0f / height;
	++source->constVersions[28];
}

// 82792D80  gfx_d3d/rb_backend.cpp:442  Store 1401A9610
void RB_DrawFullScreenColoredQuad(Material *material, float s0, float t0, float s1, float t1, unsigned int color)
{
	if (data_14418F0CC)
		RB_EndTessSurface();
	R_Set2D(&gfxCmdBufSourceState);
	RB_DrawStretchPic(material, 0.0f, 0.0f, (float)gfxCmdBufSourceState.renderTargetWidth,
		(float)gfxCmdBufSourceState.renderTargetHeight, s0, t0, s1, t1, color, 9);
	RB_EndTessSurface();
}

// 82793000  gfx_d3d/rb_backend.cpp:542  Store 1401AC0F0
void RB_FullScreenFilter(Material *material)
{
	float *bounds = gfxCmdBufSourceState.consts[62];
	if (bounds[0] != 0.0f || bounds[1] != 0.0f || bounds[2] != 1.0f || bounds[3] != 1.0f)
	{
		bounds[0] = 0.0f;
		bounds[1] = 0.0f;
		bounds[2] = 1.0f;
		bounds[3] = 1.0f;
		++gfxCmdBufSourceState.constVersions[62];
	}
	RB_DrawFullScreenColoredQuad(material, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFF);
}
