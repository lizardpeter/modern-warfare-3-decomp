// gfx_d3d/d3d9_device.h: Direct3D 9's IDirect3DDevice9 as the reconstruction calls it.
//
// Build environment, not game source: the interface is Microsoft's (d3d9.h), declared here in vtable order so a
// reconstructed function makes the same calls through the same slots as the Store build's code. A method is typed
// once a reconstructed function calls it; the rest are kept as slots. tools/renderer/d3d9_calls.py lists the calls the
// Store build makes (docs/vulkan.md).
#pragma once

#include <windows.h>  // RECT

#include "gfx_d3d/d3d9_vertex_element.h"

struct IDirect3DDevice9;

struct IDirect3DVertexBuffer9;
struct IDirect3DQuery9;
struct IDirect3DIndexBuffer9;
struct IDirect3DSurface9;

struct IDirect3DSwapChain9;

struct D3DPRESENT_PARAMETERS
{
	unsigned int BackBufferWidth;
	unsigned int BackBufferHeight;
	unsigned int BackBufferFormat;
	unsigned int BackBufferCount;
	unsigned int MultiSampleType;
	unsigned int MultiSampleQuality;
	unsigned int SwapEffect;
	HWND hDeviceWindow;
	int Windowed;
	int EnableAutoDepthStencil;
	unsigned int AutoDepthStencilFormat;
	unsigned int Flags;
	unsigned int FullScreen_RefreshRateInHz;
	unsigned int PresentationInterval;
};
static_assert(sizeof(D3DPRESENT_PARAMETERS) == 0x40, "D3DPRESENT_PARAMETERS (x64)");

struct D3DGAMMARAMP
{
	unsigned short red[256];
	unsigned short green[256];
	unsigned short blue[256];
};

