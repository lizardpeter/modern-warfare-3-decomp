// gfx_d3d/r_state.h: the device's render states from a material's state bits, as far as reconstructed.
#pragma once

#include "gfx_d3d/d3d9_device.h"

struct dvar_t;

// A material's named constant (MaterialConstantDef) and a shader argument's routing (MaterialShaderArgument).
struct MaterialConstantDef
{
	unsigned int nameHash;
	char name[12];
	float literal[4];
};
static_assert(sizeof(MaterialConstantDef) == 0x20, "MaterialConstantDef (Store)");

enum MaterialShaderArgumentType
{
	MTL_ARG_MATERIAL_VERTEX_CONST = 0,
	MTL_ARG_LITERAL_VERTEX_CONST = 1,
	MTL_ARG_MATERIAL_VERTEX_SAMPLER = 2,
	MTL_ARG_MATERIAL_PIXEL_SAMPLER = 3,
	MTL_ARG_CODE_VERTEX_CONST = 4,
	MTL_ARG_CODE_PIXEL_SAMPLER = 5,
	MTL_ARG_CODE_PIXEL_CONST = 6,
	MTL_ARG_MATERIAL_PIXEL_CONST = 7,
	MTL_ARG_LITERAL_PIXEL_CONST = 8,
};

struct MaterialArgumentCodeConst
{
	unsigned short index;
	unsigned char firstRow;
	unsigned char rowCount;
};

struct MaterialShaderArgument
{
	unsigned short type;
	unsigned short dest;
	union
	{
		const float *literalConst;
		MaterialArgumentCodeConst codeConst;
		unsigned int nameHash;
	} u;
};
static_assert(sizeof(MaterialShaderArgument) == 0x10, "MaterialShaderArgument (Store)");

struct MaterialTextureDef;
struct GfxStateBits
{
	unsigned int loadBits[2];
};

struct MaterialTechniqueSet;
struct Material
{
	const char *name;  // info.name
	char unknown8[2];
	unsigned char textureAtlasRowCount;
	unsigned char textureAtlasColumnCount;
	char unknownC[0x20 - 0xC];
	unsigned char stateBitsEntry[54];       // per technique type, the first pass's index into stateBitsTable
	char unknown56[0x59 - 0x56];
	unsigned char stateFlags;               // 1: STATEFLAG_CULL_BACK, 0x40: STATEFLAG_CULL_BACK_SHADOW
	char unknown5A[0x60 - 0x5A];
	const MaterialTechniqueSet *techniqueSet;
	MaterialTextureDef *textureTable;
	MaterialConstantDef *constantTable;
	GfxStateBits *stateBitsTable;
};
static_assert(sizeof(Material) == 0x80, "Material (Store: the pool's stride)");
static_assert(__builtin_offsetof(Material, textureAtlasRowCount) == 0xA, "Material::textureAtlasRowCount (Store)");
static_assert(__builtin_offsetof(Material, textureAtlasColumnCount) == 0xB, "Material::textureAtlasColumnCount (Store)");
static_assert(__builtin_offsetof(Material, stateFlags) == 0x59, "Material::stateFlags (Store)");
static_assert(__builtin_offsetof(Material, techniqueSet) == 0x60, "Material::techniqueSet (Store)");
static_assert(__builtin_offsetof(Material, textureTable) == 0x68, "Material::textureTable (Store)");
static_assert(__builtin_offsetof(Material, stateBitsTable) == 0x78, "Material::stateBitsTable (Store)");

struct IDirect3DVertexDeclaration9;
struct MaterialStreamRouting
{
	unsigned char source;
	unsigned char dest;
};

struct MaterialVertexStreamRouting
{
	MaterialStreamRouting data[16];
	IDirect3DVertexDeclaration9 *decl[16];  // per vertex declaration type
};

struct MaterialVertexDeclaration
{
	const char *name;
	unsigned char streamCount;
	bool hasOptionalSource;
	MaterialVertexStreamRouting routing;
};
static_assert(__builtin_offsetof(MaterialVertexDeclaration, routing.decl) == 0x30, "routing.decl (Store)");

