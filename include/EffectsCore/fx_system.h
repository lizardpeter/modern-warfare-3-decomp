// EffectsCore/fx_system.h: the effects system, as far as the reconstruction reads it (the Store's x64 layouts; the reference's
// have the same fields in the same order).
#pragma once

struct Material;
struct GfxCodeSurfGlob;

struct FxElemDef
{
	int flags;  // 0xC0: what an element moves with once it is there: 0 the world, 0x40 where it was spawned, 0x80 its effect,
	            // 0xC0 its effect with an offset
	char unknown4[0x120 - 0x4];
};
static_assert(sizeof(FxElemDef) == 0x120, "FxElemDef (Store)");

struct FxEffect
{
	const void *def;
	int status;
	char unknownC[0x2A - 0xC];
	unsigned char bolt;  // an index into FxSystem::bolts; 0xFF: not bolted to anything
};
static_assert(__builtin_offsetof(FxEffect, bolt) == 0x2A, "FxEffect::bolt (Store)");

struct FxBolt
{
	unsigned int dobjHandle : 12;  // 0xFFF: none; from 0x800 on the player's own weapons, one for each hand (CG_WeaponDObjHandle)
	unsigned int temporalBits : 1;
	unsigned int boneIndex : 11;
	unsigned int rewindBits : 1;
	unsigned int unused : 7;
	float offset[7];               // FxSpatialFrame
};
static_assert(sizeof(FxBolt) == 0x20, "FxBolt");

struct FxSystem
{
	// the run of sprites gathered so far: one material's, waiting for FX_AddCodeSurf
	struct
	{
		unsigned short *indices;
		unsigned int indexCount;
		Material *material;
		const char *name;
	} sprite;
	FxEffect *effects;
	void *unknown28;
	FxBolt *bolts;
};
static_assert(__builtin_offsetof(FxSystem, effects) == 0x20, "FxSystem::effects (Store)");
static_assert(__builtin_offsetof(FxSystem, bolts) == 0x30, "FxSystem::bolts (Store)");

struct FxDrawState
{
	FxSystem *system;
	const FxEffect *effect;
	const void *elem;
	const FxElemDef *elemDef;
	GfxCodeSurfGlob *codeSurfGlob;
};

struct RefdefView
{
	float tanHalfFovX;
	float tanHalfFovY;
	float org[3];
	float axis[3][3];
	float zNear;
};
static_assert(sizeof(RefdefView) == 0x3C, "RefdefView");

struct FxCamera;

// EffectsCore/fx_draw_elem.cpp: adds what an element shows to the frame.
void FXIR_DrawElement(const FxCamera *camera, const FxElemDef *elemDef, const void *elem, unsigned short elemHandle,
	FxDrawState *draw);
// EffectsCore/fx_draw_util.cpp: keeps a run of sprites, to be added in order with the trails.
void FX_AddCodeSurf(GfxCodeSurfGlob *codeSurfGlob, Material *material, const unsigned short *indices, unsigned int indexCount,
	const char *name);
// EffectsCore/fx_update_util.cpp: what the effects are culled with, from the view.
void FX_SetupCamera(const void *refdef, const RefdefView *view, float zfar, int thermal, FxCamera *camera);
// gfx_d3d/r_codesurf.cpp: room for indices in the frame's mesh, after the ones there are. False: there is none.
bool R_ReserveCodeSurfIndices(GfxCodeSurfGlob *codeSurfGlob, unsigned int indexCount, unsigned short **indices);
