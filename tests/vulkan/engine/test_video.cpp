// sources: vk_frame.cpp vk_copies.cpp r_video_convert.cpp
// The frame converted to YUV for video capture (Vk_sub_14021C3D0, Vk_sub_14021BF30), against the same worked out here. The
// game's two shaders stay in its exe: these are their formulas written again.
#include <math.h>
#include <new>

#include "gfx_copy.h"
#include "textures.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_video_convert.h"

enum { W = 32, H = 24, FW = 96, FH = 72 };  // the video, and the frame: three times as large, so no texel is halfway

DxGlobals dx;
GfxVideoConvert data_1448D0E40;
GfxRenderTarget gfxRenderTargets[16];
GfxCmdBufState gfxCmdBufState;
extern const unsigned int data_14049DE30[64] = {
	0xFFFE0300, 0x0002FFFE, 0x0000FFFF, 0x0000FFFF,  // a comment whose words look like end tokens
	0x0200001F, 0x80000000, 0x900F0000, 0x0200001F, 0x80000005, 0x900F0001, 0x0200001F, 0x80000000, 0xE00F0000, 0x0200001F,
	0x80000005, 0xE0030001, 0x02000001, 0xE00F0000, 0x90E40000, 0x02000001, 0xE0030001, 0x90E40001, 0x0000FFFF, 0xDEADBEEF};
unsigned int s_pixelTokens[128] __asm__("data_14049DEE0");  // the exe's name: assembled below
static int s_resets;
void R_InitCmdBufState(GfxCmdBufState *) { s_resets++; }

extern "C" void Vk_sub_14021C3D0();
extern "C" void Vk_sub_14021BF30();

VkGeometryBuffer *VkGeometryBuffer_Create(u32 size, bool, bool)
{
	VkGeometryBuffer *buffer = (VkGeometryBuffer *)calloc(1, sizeof(VkGeometryBuffer));
	CHECK(GfxVkBuffer_Create(&buffer->buffer, size + 16, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, true), "%s", gfxVk.error);
	buffer->current = buffer->buffer.buffer;
	buffer->currentOffset = 16;  // a draw must take it from here
	return buffer;
}
void *VkGeometryBuffer_Lock(VkGeometryBuffer *buffer, u32, u32, u32) { return (u8 *)buffer->buffer.allocation.mapped + 16; }
void VkGeometryBuffer_Unlock(VkGeometryBuffer *) {}

// BT.601's studio range: Y in red, a quarter of U in green and of V in blue.
static void Yuv(u32 argb, double out[3])
{
	const double r = argb >> 16 & 255, g = argb >> 8 & 255, b = argb & 255;
	out[0] = 16 + (65.481 * r + 128.553 * g + 24.966 * b) / 255;
	out[1] = (128 + (-37.797 * r - 74.203 * g + 112 * b) / 255) / 4;
	out[2] = (128 + (112 * r - 93.786 * g - 18.214 * b) / 255) / 4;
}