struct D3DVIEWPORT9
{
	unsigned int X;
	unsigned int Y;
	unsigned int Width;
	unsigned int Height;
	float MinZ;
	float MaxZ;
};
struct IDirect3DVertexDeclaration9;
struct IDirect3DBaseTexture9;
struct IDirect3DVertexShader9;
struct IDirect3DPixelShader9;
struct IDirect3DDevice9Vtbl
{
	void *QueryInterface;  // 0
	void *AddRef;  // 1
	void *Release;  // 2
	long(__stdcall *TestCooperativeLevel)(IDirect3DDevice9 *device);  // 3
	unsigned int(__stdcall *GetAvailableTextureMem)(IDirect3DDevice9 *device);  // 4
	void *EvictManagedResources;  // 5
	void *GetDirect3D;  // 6
	void *GetDeviceCaps;  // 7
	void *GetDisplayMode;  // 8
	void *GetCreationParameters;  // 9
	void *SetCursorProperties;  // 10
	void *SetCursorPosition;  // 11
	void *ShowCursor;  // 12
	void *CreateAdditionalSwapChain;  // 13
	long(__stdcall *GetSwapChain)(IDirect3DDevice9 *device, unsigned int swapChain, IDirect3DSwapChain9 **out);  // 14
	void *GetNumberOfSwapChains;  // 15
	long(__stdcall *Reset)(IDirect3DDevice9 *device, D3DPRESENT_PARAMETERS *presentParameters);  // 16
	void *Present;  // 17
	long(__stdcall *GetBackBuffer)(IDirect3DDevice9 *device, unsigned int swapChain, unsigned int backBuffer, unsigned int type, IDirect3DSurface9 **out);  // 18
	void *GetRasterStatus;  // 19
	void *SetDialogBoxMode;  // 20
	void(__stdcall *SetGammaRamp)(IDirect3DDevice9 *device, unsigned int swapChain, unsigned int flags, const D3DGAMMARAMP *ramp);  // 21
	void *GetGammaRamp;  // 22
	long(__stdcall *CreateTexture)(IDirect3DDevice9 *device, unsigned int width, unsigned int height, unsigned int levels, unsigned int usage, unsigned int format, unsigned int pool, IDirect3DBaseTexture9 **texture, void *sharedHandle);  // 23
	long(__stdcall *CreateVolumeTexture)(IDirect3DDevice9 *device, unsigned int width, unsigned int height, unsigned int depth, unsigned int levels, unsigned int usage, unsigned int format, unsigned int pool, IDirect3DBaseTexture9 **texture, void *sharedHandle);  // 24
	long(__stdcall *CreateCubeTexture)(IDirect3DDevice9 *device, unsigned int edgeLength, unsigned int levels, unsigned int usage, unsigned int format, unsigned int pool, IDirect3DBaseTexture9 **texture, void *sharedHandle);  // 25
	long(__stdcall *CreateVertexBuffer)(IDirect3DDevice9 *device, unsigned int length, unsigned int usage, unsigned int fvf, unsigned int pool, IDirect3DVertexBuffer9 **vb, void *sharedHandle);  // 26
	long(__stdcall *CreateIndexBuffer)(IDirect3DDevice9 *device, unsigned int length, unsigned int usage, unsigned int format, unsigned int pool, IDirect3DIndexBuffer9 **ib, void *sharedHandle);  // 27
	long(__stdcall *CreateRenderTarget)(IDirect3DDevice9 *device, unsigned int width, unsigned int height, unsigned int format, unsigned int multiSample, unsigned int multisampleQuality, int lockable, IDirect3DSurface9 **surface, void *sharedHandle);  // 28
	long(__stdcall *CreateDepthStencilSurface)(IDirect3DDevice9 *device, unsigned int width, unsigned int height, unsigned int format, unsigned int multiSample, unsigned int multisampleQuality, int discard, IDirect3DSurface9 **surface, void *sharedHandle);  // 29
	void *UpdateSurface;  // 30
	long(__stdcall *UpdateTexture)(IDirect3DDevice9 *device, IDirect3DBaseTexture9 *source, IDirect3DBaseTexture9 *dest);  // 31
	long(__stdcall *GetRenderTargetData)(IDirect3DDevice9 *device, IDirect3DSurface9 *renderTarget, IDirect3DSurface9 *dest);  // 32
	void *GetFrontBufferData;  // 33
	long(__stdcall *StretchRect)(IDirect3DDevice9 *device, IDirect3DSurface9 *source, const RECT *sourceRect, IDirect3DSurface9 *dest, const RECT *destRect, unsigned int filter);  // 34
	void *ColorFill;  // 35
	long(__stdcall *CreateOffscreenPlainSurface)(IDirect3DDevice9 *device, unsigned int width, unsigned int height, unsigned int format, unsigned int pool, IDirect3DSurface9 **surface, void *sharedHandle);  // 36
	long(__stdcall *SetRenderTarget)(IDirect3DDevice9 *device, unsigned int index, IDirect3DSurface9 *surface);  // 37
	void *GetRenderTarget;  // 38
	long(__stdcall *SetDepthStencilSurface)(IDirect3DDevice9 *device, IDirect3DSurface9 *surface);  // 39
	void *GetDepthStencilSurface;  // 40
	long(__stdcall *BeginScene)(IDirect3DDevice9 *device);  // 41
	long(__stdcall *EndScene)(IDirect3DDevice9 *device);  // 42
	long(__stdcall *Clear)(IDirect3DDevice9 *device, unsigned int count, const RECT *rects, unsigned int flags, unsigned int color, float z, unsigned int stencil);  // 43
	void *SetTransform;  // 44
	void *GetTransform;  // 45
	void *MultiplyTransform;  // 46
	long(__stdcall *SetViewport)(IDirect3DDevice9 *device, const D3DVIEWPORT9 *viewport);  // 47
	void *GetViewport;  // 48
	void *SetMaterial;  // 49
	void *GetMaterial;  // 50
	void *SetLight;  // 51
	void *GetLight;  // 52
	void *LightEnable;  // 53
	void *GetLightEnable;  // 54
	void *SetClipPlane;  // 55
	void *GetClipPlane;  // 56
	long(__stdcall *SetRenderState)(IDirect3DDevice9 *device, unsigned int state, unsigned int value);  // 57, +0x1C8
	void *GetRenderState;  // 58
	void *CreateStateBlock;  // 59
	void *BeginStateBlock;  // 60
	void *EndStateBlock;  // 61
	void *SetClipStatus;  // 62
	void *GetClipStatus;  // 63
	void *GetTexture;  // 64
	long(__stdcall *SetTexture)(IDirect3DDevice9 *device, unsigned int stage, IDirect3DBaseTexture9 *texture);  // 65
	void *GetTextureStageState;  // 66
	void *SetTextureStageState;  // 67
	void *GetSamplerState;  // 68
	long(__stdcall *SetSamplerState)(IDirect3DDevice9 *device, unsigned int sampler, unsigned int type, unsigned int value);  // 69
	void *ValidateDevice;  // 70
	void *SetPaletteEntries;  // 71
	void *GetPaletteEntries;  // 72
	void *SetCurrentTexturePalette;  // 73
	void *GetCurrentTexturePalette;  // 74
	long(__stdcall *SetScissorRect)(IDirect3DDevice9 *device, const RECT *rect);  // 75
	void *GetScissorRect;  // 76
	void *SetSoftwareVertexProcessing;  // 77
	void *GetSoftwareVertexProcessing;  // 78
	void *SetNPatchMode;  // 79
	void *GetNPatchMode;  // 80
	long(__stdcall *DrawPrimitive)(IDirect3DDevice9 *device, unsigned int primitiveType, unsigned int startVertex, unsigned int primitiveCount);  // 81
	long(__stdcall *DrawIndexedPrimitive)(IDirect3DDevice9 *device, unsigned int primitiveType, int baseVertexIndex, unsigned int minVertexIndex, unsigned int numVertices, unsigned int startIndex, unsigned int primCount);  // 82
	long(__stdcall *DrawPrimitiveUP)(IDirect3DDevice9 *device, unsigned int primitiveType, unsigned int primitiveCount, const void *vertexData, unsigned int vertexStride);  // 83
	void *DrawIndexedPrimitiveUP;  // 84
	void *ProcessVertices;  // 85
	long(__stdcall *CreateVertexDeclaration)(IDirect3DDevice9 *device, const D3DVERTEXELEMENT9 *elements, IDirect3DVertexDeclaration9 **decl);  // 86
	long(__stdcall *SetVertexDeclaration)(IDirect3DDevice9 *device, IDirect3DVertexDeclaration9 *decl);  // 87
	void *GetVertexDeclaration;  // 88
	void *SetFVF;  // 89
	void *GetFVF;  // 90
	long(__stdcall *CreateVertexShader)(IDirect3DDevice9 *device, const void *program, IDirect3DVertexShader9 **shader);  // 91
	long(__stdcall *SetVertexShader)(IDirect3DDevice9 *device, IDirect3DVertexShader9 *shader);  // 92
	void *GetVertexShader;  // 93
	long(__stdcall *SetVertexShaderConstantF)(IDirect3DDevice9 *device, unsigned int startRegister, const float *data, unsigned int count);  // 94
	void *GetVertexShaderConstantF;  // 95
	void *SetVertexShaderConstantI;  // 96
	void *GetVertexShaderConstantI;  // 97
	void *SetVertexShaderConstantB;  // 98
	void *GetVertexShaderConstantB;  // 99
	long(__stdcall *SetStreamSource)(IDirect3DDevice9 *device, unsigned int streamNumber, IDirect3DVertexBuffer9 *vb, unsigned int offset, unsigned int stride);  // 100
	void *GetStreamSource;  // 101
	void *SetStreamSourceFreq;  // 102
	void *GetStreamSourceFreq;  // 103
	long(__stdcall *SetIndices)(IDirect3DDevice9 *device, IDirect3DIndexBuffer9 *indexBuffer);  // 104
	void *GetIndices;  // 105
	long(__stdcall *CreatePixelShader)(IDirect3DDevice9 *device, const void *program, IDirect3DPixelShader9 **shader);  // 106
	long(__stdcall *SetPixelShader)(IDirect3DDevice9 *device, IDirect3DPixelShader9 *shader);  // 107
	void *GetPixelShader;  // 108
	long(__stdcall *SetPixelShaderConstantF)(IDirect3DDevice9 *device, unsigned int startRegister, const float *data, unsigned int count);  // 109
	void *GetPixelShaderConstantF;  // 110
	void *SetPixelShaderConstantI;  // 111
	void *GetPixelShaderConstantI;  // 112
	void *SetPixelShaderConstantB;  // 113
	void *GetPixelShaderConstantB;  // 114
	void *DrawRectPatch;  // 115
	void *DrawTriPatch;  // 116
	void *DeletePatch;  // 117
	long(__stdcall *CreateQuery)(IDirect3DDevice9 *device, unsigned int type, IDirect3DQuery9 **query);  // 118
};

