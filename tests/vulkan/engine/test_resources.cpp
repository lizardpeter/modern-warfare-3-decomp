// sources: vk_resources_engine.cpp
// The textures and buffers behind the engine's Direct3D pointers (enhanced/gfx_vk/engine/vk_resources_engine.cpp), on a real
// Vulkan driver: every byte written is compared with what the image then holds, kept here in a plain copy of what
// Direct3D 9 would hold; buffers are checked by drawing with them.
#include "check.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "../sm3_asm.cpp"
#include "gfx_d3d/d3d9_vertex_element.h"
#include "sm3_spirv.h"

void VkTargets_Forget(const VkTexture *) {}  // no texture here is a render target the frame knows (vk_frame.cpp)

enum : u32 { A8R8G8B8 = 0x15, X8R8G8B8 = 0x16, A8 = 0x1C, L8 = 0x32, A8L8 = 0x33, D24S8 = 0x4B, D24X8 = 0x4D, D16 = 0x50,
	G16R16F = 0x70, R32F = 0x72, A32B32G32R32F = 0x74, DXT1 = 0x31545844, DXT3 = 0x33545844, DXT5 = 0x35545844 };
enum : u32 { NOOVERWRITE = 0x1000, DISCARD = 0x2000 };

static u32 s_checks;
#ifdef SYNCHRONIZATION  // test_resources_order.cpp
static const bool s_synchronization = true;
#else
static const bool s_synchronization = false;
#endif
#define EXPECT(condition, ...) do { s_checks++; if (s_failures < 40) CHECK(condition, __VA_ARGS__); } while (0)

static u32 s_random = 1;
static u32 Random(u32 count)
{
	s_random ^= s_random << 13;
	s_random ^= s_random >> 17;
	s_random ^= s_random << 5;
	return s_random % count;
}

// ---- frames ------------------------------------------------------------------------------------------------
static GfxDevice s_device;
static VkCommandBuffer s_commands;

static void Begin()
{
	s_commands = GfxVk_BeginFrame();
	s_device.Begin(s_commands);
}

// As VkRecording does (vk_frame.cpp).
static void Flush()
{
	if (VkResources_Waiting())
	{
		s_device.EndPass();
		VkResources_Flush(s_commands);
	}
}