int main()
{
	if (!StartVulkan())
		return 1;
	MakeDrawing();
	std::string error;
	const std::vector<u32> program = Sm3_Assemble("ps_3_0\ndcl_texcoord v0.xy\ndcl_2d s0\n"
		"def c0, 0.256788, 0.504129, 0.0979059, 0.0627451\ndef c1, -0.0370559, -0.0727480, 0.1098039, 0.1254902\n"
		"def c2, 0.1098039, -0.0919471, -0.0178569, 0.1254902\n"
		"texld r0, v0, s0\ndp3 r1.x, r0, c0\nadd r1.x, r1.x, c0.w\ndp3 r1.y, r0, c1\nadd r1.y, r1.y, c1.w\n"
		"dp3 r1.z, r0, c2\nadd r1.z, r1.z, c2.w\nmov r1.w, c0.w\nmov oC0, r1\n", &error);
	CHECK(!program.empty() && program.size() <= 128, "%s", error.c_str());
	memcpy(s_pixelTokens, program.data(), program.size() * 4);

	for (u32 samples = 1; samples <= 4; samples *= 4)
	{
		VkTexture *frame = Texture(FW, FH, 0x15, 1, samples);
		gfxRenderTargets[1].color = (IDirect3DSurface9 *)frame;
		data_1448D0E40.width = W;
		data_1448D0E40.height = H;
		Vk_sub_14021C3D0();
		CHECK(data_1448D0E40.inited, "not marked as made");
		VkTargets_SetColor(0, frame, FW, FH);
		VkTargets_SetViewport(5, 6, 7, 8, 0, 1);  // the conversion has its own
		for (u32 round = 0; round < 3; round++)
		{
			// the filters the last draw left, with sRGB reads and wrapping, which don't count: point, or linear
			const bool linear = round == 2;
			gfxCmdBufState.decodedSamplerState[0] = linear ? 0x4012200 : 0x4011100;
			// blocks of a video pixel's size, each a colour
			std::vector<u32> colors(W * H);
			VkTargets_SetViewport(0, 0, FW, FH, 0, 1);
			for (int i = 0; i < W * H; i++)
			{
				colors[i] = (u32)(i * 7919 + round * 104729) * 2654435761u >> 8;
				const RECT block = {i % W * 3, i / W * 3, i % W * 3 + 3, i / W * 3 + 3};
				VkTargets_Clear(1, &block, 1, colors[i], 0, 0, false);
			}
			VkTargets_SetViewport(5, 6, 7, 8, 0, 1);
			Vk_sub_14021BF30();
			int worst = 0, worstChroma = 0;
			for (int y = 0; y < H; y += 2)
			{
				for (int x = 0; x < W; x += 2)
				{
					double u = 0, v = 0;
					for (int k = 0; k < 4; k++)
					{
						const int px = x + (k & 1), py = y + (k >> 1);
						// Direct3D 9's pixel centres put a pixel's on the corner of its texel, which a linear filter
						// makes the mean of the four around it (at the edge, the nearest again)
						double yuv[3] = {};
						for (int around = 0; around < 4; around++)
						{
							const int tx = px - (linear ? around & 1 : 0), ty = py - (linear ? around >> 1 : 0);
							double one[3];
							Yuv(colors[(ty < 0 ? 0 : ty) * W + (tx < 0 ? 0 : tx)], one);
							for (int c = 0; c < 3; c++)
								yuv[c] += one[c] / 4;
						}
						const int off = abs(data_1448D0E40.planeY[py * W + px] - (int)lround(yuv[0]));
						worst = off > worst ? off : worst;
						u += yuv[1];
						v += yuv[2];
					}
					const int at = y / 2 * (W / 2) + x / 2;
					const int offU = abs(data_1448D0E40.planeU[at] - (int)lround(u)), offV = abs(data_1448D0E40.planeV[at] - (int)lround(v));
					worstChroma = offU > worstChroma ? offU : worstChroma;
					worstChroma = offV > worstChroma ? offV : worstChroma;
				}
			}
			// each quarter is rounded to 8 bits before the four are added
			CHECK(worst <= 1 && worstChroma <= 3, "%u samples, round %u: Y off by %d, U and V by %d", samples, round, worst, worstChroma);
			// the engine's own drawing goes on where it was
			Draw((const Vertex[3]){{-1, 1, 0, 1, 1, 1, 1, 1}, {3, 1, 0, 1, 1, 1, 1, 1}, {-1, -3, 0, 1, 1, 1, 1, 1}}, 3);
			VkTexture *copy = Texture(FW, FH, 0x15, 1);
			VkTexture_StretchRect(frame, nullptr, copy, nullptr, 0);
			const std::vector<u32> after = Pixels(copy);
			CHECK(after[7 * FW + 6] == 0xFFFFFFFF && after[13 * FW + 11] == 0xFFFFFFFF && after[14 * FW + 12] != 0xFFFFFFFF
				&& after[5 * FW + 4] != 0xFFFFFFFF, "the viewport after a conversion");
			VkTexture_Release(copy);
			if (round == 1)
				VkFrame_Submit();
		}
		GfxVideoConvert *convert = &data_1448D0E40;
		for (IDirect3DBaseTexture9 *texture : {convert->target, convert->source, convert->readback})
			VkTexture_Release(VkTextureOf(texture));
		VkTexture_Release(frame);
		VkRenderer_WaitIdle();
		GfxVkBuffer_Destroy(&VkBufferOf(convert->vertexBuffer)->buffer);
		free(convert->vertexBuffer);
		for (VkEngineShader *shader : {VkShaderOf(convert->vertexShader), VkShaderOf(convert->pixelShader)})
		{
			GfxVkShader_Destroy(shader->shader);
			free(shader);
		}
		free((void *)convert->vertexDecl);
		for (unsigned char *plane : {convert->planeY, convert->planeU, convert->planeV})
			operator delete(plane);
		*convert = {};
	}
	CHECK(s_resets == 6, "the state was reset %d times", s_resets);
	FreeDrawing();
	GfxVkCopy_Shutdown();
	GfxVkPipelines_Shutdown();
	return Finish("video");
}