struct MaterialVertexShader;
struct MaterialPixelShader;
struct MaterialPass
{
	const MaterialVertexDeclaration *vertexDecl;
	const MaterialVertexShader *vertexShader;
	const MaterialPixelShader *pixelShader;
	unsigned char perPrimArgCount;
	unsigned char perObjArgCount;
	unsigned char stableArgCount;
	unsigned char customSamplerFlags;  // 1: reflection probe, 2: primary lightmap, 4: secondary lightmap
	char unknown1C[0x20 - 0x1C];
	MaterialShaderArgument *args;
};
static_assert(__builtin_offsetof(MaterialPass, args) == 0x20, "MaterialPass::args (Store)");
static_assert(__builtin_offsetof(MaterialPass, customSamplerFlags) == 0x1B, "MaterialPass::customSamplerFlags (Store)");
static_assert(sizeof(MaterialPass) == 0x28, "MaterialPass (Store)");

struct MaterialTechnique
{
	const char *name;
	unsigned short flags;
	unsigned short passCount;
	MaterialPass passArray[1];
};
static_assert(__builtin_offsetof(MaterialTechnique, passArray) == 0x10, "MaterialTechnique::passArray (Store)");

struct MaterialTechniqueSet
{
	const char *name;
	unsigned char worldVertFormat;  // the world vertex declaration its lit techniques take, from VERTDECL_WORLD
	char unknown9[0x10 - 9];
	const MaterialTechniqueSet *remappedTechniqueSet;
	const MaterialTechnique *techniques[54];
};
static_assert(__builtin_offsetof(MaterialTechniqueSet, remappedTechniqueSet) == 0x10, "remappedTechniqueSet (Store)");
static_assert(__builtin_offsetof(MaterialTechniqueSet, techniques) == 0x18, "MaterialTechniqueSet::techniques (Store)");

struct GfxPlacement
{
	float quat[4];
	float origin[3];
};
struct GfxScaledPlacement
{
	GfxPlacement base;
	float scale;
};
static_assert(sizeof(GfxScaledPlacement) == 0x20, "GfxScaledPlacement (Store)");

struct GfxViewport
{
	int x;
	int y;
	int width;
	int height;
};

// The code constants, matrices' versions and code images, as far as read (GfxCmdBufSourceState). The PC has 0x54
// code constants (the Xbox 360 0x52): code matrices are numbered from 0x54, 14 matrices (matrixVersions' order: view,
// projection, view projection, shadow lookup, world outdoor lookup, then world, world view and world view projection
// for each of the three object placements) in four forms each: itself, its inverse, its transpose, its inverse's
// transpose. A form is current when its version (constVersions[0x54 + form]) is its matrix's.
struct GfxCamera
{
	float origin[3];
	float axis[3][3];
	float subWindowMins[2];
	float subWindowMaxs[2];
	float tanHalfFovX;
	float tanHalfFovY;
	float zNear;
	float depthHackNearClip;
};
struct GfxViewParms
{
	float viewMatrix[4][4];
	float projectionMatrix[4][4];
	float viewProjectionMatrix[4][4];
	float inverseViewProjectionMatrix[4][4];
	GfxCamera camera;
};
static_assert(sizeof(GfxViewParms) == 0x150, "GfxViewParms");
struct GfxImage;
struct GfxBackEndData;
struct GfxCmdBufSourceState
{
	float matrices[56][4][4];                   // matrices.matrix
	float consts[0x54][4];                      // input.consts
	const GfxImage *codeImages[30];             // input.codeImages
	unsigned char codeImageSamplerStates[30];   // input.codeImageSamplerStates
	char unknown144E[0x1480 - 0x144E];
	const GfxBackEndData *data;                 // input.data
	char unknown1488[0x1490 - 0x1488];
	GfxViewParms viewParms;
	float eyeOffset[4];
	float shadowLookupMatrix[4][4];
	float shadowLookupOrigin[3];                 // PC only: what shadowLookupMatrix is relative to
	unsigned short constVersions[0x54 + 56];
	unsigned short matrixVersions[14];
	char unknown1770[0x1778 - 0x1770];
	const GfxScaledPlacement *objectPlacement[3];  // the placements the world matrices were last made from
	const GfxViewParms *viewParms3D;
	unsigned int depthHackFlags;
	char unknown179C[0x17BC - 0x179C];
	int cameraView;                              // 0: the depth range is the view model's (R_ChangeDepthRange)
	int viewMode;                                // GfxViewMode: 1 is 3D, 2 is 2D
	char unknown17C4[0x17C8 - 0x17C4];
	int sceneTime;                               // sceneDef.time
	float sceneFloatTime;                        // sceneDef.floatTime
	char unknown17D0[0x17F8 - 0x17D0];
	GfxViewport sceneViewport;
	char unknown1808[0x180C - 0x1808];
	int viewportBehavior;                        // 1: GFX_USE_VIEWPORT_FULL
	int renderTargetWidth;
	int renderTargetHeight;
	char unknown1818[0x181C - 0x1818];
	bool viewportIsDirty;
	char unknown181D;
	bool useTextureOverrides;
};
static_assert(__builtin_offsetof(GfxCmdBufSourceState, codeImages) == 0x1340, "GfxCmdBufSourceState::codeImages");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, codeImageSamplerStates) == 0x1430, "codeImageSamplerStates");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, data) == 0x1480, "GfxCmdBufSourceState::input.data (Store)");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, eyeOffset) == 0x15E0, "GfxCmdBufSourceState::eyeOffset (Store)");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, matrixVersions) == 0x1754, "GfxCmdBufSourceState::matrixVersions");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, objectPlacement) == 0x1778, "objectPlacement (Store)");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, depthHackFlags) == 0x1798, "depthHackFlags (Store)");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, cameraView) == 0x17BC, "GfxCmdBufSourceState::cameraView (Store)");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, sceneFloatTime) == 0x17CC, "GfxCmdBufSourceState::sceneDef.floatTime");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, useTextureOverrides) == 0x181E, "useTextureOverrides (Store)");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, viewMode) == 0x17C0, "GfxCmdBufSourceState::viewMode (Store)");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, sceneViewport) == 0x17F8, "sceneViewport (Store)");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, renderTargetWidth) == 0x1810, "renderTargetWidth (Store)");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, viewportIsDirty) == 0x181C, "viewportIsDirty (Store)");
static_assert(__builtin_offsetof(GfxCmdBufSourceState, constVersions) == 0x163C, "GfxCmdBufSourceState::constVersions");

