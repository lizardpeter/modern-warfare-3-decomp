// The textures and buffers behind the engine's Direct3D pointers (engine.h).
//
// Direct3D takes texels and vertices from any thread, at any time, and copies them when it likes. Here they reach the GPU
// in one of three ways:
//
// - Loading: a texture or static buffer that no frame has used yet is filled through upload batches, command buffers of
//   their own with staging memory of their own. The thread that writes copies into the staging memory and records the copy
//   at once; the batch is submitted when it is full, and at the latest right before the next frame is (gfxVk.submitting).
//   Either way it is ahead of every frame that reads the result, so loading never waits for the render thread, never
//   touches a frame being recorded, and a whole map goes through BATCHES * BATCH_SIZE bytes of memory: when all are on
//   their way, the writer waits for the GPU to finish the oldest.
// - Rewriting: a texture frames already read (the video's, the water's, the model lighting) must change between two draws
//   of the frame being recorded. Such a texture keeps its texels on the CPU (the shadow) and a list of what changed in
//   them; VkResources_Flush copies that in the frame's own commands.
// - Dynamic buffers are written by the CPU where the GPU reads them. D3DLOCK_DISCARD moves the buffer to another place, so
//   what was recorded keeps its data.
//
// Whether a frame has used an image shows in its layout: a batch leaves it TRANSFER_DST, and the first use of it by the
// render thread moves it on (GfxVkImage_Transition). One lock covers all of this file's state.

#include <string.h>

#include "engine.h"
#include "vk_platform.h"

enum
{
	BATCHES = 4,
	BATCH_SIZE = 8 << 20,
	PIECE_SIZE = 1 << 20,       // the most copied with the lock held
	COPY_GROUP = 64,            // boxes per copy command
	BOXES = 4096,               // changed boxes a texture remembers before it takes whole levels
	KEEP_FRAMES = 120,          // memory kept for reuse goes back after this many frames without use
	RING_SHARE = GFXVK_UPLOAD_RING / 4,  // of the frame's ring, for rewrites; the rest is for constants
};

static GfxVkMutex s_lock;
u32 vkResourcesWaiting;
static VkTexture *s_waiting;
struct VkSpareBuffer
{
	GfxVkBuffer buffer;
	u64 frame;                   // the last frame that may read it
};

static VkTexture *s_textures;          // every one there is, so that the device can end while the game holds some
static VkGeometryBuffer *s_buffers;

template <typename T> static void Enlist(T **list, T *item)
{
	item->next = *list;
	item->link = list;
	if (*list)
		(*list)->link = &item->next;
	*list = item;
}

template <typename T> static void Delist(T *item)
{
	*item->link = item->next;
	if (item->next)
		item->next->link = item->link;
}

struct Locked
{
	Locked() { GfxVkPlatform_Lock(&s_lock); }
	~Locked() { GfxVkPlatform_Unlock(&s_lock); }
};

static bool Fail(const char *why, int result = 0)
{
	GfxVk_SetError(why, result);
	return false;
}

static u32 LevelSize(u32 size, u32 level)
{
	return size >> level > 1 ? size >> level : 1;
}

static VkDeviceSize AlignUp(VkDeviceSize value, VkDeviceSize alignment)
{
	return (value + alignment - 1) / alignment * alignment;
}

// The frame being recorded, which the render thread moves on at any time.
static u64 FrameNumber()
{
	return __atomic_load_n(&gfxVk.frameNumber, __ATOMIC_SEQ_CST);
}

// Grows an array by doubling. False when out of memory: the array is as it was.
template <typename T> static bool Reserve(T **array, u32 count, u32 *capacity)
{
	if (count < *capacity)
		return true;
	const u32 grown = *capacity ? *capacity * 2 : 16;
	T *moved = (T *)GfxVkPlatform_Realloc(*array, (u64)grown * sizeof(T));
	if (!moved)
		return Fail("out of memory for the Vulkan resources' lists");
	*array = moved;
	*capacity = grown;
	return true;
}

