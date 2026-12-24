// The late latch in the renderer (vk_latch.h): its buffers, its two compute shaders and the list of matrices to turn.

#include <string.h>

#include "vk_latch.h"
#include "latch_spv.h"
#include "gfx_d3d/rb_backend.h"
#include "qcommon/dvar.h"
#include "vk_platform.h"

VkLatchState vkLatch;
const dvar_t *r_lateLatch;
const dvar_t *r_lateLatchTest;
const dvar_t *r_lateLatchTestYaw;
const dvar_t *r_lateLatchTestPitch;

// A part of a frame between two submissions, as vkCmdDispatchIndirect and latch_patch.comp read it. Written when the part is
// submitted, long after its dispatch was recorded.
struct Part
{
	u32 groups[3];
	u32 count;
};

enum : u32
{
	GROUP = 64,                        // latch_patch.comp's local size
	PARTS = 1024,                      // in a frame: one, and one more for each VkFrame_Flush after its scene began
	PATCHES = GFXVK_UPLOAD_RING / 64,  // in a frame: the ring is full before there are more matrices in it
	// a frame slot's share of `host`
	PARAMS_AT = 0,
	MATRICES_AT = 256,                 // no GPU wants a storage buffer's offset more aligned
	PARTS_AT = 512,
	PARTS_SIZE = PARTS * sizeof(Part) + PATCHES * sizeof(u32),
	SLOT_SIZE = (PARTS_AT + PARTS_SIZE + 255) & ~255u,
};

static struct
{
	bool available;
	GfxVkBuffer host;       // written by the CPU, for each frame slot: the parameters, matrices, parts and patches
	GfxVkBuffer turned;     // each frame slot's CameraLatchMatrices as the GPU works them out
	GfxVkBuffer live;       // CameraLatchLive, in memory the CPU caches: written at every mouse report, read once a frame
	VkDescriptorSetLayout setLayout;
	VkPipelineLayout layout;
	VkPipeline camera, patch;
	VkDescriptorPool pool;
	VkDescriptorSet cameraSets[GFXVK_FRAMES];
	VkDescriptorSet patchSets[GFXVK_FRAMES][2];  // with the CPU's matrices, with the GPU's

	// the frame being recorded
	CameraLatchMode mode;
	CameraLatchParams params;
	bool turnedAlready;     // an earlier part of the frame was submitted, with the turn the rest has to have too
	u32 part;               // being recorded
	u32 firstPatch, patchCount;
} s_latch;

static u8 *HostSlot()
{
	return (u8 *)s_latch.host.allocation.mapped + gfxVk.frame * (VkDeviceSize)SLOT_SIZE;
}

// ---- starting and stopping ---------------------------------------------------------------------------------------------
static bool Check(const char *what, VkResult result)
{
	if (result != VK_SUCCESS)
		GfxVk_SetError(what, result);
	return result == VK_SUCCESS;
}

static VkPipeline CreatePipeline(const u32 *code, size_t size)
{
	VkShaderModuleCreateInfo module = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
	module.codeSize = size;
	module.pCode = code;
	VkComputePipelineCreateInfo info = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
	info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
	info.stage.pName = "main";
	info.layout = s_latch.layout;
	if (!Check("vkCreateShaderModule (late latch)", vk.CreateShaderModule(gfxVk.device, &module, nullptr, &info.stage.module)))
		return VK_NULL_HANDLE;
	VkPipeline pipeline = VK_NULL_HANDLE;
	if (!Check("vkCreateComputePipelines (late latch)",
		vk.CreateComputePipelines(gfxVk.device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline)))
		pipeline = VK_NULL_HANDLE;
	vk.DestroyShaderModule(gfxVk.device, info.stage.module, nullptr);
	return pipeline;
}

static bool CreateLayouts()
{
	VkDescriptorSetLayoutBinding bindings[3] = {};
	for (u32 i = 0; i < 3; i++)
	{
		bindings[i].binding = i;
		bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
		bindings[i].descriptorCount = 1;
		bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
	}
	VkDescriptorSetLayoutCreateInfo set = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
	set.bindingCount = 3;
	set.pBindings = bindings;
	if (!Check("vkCreateDescriptorSetLayout (late latch)", vk.CreateDescriptorSetLayout(gfxVk.device, &set, nullptr, &s_latch.setLayout)))
		return false;
	const VkPushConstantRange constants = {VK_SHADER_STAGE_COMPUTE_BIT, 0, 8};
	VkPipelineLayoutCreateInfo layout = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
	layout.setLayoutCount = 1;
	layout.pSetLayouts = &s_latch.setLayout;
	layout.pushConstantRangeCount = 1;
	layout.pPushConstantRanges = &constants;
	return Check("vkCreatePipelineLayout (late latch)", vk.CreatePipelineLayout(gfxVk.device, &layout, nullptr, &s_latch.layout));
}

