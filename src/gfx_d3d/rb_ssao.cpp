// Store PC screen-space ambient occlusion. The quality and debug fields are copied
// from these dvars to the view at 1401F9EFA through 1401F9F83.
#include "gfx_d3d/rb_ssao.h"
#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_rendertarget.h"
#include "qcommon/dvar.h"

#include <string.h>

// Store 1401B9690
void sub_1401B9690()
{
	r_ssao = Dvar_RegisterEnum("r_ssao", data_140557168, 1, 3, "Screen Space Ambient Occlusion mode");
	r_ssaoStrength = Dvar_RegisterFloat("r_ssaoStrength", 1.2f, 0.0f, 8.0f, 0x44,
		"Strength of Screen Space Ambient Occlusion effect");
	r_ssaoPower = Dvar_RegisterFloat("r_ssaoPower", 1.0f, 0.0f, 16.0f, 0x44, "Power curve applied to SSAO factor");
	r_ssaoBlurRadius = Dvar_RegisterFloat("r_ssaoBlurRadius", 1.0f, 0.0f, 16.0f, 0,
		"Apply gaussian blur with this radius to calculated SSAO values");
	r_ssaoDownsample = Dvar_RegisterBool("r_ssaoDownsample", true, 0,
		"Perform SSAO calculation on downsampled depth buffer");
	r_ssaoDebug = Dvar_RegisterEnum("r_ssaoDebug", data_140557188, 0, 0,
		"Render calculated or applied Screen Space Ambient Occlusion values");
}

// Store 1401B97D0
void sub_1401B97D0()
{
	if (data_1441909F0)
	{
		Image_Release(data_1441909F0);
		data_1441909F0 = nullptr;
	}
}

// Store 1401B8DB0
// The rotation texture stores half floats. The first discarded bit rounds the magnitude up,
// including ties. NaNs become 0xFE00, and underflow preserves the sign of zero.
unsigned short sub_1401B8DB0(float value)
{
	unsigned int bits;
	memcpy(&bits, &value, sizeof(bits));
	unsigned int sign = (bits >> 16) & 0x8000;
	unsigned int fraction = bits & 0x7FFFFF;
	int exponent = (bits >> 23) & 0xFF;
	if (exponent == 255 && fraction)
		return 0xFE00;
	exponent -= 112;
	if (exponent >= 31)
		return (unsigned short)(sign | 0x7C00);
	if (exponent <= 0)
	{
		int shift = 14 - exponent;
		if (shift > 24)
			return (unsigned short)sign;
		fraction |= 0x800000;
		return (unsigned short)(sign | ((fraction >> shift) + ((fraction >> (shift - 1)) & 1)));
	}
	return (unsigned short)((sign | (exponent << 10) | (fraction >> 13)) + ((fraction >> 12) & 1));
}

// Store 1401B9800
bool sub_1401B9800(const GfxViewInfo *viewInfo)
{
	return viewInfo->ssaoDownsample;
}

// Store 1401B9810
bool sub_1401B9810(const GfxViewInfo *viewInfo)
{
	return !viewInfo->isPIPScene && viewInfo->ssaoEnabled && data_14442F439;
}

// Store 1401B9290
// The pass name is still passed by both callers, though the timing markers are gone.
void sub_1401B9290(const GfxViewInfo *viewInfo, const char *name)
{
	(void)name;
	R_InitCmdBufSourceState(&gfxCmdBufSourceState, &viewInfo->input, 0);
	memset(gfxCmdBufState.vertexShaderConstState, 0,
		sizeof(gfxCmdBufState.vertexShaderConstState) + sizeof(gfxCmdBufState.pixelShaderConstState));
	R_SetRenderTargetSize(&gfxCmdBufSourceState, viewInfo->renderTargetId);
	R_SetRenderTarget(gfxCmdBufContext, viewInfo->renderTargetId);
	R_BeginView(&gfxCmdBufSourceState, viewInfo->sceneDef, viewInfo->viewParms);
	R_SetViewportStruct(&gfxCmdBufSourceState, &viewInfo->sceneViewport);
	R_Set2D(&gfxCmdBufSourceState);
	++gfxCmdBufSourceState.constVersions[12];
	gfxCmdBufSourceState.consts[12][0] = viewInfo->ssaoStrength;
	gfxCmdBufSourceState.consts[12][1] = viewInfo->ssaoPower;
	gfxCmdBufSourceState.consts[12][2] = 0.0f;
	gfxCmdBufSourceState.consts[12][3] = 0.0f;
	gfxCmdBufSourceState.codeImages[28] = data_144431AC8;
}

