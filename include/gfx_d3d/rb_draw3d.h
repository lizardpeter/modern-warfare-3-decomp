// gfx_d3d/rb_draw3d.h: drawing a view of the scene, as far as reconstructed.
#pragma once

#include "gfx_d3d/rb_backend.h"

// What draws into: on PC the device alone (GfxCmdBuf).
struct GfxCmdBuf
{
	IDirect3DDevice9 *device;
};

// An entry of the static model cache (as far as read).
struct GfxCachedSModel
{
	char unknown0[3];
	unsigned char allocLevel;  // how many vertices it has room for, an index into data_140499AB0
	int baseVertIndex;
};
static_assert(sizeof(GfxCachedSModel) == 8, "static model cache entry (Store)");
const GfxCachedSModel *sub_140202C30(unsigned short cachedIndex);  // by its index plus 1
extern const int data_140499AB0[];

extern const dvar_t *r_depthPrepass;  // 0 none; 1 or 2: which surfaces
void sub_1401B2630(const void *arg);
bool R_AnySunHasShadowMap(const GfxBackEndData *data);
void RB_SunShadowMaps(const GfxBackEndData *data, const GfxViewInfo *viewInfo);
void RB_SpotShadowMaps(const GfxBackEndData *data, const GfxViewInfo *viewInfo);
int RB_IsOpaqueReady();
int RB_IsEmissiveReady();
void R_InitContext(const GfxBackEndData *data, GfxCmdBuf *cmdBuf);
void sub_1401B01D0(int renderTargetId, const GfxViewInfo *viewInfo, GfxCmdBuf *cmdBuf, bool arg3);  // the depth prepass
float R_GetFarPlaneDist();
bool sub_140208E80(float *color, int clientIndex);  // R_GetClearColor
void RB_PIP_ClearViewportZ(float depth, int clientIndex);
void sub_1401D3D80(const GfxViewInfo *viewInfo, const GfxDrawList *drawList, GfxCmdBuf *cmdBuf);
void sub_1401D3F40(const GfxViewInfo *viewInfo, const GfxDrawList *drawList, GfxCmdBuf *cmdBuf, int arg3);
void sub_1401D3FE0(const GfxViewInfo *viewInfo, const GfxDrawList *drawList, GfxCmdBuf *cmdBuf);
void R_DrawEmissive(const GfxViewInfo *viewInfo, const GfxDrawList *drawList, GfxCmdBuf *cmdBuf);
bool sub_1401B9810(const GfxViewInfo *viewInfo);  // the view has ambient occlusion
bool sub_1401B9800(const GfxViewInfo *viewInfo);  // ... at half size
void sub_1401B8F90(const GfxViewInfo *viewInfo);
void sub_1401B9020(const GfxViewInfo *viewInfo);
void RB_StandardDrawCommands_PreDrawOcclusionQueriesAndSun(const GfxViewInfo *viewInfo);
void RB_DrawSun(int localClientNum);
void RB_DrawSunPostEffects(int localClientNum);
void R_BeginView(GfxCmdBufSourceState *source, const void *sceneDef, const void *viewParms);
void R_SetViewportStruct(GfxCmdBufSourceState *source, const GfxViewport *viewport);
void RB_StandardDrawCommands(GfxViewInfo *viewInfo);
void RB_DoResampleAndPostEffects(const GfxViewInfo *viewInfo, bool mainView);
void RB_DoResampleAndPostEffectsWithCutBox(GfxViewInfo *viewInfo, GfxViewport **viewports, int count);
void RB_ExecDisplayCmds(const GfxViewInfo *viewInfo);
void RB_StandardDrawCommandsCommon();

typedef void (*GfxDrawCallback)(const void *userData, GfxCmdBufContext context);
void R_DrawCall(GfxDrawCallback callback, const void *userData, GfxCmdBufSourceState *source,
	const void *sceneDef, const GfxViewParms *viewParms, GfxCmdBuf *cmdBuf);
void R_SetViewportValues(GfxCmdBufSourceState *source, int x, int y, int width, int height);
void R_DrawSunShadowMap(const GfxViewInfo *viewInfo, const GfxDrawList *drawList, unsigned int partitionIndex,
	GfxCmdBuf *cmdBuf);
void R_DrawSpotShadowMap(const GfxViewInfo *viewInfo, const GfxDrawList *drawList, unsigned int spotIndex,
	GfxCmdBuf *cmdBuf);