struct IDirect3DDevice9
{
	const IDirect3DDevice9Vtbl *lpVtbl;
};

struct IDirect3DQuery9Vtbl
{
	void *QueryInterface;  // 0
	void *AddRef;  // 1
	void *Release;  // 2
	void *GetDevice;  // 3
	void *GetType;  // 4
	void *GetDataSize;  // 5
	long(__stdcall *Issue)(IDirect3DQuery9 *query, unsigned int flags);  // 6
	long(__stdcall *GetData)(IDirect3DQuery9 *query, void *data, unsigned int size, unsigned int flags);  // 7
};
struct IDirect3DQuery9
{
	const IDirect3DQuery9Vtbl *lpVtbl;
};
static_assert(__builtin_offsetof(IDirect3DQuery9Vtbl, Issue) == 0x30, "IDirect3DQuery9::Issue");
static_assert(__builtin_offsetof(IDirect3DQuery9Vtbl, GetData) == 0x38, "IDirect3DQuery9::GetData");

static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetIndices) == 0x340, "IDirect3DDevice9::SetIndices");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, CreateVertexBuffer) == 0xD0, "IDirect3DDevice9::CreateVertexBuffer");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, CreateIndexBuffer) == 0xD8, "IDirect3DDevice9::CreateIndexBuffer");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, BeginScene) == 0x148, "IDirect3DDevice9::BeginScene");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, EndScene) == 0x150, "IDirect3DDevice9::EndScene");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, StretchRect) == 0x110, "IDirect3DDevice9::StretchRect");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, CreateQuery) == 0x3B0, "IDirect3DDevice9::CreateQuery");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, CreateVertexShader) == 0x2D8, "IDirect3DDevice9::CreateVertexShader");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, CreatePixelShader) == 0x350, "IDirect3DDevice9::CreatePixelShader");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, CreateTexture) == 0xB8, "IDirect3DDevice9::CreateTexture");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetGammaRamp) == 0xA8, "IDirect3DDevice9::SetGammaRamp");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, CreateVolumeTexture) == 0xC0, "IDirect3DDevice9::CreateVolumeTexture");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, CreateCubeTexture) == 0xC8, "IDirect3DDevice9::CreateCubeTexture");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, CreateDepthStencilSurface) == 0xE8, "IDirect3DDevice9::CreateDepthStencilSurface");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, CreateVertexDeclaration) == 0x2B0, "IDirect3DDevice9::CreateVertexDeclaration");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetRenderTarget) == 0x128, "IDirect3DDevice9::SetRenderTarget");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetDepthStencilSurface) == 0x138, "IDirect3DDevice9::SetDepthStencilSurface");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetViewport) == 0x178, "IDirect3DDevice9::SetViewport");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetScissorRect) == 0x258, "IDirect3DDevice9::SetScissorRect");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, DrawIndexedPrimitive) == 0x290, "IDirect3DDevice9::DrawIndexedPrimitive");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, DrawPrimitiveUP) == 0x298, "IDirect3DDevice9::DrawPrimitiveUP");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetVertexDeclaration) == 0x2B8, "IDirect3DDevice9::SetVertexDeclaration");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetTexture) == 0x208, "IDirect3DDevice9::SetTexture");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetVertexShader) == 0x2E0, "IDirect3DDevice9::SetVertexShader");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetPixelShader) == 0x358, "IDirect3DDevice9::SetPixelShader");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetStreamSource) == 0x320, "IDirect3DDevice9::SetStreamSource");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetVertexShaderConstantF) == 0x2F0, "IDirect3DDevice9::SetVertexShaderConstantF");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetPixelShaderConstantF) == 0x368, "IDirect3DDevice9::SetPixelShaderConstantF");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetSamplerState) == 0x228, "IDirect3DDevice9::SetSamplerState");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, SetRenderState) == 0x1C8, "IDirect3DDevice9::SetRenderState");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, UpdateTexture) == 0xF8, "IDirect3DDevice9::UpdateTexture");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, GetRenderTargetData) == 0x100, "IDirect3DDevice9::GetRenderTargetData");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, CreateOffscreenPlainSurface) == 0x120, "IDirect3DDevice9::CreateOffscreenPlainSurface");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, DrawPrimitive) == 0x288, "IDirect3DDevice9::DrawPrimitive");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, GetSwapChain) == 0x70, "IDirect3DDevice9::GetSwapChain");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, Reset) == 0x80, "IDirect3DDevice9::Reset");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, GetBackBuffer) == 0x90, "IDirect3DDevice9::GetBackBuffer");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, CreateRenderTarget) == 0xE0, "IDirect3DDevice9::CreateRenderTarget");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, Clear) == 0x158, "IDirect3DDevice9::Clear");
static_assert(__builtin_offsetof(IDirect3DDevice9Vtbl, TestCooperativeLevel) == 0x18, "IDirect3DDevice9::TestCooperativeLevel");
static_assert(sizeof(IDirect3DDevice9Vtbl) == 119 * 8, "IDirect3DDevice9's vtable");