static bool CreateSet(VkDescriptorSet *set, const VkDescriptorBufferInfo buffers[3])
{
	VkDescriptorSetAllocateInfo info = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
	info.descriptorPool = s_latch.pool;
	info.descriptorSetCount = 1;
	info.pSetLayouts = &s_latch.setLayout;
	if (!Check("vkAllocateDescriptorSets (late latch)", vk.AllocateDescriptorSets(gfxVk.device, &info, set)))
		return false;
	VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
	write.dstSet = *set;
	write.descriptorCount = 3;
	write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
	write.pBufferInfo = buffers;
	vk.UpdateDescriptorSets(gfxVk.device, 1, &write, 0, nullptr);
	return true;
}

static bool CreateSets()
{
	const VkDescriptorPoolSize size = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, GFXVK_FRAMES * 9};
	VkDescriptorPoolCreateInfo pool = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
	pool.maxSets = GFXVK_FRAMES * 3;
	pool.poolSizeCount = 1;
	pool.pPoolSizes = &size;
	if (!Check("vkCreateDescriptorPool (late latch)", vk.CreateDescriptorPool(gfxVk.device, &pool, nullptr, &s_latch.pool)))
		return false;
	for (u32 i = 0; i < GFXVK_FRAMES; i++)
	{
		const VkDeviceSize host = i * (VkDeviceSize)SLOT_SIZE;
		const VkDescriptorBufferInfo turned[2] = {{s_latch.host.buffer, host + MATRICES_AT, sizeof(CameraLatchMatrices)},
			{s_latch.turned.buffer, i * 256ull, sizeof(CameraLatchMatrices)}};
		const VkDescriptorBufferInfo camera[3] = {{s_latch.host.buffer, host + PARAMS_AT, sizeof(CameraLatchParams)},
			{s_latch.live.buffer, 0, sizeof(CameraLatchLive)}, turned[1]};
		if (!CreateSet(&s_latch.cameraSets[i], camera))
			return false;
		for (u32 gpu = 0; gpu < 2; gpu++)
		{
			const VkDescriptorBufferInfo patch[3] = {turned[gpu], {s_latch.host.buffer, host + PARTS_AT, PARTS_SIZE},
				{gfxVk.frames[i].upload.buffer, 0, VK_WHOLE_SIZE}};
			if (!CreateSet(&s_latch.patchSets[i][gpu], patch))
				return false;
		}
	}
	return true;
}

static bool Create()
{
	const VkBufferUsageFlags storage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
	if (!GfxVkBuffer_Create(&s_latch.host, (VkDeviceSize)SLOT_SIZE * GFXVK_FRAMES, storage | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, true)
		|| !GfxVkBuffer_Create(&s_latch.turned, 256 * GFXVK_FRAMES, storage, false)
		|| !GfxVkBuffer_CreateReadBack(&s_latch.live, 256) || !CreateLayouts())
		return false;
	s_latch.camera = CreatePipeline(latch_camera_spv, sizeof(latch_camera_spv));
	s_latch.patch = CreatePipeline(latch_patch_spv, sizeof(latch_patch_spv));
	return s_latch.camera && s_latch.patch && CreateSets();
}

void VkLatch_Start()
{
	if (!Create())
	{
		GfxVkPlatform_Log("Vulkan: no late latch: ");
		GfxVkPlatform_Log(gfxVk.error);
		GfxVkPlatform_Log("\n");
		VkLatch_Stop();
		return;
	}
	memset(s_latch.live.allocation.mapped, 0, sizeof(CameraLatchLive));
	CameraLatch_SetLive((CameraLatchLive *)s_latch.live.allocation.mapped);
	__atomic_store_n(&s_latch.available, true, __ATOMIC_RELEASE);
}

void VkLatch_Stop()  // the GPU is done
{
	__atomic_store_n(&s_latch.available, false, __ATOMIC_RELEASE);
	CameraLatch_SetLive(nullptr);
	if (gfxVk.device)
	{
		if (s_latch.camera)
			vk.DestroyPipeline(gfxVk.device, s_latch.camera, nullptr);
		if (s_latch.patch)
			vk.DestroyPipeline(gfxVk.device, s_latch.patch, nullptr);
		if (s_latch.layout)
			vk.DestroyPipelineLayout(gfxVk.device, s_latch.layout, nullptr);
		if (s_latch.pool)
			vk.DestroyDescriptorPool(gfxVk.device, s_latch.pool, nullptr);
		if (s_latch.setLayout)
			vk.DestroyDescriptorSetLayout(gfxVk.device, s_latch.setLayout, nullptr);
		GfxVkBuffer_Destroy(&s_latch.host);
		GfxVkBuffer_Destroy(&s_latch.turned);
		GfxVkBuffer_Destroy(&s_latch.live);
	}
	memset(&s_latch, 0, sizeof(s_latch));
	vkLatch = {};
}

