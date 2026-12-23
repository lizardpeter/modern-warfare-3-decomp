// Vulkan's versions of gfx_d3d/r_video_convert.cpp's functions (engine.h): the frame converted to YUV for video capture.

#include <string.h>

#include "engine.h"
#include "gfx_copy.h"
#include "vk_platform.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_video_convert.h"

void *operator new(size_t size);

// How many tokens a program has, its end token included. A comment holds its length, and so does every instruction.
static u32 TokenCount(const u32 *tokens)
{
	u32 at = 1;  // the version
	while (tokens[at] != 0x0000FFFF)
		at += 1 + ((tokens[at] & 0xFFFF) == 0xFFFE ? tokens[at] >> 16 & 0x7FFF : tokens[at] >> 24 & 0xF);
	return at + 1;
}

static VkEngineShader *MakeShader(const u32 *tokens)
{
	VkEngineShader *shader = (VkEngineShader *)GfxVkPlatform_Alloc(sizeof(VkEngineShader));
	if (shader)
	{
		shader->shader = GfxVkShader_FromSm3(tokens, TokenCount(tokens));
		shader->samplers = 1;  // the pixel shader's s0; all their constants are their own
	}
	return shader;
}

static void FreeShader(VkEngineShader *shader)
{
	if (shader && shader->shader)
		GfxVkShader_Destroy(shader->shader);
	GfxVkPlatform_Free(shader);
}

void VkVideoConvert_FreeShaders()
{
	GfxVideoConvert *convert = &data_1448D0E40;
	FreeShader(VkShaderOf(convert->pixelShader));
	FreeShader(VkShaderOf(convert->vertexShader));
	GfxVkPlatform_Free((void *)convert->vertexDecl);
	convert->pixelShader = nullptr;
	convert->vertexShader = nullptr;
	convert->vertexDecl = nullptr;
}

static IDirect3DBaseTexture9 *MakeTexture(int width, int height, u32 usage, u32 pool)
{
	VkTextureParms parms = {};
	parms.width = width;
	parms.height = height;
	parms.depth = parms.levels = 1;
	parms.usage = usage;
	parms.pool = pool;
	parms.d3dFormat = 0x15;  // A8R8G8B8
	return (IDirect3DBaseTexture9 *)VkTexture_Create(&parms);
}

// For sub_14021C3D0.
extern "C" void Vk_sub_14021C3D0()
{
	GfxVideoConvert *convert = &data_1448D0E40;
	const int height = convert->height;
	const int width = convert->width;
	const int size = height * width;
	convert->planeY = (unsigned char *)operator new((size_t)(long long)size);
	convert->planeU = (unsigned char *)operator new((size_t)(long long)(size / 4));
	convert->planeV = (unsigned char *)operator new((size_t)(long long)(size / 4));
	convert->target = MakeTexture(width, height, 1, 0);  // D3DUSAGE_RENDERTARGET
	convert->source = MakeTexture(width, height, 1, 0);
	convert->readback = MakeTexture(width, height, 0, 2);  // D3DPOOL_SYSTEMMEM

	static const float quad[4][6] = {
		{-1.0f, -1.0f, 0.0f, 1.0f, 0.0f, 1.0f},
		{1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 1.0f},
		{1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f},
		{-1.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f},
	};
	VkGeometryBuffer *buffer = VkGeometryBuffer_Create(sizeof(quad), false, false);
	convert->vertexBuffer = (IDirect3DVertexBuffer9 *)buffer;
	if (void *vertices = buffer ? VkGeometryBuffer_Lock(buffer, 0, 0, 0) : nullptr)
	{
		memcpy(vertices, quad, sizeof(quad));
		VkGeometryBuffer_Unlock(buffer);
	}

	const D3DVERTEXELEMENT9 elements[3] = {
		{0, 0, 3, 0, 0, 0},      // FLOAT4 POSITION
		{0, 0x10, 1, 0, 5, 0},   // FLOAT2 TEXCOORD
		{0xFF, 0, 0x11, 0, 0, 0},  // D3DDECL_END
	};
	GfxVkVertexLayout layout;
	convert->vertexDecl = GfxVkD3d9_VertexLayout(elements, &layout)
		? (IDirect3DVertexDeclaration9 *)GfxVkVertexLayout_Create(&layout) : nullptr;
	convert->vertexShader = (IDirect3DVertexShader9 *)MakeShader(data_14049DE30);
	convert->pixelShader = (IDirect3DPixelShader9 *)MakeShader(data_14049DEE0);
	convert->inited = true;
}