// Store 1401B91B0
// FloatZ debug display. When using half size depth, switch code image 16 for this draw alone.
void sub_1401B91B0(const GfxViewInfo *viewInfo)
{
	float width = (float)gfxCmdBufSourceState.renderTargetWidth;
	float height = (float)gfxCmdBufSourceState.renderTargetHeight;
	if (data_14418F0CC)
		RB_EndTessSurface();
	if (viewInfo->ssaoDownsample)
		gfxCmdBufSourceState.codeImages[16] = gfxRenderTargets[14].image;
	RB_DrawStretchPic(data_144431B88, 0.0f, 0.0f, width, height, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFF, 9);
	RB_EndTessSurface();
	if (viewInfo->ssaoDownsample)
		gfxCmdBufSourceState.codeImages[16] = gfxRenderTargets[5].image;
}

static bool RB_BlurSSAO(const GfxViewInfo *viewInfo)
{
	return viewInfo->ssaoBlurRadius > 0.0f && viewInfo->ssaoDebug != 2;
}

static void RB_SetSSAOTarget(int target)
{
	R_SetRenderTargetSize(&gfxCmdBufSourceState, target);
	R_SetRenderTarget(gfxCmdBufContext, target);
	R_Set2D(&gfxCmdBufSourceState);
}

// Store 1401B90F0
// Calculate on target 12. Debug mode 2 displays this result before any blur.
void sub_1401B90F0(const GfxViewInfo *viewInfo)
{
	RB_SetSSAOTarget(12);
	gfxCmdBufContext.source->codeImages[16] = gfxRenderTargets[14].image;
	RB_FullScreenFilter(data_144431C38[viewInfo->ssaoLowQuality ? 1 : 0]);
	gfxCmdBufContext.source->codeImages[16] = gfxRenderTargets[5].image;
	if (RB_BlurSSAO(viewInfo))
		RB_GaussianFilterImage(viewInfo->ssaoBlurRadius, 12, 13, viewInfo);
}

// Store 1401B8E80
// Composite the downsampled result with the resolved scene or display a debug texture.
void sub_1401B8E80(const GfxViewInfo *viewInfo)
{
	gfxCmdBufContext.source->codeImages[10] = gfxRenderTargets[4].image;
	gfxCmdBufContext.source->codeImages[29] = gfxRenderTargets[RB_BlurSSAO(viewInfo) ? 13 : 12].image;
	R_SetRenderSourceSize(&gfxCmdBufSourceState, &gfxRenderTargets[12]);
	RB_SetSSAOTarget(viewInfo->renderTargetId);
	switch (viewInfo->ssaoDebug)
	{
	case 1:
		sub_1401B91B0(viewInfo);
		break;
	case 2:
	case 3:
		RB_FullScreenFilter(data_144431C38[7]);
		break;
	case 4:
		RB_FullScreenFilter(data_144431C38[6]);
		break;
	default:
		RB_FullScreenFilter(data_144431C38[5]);
		break;
	}
}

// Store 1401B8F90
void sub_1401B8F90(const GfxViewInfo *viewInfo)
{
	sub_1401B9290(viewInfo, "SSAO Calc/Apply Downsampled");
	sub_1401B0120(gfxCmdBufContext, gfxRenderTargets[4].image);
	RB_SetSSAOTarget(14);
	RB_FullScreenFilter(data_144431C38[8]);
	sub_1401B90F0(viewInfo);
	sub_1401B8E80(viewInfo);
}

// Store 1401B9020
void sub_1401B9020(const GfxViewInfo *viewInfo)
{
	sub_1401B9290(viewInfo, "SSAO Calc/Apply Fullres");
	if (viewInfo->ssaoDebug == 1)
	{
		sub_1401B91B0(viewInfo);
		return;
	}
	RB_FullScreenFilter(data_144431C38[viewInfo->ssaoLowQuality ? 1 : 0]);
	sub_1401B0120(gfxCmdBufContext, gfxRenderTargets[4].image);
	gfxCmdBufContext.source->codeImages[10] = gfxRenderTargets[4].image;
	R_SetRenderSourceSize(&gfxCmdBufSourceState, &gfxRenderTargets[4]);
	if (viewInfo->ssaoDebug == 2)
		RB_FullScreenFilter(data_144431C38[4]);
	else if (viewInfo->ssaoDebug == 3 || viewInfo->ssaoDebug == 4)
		RB_FullScreenFilter(data_144431C38[3]);
	else
		RB_FullScreenFilter(data_144431C38[2]);
}