static void MemoryBarrier(VkCommandBuffer cmd, VkPipelineStageFlags2 stages, VkAccessFlags2 access)
{
	VkMemoryBarrier2 barrier = {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
	barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
	barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
	barrier.dstStageMask = stages;
	barrier.dstAccessMask = access;
	VkDependencyInfo dependency = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
	dependency.memoryBarrierCount = 1;
	dependency.pMemoryBarriers = &barrier;
	vk.CmdPipelineBarrier2(cmd, &dependency);
}

// ---- upload batches ----------------------------------------------------------------------------------------
struct ReleasedResource
{
	GfxVkImage image;
	GfxVkBuffer buffer;
};

struct UploadBatch
{
	u64 serial;                  // of the work it holds or last held
	GfxVkBuffer staging;
	VkDeviceSize used;
	VkCommandPool pool;
	VkCommandBuffer cmd;
	VkFence fence;
	bool recording, submitted;
	bool buffers;                // it fills vertex or index buffers
	u64 frame;                   // the frame it was last used in
	ReleasedResource *released;  // what it writes and the game has let go of
	u32 releasedCount, releasedCapacity;
};

static UploadBatch s_batches[BATCHES];
static UploadBatch *s_batch;     // the one being recorded
static u64 s_serial;

static void FinishBatch(UploadBatch *batch)
{
	vk.ResetFences(gfxVk.device, 1, &batch->fence);
	batch->submitted = false;
	// a frame may have used them too: from here they wait for the frames
	for (u32 i = 0; i < batch->releasedCount; i++)
	{
		GfxVkImage_Destroy(&batch->released[i].image);
		GfxVkBuffer_Destroy(&batch->released[i].buffer);
	}
	batch->releasedCount = 0;
}

static void FinishBatches()
{
	for (UploadBatch &batch : s_batches)
		if (batch.submitted && vk.GetFenceStatus(gfxVk.device, batch.fence) == VK_SUCCESS)
			FinishBatch(&batch);
}

static bool SubmitBatch()
{
	UploadBatch *batch = s_batch;
	if (!batch)
		return true;
	s_batch = nullptr;
	batch->recording = false;
	// Images are made visible by the transition at their first use, buffers here.
	if (batch->buffers)
		MemoryBarrier(batch->cmd, VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT,
			VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT);
	VkResult result = vk.EndCommandBuffer(batch->cmd);
	if (result != VK_SUCCESS)
		return Fail("ending an upload", result);
	VkCommandBufferSubmitInfo cmd = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
	cmd.commandBuffer = batch->cmd;
	VkSubmitInfo2 submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
	submit.commandBufferInfoCount = 1;
	submit.pCommandBufferInfos = &cmd;
	result = GfxVk_Submit(&submit, batch->fence);
	if (result != VK_SUCCESS)
		return Fail("submitting an upload", result);
	batch->submitted = true;
	return true;
}

static void DestroyBatch(UploadBatch *batch)
{
	GfxVkBuffer_Destroy(&batch->staging);
	if (batch->pool)
		vk.DestroyCommandPool(gfxVk.device, batch->pool, nullptr);
	if (batch->fence)
		vk.DestroyFence(gfxVk.device, batch->fence, nullptr);
	GfxVkPlatform_Free(batch->released);
	memset(batch, 0, sizeof(*batch));
}

// Right before a frame is submitted: what was loaded so far goes first.
static void BeforeFrame()
{
	Locked lock;
	SubmitBatch();
	FinishBatches();
	for (UploadBatch &batch : s_batches)
		if (batch.pool && !batch.submitted && batch.frame + KEEP_FRAMES < FrameNumber())
			DestroyBatch(&batch);
}

// The game lets go of some textures only after the device they were made for is gone (R_Shutdown), which Direct3D allows by
// keeping the device until then. Here they lose their memory with it, and are only their description until released.
static void ShutDown()
{
	Locked lock;
	for (VkTexture *texture = s_textures; texture; texture = texture->next)
	{
		GfxVkImage_Destroy(&texture->image);
		texture->waiting = false;
		texture->nextWaiting = nullptr;
		texture->batch = 0;
	}
	for (VkGeometryBuffer *buffer = s_buffers; buffer; buffer = buffer->next)
	{
		GfxVkBuffer_Destroy(&buffer->buffer);
		for (u32 i = 0; i < buffer->spareCount; i++)
			GfxVkBuffer_Destroy(&buffer->spares[i].buffer);
		buffer->spareCount = 0;
		buffer->current = VK_NULL_HANDLE;
		buffer->batch = 0;
	}
	for (UploadBatch &batch : s_batches)
	{
		if (batch.submitted)
			FinishBatch(&batch);
		for (u32 i = 0; i < batch.releasedCount; i++)  // of one never submitted
		{
			GfxVkImage_Destroy(&batch.released[i].image);
			GfxVkBuffer_Destroy(&batch.released[i].buffer);
		}
		DestroyBatch(&batch);
	}
	s_batch = nullptr;
	s_waiting = nullptr;
	__atomic_store_n(&vkResourcesWaiting, 0, __ATOMIC_RELEASE);
}

static bool PrepareBatch(UploadBatch *batch)
{
	if (batch->pool && batch->fence && batch->staging.buffer)
		return true;
	DestroyBatch(batch);
	VkCommandPoolCreateInfo pool = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
	pool.queueFamilyIndex = gfxVk.queueFamily;
	VkResult result = vk.CreateCommandPool(gfxVk.device, &pool, nullptr, &batch->pool);
	if (result == VK_SUCCESS)
	{
		VkCommandBufferAllocateInfo info = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
		info.commandPool = batch->pool;
		info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		info.commandBufferCount = 1;
		result = vk.AllocateCommandBuffers(gfxVk.device, &info, &batch->cmd);
	}
	if (result == VK_SUCCESS)
	{
		VkFenceCreateInfo fence = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
		result = vk.CreateFence(gfxVk.device, &fence, nullptr, &batch->fence);
	}
	if (result != VK_SUCCESS)
		return Fail("making an upload batch", result);
	return GfxVkBuffer_Create(&batch->staging, BATCH_SIZE, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
}

// The batch being recorded, with room for `size` bytes (at most BATCH_SIZE) at *offset. Null when the GPU is lost or out
// of memory.
static UploadBatch *BatchWithRoom(VkDeviceSize size, VkDeviceSize *offset)
{
	// a copy starts at a whole texel or block (16 bytes at most) and where the GPU likes it
	VkDeviceSize alignment = gfxVk.properties.limits.optimalBufferCopyOffsetAlignment;
	if (alignment < 16)
		alignment = 16;
	if (s_batch && AlignUp(s_batch->used, alignment) + size > BATCH_SIZE && !SubmitBatch())
		return nullptr;
	if (!s_batch)
	{
		__atomic_store_n(&gfxVk.shuttingDown, &ShutDown, __ATOMIC_RELEASE);
		__atomic_store_n(&gfxVk.submitting, &BeforeFrame, __ATOMIC_RELEASE);
		FinishBatches();
		// one that is free, better one that has its memory; else the one submitted first
		UploadBatch *batch = nullptr;
		for (UploadBatch &one : s_batches)
			if (!one.submitted && (!batch || (one.pool && !batch->pool)))
				batch = &one;
		if (!batch)
		{
			batch = &s_batches[0];
			for (UploadBatch &one : s_batches)
				if (one.serial < batch->serial)
					batch = &one;
			VkResult result = vk.WaitForFences(gfxVk.device, 1, &batch->fence, VK_TRUE, ~0ull);
			if (result != VK_SUCCESS)
			{
				Fail("waiting for an upload", result);
				return nullptr;
			}
			FinishBatch(batch);
		}
		if (!PrepareBatch(batch))
			return nullptr;
		vk.ResetCommandPool(gfxVk.device, batch->pool, 0);
		VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
		begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		VkResult result = vk.BeginCommandBuffer(batch->cmd, &begin);
		if (result != VK_SUCCESS)
		{
			Fail("beginning an upload", result);
			return nullptr;
		}
		batch->serial = ++s_serial;
		batch->used = 0;
		batch->buffers = false;
		batch->recording = true;
		s_batch = batch;
	}
	*offset = AlignUp(s_batch->used, alignment);
	s_batch->used = *offset + size;
	s_batch->frame = FrameNumber();
	return s_batch;
}

// Destroys an image or buffer when neither a batch nor a frame needs it any more. The frames' own list alone would not
// do: a batch submitted while no frame is recorded isn't covered by any frame's fence.
static void DestroyAfterBatch(u64 serial, GfxVkImage *image, GfxVkBuffer *buffer)
{
	FinishBatches();
	for (UploadBatch &batch : s_batches)
	{
		if (!serial || batch.serial != serial || !(batch.recording || batch.submitted))
			continue;
		if (!Reserve(&batch.released, batch.releasedCount, &batch.releasedCapacity))
			return;  // leaked rather than destroyed under the GPU
		ReleasedResource *released = &batch.released[batch.releasedCount++];
		memset(released, 0, sizeof(*released));
		if (image)
			released->image = *image;
		if (buffer)
			released->buffer = *buffer;
		return;
	}
	if (image)
		GfxVkImage_Destroy(image);
	if (buffer)
		GfxVkBuffer_Destroy(buffer);
}

// ---- texels ------------------------------------------------------------------------------------------------
// How Direct3D's texels lie in a level: tight, but for rows, which start on four bytes as its locks' do.
static u32 Blocks(const VkTexture *texture, u32 texels)
{
	return (texels + texture->blockSize - 1) / texture->blockSize;
}

static u32 RowPitch(const VkTexture *texture, u32 level)
{
	return (Blocks(texture, LevelSize(texture->width, level)) * texture->blockBytes + 3) & ~3u;
}

static u32 SlicePitch(const VkTexture *texture, u32 level)
{
	return RowPitch(texture, level) * Blocks(texture, LevelSize(texture->height, level));
}

static u64 FaceBytes(const VkTexture *texture, u32 levels)
{
	u64 bytes = 0;
	for (u32 level = 0; level < levels; level++)
		bytes += (u64)SlicePitch(texture, level) * LevelSize(texture->depth, level);
	return bytes;
}

static u8 *ShadowLevel(const VkTexture *texture, u32 face, u32 level)
{
	return texture->shadow + face * FaceBytes(texture, texture->levels) + FaceBytes(texture, level);
}

static u8 *ShadowBox(const VkTexture *texture, const VkTextureBox *box)
{
	return ShadowLevel(texture, box->face, box->level) + (u64)box->z * SlicePitch(texture, box->level)
		+ (u64)(box->y / texture->blockSize) * RowPitch(texture, box->level)
		+ (u64)(box->x / texture->blockSize) * texture->blockBytes;
}

static VkTextureBox WholeLevel(const VkTexture *texture, u32 face, u32 level)
{
	return {face, level, 0, 0, 0, LevelSize(texture->width, level), LevelSize(texture->height, level),
		LevelSize(texture->depth, level)};
}

// Inside the level, and for a compressed format whole blocks: only at the level's own edge may one be cut.
static bool ValidBox(const VkTexture *texture, const VkTextureBox *box)
{
	if (box->face >= texture->faces || box->level >= texture->levels)
		return false;
	const VkTextureBox level = WholeLevel(texture, box->face, box->level);
	if (!box->width || !box->height || !box->depth || box->x >= level.width || box->width > level.width - box->x
		|| box->y >= level.height || box->height > level.height - box->y
		|| box->z >= level.depth || box->depth > level.depth - box->z)
		return false;
	const u32 mask = texture->blockSize - 1;
	return !(box->x & mask) && !(box->y & mask) && (!(box->width & mask) || box->x + box->width == level.width)
		&& (!(box->height & mask) || box->y + box->height == level.height);
}

static bool Contains(const VkTextureBox *a, const VkTextureBox *b)
{
	return a->face == b->face && a->level == b->level && b->x >= a->x && b->x + b->width <= a->x + a->width
		&& b->y >= a->y && b->y + b->height <= a->y + a->height && b->z >= a->z && b->z + b->depth <= a->z + a->depth;
}

static bool Overlap(const VkTextureBox *a, const VkTextureBox *b)
{
	return a->face == b->face && a->level == b->level && a->x < b->x + b->width && b->x < a->x + a->width
		&& a->y < b->y + b->height && b->y < a->y + a->height && a->z < b->z + b->depth && b->z < a->z + a->depth;
}

static u32 StagedRowBytes(const VkTexture *texture, u32 width)
{
	return Blocks(texture, width) * (texture->expandLuminance ? 4 : texture->blockBytes);
}

static VkDeviceSize StagedBytes(const VkTexture *texture, const VkTextureBox *box)
{
	return (VkDeviceSize)StagedRowBytes(texture, box->width) * Blocks(texture, box->height) * box->depth;
}

// A box's texels, tight, as the image takes them. Staging memory may be write-combined: it is only written, in order.
static void Stage(const VkTexture *texture, const VkTextureBox *box, const u8 *texels, u64 rowPitch, u64 slicePitch,
	void *staged)
{
	const u32 rows = Blocks(texture, box->height);
	const u32 rowBytes = StagedRowBytes(texture, box->width);
	u8 *out = (u8 *)staged;
	for (u32 z = 0; z < box->depth; z++)
	{
		const u8 *row = texels + z * slicePitch;
		for (u32 y = 0; y < rows; y++, row += rowPitch, out += rowBytes)
		{
			if (!texture->expandLuminance)
			{
				memcpy(out, row, rowBytes);
				continue;
			}
			// L8 (0x32) reads as (L, L, L, 1), A8L8 as (L, L, L, A), and the sRGB conversion is the colour's alone
			const bool alpha = texture->d3dFormat == 0x33;
			for (u32 x = 0; x < box->width; x++)
			{
				const u32 luminance = alpha ? row[2 * x] : row[x];
				const u32 texel = luminance * 0x010101u | (alpha ? (u32)row[2 * x + 1] : 0xFFu) << 24;
				memcpy(out + 4 * x, &texel, 4);
			}
		}
	}
}

static VkBufferImageCopy CopyRegion(const VkTextureBox *box, VkDeviceSize offset)
{
	VkBufferImageCopy region = {};
	region.bufferOffset = offset;
	region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, box->level, box->face, 1};
	region.imageOffset = {(int)box->x, (int)box->y, (int)box->z};
	region.imageExtent = {box->width, box->height, box->depth};
	return region;
}

// ---- loading -----------------------------------------------------------------------------------------------
// Whether a batch may still write the image: the render thread's commands don't have it yet.
static bool Unused(const VkTexture *texture)
{
	return texture->image.layout == VK_IMAGE_LAYOUT_UNDEFINED
		|| (texture->batch && texture->image.layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
}

static bool CopyPiece(VkTexture *texture, const VkTextureBox *box, const u8 *texels, u64 rowPitch, u64 slicePitch,
	bool first)
{
	Locked lock;
	VkDeviceSize offset;
	UploadBatch *batch = BatchWithRoom(StagedBytes(texture, box), &offset);
	if (!batch)
		return false;
	Stage(texture, box, texels, rowPitch, slicePitch, (u8 *)batch->staging.allocation.mapped + offset);
	const u16 bit = (u16)(1u << box->level);
	if (first && texture->written[box->face] & bit)
	{
		// written twice: the copies must land in order
		MemoryBarrier(batch->cmd, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
		memset(texture->written, 0, sizeof(texture->written));
	}
	texture->written[box->face] |= bit;
	texture->batch = batch->serial;
	if (texture->image.layout != VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
		GfxVkImage_Transition(batch->cmd, &texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	const VkBufferImageCopy region = CopyRegion(box, offset);
	vk.CmdCopyBufferToImage(batch->cmd, batch->staging.buffer, texture->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		1, &region);
	return true;
}

// In pieces of at most PIECE_SIZE: as many slices as fit, or of one slice as many rows.
static bool Load(VkTexture *texture, const VkTextureBox *box, const u8 *texels, u64 rowPitch, u64 slicePitch)
{
	const u32 rowBytes = StagedRowBytes(texture, box->width);
	const u32 rows = Blocks(texture, box->height);
	const u64 sliceBytes = (u64)rowBytes * rows;
	u32 slicesAtOnce = 1, rowsAtOnce = rows;
	if (sliceBytes <= PIECE_SIZE)
		slicesAtOnce = (u32)(PIECE_SIZE / sliceBytes);
	else
		rowsAtOnce = PIECE_SIZE / rowBytes;  // a row is 16384 texels of 16 bytes at most
	bool first = true;
	for (u32 z = 0; z < box->depth; z += slicesAtOnce)
	{
		for (u32 row = 0; row < rows; row += rowsAtOnce)
		{
			VkTextureBox piece = *box;
			piece.z += z;
			piece.depth = box->depth - z < slicesAtOnce ? box->depth - z : slicesAtOnce;
			const u32 y = row * texture->blockSize;
			piece.y += y;
			piece.height = rows - row <= rowsAtOnce ? box->height - y : rowsAtOnce * texture->blockSize;
			if (!CopyPiece(texture, &piece, texels + z * slicePitch + row * rowPitch, rowPitch, slicePitch, first))
				return false;
			first = false;
		}
	}
	return true;
}

// ---- rewriting ---------------------------------------------------------------------------------------------
static bool AnyDirty(const VkTexture *texture)
{
	u32 levels = 0;
	for (u32 face = 0; face < texture->faces; face++)
		levels |= texture->dirtyLevels[face];
	return levels || texture->dirtyCount;
}

static void ForgetDirty(VkTexture *texture)
{
	memset(texture->dirtyLevels, 0, sizeof(texture->dirtyLevels));
	texture->dirtyCount = 0;
}

static void Wait(VkTexture *texture)
{
	if (texture->waiting || texture->locks || !texture->image.image || !AnyDirty(texture))
		return;
	texture->waiting = true;
	texture->nextWaiting = s_waiting;
	s_waiting = texture;
	__atomic_fetch_add(&vkResourcesWaiting, 1, __ATOMIC_RELEASE);
}

static void StopWaiting(VkTexture *texture)
{
	if (!texture->waiting)
		return;
	VkTexture **link = &s_waiting;
	while (*link != texture)
		link = &(*link)->nextWaiting;
	*link = texture->nextWaiting;
	texture->nextWaiting = nullptr;
	texture->waiting = false;
	__atomic_fetch_sub(&vkResourcesWaiting, 1, __ATOMIC_RELEASE);
}

static bool MakeShadow(VkTexture *texture)
{
	if (texture->shadow)
		return true;
	texture->shadow = (u8 *)GfxVkPlatform_Alloc(texture->faces * FaceBytes(texture, texture->levels));
	if (!texture->shadow)
		return Fail("out of memory for a texture's texels");
	// Texels already on the GPU aren't here. Otherwise the shadow is the texture, zeros and all.
	texture->shadowPartial = texture->batch || texture->usage & 3;
	if (!texture->shadowPartial)
		for (u32 face = 0; face < texture->faces; face++)
			texture->dirtyLevels[face] = (u16)((1u << texture->levels) - 1);
	return true;
}

static bool AddDirty(VkTexture *texture, const VkTextureBox *box)
{
	if (texture->dirtyLevels[box->face] >> box->level & 1)
		return true;
	const VkTextureBox level = WholeLevel(texture, box->face, box->level);
	if (Contains(box, &level))
	{
		texture->dirtyLevels[box->face] |= (u16)(1u << box->level);
		return true;
	}
	if (texture->dirtyCount >= BOXES && texture->dirtyCount == texture->dirtyCapacity)
	{
		// Nobody has taken them for long. The shadow can give whole levels, but a partial one only what was written.
		u32 kept = 0;
		for (u32 i = 0; i < texture->dirtyCount; i++)
		{
			const VkTextureBox one = texture->dirty[i];
			if (!texture->shadowPartial)
			{
				texture->dirtyLevels[one.face] |= (u16)(1u << one.level);
				continue;
			}
			bool inside = Contains(box, &one);
			for (u32 other = 0; other < kept && !inside; other++)
				inside = Contains(&texture->dirty[other], &one);
			if (!inside)
				texture->dirty[kept++] = one;
		}
		texture->dirtyCount = kept;
		if (texture->dirtyLevels[box->face] >> box->level & 1)
			return true;
	}
	if (!Reserve(&texture->dirty, texture->dirtyCount, &texture->dirtyCapacity))
		return false;
	texture->dirty[texture->dirtyCount++] = *box;
	return true;
}

// Staging memory for the frame being recorded, gone when the GPU has finished it.
static bool FrameStaging(VkDeviceSize size, GfxVkUpload *out)
{
	static u64 ringFrame;
	static VkDeviceSize ringUsed;
	if (ringFrame != FrameNumber())
	{
		ringFrame = FrameNumber();
		ringUsed = 0;
	}
	const VkDeviceSize ringFree = GFXVK_UPLOAD_RING - gfxVk.frames[gfxVk.frame].uploadUsed;
	VkDeviceSize alignment = gfxVk.properties.limits.optimalBufferCopyOffsetAlignment;
	if (alignment < 16)
		alignment = 16;
	if (ringUsed + size <= RING_SHARE && size + RING_SHARE <= ringFree)
	{
		ringUsed += size;
		return GfxVkUpload_Alloc(size, alignment, out);
	}
	GfxVkBuffer buffer;
	if (!GfxVkBuffer_Create(&buffer, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true))
		return false;
	out->buffer = buffer.buffer;
	out->offset = 0;
	out->data = buffer.allocation.mapped;
	GfxVkBuffer_Destroy(&buffer);  // deferred until this frame is done
	return true;
}

// Copies boxes that don't overlap.
static bool CopyGroup(VkCommandBuffer cmd, VkTexture *texture, const VkTextureBox *boxes, u32 count)
{
	VkDeviceSize offsets[COPY_GROUP];
	VkDeviceSize size = 0;
	for (u32 i = 0; i < count; i++)
	{
		offsets[i] = AlignUp(size, 16);
		size = offsets[i] + StagedBytes(texture, &boxes[i]);
	}
	GfxVkUpload staging;
	if (!FrameStaging(size, &staging))
		return false;
	VkBufferImageCopy regions[COPY_GROUP];
	for (u32 i = 0; i < count; i++)
	{
		Stage(texture, &boxes[i], ShadowBox(texture, &boxes[i]), RowPitch(texture, boxes[i].level),
			SlicePitch(texture, boxes[i].level), (u8 *)staging.data + offsets[i]);
		regions[i] = CopyRegion(&boxes[i], staging.offset + offsets[i]);
	}
	vk.CmdCopyBufferToImage(cmd, staging.buffer, texture->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, count, regions);
	return true;
}

static void Rewrite(VkCommandBuffer cmd, VkTexture *texture)
{
	GfxVkImage_Transition(cmd, &texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	VkTextureBox group[COPY_GROUP];
	u32 count = 0;
	bool ok = true;
	auto add = [&](const VkTextureBox &box)
	{
		bool apart = count < COPY_GROUP;
		for (u32 i = 0; i < count && apart; i++)
			apart = !Overlap(&group[i], &box);
		if (!apart)
		{
			ok &= CopyGroup(cmd, texture, group, count);
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
			count = 0;
		}
		group[count++] = box;
	};
	for (u32 face = 0; face < texture->faces; face++)
		for (u32 level = 0; level < texture->levels; level++)
			if (texture->dirtyLevels[face] >> level & 1)
				add(WholeLevel(texture, face, level));
	for (u32 i = 0; i < texture->dirtyCount; i++)
		if (!(texture->dirtyLevels[texture->dirty[i].face] >> texture->dirty[i].level & 1))
			add(texture->dirty[i]);
	if (count)
		ok &= CopyGroup(cmd, texture, group, count);
	// It may be bound already, and then the device wouldn't look at its layout again (GfxDevice::PrepareImages).
	if (texture->image.usage & VK_IMAGE_USAGE_SAMPLED_BIT)
		GfxVkImage_Transition(cmd, &texture->image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	if (ok)
		ForgetDirty(texture);  // else the error is set, and the next flush tries again
}

void VkResources_Flush(VkCommandBuffer cmd)
{
	Locked lock;
	VkTexture *failed = nullptr;
	while (VkTexture *texture = s_waiting)
	{
		StopWaiting(texture);
		Rewrite(cmd, texture);
		if (AnyDirty(texture))
		{
			texture->nextWaiting = failed;
			failed = texture;
		}
	}
	while (VkTexture *texture = failed)
	{
		failed = texture->nextWaiting;
		Wait(texture);
	}
}

// ---- textures ----------------------------------------------------------------------------------------------
static VkSampleCountFlagBits Samples(u32 multiSampleType)
{
	return multiSampleType > 1 ? (VkSampleCountFlagBits)multiSampleType : VK_SAMPLE_COUNT_1_BIT;
}

static bool CreateImage(VkTexture *texture, const VkTextureParms *parms)
{
	const VkPhysicalDeviceLimits *limits = &gfxVk.properties.limits;
	const u32 most = parms->volume ? limits->maxImageDimension3D : parms->cube ? limits->maxImageDimensionCube
		: limits->maxImageDimension2D;
	if (texture->width > most || texture->height > most || texture->depth > limits->maxImageDimension3D)
		return Fail("a texture larger than the GPU takes");
	const bool target = parms->usage & 1, depth = texture->format.depth;
	const VkSampleCountFlagBits samples = Samples(parms->samples);
	const VkSampleCountFlags supported = depth
		? limits->framebufferDepthSampleCounts & limits->framebufferStencilSampleCounts : limits->framebufferColorSampleCounts;
	if (samples != VK_SAMPLE_COUNT_1_BIT && (samples & (samples - 1) || !(samples & supported) || !(target || depth)))
		return Fail("a number of samples the GPU doesn't have for a texture", samples);
	if (texture->blockSize > 1 && !gfxVk.enabled.textureCompressionBC)
		return Fail("the GPU doesn't read DXT textures");
	GfxVkImageParms image = {};
	image.format = texture->format.format;
	image.width = texture->width;
	image.height = texture->height;
	image.depth = texture->depth;
	image.mipLevels = texture->levels;
	image.arrayLayers = texture->faces;
	image.samples = samples;
	image.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	if (samples == VK_SAMPLE_COUNT_1_BIT)
		image.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;  // Direct3D 9 can't sample the others
	if (target)
		image.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	if (depth)
		image.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
	image.cube = parms->cube;
	image.volume = parms->volume;
	image.components = texture->format.components;
	const VkFormat srgb = texture->format.srgbFormat;
	image.srgbTextureFormat = srgb;  // whether it is read so is the sampler's, and the game changes its mind (1401DB3D0)
	if (target && srgb != texture->format.format)
		image.srgbTargetFormat = srgb;
	if (GfxVkImage_Create(&texture->image, &image))
		return true;
	GfxVkImage_Destroy(&texture->image);  // what was made of it
	return false;
}

VkTexture *VkTexture_Create(const VkTextureParms *parms)
{
	GfxVkD3d9Format format;
	const bool depthStencil = parms->usage & 2;
	if (!GfxVkD3d9_Format(parms->d3dFormat, &format) || !parms->width || !parms->height || (parms->volume && !parms->depth)
		|| (parms->cube && (parms->volume || parms->width != parms->height))
		|| (parms->pool != 2 && format.depth != depthStencil) || (parms->pool != 0 && parms->usage & 3)
		|| (depthStencil && (parms->cube || parms->volume)) || (parms->usage & 1 && (format.blockSize > 1 || parms->volume)))
	{
		Fail("a texture Direct3D 9 doesn't have", (int)parms->d3dFormat);
		return nullptr;
	}
	VkTexture *texture = (VkTexture *)GfxVkPlatform_Alloc(sizeof(VkTexture));
	if (!texture)
	{
		Fail("out of memory for a texture");
		return nullptr;
	}
	texture->d3dFormat = parms->d3dFormat;
	texture->usage = parms->usage;
	texture->pool = parms->pool;
	texture->references = 1;
	texture->width = parms->width;
	texture->height = parms->height;
	texture->depth = parms->volume ? parms->depth : 1;
	texture->faces = parms->cube ? 6 : 1;
	texture->blockSize = format.blockSize;
	texture->blockBytes = format.blockBytes;
	texture->format = format;
	if (parms->srgbReads && (parms->d3dFormat == 0x32 || parms->d3dFormat == 0x33))  // D3DFMT_L8, D3DFMT_A8L8
	{
		texture->expandLuminance = true;
		GfxVkD3d9_Format(0x15, &texture->format);
	}
	u32 chain = 1;
	while (texture->width >> chain || texture->height >> chain || texture->depth >> chain)
		chain++;
	texture->levels = parms->levels ? parms->levels : chain;
	const bool ok = texture->levels > chain || chain > 16 ? Fail("a texture with more levels than its size has")
		: texture->pool == 2 ? MakeShadow(texture) : CreateImage(texture, parms);
	if (ok)
	{
		Locked lock;
		__atomic_store_n(&gfxVk.shuttingDown, &ShutDown, __ATOMIC_RELEASE);
		Enlist(&s_textures, texture);
		return texture;
	}
	GfxVkPlatform_Free(texture);
	return nullptr;
}

VkTexture *VkTexture_CreateNone(u32 width, u32 height)
{
	VkTexture *texture = (VkTexture *)GfxVkPlatform_Alloc(sizeof(VkTexture));
	if (!texture)
	{
		Fail("out of memory for a texture");
		return nullptr;
	}
	texture->d3dFormat = 0x4C4C554E;  // 'NULL'
	texture->usage = 1;
	texture->references = 1;
	texture->width = width;
	texture->height = height;
	texture->depth = texture->levels = texture->faces = texture->blockSize = 1;
	Locked lock;
	Enlist(&s_textures, texture);
	return texture;
}

static bool WriteShadow(VkTexture *texture, const VkTextureBox *box, const u8 *texels, u64 rowPitch, u64 slicePitch)
{
	Locked lock;
	if (!MakeShadow(texture))
		return false;
	const u32 rowBytes = Blocks(texture, box->width) * texture->blockBytes;
	const u32 rows = Blocks(texture, box->height);
	u8 *to = ShadowBox(texture, box);
	for (u32 z = 0; z < box->depth; z++)
		for (u32 row = 0; row < rows; row++)
			memcpy(to + (u64)z * SlicePitch(texture, box->level) + (u64)row * RowPitch(texture, box->level),
				texels + z * slicePitch + row * rowPitch, rowBytes);
	const bool ok = AddDirty(texture, box);
	Wait(texture);
	return ok;
}

bool VkTexture_Write(VkTexture *texture, u32 face, u32 level, u32 x, u32 y, u32 z, u32 width, u32 height, u32 depth,
	const void *texels, u32 rowPitch, u32 slicePitch)
{
	const VkTextureBox box = {face, level, x, y, z, width, height, depth};
	if (!ValidBox(texture, &box))
		return Fail("texels outside a texture");
	if (texture->format.depth || texture->image.samples > VK_SAMPLE_COUNT_1_BIT)
		return Fail("texels for a texture only the GPU writes");
	// A dynamic texture will be written again and may be locked, so it has its shadow from the start.
	if (texture->shadow || texture->pool == 2 || texture->usage & 0x200 || !Unused(texture))
		return WriteShadow(texture, &box, (const u8 *)texels, rowPitch, slicePitch);
	return Load(texture, &box, (const u8 *)texels, rowPitch, slicePitch);
}

u8 *VkTexture_Lock(VkTexture *texture, u32 face, u32 level, u32 *rowPitch, u32 *slicePitch)
{
	if (face >= texture->faces || level >= texture->levels || texture->usage & 3
		|| (texture->format.depth && texture->pool != 2))
	{
		Fail("a lock of what a texture doesn't have");
		return nullptr;
	}
	Locked lock;
	if (texture->shadow ? texture->shadowPartial : texture->batch != 0)
	{
		Fail("a lock of a texture whose texels are only on the GPU");
		return nullptr;
	}
	if (!MakeShadow(texture))
		return nullptr;
	// a flush now would copy half of what is about to be written
	StopWaiting(texture);
	texture->locks++;
	*rowPitch = RowPitch(texture, level);
	*slicePitch = SlicePitch(texture, level);
	return ShadowLevel(texture, face, level);
}

void VkTexture_AddDirtyBox(VkTexture *texture, const VkTextureBox *box)
{
	if (!ValidBox(texture, box) || !texture->shadow)
	{
		Fail("a changed box outside a texture");
		return;
	}
	Locked lock;
	AddDirty(texture, box);
	Wait(texture);
}

void VkTexture_Unlock(VkTexture *texture, u32 face, u32 level, bool changed)
{
	Locked lock;
	if (!texture->locks)
		return;
	if (changed)
		texture->dirtyLevels[face] |= (u16)(1u << level);
	texture->locks--;
	Wait(texture);
}

bool VkTexture_Update(VkTexture *source, VkTexture *destination)
{
	if (!source->shadow || source->d3dFormat != destination->d3dFormat || source->width != destination->width
		|| source->height != destination->height || source->depth != destination->depth
		|| source->levels != destination->levels || source->faces != destination->faces)
		return Fail("a texture updated from one of another kind");
	bool ok = true;
	auto update = [&](const VkTextureBox &box)
	{
		ok &= VkTexture_Write(destination, box.face, box.level, box.x, box.y, box.z, box.width, box.height, box.depth,
			ShadowBox(source, &box), RowPitch(source, box.level), SlicePitch(source, box.level));
	};
	for (u32 face = 0; face < source->faces; face++)
		for (u32 level = 0; level < source->levels; level++)
			if (source->dirtyLevels[face] >> level & 1)
				update(WholeLevel(source, face, level));
	for (u32 i = 0; i < source->dirtyCount; i++)
		if (!(source->dirtyLevels[source->dirty[i].face] >> source->dirty[i].level & 1))
			update(source->dirty[i]);
	ForgetDirty(source);
	return ok;
}

void VkTexture_AddReference(VkTexture *texture)
{
	__atomic_fetch_add(&texture->references, 1, __ATOMIC_RELAXED);
}

void VkTexture_Release(VkTexture *texture)
{
	if (!texture || __atomic_sub_fetch(&texture->references, 1, __ATOMIC_ACQ_REL))
		return;
	VkTargets_Forget(texture);
	{
		Locked lock;
		StopWaiting(texture);
		Delist(texture);
		DestroyAfterBatch(texture->batch, &texture->image, nullptr);
	}
	GfxVkPlatform_Free(texture->shadow);
	GfxVkPlatform_Free(texture->dirty);
	GfxVkPlatform_Free(texture);
}

// ---- vertex and index buffers ------------------------------------------------------------------------------

VkGeometryBuffer *VkGeometryBuffer_Create(u32 size, bool index, bool dynamic)
{
	VkGeometryBuffer *buffer = size ? (VkGeometryBuffer *)GfxVkPlatform_Alloc(sizeof(VkGeometryBuffer)) : nullptr;
	if (!buffer)
	{
		Fail("an empty vertex or index buffer, or no memory for one");
		return nullptr;
	}
	buffer->size = size;
	buffer->dynamic = dynamic;
	buffer->references = 1;
	buffer->usage = (index ? VK_BUFFER_USAGE_INDEX_BUFFER_BIT : VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)
		| (dynamic ? 0 : VK_BUFFER_USAGE_TRANSFER_DST_BIT);
	if (!GfxVkBuffer_Create(&buffer->buffer, size, buffer->usage, dynamic))
	{
		GfxVkPlatform_Free(buffer);
		return nullptr;
	}
	buffer->current = buffer->buffer.buffer;
	Locked lock;
	__atomic_store_n(&gfxVk.shuttingDown, &ShutDown, __ATOMIC_RELEASE);
	Enlist(&s_buffers, buffer);
	return buffer;
}

// Moves a dynamic buffer to memory the GPU doesn't read, leaving the old to the draws recorded with it.
static bool Move(VkGeometryBuffer *buffer, bool keepContents)
{
	const u64 now = FrameNumber();
	GfxVkBuffer next = {};
	u32 kept = 0;
	for (u32 i = 0; i < buffer->spareCount; i++)
	{
		VkSpareBuffer spare = buffer->spares[i];
		// frame n is recorded once the GPU has finished n - GFXVK_FRAMES
		if (!next.buffer && spare.frame + GFXVK_FRAMES <= now)
			next = spare.buffer;
		else if (spare.frame + KEEP_FRAMES < now)
			GfxVkBuffer_Destroy(&spare.buffer);
		else
			buffer->spares[kept++] = spare;
	}
	buffer->spareCount = kept;
	if (!Reserve(&buffer->spares, buffer->spareCount, &buffer->spareCapacity))
	{
		GfxVkBuffer_Destroy(&next);
		return false;
	}
	if (!next.buffer && !GfxVkBuffer_Create(&next, buffer->size, buffer->usage, true))
		return false;
	if (keepContents)
		memcpy(next.allocation.mapped, buffer->buffer.allocation.mapped, buffer->size);
	VkSpareBuffer *spare = &buffer->spares[buffer->spareCount++];
	spare->buffer = buffer->buffer;
	buffer->buffer = next;
	__atomic_store_n(&buffer->current, next.buffer, __ATOMIC_SEQ_CST);
	// Read after the store: a draw that still took the old place was recorded in this frame or an earlier one.
	spare->frame = FrameNumber();
	return true;
}

void *VkGeometryBuffer_Lock(VkGeometryBuffer *buffer, u32 offset, u32 size, u32 d3dLockFlags)
{
	if (offset > buffer->size || size > buffer->size - offset)
	{
		Fail("a lock past the end of a vertex or index buffer");
		return nullptr;
	}
	if (buffer->dynamic)
	{
		const bool discard = d3dLockFlags & 0x2000;  // D3DLOCK_DISCARD
		const bool inPlace = d3dLockFlags & (0x1000 | 0x10);  // D3DLOCK_NOOVERWRITE, D3DLOCK_READONLY
		if (discard || !inPlace)
		{
			Locked lock;
			// without either flag Direct3D waits until the GPU is done with the buffer; a copy needs no wait
			if (buffer->filled && !Move(buffer, !discard))
				return nullptr;
			buffer->filled = true;
		}
		else
			__atomic_store_n(&buffer->filled, true, __ATOMIC_RELAXED);
		return (u8 *)buffer->buffer.allocation.mapped + offset;
	}
	if (buffer->filled || buffer->locked)
	{
		Fail("a static vertex or index buffer locked again");
		return nullptr;
	}
	buffer->locked = (u8 *)GfxVkPlatform_Alloc(buffer->size);
	if (!buffer->locked)
	{
		Fail("out of memory for a vertex or index buffer's contents");
		return nullptr;
	}
	return buffer->locked + offset;
}

void VkGeometryBuffer_Unlock(VkGeometryBuffer *buffer)
{
	if (!buffer->locked)
		return;
	for (u32 at = 0; at < buffer->size; at += PIECE_SIZE)
	{
		const u32 bytes = buffer->size - at < PIECE_SIZE ? buffer->size - at : (u32)PIECE_SIZE;
		Locked lock;
		VkBufferCopy region = {0, at, bytes};
		UploadBatch *batch = BatchWithRoom(bytes, &region.srcOffset);
		if (!batch)
			break;
		memcpy((u8 *)batch->staging.allocation.mapped + region.srcOffset, buffer->locked + at, bytes);
		vk.CmdCopyBuffer(batch->cmd, batch->staging.buffer, buffer->buffer.buffer, 1, &region);
		batch->buffers = true;
		buffer->batch = batch->serial;
	}
	GfxVkPlatform_Free(buffer->locked);
	buffer->locked = nullptr;
	buffer->filled = true;
}

void VkGeometryBuffer_Release(VkGeometryBuffer *buffer)
{
	if (!buffer || __atomic_sub_fetch(&buffer->references, 1, __ATOMIC_ACQ_REL))
		return;
	{
		Locked lock;
		Delist(buffer);
		DestroyAfterBatch(buffer->batch, nullptr, &buffer->buffer);
	}
	for (u32 i = 0; i < buffer->spareCount; i++)
		GfxVkBuffer_Destroy(&buffer->spares[i].buffer);
	GfxVkPlatform_Free(buffer->spares);
	GfxVkPlatform_Free(buffer->locked);
	GfxVkPlatform_Free(buffer);
}
