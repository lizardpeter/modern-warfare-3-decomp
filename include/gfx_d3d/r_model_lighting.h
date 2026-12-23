// gfx_d3d/r_model_lighting.h: the model lighting volume texture, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_state.h"

// One model's new lighting (IW4 PC's GfxModelLightingPatch), as far as read here; sub_1401B2930 reads the rest.
struct GfxModelLightingPatch
{
	unsigned short modelLightingIndex;
	unsigned char primaryLightWeight;
	unsigned char colorsCount;      // 0: one colour for the whole box
	unsigned int groundLighting;    // that colour, as a texel
	char unknown8[0x50 - 8];
};
static_assert(__builtin_offsetof(GfxModelLightingPatch, groundLighting) == 4, "groundLighting (Store)");
static_assert(sizeof(GfxModelLightingPatch) == 0x50, "GfxModelLightingPatch (Store)");

extern unsigned int data_144440690;    // modelLightGlob.imageHeight
extern GfxImage *data_144440698;       // modelLightGlob.image
extern GfxImage *data_1444406A0;       // its system memory copy, with r_altModelLightingUpdate
extern GfxImage *data_1444406A8;       // the image the shaders use
extern D3DLOCKED_BOX data_144440728;   // the image's lock while patching
extern int data_144436490[64];         // byte offsets of a 4 x 4 x 4 box's texels under that lock
extern int data_1441904C8;             // the lock's row pitch
extern int data_1441904CC;             // from a slice's last row to the next slice's first

extern float data_144440680;           // modelLightGlob: 1 over the lighting texture's height

void sub_1401B54D0(int rowPitch, int slicePitch);
void sub_1401B2930(const GfxModelLightingPatch *patch, unsigned char *texels);
void RB_PatchModelLighting(const GfxModelLightingPatch *patchList, unsigned int patchCount);
void R_InitModelLightingImage();
void sub_1401EA350(const unsigned int *groundLighting, GfxCmdBufSourceState *source);
void R_SetModelLightingCoordsForSource(unsigned int lightingHandle, GfxCmdBufSourceState *source);