// The device, index buffer, vertex declaration and streams last given to the device (GfxCmdBufPrimState).
struct IDirect3DVertexBuffer9;
struct IDirect3DIndexBuffer9;
struct IDirect3DVertexDeclaration9;
struct GfxCmdBufPrimStream
{
	unsigned int stride;
	IDirect3DVertexBuffer9 *vb;
	unsigned int offset;
};
struct GfxCmdBufPrimState
{
	IDirect3DDevice9 *device;
	IDirect3DIndexBuffer9 *indexBuffer;
	int vertDeclType;
	unsigned int primType;
	GfxCmdBufPrimStream streams[2];
	IDirect3DVertexDeclaration9 *vertexDecl;
};
static_assert(__builtin_offsetof(GfxCmdBufPrimState, streams) == 0x18, "GfxCmdBufPrimState::streams (Store)");
static_assert(__builtin_offsetof(GfxCmdBufPrimState, streams[1].offset) == 0x40, "GfxCmdBufPrimState::streams[1]");
static_assert(sizeof(GfxCmdBufPrimState) == 0x50, "GfxCmdBufPrimState (Store)");

// Sets a stream if it differs from the one the device has (R_ChangeStreamSource and its callers, r_state.h).
inline void R_ChangeStreamSource(GfxCmdBufPrimState *state, unsigned int streamIndex, IDirect3DVertexBuffer9 *vb,
	unsigned int offset, unsigned int stride)
{
	state->streams[streamIndex].vb = vb;
	state->streams[streamIndex].offset = offset;
	state->streams[streamIndex].stride = stride;
	state->device->lpVtbl->SetStreamSource(state->device, streamIndex, vb, offset, stride);
}

inline void R_SetDoubleStreamSource(GfxCmdBufPrimState *state, IDirect3DVertexBuffer9 *vb0, unsigned int offset0,
	unsigned int stride0, IDirect3DVertexBuffer9 *vb1, unsigned int offset1, unsigned int stride1)
{
	if (state->streams[0].vb != vb0 || state->streams[0].offset != offset0 || state->streams[0].stride != stride0)
		R_ChangeStreamSource(state, 0, vb0, offset0, stride0);
	if (state->streams[1].vb != vb1 || state->streams[1].offset != offset1 || state->streams[1].stride != stride1)
		R_ChangeStreamSource(state, 1, vb1, offset1, stride1);
}

inline void R_SetIndexBuffer(GfxCmdBufPrimState *state, IDirect3DIndexBuffer9 *ib)
{
	if (state->indexBuffer != ib)
	{
		state->indexBuffer = ib;
		state->device->lpVtbl->SetIndices(state->device, ib);
	}
}