// The render states the reconstruction sets (D3DRENDERSTATETYPE).
enum
{
	D3DRS_ZENABLE = 7,
	D3DRS_FILLMODE = 8,
	D3DRS_ZWRITEENABLE = 14,
	D3DRS_ALPHATESTENABLE = 15,
	D3DRS_SRCBLEND = 19,
	D3DRS_DESTBLEND = 20,
	D3DRS_CULLMODE = 22,
	D3DRS_ZFUNC = 23,
	D3DRS_ALPHABLENDENABLE = 27,
	D3DRS_STENCILENABLE = 52,
	D3DRS_STENCILFAIL = 53,
	D3DRS_STENCILZFAIL = 54,
	D3DRS_STENCILPASS = 55,
	D3DRS_STENCILFUNC = 56,
	D3DRS_ALPHAFUNC = 25,
	D3DRS_ALPHAREF = 24,
	D3DRS_COLORWRITEENABLE = 168,
	D3DRS_BLENDOP = 171,
	D3DRS_SCISSORTESTENABLE = 174,
	D3DRS_SLOPESCALEDEPTHBIAS = 175,
	D3DRS_TWOSIDEDSTENCILMODE = 185,
	D3DRS_CCW_STENCILFAIL = 186,
	D3DRS_CCW_STENCILZFAIL = 187,
	D3DRS_CCW_STENCILPASS = 188,
	D3DRS_CCW_STENCILFUNC = 189,
	D3DRS_SRGBWRITEENABLE = 194,
	D3DRS_DEPTHBIAS = 195,
	D3DRS_SEPARATEALPHABLENDENABLE = 206,
	D3DRS_SRCBLENDALPHA = 207,
	D3DRS_DESTBLENDALPHA = 208,
	D3DRS_BLENDOPALPHA = 209,
};