// Draws `source` through the conversion shader over all of `target`. With a device of its own, so that nothing the engine's
// draws have set changes. Direct3D's pixel centres and the sampler's filters as the last draw left them are the original's;
// the capture takes the values as they are, so what that draw left of sRGB reads and writes isn't.
static void Convert(const GfxVideoConvert *convert)
{
	const GfxVkD3d9States *states;
	GfxVkD3d9RenderState wanted = {};
	wanted.stateBits[0] = 0x18000800;  // colour and alpha written, no alpha test, both faces drawn
	wanted.stateBits[1] = 2;           // no depth test
	wanted.targetAlphaMax = 255;
	states = GfxVkD3d9_States(&wanted);
	float mipBias;
	memcpy(&mipBias, &dx.mipBias, sizeof(mipBias));
	const u32 clamped = 3u << 20 | 3u << 22;  // D3DTADDRESS_CLAMP
	const VkSampler sampler = GfxVkD3d9_Sampler((gfxCmdBufState.decodedSamplerState[0] & ~0x4F00000u) | clamped, mipBias, false);
	const VkEngineShader *vertexShader = VkShaderOf(convert->vertexShader), *pixelShader = VkShaderOf(convert->pixelShader);
	const VkGeometryBuffer *quad = VkBufferOf(convert->vertexBuffer);
	const VkCommandBuffer commands = VkCommands();
	if (!states || !sampler || !vertexShader || !pixelShader || !quad || !convert->vertexDecl || !commands)
		return;
	GfxVkImage *target = &VkTextureOf(convert->target)->image, *source = &VkTextureOf(convert->source)->image;
	// Direct3D's triangle fan, which not every Vulkan GPU has
	static const unsigned short indices[6] = {0, 1, 2, 0, 2, 3};
	GfxVkUpload upload;
	if (!GfxVkUpload_Alloc(sizeof(indices), 2, &upload))
		return;
	memcpy(upload.data, indices, sizeof(indices));
	static GfxDevice device;  // too large for the stack
	device.Begin(commands);
	device.SetPixelCenters(true);
	device.SetRenderTargets(1, &target, nullptr);
	const int all[4] = {0, 0, (int)target->extent.width, (int)target->extent.height};
	device.SetViewport(all, 0.0f, 1.0f);
	device.SetScissor(all);
	device.SetRenderStates(states->blend, states->depthStencil, states->rasterizer, 0);
	device.SetPixelVariant(&states->pixelVariant);
	device.SetVertexLayout(VkLayoutOf(convert->vertexDecl));
	device.SetTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
	device.SetVertexBuffer(0, quad->current, quad->currentOffset, 0x18);
	device.SetIndexBuffer(upload.buffer, upload.offset, VK_INDEX_TYPE_UINT16);
	device.SetShader(GFXVK_VS, vertexShader->shader);
	device.SetShader(GFXVK_PS, pixelShader->shader);
	device.SetTexture(GFXVK_PS, 0, source, source->textureView);
	device.SetSampler(GFXVK_PS, 0, sampler);
	device.DrawIndexed(6, 1, 0, 0, 0);
	device.End();
	VkRecording()->Continue(commands);
}

// For sub_14021BF30.
extern "C" void Vk_sub_14021BF30()
{
	GfxVideoConvert *convert = &data_1448D0E40;
	VkTexture *target = VkTextureOf(convert->target), *source = VkTextureOf(convert->source);
	VkTexture *readback = VkTextureOf(convert->readback);
	VkTexture_StretchRect(VkTextureOf(gfxRenderTargets[1].color), nullptr, source, nullptr, 0);  // D3DTEXF_NONE
	Convert(convert);
	const int width = convert->width;
	const int height = convert->height;
	// the system memory texture's rows are width * 4 bytes apart, what the original took every driver's to be (B0035)
	VkTexture_ReadBack(target, readback->shadow, (u32)width * 4);
	const unsigned char *pixels = readback->shadow;
	unsigned char *planeY = convert->planeY;
	unsigned char *planeU = convert->planeU;
	unsigned char *planeV = convert->planeV;
	for (int y = 0; y < height; y += 2)
	{
		const unsigned char *upper = pixels + (long long)(y * width * 4);
		const unsigned char *lower = pixels + (long long)(y * width * 4 + width * 4);
		unsigned char *upperY = planeY + (long long)(y * width);
		unsigned char *lowerY = planeY + (long long)(y * width + width);
		for (int x = 0; x < width; x += 2)
		{
			upperY[0] = upper[2];
			upperY[1] = upper[6];
			lowerY[0] = lower[2];
			lowerY[1] = lower[6];
			*planeU++ = lower[5] + lower[1] + upper[5] + upper[1];
			*planeV++ = upper[0] + lower[4] + lower[0] + upper[4];
			upper += 8;
			lower += 8;
			upperY += 2;
			lowerY += 2;
		}
	}
	R_InitCmdBufState(&gfxCmdBufState);
}