// Store 1401BA5A0 is an out-of-line copy (gfx_d3d/r_state.h:808); the rest of the build inlines it.
void R_SetStreamSource(GfxCmdBufPrimState *state, IDirect3DVertexBuffer9 *vb, unsigned int offset, unsigned int stride);
inline void R_SetStreamSourceInline(GfxCmdBufPrimState *state, IDirect3DVertexBuffer9 *vb, unsigned int offset,
	unsigned int stride)
{
	R_SetDoubleStreamSource(state, vb, offset, stride, nullptr, 0, 0);
}

// A dynamic mesh (GfxMeshData, the Store's x64 layout, as far as read).
struct GfxMeshData
{
	unsigned int indexCount;
	unsigned int totalIndexCount;
	unsigned short *indices;
	int vbUsed;      // vb.used
	int vbTotal;     // vb.total
	IDirect3DVertexBuffer9 *vbBuffer;  // vb.buffer
	unsigned char *vbVerts;            // vb.verts
	unsigned int vertSize;
};
static_assert(sizeof(GfxMeshData) == 0x30, "GfxMeshData (Store)");
static_assert(__builtin_offsetof(GfxMeshData, vbBuffer) == 0x18, "GfxMeshData::vb.buffer (Store)");
static_assert(__builtin_offsetof(GfxMeshData, vertSize) == 0x28, "GfxMeshData::vertSize (Store)");

struct IDirect3DBaseTexture9;
struct IDirect3DVertexShader9;
struct IDirect3DPixelShader9;

struct GfxImage
{
	IDirect3DBaseTexture9 *texture;  // texture.basemap
	unsigned char mapType;
	unsigned char semantic;
	unsigned char category;
	unsigned char flags;  // 1: useSrgbReads, 4: delayLoadPixels
	unsigned char picmip[2];         // picmip.platform: for cardMemory and cardMemory2
	char unknownE[0x10 - 0xE];
	int cardMemory;
	int cardMemory2;
	unsigned short width;
	unsigned short height;
	unsigned short depth;
	const char *name;
};
static_assert(__builtin_offsetof(GfxImage, width) == 0x18, "GfxImage::width (Store)");
static_assert(__builtin_offsetof(GfxImage, name) == 0x20, "GfxImage::name (Store)");
static_assert(__builtin_offsetof(GfxImage, flags) == 0xB, "GfxImage::flags (Store)");

// A shader's bytecode in its zone (GfxVertexShaderLoadDef and GfxPixelShaderLoadDef are alike).
struct GfxShaderLoadDef
{
	const unsigned int *program;
	unsigned short programSize;
	unsigned short loadForRenderer;  // the r_rendererInUse it's for
};
static_assert(__builtin_offsetof(GfxShaderLoadDef, loadForRenderer) == 0xA, "loadDef.loadForRenderer (Store)");

struct MaterialVertexShader
{
	const char *name;
	IDirect3DVertexShader9 *vs;  // prog.vs
	GfxShaderLoadDef loadDef;    // prog.loadDef
};

struct MaterialPixelShader
{
	const char *name;
	IDirect3DPixelShader9 *ps;  // prog.ps
	GfxShaderLoadDef loadDef;   // prog.loadDef
};


struct GfxDrawPrimArgs
{
	int vertexCount;
	int triCount;
	int baseIndex;
};

struct water_t
{
	float floatTime;  // writable.floatTime
	char unknown4[0x58 - 4];
	const GfxImage *image;
};
static_assert(__builtin_offsetof(water_t, image) == 0x58, "water_t::image (Store)");

struct MaterialTextureDef
{
	unsigned int nameHash;
	char nameStart;
	char nameEnd;
	unsigned char samplerState;
	unsigned char semantic;
	union
	{
		const GfxImage *image;
		water_t *water;
	} u;
};
static_assert(sizeof(MaterialTextureDef) == 0x10, "MaterialTextureDef (Store)");

enum SamplerType
{
	VERTEX_SAMPLER = 0,
	PIXEL_SAMPLER = 1,
};