// D3DSAMPLERSTATETYPE
enum
{
	D3DSAMP_ADDRESSU = 1,
	D3DSAMP_ADDRESSV = 2,
	D3DSAMP_ADDRESSW = 3,
	D3DSAMP_MAGFILTER = 5,
	D3DSAMP_MINFILTER = 6,
	D3DSAMP_MIPFILTER = 7,
	D3DSAMP_MIPMAPLODBIAS = 8,
	D3DSAMP_MAXANISOTROPY = 10,
	D3DSAMP_SRGBTEXTURE = 11,
};

// The COM methods the reconstruction calls on objects other than the device, by vtable slot (IUnknown's first).
struct IUnknownVtbl
{
	long(__stdcall *QueryInterface)(void *object, const void *iid, void **out);
	unsigned long(__stdcall *AddRef)(void *object);
	unsigned long(__stdcall *Release)(void *object);
};

// Releases a COM object and clears the pointer to it, as the renderer's release macro does: again while the debugging
// variable `alwaysfails` is set, which nothing does (the second Release would be on a null object).
extern int alwaysfails;
template <class T> static inline void R_ReleaseAndClear(T *&object)
{
	do
	{
		(*(IUnknownVtbl **)object)->Release((void *)object);
		object = nullptr;
	} while (alwaysfails);
}