bool VkLatch_Available()
{
	return __atomic_load_n(&s_latch.available, __ATOMIC_ACQUIRE);
}

void VkLatch_RegisterDvars()
{
	r_lateLatch = Dvar_RegisterInt("r_lateLatch", CAMERA_LATCH_GPU, CAMERA_LATCH_OFF, CAMERA_LATCH_GPU, DVAR_ARCHIVE,
		"Turns a frame's camera by the newest mouse movement: 0 off, 1 as the frame is given to the GPU, 2 when the GPU gets to "
		"its scene");
	r_lateLatchTest = Dvar_RegisterInt("r_lateLatchTest", 0, 0, 2, 0,
		"For checking r_lateLatch's pictures: 1 turns the camera late by r_lateLatchTestYaw and r_lateLatchTestPitch instead of "
		"by the mouse, 2 turns the frame's own view by them");
	r_lateLatchTestYaw = Dvar_RegisterFloat("r_lateLatchTestYaw", 0.0f, -10.0f, 10.0f, 0, "Degrees to the left");
	r_lateLatchTestPitch = Dvar_RegisterFloat("r_lateLatchTestPitch", 0.0f, -10.0f, 10.0f, 0, "Degrees down");
}

// ---- the frame ---------------------------------------------------------------------------------------------------------
static void Barrier(VkCommandBuffer cmd, VkPipelineStageFlags2 from, VkAccessFlags2 written, VkPipelineStageFlags2 to, VkAccessFlags2 used)
{
	VkMemoryBarrier2 barrier = {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
	barrier.srcStageMask = from;
	barrier.srcAccessMask = written;
	barrier.dstStageMask = to;
	barrier.dstAccessMask = used;
	VkDependencyInfo dependency = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
	dependency.memoryBarrierCount = 1;
	dependency.pMemoryBarriers = &barrier;
	vk.CmdPipelineBarrier2(cmd, &dependency);
}

// The dispatch that turns the matrices of what is recorded from here to the next submission.
static void BeginPart(VkCommandBuffer cmd)
{
	const bool gpu = s_latch.mode == CAMERA_LATCH_GPU;
	vk.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s_latch.layout, 0, 1, &s_latch.patchSets[gfxVk.frame][gpu], 0, nullptr);
	vk.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s_latch.patch);
	const u32 constants[2] = {(u32)(PARTS * sizeof(Part) / sizeof(u32)) + s_latch.firstPatch, s_latch.part * 4 + 3};
	vk.CmdPushConstants(cmd, s_latch.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(constants), constants);
	vk.CmdDispatchIndirect(cmd, s_latch.host.buffer, gfxVk.frame * (VkDeviceSize)SLOT_SIZE + PARTS_AT + s_latch.part * sizeof(Part));
	// for the constants; the ring's vertices, indices and texels it doesn't touch, but one buffer is one hazard
	Barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
		VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
}

void VkLatch_BeginScene(const GfxBackEndData *data, const GfxViewParms *viewParms)
{
	if (vkLatch.viewParms || !s_latch.available)
		return;
	const CameraLatchMode mode = CameraLatch_SceneParams(data, &s_latch.params);
	if (mode == CAMERA_LATCH_OFF)
		return;
	const VkCommandBuffer cmd = VkCommands();
	if (!cmd)
		return;
	vkLatch.viewParms = viewParms;
	s_latch.mode = mode;
	s_latch.turnedAlready = false;
	s_latch.part = s_latch.firstPatch = s_latch.patchCount = 0;
	// Everything recorded before the scene comes first: the ring is still being read by it, and the mouse is to be read when
	// the GPU gets here, not when it starts on the frame.
	Barrier(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_HOST_WRITE_BIT,
		VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
	if (mode == CAMERA_LATCH_GPU)
	{
		vk.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s_latch.layout, 0, 1, &s_latch.cameraSets[gfxVk.frame], 0, nullptr);
		vk.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s_latch.camera);
		vk.CmdDispatch(cmd, 1, 1, 1);
		Barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
			VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
	}
	BeginPart(cmd);
}