static void End(bool wait = true)
{
	s_device.End();
	EXPECT(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
	if (wait)
		GfxVk_WaitIdle();
}

static void Frames(u32 count)
{
	for (u32 i = 0; i < count; i++)
	{
		Begin();
		End(false);
	}
	GfxVk_WaitIdle();
}

// ---- what Direct3D would hold ------------------------------------------------------------------------------
struct Layout { u32 block, bytes; };
static Layout LayoutOf(u32 format)
{
	switch (format)
	{
	case A8: case L8: return {1, 1};
	case A8L8: return {1, 2};
	case A32B32G32R32F: return {1, 16};
	case DXT1: return {4, 8};
	case DXT3: case DXT5: return {4, 16};
	default: return {1, 4};
	}
}

static u32 Size(u32 size, u32 level) { return size >> level ? size >> level : 1; }

struct Model
{
	VkTexture *texture;
	VkTextureParms parms;
	u32 levels, faces;
	Layout layout;
	std::vector<std::vector<u8>> texels;  // by face, then level: tight

	u32 Blocks(u32 texelCount) const { return (texelCount + layout.block - 1) / layout.block; }
	u32 Row(u32 level) const { return Blocks(Size(parms.width, level)) * layout.bytes; }
	u32 Rows(u32 level) const { return Blocks(Size(parms.height, level)); }
	u32 Depth(u32 level) const { return parms.volume ? Size(parms.depth, level) : 1; }
	std::vector<u8> &At(u32 face, u32 level) { return texels[face * levels + level]; }

	Model(const VkTextureParms &p) : parms(p), layout(LayoutOf(p.d3dFormat))
	{
		texture = VkTexture_Create(&p);
		CHECK(texture, "create %x: %s", p.d3dFormat, gfxVk.error);
		faces = p.cube ? 6 : 1;
		levels = p.levels;
		if (!levels)
			for (levels = 1; Size(p.width, levels - 1) > 1 || Size(p.height, levels - 1) > 1 || (p.volume && Size(p.depth, levels - 1) > 1);)
				levels++;
		if (texture)
			CHECK(texture->levels == levels && (p.pool == 2 || texture->image.mipLevels == levels), "%u levels, expected %u",
				texture->levels, levels);
		for (u32 face = 0; face < faces; face++)
			for (u32 level = 0; level < levels; level++)
				texels.push_back(std::vector<u8>((size_t)Row(level) * Rows(level) * Depth(level)));
	}

	// Random texels in a box of blocks, given with padding between the rows and slices.
	void Write(u32 face, u32 level, u32 bx, u32 by, u32 z, u32 bw, u32 bh, u32 d, bool toTexture = true)
	{
		const u32 pitch = bw * layout.bytes + Random(3) * 12, slice = pitch * bh + (d > 1 ? 20 : 0);
		std::vector<u8> data((size_t)slice * d);
		for (u8 &byte : data)
			byte = (u8)Random(256);
		for (u32 s = 0; s < d; s++)
			for (u32 y = 0; y < bh; y++)
				memcpy(&At(face, level)[((size_t)(z + s) * Rows(level) + by + y) * Row(level) + bx * layout.bytes],
					&data[(size_t)s * slice + y * pitch], bw * layout.bytes);
		if (!toTexture)
			return;
		const u32 x = bx * layout.block, y = by * layout.block, w = Size(parms.width, level), h = Size(parms.height, level);
		const u32 right = x + bw * layout.block, bottom = y + bh * layout.block;
		EXPECT(VkTexture_Write(texture, face, level, x, y, z, (right < w ? right : w) - x, (bottom < h ? bottom : h) - y, d,
			data.data(), pitch, slice), "write %x: %s", parms.d3dFormat, gfxVk.error);
	}
	void WriteLevel(u32 face, u32 level) { Write(face, level, 0, 0, 0, Row(level) / layout.bytes, Rows(level), Depth(level)); }
	void WriteAll()
	{
		for (u32 face = 0; face < faces; face++)
			for (u32 level = 0; level < levels; level++)
				WriteLevel(face, level);
	}
	void WriteSome(u32 count, bool toTexture = true)
	{
		while (count--)
		{
			const u32 face = Random(faces), level = Random(levels), w = Row(level) / layout.bytes, h = Rows(level), d = Depth(level);
			const u32 x = Random(w), y = Random(h), z = Random(d);
			Write(face, level, x, y, z, 1 + Random(w - x), 1 + Random(h - y), 1 + Random(d - z), toTexture);
		}
	}

	// One level of the image as the GPU has it against the copy here.
	void Compare(const char *when)
	{
		size_t total = 0;
		const bool expanded = parms.srgbReads && (parms.d3dFormat == L8 || parms.d3dFormat == A8L8);
		const u32 factor = expanded ? 4 / layout.bytes : 1;
		for (const auto &level : texels)
			total += (level.size() * factor + 15) & ~15;
		GfxVkBuffer buffer;
		CHECK(GfxVkBuffer_Create(&buffer, total, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true), "%s", gfxVk.error);
		Begin();
		Flush();
		const VkImageLayout after = texture->image.layout;
		GfxVkImage_Transition(s_commands, &texture->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		size_t offset = 0;
		for (u32 i = 0; i < texels.size(); i++)
		{
			const u32 level = i % levels;
			VkBufferImageCopy region = {};
			region.bufferOffset = offset;
			region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, i / levels, 1};
			region.imageExtent = {Size(parms.width, level), Size(parms.height, level), Depth(level)};
			vk.CmdCopyImageToBuffer(s_commands, texture->image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer.buffer, 1, &region);
			offset += (texels[i].size() * factor + 15) & ~15;
		}
		// as a draw leaves it: later writes are no longer loading
		GfxVkImage_Transition(s_commands, &texture->image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		End();
		EXPECT(after == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL || after == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, "layout %d", after);
		offset = 0;
		for (u32 i = 0; i < texels.size(); i++)
		{
			std::vector<u8> expected = texels[i];
			if (expanded)
			{
				expected.clear();
				for (size_t t = 0; t < texels[i].size(); t += layout.bytes)
				{
					const u8 l = texels[i][t], a = layout.bytes == 2 ? texels[i][t + 1] : 255;
					const u8 bgra[4] = {l, l, l, a};
					expected.insert(expected.end(), bgra, bgra + 4);
				}
			}
			const u8 *got = (const u8 *)buffer.allocation.mapped + offset;
			size_t at = 0;
			while (at < expected.size() && got[at] == expected[at])
				at++;
			EXPECT(at == expected.size(), "%s: format %x %ux%ux%u%s, face %u level %u: byte %zu is %02x, expected %02x", when,
				parms.d3dFormat, parms.width, parms.height, parms.depth, parms.cube ? " cube" : "", i / levels, i % levels, at,
				got[at], expected[at]);
			offset += (expected.size() + 15) & ~15;
		}
		GfxVkBuffer_Destroy(&buffer);
	}
};

static VkTextureParms Parms(u32 format, u32 width, u32 height, u32 depth = 0)
{
	VkTextureParms parms = {};
	parms.d3dFormat = format;
	parms.width = width;
	parms.height = height;
	parms.depth = depth ? depth : 1;
	parms.volume = depth != 0;
	parms.pool = 1;
	return parms;
}

// ---- every format and shape --------------------------------------------------------------------------------
static void TestTexels()
{
	const u32 formats[] = {A8R8G8B8, X8R8G8B8, A8, L8, A8L8, G16R16F, R32F, A32B32G32R32F, DXT1, DXT3, DXT5};
	u32 count = 0;
	for (u32 format : formats)
	{
		if (s_synchronization && LayoutOf(format).block > 1)
			continue;  // the layer takes the small levels of a compressed image for parts of each other
		const VkTextureParms shapes[] = {Parms(format, 16, 8), Parms(format, 13, 7), Parms(format, 37, 1), Parms(format, 130, 66),
			Parms(format, 5, 70), Parms(format, 9, 6, 5), Parms(format, 3, 5, 17), Parms(format, 16, 16, 16),
			Parms(format, 10, 10), Parms(format, 32, 32)};
		for (u32 shape = 0; shape < 10; shape++)
		{
			for (u32 way = 0; way < 4; way++)  // loaded; dynamic; locked; loaded in pieces
			{
				VkTextureParms parms = shapes[shape];
				parms.cube = shape >= 8;
				parms.srgbReads = (count++ & 1) != 0;
				if (shape == 9)
					parms.levels = 2;
				if (way == 1)
				{
					parms.usage = 0x200;
					parms.pool = 0;
				}
				Model model(parms);
				if (!model.texture)
					continue;
				if (way == 2)
				{
					for (u32 face = 0; face < model.faces; face++)
					{
						for (u32 level = 0; level < model.levels; level++)
						{
							if (Random(4) == 0)
								continue;  // never written: Direct3D's zeros
							model.Write(face, level, 0, 0, 0, model.Row(level) / model.layout.bytes, model.Rows(level), model.Depth(level), false);
							u32 rowPitch, slicePitch;
							u8 *bits = VkTexture_Lock(model.texture, face, level, &rowPitch, &slicePitch);
							EXPECT(bits && rowPitch >= model.Row(level) && slicePitch >= rowPitch * model.Rows(level), "lock: %s", gfxVk.error);
							EXPECT(!VkResources_Waiting() , "a flush could take a locked texture");
							for (u32 z = 0; bits && z < model.Depth(level); z++)
								for (u32 y = 0; y < model.Rows(level); y++)
									memcpy(bits + z * slicePitch + y * rowPitch, &model.At(face, level)[(z * model.Rows(level) + y) * model.Row(level)],
										model.Row(level));
							VkTexture_Unlock(model.texture, face, level, true);
						}
					}
				}
				else if (way == 1)
				{
					model.WriteSome(3);  // and the rest is zeros
				}
				else
				{
					model.WriteAll();
					if (way == 3)
						model.WriteSome(6);
				}
				model.Compare("first");
				model.WriteSome(5);
				model.Compare("rewritten");
				model.WriteLevel(Random(model.faces), Random(model.levels));
				model.WriteSome(2);
				model.Compare("rewritten again");
				VkTexture_Release(model.texture);
			}
		}
	}
	printf("texels: %u textures\n", count);
}

// ---- loads bigger than the staging memory ------------------------------------------------------------------
static void TestBigLoads()
{
	// one level bigger than all the staging memory, in rows; a volume, in slices; a compressed one
	for (u32 i = 0; i < 3; i++)
	{
		VkTextureParms parms = i == 0 ? Parms(A32B32G32R32F, 2048, 1100) : i == 1 ? Parms(A8R8G8B8, 200, 300, 50) : Parms(DXT5, 2046, 1022);
		parms.levels = i == 2 ? 0 : 1;
		Model model(parms);
		model.WriteAll();
		model.Compare("big");
		VkTexture_Release(model.texture);
	}
	Frames(130);
	// a map's worth with no frame recorded: the memory taken is the textures' and the batches'
	const u64 before = GfxVkMemory_BytesInUse();
	std::vector<Model> models;
	for (u32 i = 0; i < 40; i++)
	{
		models.push_back(Model(Parms(A8R8G8B8, 1024, 1024)));
		models.back().WriteAll();
	}
	const u64 used = GfxVkMemory_BytesInUse() - before, textures = 40ull * 1024 * 1024 * 4 * 4 / 3;
	EXPECT(used < textures + (34 << 20) && used >= textures + (8 << 20), "%llu bytes in use for %llu of textures", used, textures);
	for (u32 i = 0; i < 40; i += 13)
		models[i].Compare("many");
	for (Model &model : models)
		VkTexture_Release(model.texture);
	printf("big loads: %llu MB of textures, %llu MB in use\n", textures >> 20, used >> 20);
}

// ---- drawing -----------------------------------------------------------------------------------------------
enum { SIZE = 64 };
struct Vertex { float position[4], value[4]; };
static GfxVkImage s_color;
static GfxVkBuffer s_readback;
static GfxVkShader *s_vs, *s_flat, *s_textured;
static const GfxVkVertexLayout *s_layout;

static GfxVkShader *Shader(const char *text)
{
	std::string error;
	const std::vector<u32> tokens = Sm3_Assemble(text, &error);
	GfxVkSm3Options options = {};
	options.precise = true;
	GfxVkSm3Shader converted;
	if (tokens.empty() || !GfxVkSm3_Convert(tokens.data(), (u32)tokens.size(), &options, &converted))
	{
		CHECK(false, "%s: %s", text, error.c_str());
		return nullptr;
	}
	GfxVkShader *shader = GfxVkShader_CreateSm3(&converted);
	GfxVkSm3_Free(&converted);
	return shader;
}

static void StartDrawing()
{
	GfxVkImageParms parms = {};
	parms.width = parms.height = SIZE;
	parms.depth = parms.mipLevels = parms.arrayLayers = 1;
	parms.samples = VK_SAMPLE_COUNT_1_BIT;
	parms.format = VK_FORMAT_R32G32B32A32_SFLOAT;
	parms.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	CHECK(GfxVkImage_Create(&s_color, &parms), "target: %s", gfxVk.error);
	CHECK(GfxVkBuffer_Create(&s_readback, SIZE * SIZE * 16, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true), "%s", gfxVk.error);
	s_vs = Shader("vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_position o0\ndcl_texcoord0 o1\nmov o0, v0\nmov o1, v1\n");
	s_flat = Shader("ps_3_0\ndcl_texcoord0 v0\nmov oC0, v0\n");
	s_textured = Shader("ps_3_0\ndcl_texcoord0 v0\ndcl_2d s0\ntexld r0, v0, s0\nmov oC0, r0\n");
	const D3DVERTEXELEMENT9 elements[] = {{0, 0, 3, 0, 0, 0}, {0, 16, 3, 0, 5, 0}, {0xFF, 0, 17, 0, 0, 0}};
	GfxVkVertexLayout layout;
	CHECK(GfxVkD3d9_VertexLayout(elements, &layout), "%s", gfxVk.error);
	s_layout = GfxVkVertexLayout_Create(&layout);
}

static void BeginDrawing(GfxVkShader *ps)
{
	Begin();
	const float black[4] = {};
	s_device.ClearColor(&s_color, black);
	GfxVkImage *targets[1] = {&s_color};
	s_device.SetRenderTargets(1, targets, nullptr);
	const int full[4] = {0, 0, SIZE, SIZE};
	s_device.SetViewport(full, 0, 1);
	s_device.SetScissor(full);
	s_device.SetVertexLayout(s_layout);
	s_device.SetShader(GFXVK_VS, s_vs);
	s_device.SetShader(GFXVK_PS, ps);
	s_device.SetTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
	GfxVkD3d9RenderState state = {};
	state.stateBits[0] = 0x18004800;  // colour and alpha written, no alpha test, no culling
	state.stateBits[1] = 2;           // no depth test
	state.targetAlphaMax = 255;
	state.depthSteps = 16777216.0f;
	const GfxVkD3d9States *states = GfxVkD3d9_States(&state);
	s_device.SetRenderStates(states->blend, states->depthStencil, states->rasterizer, 0);
	s_device.SetPixelVariant(&states->pixelVariant);
}

static const float (*EndDrawing())[4]
{
	s_device.CopyImageToBuffer(&s_color, &s_readback);
	End();
	return (const float(*)[4])s_readback.allocation.mapped;
}

// Two triangles over pixel (n % SIZE, n / SIZE).
static void Quad(Vertex *v, u32 n, const float *value)
{
	static const u8 corners[6] = {0, 1, 2, 1, 3, 2};
	for (u32 i = 0; i < 6; i++)
	{
		v[i].position[0] = (float)(n % SIZE + (corners[i] & 1)) * 2 / SIZE - 1;
		v[i].position[1] = 1 - (float)(n / SIZE + (corners[i] >> 1)) * 2 / SIZE;
		v[i].position[2] = 0.5f;
		v[i].position[3] = 1;
		memcpy(v[i].value, value, 16);
	}
}

static void Draw(VkGeometryBuffer *vb, u32 offset)
{
	Flush();
	s_device.SetVertexBuffer(0, vb->current, vb->currentOffset + offset, sizeof(Vertex));
	EXPECT(s_device.Draw(6, 1, 0, 0), "draw: %s", gfxVk.error);
}

static void Color(u32 n, float *out)
{
	for (u32 i = 0; i < 4; i++)
		out[i] = (float)((n * 2654435761u >> (8 * i) & 0xFF) + 1);
}

static void ExpectColor(const float (*pixels)[4], u32 pixel, const float *expected, const char *what)
{
	EXPECT(!memcmp(pixels[pixel], expected, 16), "%s, pixel %u: %g %g %g %g, expected %g %g %g %g", what, pixel, pixels[pixel][0],
		pixels[pixel][1], pixels[pixel][2], pixels[pixel][3], expected[0], expected[1], expected[2], expected[3]);
}

// ---- buffers -----------------------------------------------------------------------------------------------
static void TestStaticBuffers()
{
	const u32 size = 20 << 20, quads = size / (6 * sizeof(Vertex));
	VkGeometryBuffer *vb = VkGeometryBuffer_Create(size, false, false);
	EXPECT(vb && !vb->dynamic, "static buffer: %s", gfxVk.error);
	Vertex *v = (Vertex *)VkGeometryBuffer_Lock(vb, 0, 0, 0);
	EXPECT(v, "lock: %s", gfxVk.error);
	EXPECT(!VkGeometryBuffer_Lock(vb, 0, 0, 0), "locked twice");
	std::vector<u32> drawn;
	for (u32 n = 0; n < SIZE * 8; n++)
		drawn.push_back((u32)((u64)n * (quads - 1) / (SIZE * 8 - 1)));
	for (u32 n = 0; n < drawn.size(); n++)
	{
		float color[4];
		Color(n, color);
		Quad(v + drawn[n] * 6, n, color);
	}
	VkGeometryBuffer_Unlock(vb);
	EXPECT(!VkGeometryBuffer_Lock(vb, 0, 0, 0), "a filled static buffer locked again");
	// indices: pixel n through the quad whose vertices are at 6 * (511 - n)
	VkGeometryBuffer *ib = VkGeometryBuffer_Create(512 * 12, true, false);
	u16 *indices = (u16 *)VkGeometryBuffer_Lock(ib, 0, 0, 0);
	VkGeometryBuffer *small = VkGeometryBuffer_Create(512 * 6 * sizeof(Vertex), false, false);
	Vertex *w = (Vertex *)VkGeometryBuffer_Lock(small, 0, 0, 0);
	for (u32 n = 0; n < 512; n++)
	{
		float color[4];
		Color(n + 5000, color);
		Quad(w + n * 6, 1024 + n, color);
		for (u32 i = 0; i < 6; i++)
			indices[n * 6 + i] = (u16)((511 - n) * 6 + i);
	}
	VkGeometryBuffer_Unlock(small);
	VkGeometryBuffer_Unlock(ib);
	BeginDrawing(s_flat);
	for (u32 n = 0; n < drawn.size(); n++)
		Draw(vb, drawn[n] * 6 * sizeof(Vertex));
	s_device.SetVertexBuffer(0, small->current, small->currentOffset, sizeof(Vertex));
	s_device.SetIndexBuffer(ib->current, ib->currentOffset, VK_INDEX_TYPE_UINT16);
	EXPECT(s_device.DrawIndexed(256 * 6, 1, 0, 0, 0), "%s", gfxVk.error);  // pixels 1024 + 256 to 1024 + 511
	const float(*pixels)[4] = EndDrawing();
	const float black[4] = {};
	for (u32 n = 0; n < 512; n++)
	{
		float color[4];
		Color(n, color);
		ExpectColor(pixels, n, color, "static vertices");
		Color(n + 5000, color);
		ExpectColor(pixels, 1024 + n, n >= 256 ? color : black, "static indices");
	}
	VkGeometryBuffer_Release(vb);
	VkGeometryBuffer_Release(ib);
	VkGeometryBuffer_Release(small);
}

// The engine's way with its dynamic buffers: append until full, then discard; each draw keeps what it was given.
static void TestDynamicBuffers()
{
	enum { QUADS = 7 };
	const u32 quad = 6 * sizeof(Vertex);
	VkGeometryBuffer *vb = VkGeometryBuffer_Create(QUADS * quad, false, true);
	EXPECT(!VkGeometryBuffer_Lock(vb, QUADS * quad - 8, 16, NOOVERWRITE), "a lock past the end");
	u32 used = 0, serial = 0, most = 0;
	for (u32 frame = 0; frame < 6; frame++)
	{
		BeginDrawing(s_flat);
		const u32 first = serial;
		for (u32 n = 0; n < 200; n++, serial++)
		{
			if (used == QUADS)
				used = 0;
			const VkBuffer before = vb->current;
			void *data = VkGeometryBuffer_Lock(vb, used * quad, quad, used ? NOOVERWRITE : DISCARD);
			EXPECT(data, "lock: %s", gfxVk.error);
			EXPECT((vb->current == before) == (used || !serial), "draw %u: %s", n, used ? "moved" : "not moved");
			float color[4];
			Color(serial, color);
			Quad((Vertex *)data, n, color);
			VkGeometryBuffer_Unlock(vb);
			Draw(vb, used * quad);
			used++;
		}
		most = vb->spareCount > most ? vb->spareCount : most;
		if (frame % 2)
		{
			End(false);  // the next frame is recorded while the GPU may still read this one's
			continue;
		}
		const float(*pixels)[4] = EndDrawing();
		for (u32 n = 0; n < 200; n++)
		{
			float color[4];
			Color(first + n, color);
			ExpectColor(pixels, n, color, "dynamic vertices");
		}
	}
	EXPECT(most <= 3 * (200 / QUADS + 1), "%u places kept", most);
	// neither flag: what isn't written stays, and what was drawn too
	BeginDrawing(s_flat);
	float colors[3][4];
	Vertex *v = (Vertex *)VkGeometryBuffer_Lock(vb, 0, 0, DISCARD);
	for (u32 i = 0; i < 3; i++)
	{
		Color(900 + i, colors[i]);
		if (i < 2)
			Quad(v + 6 * i, i, colors[i]);
	}
	VkGeometryBuffer_Unlock(vb);
	Draw(vb, 0);
	Quad((Vertex *)VkGeometryBuffer_Lock(vb, 0, quad, 0), 2, colors[2]);
	VkGeometryBuffer_Unlock(vb);
	Draw(vb, 0);
	Draw(vb, quad);
	const float(*pixels)[4] = EndDrawing();
	for (u32 i = 0; i < 3; i++)
		ExpectColor(pixels, i, colors[i], "a plain lock");
	VkGeometryBuffer_Release(vb);
	printf("dynamic buffers: %u draws, at most %u places\n", serial, most);
}

// ---- textures that change between draws ---------------------------------------------------------------------
static void Bind(VkTexture *texture, bool srgb = false)
{
	s_device.SetSampler(GFXVK_PS, 0, GfxVkD3d9_Sampler(0x1111101, 0, false));
	s_device.SetTexture(GFXVK_PS, 0, &texture->image, srgb ? texture->image.srgbTextureView : texture->image.textureView);
}

static void TestRewrites()
{
	const float center[4] = {0.5f, 0.5f, 0, 1};
	VkGeometryBuffer *vb = VkGeometryBuffer_Create(64 * 6 * sizeof(Vertex), false, false);
	Vertex *v = (Vertex *)VkGeometryBuffer_Lock(vb, 0, 0, 0);
	for (u32 n = 0; n < 64; n++)
		Quad(v + n * 6, n, center);
	VkGeometryBuffer_Unlock(vb);
	for (u32 dynamic = 0; dynamic < 2; dynamic++)
	{
		VkTextureParms parms = Parms(R32F, 1, 1);
		parms.usage = dynamic ? 0x200 : 0;
		parms.pool = !dynamic;
		VkTexture *texture = VkTexture_Create(&parms);
		float value = 1;
		VkTexture_Write(texture, 0, 0, 0, 0, 0, 1, 1, 1, &value, 4, 4);
		BeginDrawing(s_textured);
		Bind(texture);  // once: the texture stays bound while it changes
		for (u32 n = 0; n < 64; n++)
		{
			Draw(vb, n * 6 * sizeof(Vertex));
			if (n % 3 == 2)
				continue;  // not every draw has new texels
			value = (float)n + 2;
			VkTexture_Write(texture, 0, 0, 0, 0, 0, 1, 1, 1, &value, 4, 4);
		}
		const float(*pixels)[4] = EndDrawing();
		value = 1;
		for (u32 n = 0; n < 64; n++)
		{
			EXPECT(pixels[n][0] == value, "draw %u read %g, expected %g", n, pixels[n][0], value);
			if (n % 3 != 2)
				value = (float)n + 2;
		}
		VkTexture_Release(texture);
	}
	// Direct3D's sRGB reads of luminance: the colour converted, the alpha not
	for (u32 format : {L8, A8L8, A8R8G8B8})
	{
		VkTextureParms parms = Parms(format, 1, 1);
		parms.srgbReads = true;
		VkTexture *texture = VkTexture_Create(&parms);
		const u8 texel[4] = {128, format == A8L8 ? (u8)77 : (u8)128, 128, 77};
		VkTexture_Write(texture, 0, 0, 0, 0, 0, 1, 1, 1, texel, 4, 4);
		BeginDrawing(s_textured);
		Bind(texture, true);
		Draw(vb, 0);
		const float(*pixels)[4] = EndDrawing();
		const float alpha = format == L8 ? 1.0f : 77 / 255.0f;
		for (u32 i = 0; i < 4; i++)
		{
			const float expected = i == 3 ? alpha : 0.2158605f;
			EXPECT(pixels[0][i] > expected - 0.002f && pixels[0][i] < expected + 0.002f, "sRGB %x: component %u is %g, expected %g",
				format, i, pixels[0][i], expected);
		}
		VkTexture_Release(texture);
	}
	VkGeometryBuffer_Release(vb);
}

// ---- release while the GPU uses it -------------------------------------------------------------------------
static void TestReleases()
{
	const float center[4] = {0.5f, 0.5f, 0, 1};
	for (u32 round = 0; round < 12; round++)
	{
		BeginDrawing(s_textured);
		for (u32 n = 0; n < 16; n++)
		{
			VkTextureParms parms = Parms(R32F, 64, 64);
			parms.levels = 1;
			parms.usage = n & 1 ? 0x200 : 0;
			parms.pool = !(n & 1);
			VkTexture *texture = VkTexture_Create(&parms);
			std::vector<float> texels(64 * 64, (float)(round * 16 + n + 1));
			VkTexture_Write(texture, 0, 0, 0, 0, 0, 64, 64, 1, texels.data(), 256, 0);
			VkGeometryBuffer *vb = VkGeometryBuffer_Create(6 * sizeof(Vertex), false, n & 2);
			Quad((Vertex *)VkGeometryBuffer_Lock(vb, 0, 0, n & 2 ? DISCARD : 0), n, center);
			VkGeometryBuffer_Unlock(vb);
			VkTexture_AddReference(texture);
			Flush();
			Bind(texture);
			Draw(vb, 0);
			VkTexture_Release(texture);
			EXPECT(texture->image.image, "released with a reference left");
			VkTexture_Release(texture);
			VkGeometryBuffer_Release(vb);
		}
		if (round % 3)
		{
			End(false);
			continue;
		}
		const float(*pixels)[4] = EndDrawing();
		for (u32 n = 0; n < 16; n++)
			EXPECT(pixels[n][0] == (float)(round * 16 + n + 1), "a released texture read %g", pixels[n][0]);
	}
	// between frames, with uploads recorded or on their way, and waiting to be flushed
	for (u32 i = 0; i < 40; i++)
	{
		VkTextureParms parms = Parms(A8R8G8B8, 1024, 1024);
		parms.levels = 1;
		parms.usage = i % 8 == 7 ? 0x200 : 0;
		parms.pool = i % 8 != 7;
		VkTexture *texture = VkTexture_Create(&parms);
		std::vector<u32> texels(1024 * 1024, i);
		VkTexture_Write(texture, 0, 0, 0, 0, 0, 1024, 1024, 1, texels.data(), 4096, 0);
		VkTexture_Release(texture);
		if (i % 10 == 9)
		{
			Begin();
			End(false);
			Begin();
			End(false);
		}
	}
	EXPECT(!VkResources_Waiting(), "a released texture still waits");
}

// ---- a second thread ---------------------------------------------------------------------------------------
enum { LOADED = 160 };
struct Loader
{
	Model *models[LOADED];
	VkGeometryBuffer *buffers[LOADED];
	u32 ready;
	Model *rewritten;
};

static void *Load(void *argument)
{
	Loader *loader = (Loader *)argument;
	const float center[4] = {0.5f, 0.5f, 0, 1};
	for (u32 i = 0; i < LOADED; i++)
	{
		VkTextureParms parms = Parms(R32F, 256, 256);
		parms.levels = 0;
		loader->models[i] = new Model(parms);
		std::vector<float> texels(256 * 256, (float)i + 1);
		for (u32 level = 0; level < 9; level++)
		{
			VkTexture_Write(loader->models[i]->texture, 0, level, 0, 0, 0, 256 >> level, 256 >> level, 1, texels.data(), 1024 >> level, 0);
			memcpy(loader->models[i]->At(0, level).data(), texels.data(), loader->models[i]->At(0, level).size());
		}
		loader->buffers[i] = VkGeometryBuffer_Create(6 * sizeof(Vertex), false, false);
		Quad((Vertex *)VkGeometryBuffer_Lock(loader->buffers[i], 0, 0, 0), i, center);
		VkGeometryBuffer_Unlock(loader->buffers[i]);
		// one that comes and goes, and one the render thread reads all the while
		VkTexture *passing = VkTexture_Create(&parms);
		VkTexture_Write(passing, 0, 0, 0, 0, 0, 256, 256, 1, texels.data(), 1024, 0);
		VkTexture_Release(passing);
		VkTexture_Write(loader->rewritten->texture, 0, 0, i % 16, 0, 0, 1, 1, 1, texels.data(), 4, 4);
		memcpy(&loader->rewritten->At(0, 0)[i % 16 * 4], texels.data(), 4);
		__atomic_store_n(&loader->ready, i + 1, __ATOMIC_RELEASE);
	}
	return nullptr;
}

static void TestThreads()
{
	static Loader loader;
	VkTextureParms parms = Parms(R32F, 16, 1);
	parms.levels = 1;
	parms.usage = 0x200;
	parms.pool = 0;
	loader.rewritten = new Model(parms);
	pthread_t thread;
	pthread_create(&thread, nullptr, Load, &loader);
	u32 ready = 0, frames = 0;
	while (ready < LOADED)
	{
		ready = __atomic_load_n(&loader.ready, __ATOMIC_ACQUIRE);
		BeginDrawing(s_textured);
		for (u32 i = ready > 40 ? ready - 40 : 0; i < ready; i++)
		{
			Flush();
			Bind(loader.models[i]->texture);
			Draw(loader.buffers[i], 0);
		}
		frames++;
		if (frames % 4)
		{
			End(false);
			continue;
		}
		const float(*pixels)[4] = EndDrawing();
		for (u32 i = ready > 40 ? ready - 40 : 0; i < ready; i++)
			EXPECT(pixels[i][0] == (float)i + 1, "frame %u: texture %u of the loader read %g", frames, i, pixels[i][0]);
	}
	pthread_join(thread, nullptr);
	for (u32 i = 0; i < LOADED; i += 7)
		loader.models[i]->Compare("loaded by another thread");
	loader.rewritten->Compare("rewritten by another thread");
	for (u32 i = 0; i < LOADED; i++)
	{
		VkTexture_Release(loader.models[i]->texture);
		VkGeometryBuffer_Release(loader.buffers[i]);
		delete loader.models[i];
	}
	VkTexture_Release(loader.rewritten->texture);
	delete loader.rewritten;
	printf("threads: %u textures loaded over %u frames\n", LOADED, frames);
}

// ---- system memory, many boxes -----------------------------------------------------------------------------
static void TestUpdates()
{
	// the model lighting's volumes: boxes of 4 x 4 x 4 in a copy in system memory
	VkTextureParms parms = Parms(A8R8G8B8, 256, 64, 4);
	parms.levels = 1;
	parms.pool = 2;
	Model source(parms);
	EXPECT(!source.texture->image.image, "a system memory texture on the GPU");
	parms.pool = 0;
	Model destination(parms);
	source.WriteSome(4);
	EXPECT(!VkResources_Waiting(), "a system memory texture waits for the GPU");
	for (u32 round = 0; round < 3; round++)
	{
		EXPECT(VkTexture_Update(source.texture, destination.texture), "update: %s", gfxVk.error);
		destination.texels = source.texels;
		destination.Compare("updated");
		u32 rowPitch, slicePitch;
		u8 *bits = VkTexture_Lock(source.texture, 0, 0, &rowPitch, &slicePitch);
		for (u32 i = 0; i < 90; i++)
		{
			const u32 x = Random(64) * 4, y = Random(16) * 4;
			const VkTextureBox box = {0, 0, x, y, 0, 4, 4, 4};
			for (u32 z = 0; z < 4; z++)
			{
				for (u32 row = 0; row < 4; row++)
				{
					u8 *texels = &source.At(0, 0)[(z * 64 + y + row) * 1024 + x * 4];
					for (u32 k = 0; k < 16; k++)
						texels[k] = (u8)Random(256);
					memcpy(bits + z * slicePitch + (y + row) * rowPitch + x * 4, texels, 16);
				}
			}
			VkTexture_AddDirtyBox(source.texture, &box);
		}
		VkTexture_Unlock(source.texture, 0, 0, false);
	}
	// what isn't said to have changed isn't copied
	u32 rowPitch, slicePitch;
	EXPECT(VkTexture_Update(source.texture, destination.texture), "update: %s", gfxVk.error);
	destination.texels = source.texels;
	memset(VkTexture_Lock(source.texture, 0, 0, &rowPitch, &slicePitch), 0x55, 1024);
	VkTexture_Unlock(source.texture, 0, 0, false);
	EXPECT(VkTexture_Update(source.texture, destination.texture), "update: %s", gfxVk.error);
	destination.Compare("nothing said to have changed");
	VkTexture_Release(source.texture);
	VkTexture_Release(destination.texture);
	// more boxes than are remembered, with a whole shadow and with a partial one, with no frame to take them
	for (u32 whole = 0; whole < 2; whole++)
	{
		VkTextureParms many = Parms(A8R8G8B8, 128, 128);
		many.levels = 2;
		many.usage = whole ? 0x200 : 0;
		many.pool = !whole;
		Model model(many);
		model.WriteAll();
		model.Compare("before many boxes");
		for (u32 i = 0; i < 9500; i++)
			model.Write(0, Random(2), Random(64), Random(64), 0, 1, 1, 1);
		EXPECT(model.texture->dirtyCount <= 8192, "%u boxes remembered", model.texture->dirtyCount);
		model.Compare("many boxes");
		VkTexture_Release(model.texture);
	}
}

// ---- render targets and what can't be ----------------------------------------------------------------------
static void TestTargets()
{
	struct Target { u32 format, usage, samples; };
	const Target targets[] = {{A8R8G8B8, 1, 0}, {X8R8G8B8, 1, 1}, {R32F, 1, 0}, {G16R16F, 1, 0}, {A32B32G32R32F, 1, 0}, {L8, 1, 0},
		{D24S8, 2, 0}, {D24X8, 2, 0}, {D16, 2, 0}, {A8R8G8B8, 1, 4}, {D24S8, 2, 4}};
	for (const Target &target : targets)
	{
		VkTextureParms parms = Parms(target.format, 100, 60);
		parms.levels = 1;
		parms.pool = 0;
		parms.usage = target.usage;
		parms.samples = target.samples;
		VkTexture *texture = VkTexture_Create(&parms);
		EXPECT(texture, "target %x with %u samples: %s", target.format, target.samples, gfxVk.error);
		if (!texture)
			continue;
		EXPECT((texture->image.srgbTargetView != VK_NULL_HANDLE) == (target.format == A8R8G8B8 || target.format == X8R8G8B8),
			"target %x: its sRGB form", target.format);
		Begin();
		const float gray[4] = {0.5f, 0.5f, 0.5f, 0.5f};
		if (target.usage == 1)
		{
			s_device.ClearColor(&texture->image, gray);
			s_device.ClearColor(&texture->image, gray);  // with nothing drawn between
		}
		else
			s_device.ClearDepthStencil(&texture->image, true, 0.25f, true, 3);
		End(false);
		u32 pitch;
		EXPECT(!VkTexture_Lock(texture, 0, 0, &pitch, &pitch), "a render target locked");
		VkTexture_Release(texture);
	}
	// a colour target can be written (UpdateSurface): only there
	VkTextureParms parms = Parms(A8R8G8B8, 8, 8);
	parms.levels = 1;
	parms.pool = 0;
	parms.usage = 1;
	Model written(parms);
	const float zero[4] = {};
	Begin();
	s_device.ClearColor(&written.texture->image, zero);
	End();
	written.WriteSome(3);
	written.Compare("a render target written");
	VkTexture_Release(written.texture);

	const VkTextureParms good = Parms(A8R8G8B8, 16, 16);
	auto refused = [&](const char *what, auto change)
	{
		VkTextureParms bad = good;
		change(bad);
		const u64 before = GfxVkMemory_BytesInUse();
		EXPECT(!VkTexture_Create(&bad), "made %s", what);
		EXPECT(GfxVkMemory_BytesInUse() == before, "%s left memory behind", what);
	};
	refused("too many levels", [](VkTextureParms &p) { p.levels = 6; });
	refused("an unknown format", [](VkTextureParms &p) { p.d3dFormat = 0x17; });
	refused("a huge one", [](VkTextureParms &p) { p.width = 65535; });
	refused("no width", [](VkTextureParms &p) { p.width = 0; });
	refused("a managed render target", [](VkTextureParms &p) { p.usage = 1; });
	refused("a depth format as a plain texture", [](VkTextureParms &p) { p.d3dFormat = D24S8; });
	refused("three samples", [](VkTextureParms &p) { p.pool = 0; p.usage = 1; p.levels = 1; p.samples = 3; });
	refused("a cube that isn't square", [](VkTextureParms &p) { p.cube = true; p.height = 8; });

	VkTextureParms compressed = Parms(DXT1, 10, 10);
	compressed.levels = 0;
	VkTexture *texture = VkTexture_Create(&compressed);
	const u8 texels[256] = {};
	EXPECT(!VkTexture_Write(texture, 0, 0, 2, 0, 0, 4, 4, 1, texels, 8, 0), "a box that starts inside a block");
	EXPECT(!VkTexture_Write(texture, 0, 0, 0, 0, 0, 6, 4, 1, texels, 16, 0), "a box that ends inside a block");
	EXPECT(!VkTexture_Write(texture, 0, 4, 0, 0, 0, 1, 1, 1, texels, 8, 0), "a level that isn't there");
	EXPECT(!VkTexture_Write(texture, 1, 0, 0, 0, 0, 4, 4, 1, texels, 8, 0), "a face that isn't there");
	EXPECT(!VkTexture_Write(texture, 0, 0, 8, 0, 0, 4, 4, 1, texels, 8, 0), "a box past the edge");
	EXPECT(VkTexture_Write(texture, 0, 0, 8, 0, 0, 2, 4, 1, texels, 8, 0), "a box at the edge: %s", gfxVk.error);
	u32 pitch;
	EXPECT(!VkTexture_Lock(texture, 0, 0, &pitch, &pitch), "a lock without the texels");
	VkTexture_Release(texture);
}

int main()
{
	setvbuf(stdout, nullptr, _IOLBF, 0);
	if (s_synchronization)
		setenv("VK_LAYER_ENABLES", "VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT", 1);
	if (!StartVulkan())
		return 1;
	StartDrawing();
	Frames(3);
	const u64 baseline = GfxVkMemory_BytesInUse();
	struct { const char *name; void (*run)(); } tests[] = {{"texels", TestTexels}, {"static buffers", TestStaticBuffers},
		{"dynamic buffers", TestDynamicBuffers}, {"rewrites", TestRewrites}, {"releases", TestReleases}, {"updates", TestUpdates},
		{"targets", TestTargets}, {"threads", TestThreads}, {"big loads", TestBigLoads}};
	for (auto &test : tests)
	{
		test.run();
		// two frames for the last ones the GPU used, and the rest for the memory kept for reuse
		Frames(130);
		EXPECT(GfxVkMemory_BytesInUse() == baseline, "%s: %llu bytes in use, %llu at the start", test.name, GfxVkMemory_BytesInUse(),
			baseline);
	}
	// shut down with an upload recorded, and a texture released in it
	VkTextureParms parms = Parms(A8R8G8B8, 16, 16);
	VkTexture *last = VkTexture_Create(&parms);
	const u32 texels[256] = {};
	VkTexture_Write(last, 0, 0, 0, 0, 0, 16, 16, 1, texels, 64, 0);
	VkTexture_Release(last);
	GfxVkImage_Destroy(&s_color);
	GfxVkBuffer_Destroy(&s_readback);
	for (GfxVkShader *shader : {s_vs, s_flat, s_textured})
		GfxVkShader_Destroy(shader);
	GfxVkPipelines_Shutdown();
	printf("%u checks\n", s_checks);
	return Finish("resources");
}