struct D3DLOCKED_RECT
{
	int Pitch;
	void *pBits;
};
static_assert(sizeof(D3DLOCKED_RECT) == 0x10, "D3DLOCKED_RECT");

// D3DSURFACE_DESC and D3DVOLUME_DESC share their size and their first four fields.
struct D3DSURFACE_DESC
{
	unsigned int Format;
	unsigned int Type;
	unsigned int Usage;
	unsigned int Pool;
	unsigned int MultiSampleType;
	unsigned int MultiSampleQuality;
	unsigned int Width;
	unsigned int Height;
};
struct D3DVOLUME_DESC
{
	unsigned int Format;
	unsigned int Type;
	unsigned int Usage;
	unsigned int Pool;
	unsigned int Width;
	unsigned int Height;
	unsigned int Depth;
};

struct IDirect3DTexture9Vtbl
{
	void *methods[17];  // IUnknown, IDirect3DResource9, IDirect3DBaseTexture9
	long(__stdcall *GetLevelDesc)(void *texture, unsigned int level, void *desc);  // the same slot in the cube and volume textures
	long(__stdcall *GetSurfaceLevel)(void *texture, unsigned int level, IDirect3DSurface9 **surface);
	long(__stdcall *LockRect)(void *texture, unsigned int level, D3DLOCKED_RECT *lockedRect, const RECT *rect, unsigned int flags);
	long(__stdcall *UnlockRect)(void *texture, unsigned int level);
};
struct IDirect3DCubeTexture9Vtbl
{
	void *methods[19];  // IUnknown, IDirect3DResource9, IDirect3DBaseTexture9, GetLevelDesc, GetCubeMapSurface
	long(__stdcall *LockRect)(void *texture, unsigned int face, unsigned int level, D3DLOCKED_RECT *lockedRect, const RECT *rect, unsigned int flags);
	long(__stdcall *UnlockRect)(void *texture, unsigned int face, unsigned int level);
};

struct IDirect3DSurface9Vtbl
{
	void *methods[12];  // IUnknown, IDirect3DResource9, GetContainer
	long(__stdcall *GetDesc)(void *surface, D3DSURFACE_DESC *desc);
	long(__stdcall *LockRect)(void *surface, D3DLOCKED_RECT *lockedRect, const RECT *rect, unsigned int flags);
	long(__stdcall *UnlockRect)(void *surface);
};
static_assert(__builtin_offsetof(IDirect3DSurface9Vtbl, LockRect) == 0x68, "IDirect3DSurface9::LockRect");

struct D3DLOCKED_BOX
{
	int RowPitch;
	int SlicePitch;
	void *pBits;
};
static_assert(sizeof(D3DLOCKED_BOX) == 0x10, "D3DLOCKED_BOX");

struct D3DBOX
{
	unsigned int Left;
	unsigned int Top;
	unsigned int Right;
	unsigned int Bottom;
	unsigned int Front;
	unsigned int Back;
};

struct IDirect3DVolumeTexture9Vtbl
{
	void *methods[19];  // IUnknown, IDirect3DResource9, IDirect3DBaseTexture9, GetLevelDesc, GetVolumeLevel
	long(__stdcall *LockBox)(void *texture, unsigned int level, D3DLOCKED_BOX *lockedVolume, const D3DBOX *box, unsigned int flags);
	long(__stdcall *UnlockBox)(void *texture, unsigned int level);
	long(__stdcall *AddDirtyBox)(void *texture, const D3DBOX *dirtyBox);
};
static_assert(__builtin_offsetof(IDirect3DVolumeTexture9Vtbl, LockBox) == 0x98, "IDirect3DVolumeTexture9::LockBox");
static_assert(__builtin_offsetof(IDirect3DVolumeTexture9Vtbl, AddDirtyBox) == 0xA8, "IDirect3DVolumeTexture9::AddDirtyBox");

struct IDirect3DSwapChain9Vtbl
{
	void *methods[3];  // IUnknown
	long(__stdcall *Present)(void *swapChain, const RECT *sourceRect, const RECT *destRect, HWND destWindowOverride, const void *dirtyRegion, unsigned int flags);
};