void VkLatch_Submitting(bool last)
{
	if (!vkLatch.viewParms)
		return;
	u8 *slot = HostSlot();
	if (s_latch.part < PARTS)
	{
		const u32 groups = (s_latch.patchCount + GROUP - 1) / GROUP;
		const Part part = {{groups, 1, 1}, s_latch.patchCount};
		memcpy(slot + PARTS_AT + s_latch.part * sizeof(Part), &part, sizeof(part));
	}
	if (!s_latch.turnedAlready)
	{
		int x, y;
		CameraLatch_MouseNow(&x, &y);
		if (s_latch.mode == CAMERA_LATCH_GPU)
		{
			s_latch.params.fallbackX = x;
			s_latch.params.fallbackY = y;
			memcpy(slot + PARAMS_AT, &s_latch.params, sizeof(s_latch.params));
		}
		else
		{
			CameraLatchMatrices matrices;
			CameraLatch_Matrices(&s_latch.params, x, y, &matrices);
			memcpy(slot + MATRICES_AT, &matrices, sizeof(matrices));
		}
		s_latch.turnedAlready = true;
	}
	if (last)
		vkLatch = {};
}

void VkLatch_Flushed(VkCommandBuffer cmd)
{
	if (!vkLatch.viewParms)
		return;
	s_latch.part++;
	s_latch.firstPatch += s_latch.patchCount;
	s_latch.patchCount = 0;
	if (s_latch.part >= PARTS)
		return;  // VkLatch_Patch refuses
	Barrier(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
		VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
	BeginPart(cmd);
}

// ---- the matrices ------------------------------------------------------------------------------------------------------
u32 VkLatch_MatrixKind(const GfxCmdBufSourceState *source, u32 codeConst, u32 firstRow, u32 rowCount)
{
	if (!vkLatch.viewParms || codeConst < 0x54)
		return 0;
	// The weapon in the player's hands (R_ChangeDepthHackNearClip's 2) moves with the camera: it stays where it is on the
	// screen. So does what is flat (R_Set2D), and what isn't seen through this scene's camera at all (shadow maps, a picture in
	// picture). What the CPU placed in clip space (RB_SetIdentity) is the caller's to say.
	const bool turns = source->viewMode == 3 ? vkLatch.billboards
		: source->viewMode != 2 && source->viewParms3D == vkLatch.viewParms && source->depthHackFlags != 2;
	if (!turns)
		return 0;
	const u32 form = (codeConst - 0x54) & 3;  // the matrix, its inverse, its transpose, its inverse's transpose
	u32 matrix;
	switch ((codeConst - 0x54) >> 2)
	{
	case 0:                     // view
	case 6: case 9: case 12:    // world view
		matrix = CAMERA_LATCH_VIEW;
		break;
	case 2:                     // view projection
	case 7: case 10: case 13:   // world view projection
		matrix = form & 1 ? CAMERA_LATCH_INVERSE_CLIP : CAMERA_LATCH_CLIP;
		break;
	default:                    // projection, shadow and outdoor lookup, world
		return 0;
	}
	const bool mixed = form == 1 || form == 2;
	if (mixed && (firstRow || rowCount < (matrix == CAMERA_LATCH_VIEW ? 3u : 4u)))
	{
		// No pass of the game's asks for a part of one (docs/vulkan.md). It couldn't be turned from what is in the registers.
		static bool s_told;
		if (!s_told)
			GfxVkPlatform_Log("Vulkan: the late latch can't turn a part of a matrix a shader asks for\n");
		s_told = true;
		return 0;
	}
	return VKLATCH_CAMERA | (mixed ? VKLATCH_MIXED : 0) | matrix;
}

bool VkLatch_IsWeaponSprite(const GfxBackEndData *data, const unsigned short *indices)
{
	for (u32 i = 0; i < 2; i++)  // the effects' meshes: transparent and emissive
	{
		const GfxMeshData *mesh = &data->mesh[i];
		if (indices >= mesh->indices + 4 && indices < mesh->indices + mesh->totalIndexCount)
			return !memcmp(indices - 4, CAMERA_LATCH_WEAPON_MARK, sizeof(CAMERA_LATCH_WEAPON_MARK));
	}
	return false;
}

bool VkLatch_Patch(VkDeviceSize offset, u32 rowCount, u32 kind)
{
	const u32 index = s_latch.firstPatch + s_latch.patchCount;
	if (s_latch.part >= PARTS || index >= PATCHES)
	{
		GfxVk_SetError("too many matrices for the late latch", 0);
		return false;
	}
	static_assert(GFXVK_UPLOAD_RING / 16 <= 1 << 22, "a register's place in the ring");
	const u32 patch = (u32)(offset / 16) | (kind & (VKLATCH_MIXED | 3)) << 22 | rowCount << 25;
	((u32 *)(HostSlot() + PARTS_AT + PARTS * sizeof(Part)))[index] = patch;
	s_latch.patchCount++;
	return true;
}