// The command buffer state, as far as the reconstruction reads it (the Store's x64 offsets; the Xbox 360 reference
// has the same fields in the same order at its own).
struct GfxCmdBufState
{
	unsigned char samplerState[20];          // as set, per pixel sampler then vertex sampler (index 16 + n)
	char unknown14[0x20 - 0x14];
	unsigned int decodedSamplerState[20];    // as R_HW_SetSamplerState left the device
	const GfxImage *samplerImage[20];
	GfxCmdBufPrimState prim;
	Material *material;
	int techType;
	const MaterialTechnique *technique;
	const MaterialPass *pass;
	unsigned int passIndex;
	int depthRangeType;  // GfxDepthRangeType: 0 the scene, otherwise the view model's
	float depthRangeNear;
	float depthRangeFar;
	unsigned long long vertexShaderConstState[64];
	unsigned long long pixelShaderConstState[256];
	unsigned char alphaRef;
	unsigned int refStateBits[2];
	unsigned int activeStateBits[2];
	const MaterialPixelShader *pixelShader;
	const MaterialVertexShader *vertexShader;
	int scissorX;
	int scissorY;
	int scissorW;
	int scissorH;
	GfxViewport viewport;
	int renderTargetId;  // GfxRenderTargetId; 16 is none
};
static_assert(__builtin_offsetof(GfxCmdBufState, material) == 0x160, "GfxCmdBufState::material (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, pass) == 0x178, "GfxCmdBufState::pass (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, techType) == 0x168, "GfxCmdBufState::techType (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, technique) == 0x170, "GfxCmdBufState::technique (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, passIndex) == 0x180, "GfxCmdBufState::passIndex (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, vertexShaderConstState) == 0x190, "GfxCmdBufState::vertexShaderConstState");
static_assert(__builtin_offsetof(GfxCmdBufState, pixelShaderConstState) == 0x390, "GfxCmdBufState::pixelShaderConstState");

struct GfxCmdBufContext
{
	GfxCmdBufSourceState *source;
	GfxCmdBufState *state;
};
static_assert(__builtin_offsetof(GfxCmdBufState, decodedSamplerState) == 0x20, "GfxCmdBufState::samplerState (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, samplerImage) == 0x70, "GfxCmdBufState::samplerImage (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, prim) == 0x110, "GfxCmdBufState::prim (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, pixelShader) == 0xBA8, "GfxCmdBufState::pixelShader (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, vertexShader) == 0xBB0, "GfxCmdBufState::vertexShader (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, depthRangeType) == 0x184, "GfxCmdBufState::depthRangeType (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, scissorX) == 0xBB8, "GfxCmdBufState::scissorX (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, viewport) == 0xBC8, "GfxCmdBufState::viewport (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, renderTargetId) == 0xBD8, "GfxCmdBufState::renderTargetId (Store)");
static_assert(sizeof(GfxCmdBufState) == 0xBE0, "GfxCmdBufState (Store: R_InitCmdBufState clears 0xBE0 bytes)");

struct IDirect3DSurface9;
struct GfxRenderTarget
{
	const GfxImage *image;
	IDirect3DSurface9 *color;         // surface.color
	IDirect3DSurface9 *depthStencil;  // surface.depthStencil
	unsigned int width;
	unsigned int height;
};
static_assert(sizeof(GfxRenderTarget) == 0x20, "GfxRenderTarget (Store)");
extern GfxRenderTarget gfxRenderTargets[];
static_assert(__builtin_offsetof(GfxCmdBufState, alphaRef) == 0xB90, "GfxCmdBufState::alphaRef (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, refStateBits) == 0xB94, "GfxCmdBufState::refStateBits (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, activeStateBits) == 0xB9C, "GfxCmdBufState::activeStateBits");

extern const dvar_t *r_polygonOffsetScale;
extern const dvar_t *r_polygonOffsetBias;
extern const dvar_t *r_polygonOffsetBiasMult;
extern bool g_slopeScaleDepthBias;  // the device can do D3DRS_SLOPESCALEDEPTHBIAS (gfxMetrics.slopeScaleDepthBias)

// Direct3D 9's values for the state bits' fields (r_state_utils.cpp in the reference).
extern const unsigned int s_cullTable[4];
extern const unsigned int s_blendTable[12];
extern const unsigned int s_blendOpTable[6];
extern const unsigned int s_depthTestTable[4];
extern const unsigned int s_stencilOpTable[8];
extern const unsigned int s_stencilFuncTable[8];

void R_HW_SetFrontStencilOp(IDirect3DDevice9 *device, unsigned int pass, unsigned int fail, unsigned int zfail);
void R_HW_SetBackStencilOp(IDirect3DDevice9 *device, unsigned int pass, unsigned int fail, unsigned int zfail);
void R_ForceSetPolygonOffset(IDirect3DDevice9 *device, unsigned int stateBits1);
unsigned int R_HW_SetSamplerState(IDirect3DDevice9 *device, unsigned int sampler, unsigned int samplerState,
	unsigned int oldSamplerState);
void R_HW_ForceSamplerState(IDirect3DDevice9 *device, unsigned int sampler, unsigned int samplerState);
void R_HW_SetBlend(IDirect3DDevice9 *device, bool blendWasEnabled, unsigned int changedBits, unsigned int stateBits0);
void R_ChangeState_0(GfxCmdBufState *state, unsigned int stateBits0);
void R_ChangeState_1(GfxCmdBufState *state, unsigned int stateBits1);
void R_SetPassPixelShaderStableArguments(GfxCmdBufContext context, unsigned int argCount,
	const MaterialShaderArgument *arg);
void R_SetupPassCriticalPixelShaderArgs(GfxCmdBufContext context);
extern unsigned int s_decodeSamplerFilterState[32];
extern const GfxCmdBufContext gfxCmdBufContext;
extern const GfxImage *data_144431A90;  // the image the shader warm-up binds to 2D samplers
extern const GfxImage *data_144431A98;  // ... to code sampler 3 (3D)
extern const GfxImage *data_144431AA0;  // ... to code sampler 26 (cube)

void R_SetSampler(GfxCmdBufContext context, unsigned int samplerIndex, unsigned char samplerState,
	const GfxImage *image);
void R_SetSamplerState(GfxCmdBufState *state, unsigned int samplerIndex, unsigned char samplerState);
void R_SetVertexShader(GfxCmdBufState *state, const MaterialVertexShader *vertexShader);
void R_SetPixelShader(GfxCmdBufState *state, const MaterialPixelShader *pixelShader);
unsigned int sub_1401BC4A0(const MaterialTechnique *technique, int techType);
void R_DisableSampler(GfxCmdBufState *state, unsigned int samplerIndex);
void R_DrawIndexedPrimitive(GfxCmdBufPrimState *state, const GfxDrawPrimArgs *args);
void R_ClearAllStreamSources(GfxCmdBufPrimState *state);
void R_ChangeDepthRange(GfxCmdBufState *state, int depthRangeType);
void R_HW_SetScissor(GfxCmdBufState *state, const GfxViewport *scissor);
void R_HW_DisableScissor(GfxCmdBufState *state);
void R_HW_EnableScissor2D(GfxCmdBufState *state, const GfxViewport *scissor);
extern float data_14418F160;  // r_scaleViewport's value, cached
void R_Set3D(GfxCmdBufSourceState *source);
float (*R_GetActiveWorldMatrix(GfxCmdBufSourceState *source))[4];
void sub_1401FF010(GfxCmdBufSourceState *source);
void R_DeriveViewProjectionMatrix(GfxCmdBufSourceState *source);
void R_DeriveWorldViewMatrix(GfxCmdBufSourceState *source, unsigned int worldMatrixIndex);
void R_DeriveWorldViewProjectionMatrix(GfxCmdBufSourceState *source, unsigned int worldMatrixIndex);
void R_GenerateWorldOutdoorLookupMatrix(GfxCmdBufSourceState *source, float outMatrix[4][4]);
extern float data_14418F100[4][4];  // the world to outdoor lookup texture matrix
void R_SetViewport(GfxCmdBufState *state, const GfxViewport *viewport);
void R_GetViewport(const GfxCmdBufSourceState *source, GfxViewport *viewport);
void R_UpdateViewport(GfxCmdBufSourceState *source, const GfxViewport *viewport);
void sub_1401FF360(GfxCmdBufContext context);
void R_HW_EnableScissor(GfxCmdBufContext context, const GfxViewport *scissor);
void sub_140200660(IDirect3DDevice9 *device);
extern const char *data_144432508[];  // rg.codeImageNames
extern const dvar_t *r_drawWater;
extern const dvar_t *r_colorMap;
extern const dvar_t *r_detailMap;
extern const dvar_t *r_normalMap;
extern const dvar_t *r_specularMap;
extern int data_144432504;             // rg.colorMap
extern bool data_14443249C;            // rg.hasAnyImageOverrides
extern float data_144432618;           // rg.waterFloatTime
extern const GfxImage *data_144431A88; // the built-in image R_OverrideGrayscaleImage gives for 2
extern const GfxImage *data_144431A90; // and for 0
extern const GfxImage *data_144431AA8; // rgp.grayImage
extern const GfxImage *data_144431AB0; // rgp.identityNormalMapImage

void R_UploadWaterTexture(water_t **water, float floatTime);
const GfxImage *R_OverrideGrayscaleImage(int setting, const dvar_t *dvar);
const MaterialTextureDef *R_SetSamplerFromMaterial(SamplerType samplerType, GfxCmdBufContext context,
	const MaterialShaderArgument *arg, const MaterialTextureDef *texDef);

const float *R_GetCodeMatrix(GfxCmdBufSourceState *source, unsigned int sourceIndex, unsigned int firstRow);
const GfxImage *R_GetTextureFromCode(GfxCmdBufSourceState *source, unsigned int codeTexture, unsigned char *samplerState);
void R_TextureFromCodeError(GfxCmdBufSourceState *source, unsigned int codeTexture);
void R_SetVertexShaderConstantFromCode(GfxCmdBufContext context, const MaterialShaderArgument *arg);
void R_SetPassVertexShaderStableArguments(GfxCmdBufContext context, unsigned int argCount,
	const MaterialShaderArgument *arg);
void R_SetupPassPerPrimArgs(GfxCmdBufContext context);
void R_SetPassShaderObjectArguments(GfxCmdBufContext context, unsigned int argCount, const MaterialShaderArgument *arg);
void R_SetPassShaderStableArguments(GfxCmdBufContext context, unsigned int argCount, const MaterialShaderArgument *arg);
void R_UpdateVertexDecl(GfxCmdBufState *state);
void R_SetupPass(GfxCmdBufContext context, unsigned int passIndex);
struct GfxCmdBufState;
void sub_140200760(GfxCmdBufState *state, const GfxMeshData *mesh);
void R_SetRenderTarget(GfxCmdBufContext context, int newTargetId);
extern unsigned int data_144432698;  // pixel samplers the device has (at most 20)
extern unsigned int data_14443269C;  // vertex samplers the device has (4 with vertex shader 3.0, else 0)
void R_InitCmdBufState(GfxCmdBufState *state);
extern const int data_140499608[];  // per render target, its GfxViewportBehavior (R_ViewportBehaviorForRenderTarget)
void R_SetRenderTargetSize(GfxCmdBufSourceState *source, int newTargetId);
extern const unsigned char gfxCmdBufInput[];  // GfxCmdBufInput, 0x690 bytes
void R_InitCmdBufSourceState(GfxCmdBufSourceState *source, const void *input, int cameraView);
void R_Set2D(GfxCmdBufSourceState *source);
void R_ClearScreen(IDirect3DDevice9 *device, unsigned char whichToClear, const float *color, float depth,
	unsigned char stencil, const GfxViewport *viewport);
void R_DrawQuadMesh(GfxCmdBufContext context, Material *material, const GfxMeshData *mesh);
extern const float shadowmapClearColor[4];
extern const float colorWhite[4];
extern GfxCmdBufState gfxCmdBufState;
void sub_1401B8160();
void sub_1401B8190();
void sub_1401B81C0();
// A dynamic vertex or index buffer (GfxVertexBufferState / GfxIndexBufferState): how much of it this frame has used.
struct GfxDynamicBuffer
{
	int used;
	int total;
	void *buffer;  // IDirect3DVertexBuffer9 or IDirect3DIndexBuffer9
	unsigned char *verts;
};
static_assert(sizeof(GfxDynamicBuffer) == 0x18, "GfxVertexBufferState (Store)");

extern GfxDynamicBuffer *data_14419D150;  // gfxBuf.dynamicIndexBuffer
extern GfxDynamicBuffer data_14419D138;   // gfxBuf.dynamicIndexBufferPool[0]
extern GfxDynamicBuffer *data_14419D1A8;  // gfxBuf.dynamicVertexBuffer
extern GfxDynamicBuffer data_14419D190;   // gfxBuf.dynamicVertexBufferPool[0]
extern GfxDynamicBuffer data_14419D158[2];  // gfxBuf.skinnedCacheVbPool
extern GfxDynamicBuffer data_14419D0F8[2];  // gfxBuf.preTessIndexBufferPool
extern GfxDynamicBuffer *data_14419D128;  // gfxBuf.preTessIndexBuffer
extern int data_14419D130;                // gfxBuf.preTessBufferFrame

void *R_LockIndexBuffer(void *buffer, int offset, int bytes, int lockFlags);
void R_UnlockIndexBuffer(void *buffer);
// The buffers' Lock and Unlock (IDirect3DVertexBuffer9 and IDirect3DIndexBuffer9 have them in the same slots).
struct IDirect3DBufferVtbl
{
	void *resourceMethods[11];  // IUnknown's QueryInterface, AddRef, Release, then IDirect3DResource9's
	long(__stdcall *Lock)(void *buffer, unsigned int offset, unsigned int size, void **data, unsigned int flags);
	long(__stdcall *Unlock)(void *buffer);
};
void Com_Memcpy(void *dest, const void *src, long long count);
bool sub_1401FBCE0(int triCount);
void R_ChangeDepthHackNearClip(GfxCmdBufSourceState *source, unsigned int depthHackFlags);
void R_ChangeObjectPlacement_Core(GfxCmdBufSourceState *source, const GfxPlacement *placement, float scale,
	int worldMatrixAlternateIndex);
void R_ChangeObjectPlacementAlternate(GfxCmdBufSourceState *source, const GfxScaledPlacement *placement,
	int worldMatrixAlternateIndex);
void R_ChangeObjectScaledPlacementRemote(GfxCmdBufSourceState *source, const GfxScaledPlacement *placement);
int R_SetIndexData(GfxCmdBufPrimState *state, const unsigned short *indices, int triCount);
int R_SetVertexData(GfxCmdBufState *state, const void *data, int vertexCount, int stride);
void R_SetupPassPerObjectArgs(GfxCmdBufContext context);
extern GfxCmdBufSourceState gfxCmdBufSourceState;
extern unsigned int data_14418F0C8;       // tess.indexCount
extern int data_14418F0CC;                // tess.vertexCount
extern unsigned char data_143F64780[];    // tess.verts (GfxVertex, 0x20 bytes each)
extern unsigned short data_143F8F0C0[];   // tess.indices
void RB_EndTessSurface();
IDirect3DSurface9 *Image_GetSurface(const GfxImage *image);
void sub_1401B0120(GfxCmdBufContext context, const GfxImage *image);

// The occlusion queries (the reference's occlusionQueryArray): 16 slots, each a pair of queries.
struct OcclusionQuery
{
	bool enabled;
	bool error;
	bool unknown2;  // RB_AllocOcclusionQuery's third argument
	bool isValidPos;
	float position[3];
	float depthBias;
	float lastVisibility;  // the share of its samples seen last, 0 to 1
	int localClientNum;
	int hitNum;            // what sub_1401B7E50's trace hit last
	bool issued[2];
	IDirect3DQuery9 *query[2];
};
static_assert(__builtin_offsetof(OcclusionQuery, localClientNum) == 0x18, "OcclusionQuery::localClientNum (Store)");
static_assert(__builtin_offsetof(OcclusionQuery, issued) == 0x20, "OcclusionQuery::issued (Store)");
static_assert(__builtin_offsetof(OcclusionQuery, query) == 0x28, "OcclusionQuery::query (Store)");
static_assert(sizeof(OcclusionQuery) == 0x38, "OcclusionQuery (Store)");
extern OcclusionQuery occlusionQueryArray[16];
extern bool s_occlusionQueriesInited;
void Sys_EnterCriticalSection(int critSect);
void Sys_LeaveCriticalSection(int critSect);
void sub_1401B7110();
void sub_1401B7E50(OcclusionQuery *query);
void RB_DrawOcclusionQueries(int localClientNum);
void RB_FreeOcclusionQueries();
void RB_SetIdentity();
void RB_SetTessTechnique(const Material *material, int techType, int statsTarget);
void RB_TessRectBillboard(const float *position, bool inWorld, float width, float height, unsigned int color,
	float depthBias);
void RB_InitOcclusionQueries();
unsigned short RB_AllocOcclusionQuery(int localClientNum, const float *position, bool arg2, float depthBias);
void R_WarnOncePerFrame(int warnType, ...);

// The sun sprite's occlusion query, one per client view.
struct GfxSunQuery
{
	unsigned short occlusionQuery;
	char unknown2[0x1C - 2];
};
static_assert(sizeof(GfxSunQuery) == 0x1C, "sun query (Store)");
extern GfxSunQuery data_144190968[];
extern unsigned int data_14442F468;  // gfxCfg.maxClientRenderViews
void RB_AllocSunSpriteQueries();
void sub_140200340(IDirect3DDevice9 *device, const unsigned int *stateBits);