// IDirect3D9: what the machine's adapters can do, and the device's creation.
struct IDirect3D9;
struct D3DDISPLAYMODE;
struct D3DCAPS9;
struct IDirect3D9Vtbl
{
	void *methods[4];  // IUnknown, RegisterSoftwareDevice
	unsigned int(__stdcall *GetAdapterCount)(IDirect3D9 *d3d9);  // 4
	void *GetAdapterIdentifier;  // 5
	unsigned int(__stdcall *GetAdapterModeCount)(IDirect3D9 *d3d9, unsigned int adapter, unsigned int format);  // 6
	long(__stdcall *EnumAdapterModes)(IDirect3D9 *d3d9, unsigned int adapter, unsigned int format, unsigned int mode, D3DDISPLAYMODE *out);  // 7
	long(__stdcall *GetAdapterDisplayMode)(IDirect3D9 *d3d9, unsigned int adapter, D3DDISPLAYMODE *out);  // 8
	void *CheckDeviceType;  // 9
	long(__stdcall *CheckDeviceFormat)(IDirect3D9 *d3d9, unsigned int adapter, unsigned int deviceType, unsigned int adapterFormat, unsigned int usage, unsigned int resourceType, unsigned int checkFormat);  // 10
	long(__stdcall *CheckDeviceMultiSampleType)(IDirect3D9 *d3d9, unsigned int adapter, unsigned int deviceType, unsigned int surfaceFormat, int windowed, unsigned int multiSampleType, unsigned int *qualityLevels);  // 11
	long(__stdcall *CheckDepthStencilMatch)(IDirect3D9 *d3d9, unsigned int adapter, unsigned int deviceType, unsigned int adapterFormat, unsigned int renderTargetFormat, unsigned int depthStencilFormat);  // 12
	void *CheckDeviceFormatConversion;  // 13
	long(__stdcall *GetDeviceCaps)(IDirect3D9 *d3d9, unsigned int adapter, unsigned int deviceType, D3DCAPS9 *caps);  // 14
	HMONITOR(__stdcall *GetAdapterMonitor)(IDirect3D9 *d3d9, unsigned int adapter);  // 15
	long(__stdcall *CreateDevice)(IDirect3D9 *d3d9, unsigned int adapter, unsigned int deviceType, HWND focusWindow, unsigned int behaviorFlags, D3DPRESENT_PARAMETERS *presentParameters, void **device);  // 16
};
struct IDirect3D9
{
	const IDirect3D9Vtbl *lpVtbl;
};
static_assert(__builtin_offsetof(IDirect3D9Vtbl, CheckDeviceFormat) == 0x50, "IDirect3D9::CheckDeviceFormat");
static_assert(__builtin_offsetof(IDirect3D9Vtbl, CreateDevice) == 0x80, "IDirect3D9::CreateDevice");
extern "C" IDirect3D9 *__stdcall Direct3DCreate9(unsigned int sdkVersion);

// D3DCAPS9, as far as read.
struct D3DCAPS9
{
	unsigned int DeviceType;
	unsigned int AdapterOrdinal;
	unsigned int Caps;
	unsigned int Caps2;
	char unknown10[0x24 - 0x10];
	unsigned int RasterCaps;
	char unknown28[0x3C - 0x28];
	unsigned int TextureCaps;
	unsigned int TextureFilterCaps;
	char unknown44[0x58 - 0x44];
	unsigned int MaxTextureWidth;
	unsigned int MaxTextureHeight;
	char unknown60[0x6C - 0x60];
	unsigned int MaxAnisotropy;
	char unknown70[0xA4 - 0x70];
	unsigned int MaxUserClipPlanes;
	char unknownA8[0xC4 - 0xA8];
	unsigned int VertexShaderVersion;
	unsigned int MaxVertexShaderConst;
	unsigned int PixelShaderVersion;
	char unknownD0[0x130 - 0xD0];
};
static_assert(__builtin_offsetof(D3DCAPS9, RasterCaps) == 0x24, "D3DCAPS9::RasterCaps");
static_assert(__builtin_offsetof(D3DCAPS9, MaxUserClipPlanes) == 0xA4, "D3DCAPS9::MaxUserClipPlanes");
static_assert(sizeof(D3DCAPS9) == 0x130, "D3DCAPS9");
