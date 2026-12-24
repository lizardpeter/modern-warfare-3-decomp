// Which pipelines will be drawn with (vk_pipelines.h).

#include <string.h>

#include "vk_pipelines.h"
#include "gfx_wide.h"
#include "vk_hdr.h"
#include "gfx_d3d/r_draw_staticmodel.h"
#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_state_vertex.h"
#include "gfx_d3d/rb_tess.h"
#include "qcommon/dvar.h"
#include "vk_platform.h"

enum
{
	// What is made first (GfxVkPipeline_Queue): what this player drew before, then what the materials of the zone can be
	// drawn with, then what of that most maps never show: directional fog, omnidirectional and dynamic lights, thermal sights.
	URGENCY_DRAWN = 0,
	URGENCY_MATERIAL = 1,
	URGENCY_RARE = 2,

	MAX_RECORDS = 8192,        // in the list's file, those drawn last kept (a match draws with about 200)
	MAX_CACHE = 256 << 20,     // bytes of the driver's cache
	SAVE_MILLISECONDS = 10000, // at least this long between two saves
	LOGGED_WAITS = 100,        // lines for draws that waited
};

static const dvar_t *r_vkPipelineThreads;
static const dvar_t *r_vkPipelineWait;
static bool s_started;
static u32 s_samples;               // the back buffer's
static u32 s_mode;                  // GFXVK_DRAWN_...: what pipelines are prepared for
static GfxVkMutex s_materialsLock;  // one thread at a time goes through the materials

void VkPipelines_RegisterDvars()
{
	r_vkPipelineThreads = Dvar_RegisterInt("r_vkPipelineThreads", 0, 0, 16, DVAR_ARCHIVE,
		"Vulkan: threads that prepare the renderer's pipelines while a map loads (0: half of the processor's), from the next start");
	r_vkPipelineWait = Dvar_RegisterInt("r_vkPipelineWait", 5000, 0, 30000, DVAR_ARCHIVE,
		"Vulkan: the longest the loading screen stays for pipelines, in milliseconds");
}

// ---- words for the log -----------------------------------------------------------------------------------------
struct Line
{
	char text[512];
	u32 length;

	Line &operator<<(const char *add)
	{
		while (add && *add && length < sizeof(text) - 1)
			text[length++] = *add++;
		text[length] = 0;
		return *this;
	}
	Line &operator<<(u32 value)
	{
		char digits[11];
		char *at = digits + sizeof(digits) - 1;
		*at = 0;
		do
			*--at = (char)('0' + value % 10);
		while (value /= 10);
		return *this << at;
	}
	Line &operator<<(double milliseconds)  // with a tenth
	{
		const u32 tenths = (u32)(milliseconds * 10.0 + 0.5);
		return *this << tenths / 10 << "." << tenths % 10;
	}
};

static void Log(Line *line)
{
	*line << "\n";
	GfxVkPlatform_Log(line->text);
}

// ---- records ---------------------------------------------------------------------------------------------------
bool VkPipelineRecord_From(const GfxVkPipeline *pipeline, VkPipelineRecord *record)
{
	const GfxVkPipelineKey *key = &pipeline->key;
	const GfxVkPipelineParts *parts = &pipeline->parts;
	memset(record, 0, sizeof(*record));
	for (u32 i = 0; i < GFXVK_GRAPHICS_STAGES; i++)
	{
		const GfxVkShader *shader = parts->shaders[i];
		if (!shader)
			continue;
		if (i > GFXVK_PS || !(shader->identity[0] | shader->identity[1]))
			return false;
		record->programs[i][0] = shader->identity[0];
		record->programs[i][1] = shader->identity[1];
	}
	const VkPipelineColorBlendAttachmentState *targets = parts->blend->targets;
	for (u32 i = 1; !key->wideDraw && i < key->colorCount; i++)
		if (memcmp(&targets[i], &targets[0], sizeof(targets[0])))
			return false;
	if (!parts->shaders[GFXVK_VS] || parts->blend->alphaToCoverage || key->colorCount > 4)
		return false;  // Direct3D 9 has none of these
	record->blend = targets[0];
	record->polygonMode = key->polygonMode;
	record->depthClip = key->depthClip;
	record->topologyClass = key->topologyClass;
	record->depthFormat = key->depthFormat;
	record->samples = key->samples;
	record->colorCount = key->colorCount;
	memcpy(record->colorFormats, key->colorFormats, sizeof(record->colorFormats));
	record->wideDraw = key->wideDraw;
	record->variant = key->pixelVariant;
	const GfxVkVertexLayout *layout = parts->layout;
	if (!layout)
		return true;
	record->streamCount = (u16)layout->streamCount;
	record->attributeCount = (u16)layout->attributeCount;
	for (u32 i = 0; i < layout->attributeCount; i++)
	{
		const VkVertexInputAttributeDescription *attribute = &layout->attributes[i];
		record->attributes[i] = {(u8)attribute->location, (u8)attribute->binding, (u16)attribute->offset, (u32)attribute->format};
	}
	for (u32 i = 0; i < layout->streamCount; i++)
		if (layout->streamRate[i] != VK_VERTEX_INPUT_RATE_VERTEX)
			return false;  // the game has no instancing streams
	return true;
}

static bool HasFeatures(u32 format, VkFormatFeatureFlags features, bool vertices)
{
	if (!format || format > VK_FORMAT_ASTC_12x12_SRGB_BLOCK)
		return false;  // an extension's, or no format at all
	VkFormatProperties properties;
	vk.GetPhysicalDeviceFormatProperties(gfxVk.gpu, (VkFormat)format, &properties);
	return ((vertices ? properties.bufferFeatures : properties.optimalTilingFeatures) & features) == features;
}

// Whether the numbers say a pipeline this GPU can make, whatever they come from.
static bool IsPossible(const VkPipelineRecord *record)
{
	const VkPipelineColorBlendAttachmentState *blend = &record->blend;
	const VkPhysicalDeviceLimits *limits = &gfxVk.properties.limits;
	const VkSampleCountFlags samples = (record->colorCount ? limits->framebufferColorSampleCounts : ~0u)
		& (record->depthFormat ? limits->framebufferDepthSampleCounts : ~0u);
	if (blend->blendEnable > 1 || blend->srcColorBlendFactor > VK_BLEND_FACTOR_SRC_ALPHA_SATURATE
		|| blend->dstColorBlendFactor > VK_BLEND_FACTOR_SRC_ALPHA_SATURATE || blend->colorBlendOp > VK_BLEND_OP_MAX
		|| blend->srcAlphaBlendFactor > VK_BLEND_FACTOR_SRC_ALPHA_SATURATE
		|| blend->dstAlphaBlendFactor > VK_BLEND_FACTOR_SRC_ALPHA_SATURATE || blend->alphaBlendOp > VK_BLEND_OP_MAX
		|| blend->colorWriteMask > 0xF || record->polygonMode > VK_POLYGON_MODE_LINE || record->depthClip > 1
		|| record->topologyClass > VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST
		|| record->topologyClass == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP || record->colorCount > 4
		|| record->streamCount > GFXVK_VERTEX_STREAMS || record->attributeCount > GFXVK_VERTEX_ATTRIBUTES
		|| record->variant.alphaFunc > VK_COMPARE_OP_ALWAYS || record->variant.alphaRef > 255 || record->variant.alphaMax > 255
		|| record->variant.srgbWrite > 1 || record->variant.wide > 2 || record->wideDraw > GFXVK_WIDE_SECOND
		|| (record->wideDraw ? record->colorCount != 2 || record->colorFormats[1] != GFXVK_WIDE_FORMAT : record->variant.wide)
		|| (!record->colorCount && !record->depthFormat)
		|| !record->samples || record->samples & (record->samples - 1) || !(record->samples & samples))
		return false;
	const VkFormatFeatureFlags drawn = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT
		| (blend->blendEnable ? VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT : 0);
	for (u32 i = 0; i < record->colorCount; i++)
		if (!HasFeatures(record->colorFormats[i], drawn, false))
			return false;
	if (record->depthFormat && !HasFeatures(record->depthFormat, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT, false))
		return false;
	u32 locations = 0;
	for (u32 i = 0; i < record->attributeCount; i++)
	{
		const u32 location = record->attributes[i].location;
		if (location >= 32 || locations >> location & 1 || record->attributes[i].stream >= record->streamCount
			|| record->attributes[i].offset > limits->maxVertexInputAttributeOffset
			|| !HasFeatures(record->attributes[i].format, VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT, true))
			return false;
		locations |= 1u << location;
	}
	return true;
}

bool VkPipelineRecord_Resolve(const VkPipelineRecord *record, GfxVkPipelineKey *key, GfxVkPipelineParts *parts)
{
	memset(key, 0, sizeof(*key));
	memset(parts, 0, sizeof(*parts));
	for (u32 stage = GFXVK_VS; stage <= GFXVK_PS; stage++)
	{
		const u64 *program = record->programs[stage];
		if (stage == GFXVK_PS && !(program[0] | program[1]))
			continue;
		const GfxVkShader *shader = VkShader_Find(program);
		if (!shader || shader->stage != stage)
			return false;
		parts->shaders[stage] = shader;
	}
	if (!IsPossible(record))
		return false;
	GfxVkVertexLayout layout;
	memset(&layout, 0, sizeof(layout));
	layout.streamCount = record->streamCount;
	layout.attributeCount = record->attributeCount;
	for (u32 i = 0; i < record->attributeCount; i++)
		layout.attributes[i] = {record->attributes[i].location, record->attributes[i].stream,
			(VkFormat)record->attributes[i].format, record->attributes[i].offset};
	parts->layout = VkLayout_Shared(&layout);
	GfxVkBlendState blend;
	memset(&blend, 0, sizeof(blend));
	for (VkPipelineColorBlendAttachmentState &target : blend.targets)
		target = record->blend;
	parts->blend = GfxVkD3d9_Blend(&blend);
	if (!parts->layout || !parts->blend)
		return false;
	key->polygonMode = record->polygonMode;
	key->depthClip = record->depthClip;
	key->topologyClass = record->topologyClass;
	key->colorCount = record->colorCount;
	for (u32 i = 0; i < record->colorCount; i++)
		key->colorFormats[i] = record->colorFormats[i];
	key->depthFormat = record->depthFormat;
	key->samples = record->samples;
	key->wideDraw = record->wideDraw;
	key->pixelVariant.wide = record->variant.wide;
	GfxVkPipeline_FinishKey(key, parts, &record->variant);
	return true;
}

// ---- the list of earlier runs -----------------------------------------------------------------------------------
struct ListFile
{
	char magic[8];
	u32 version, entrySize;
	u32 run;                       // the run of the game that wrote it, counted from 1
	u32 count;                     // entries that follow
};

struct ListEntry
{
	VkPipelineRecord record;
	u32 lastRun;                   // when it was last drawn with
	u32 modes;                     // GFXVK_DRAWN_...: whether without HDR, with it or both
	u32 zero;
	u32 check;                     // of what is above: a damaged or cut-off file loses only the entries it lost
};

struct Listed
{
	ListEntry entry;
	int next[2];                   // of those with the same vertex program, and pixel program; -1: none
};

enum { LIST_VERSION = 2, CHAINS = 1024 };
static const char s_listMagic[8] = {'I', 'W', '5', 'V', 'K', 'P', 'L', 0};
static const char s_listName[] = "pipelines.bin";

// The list and its chains are the loading threads' and the renderer's first thread's, under this lock; never a draw's.
static GfxVkMutex s_listLock;
static Listed *s_list;
static u32 s_listCount, s_run;
static int s_chains[2][CHAINS];

static u32 Check(const void *data, u32 size)
{
	u32 hash = 2166136261u;
	for (u32 i = 0; i < size; i++)
		hash = (hash ^ ((const u8 *)data)[i]) * 16777619u;
	return hash;
}

static u32 CheckOf(const ListEntry *entry)
{
	return Check(entry, __builtin_offsetof(ListEntry, check));
}

static void LinkChains(u32 index)
{
	for (u32 stage = 0; stage < 2; stage++)
	{
		int *chain = &s_chains[stage][s_list[index].entry.record.programs[stage][0] % CHAINS];
		s_list[index].next[stage] = *chain;
		*chain = (int)index;
	}
}

static Listed *FindListed(const VkPipelineRecord *record)
{
	for (int i = s_chains[0][record->programs[0][0] % CHAINS]; i >= 0; i = s_list[i].next[0])
		if (!memcmp(&s_list[i].entry.record, record, sizeof(*record)))
			return &s_list[i];
	return nullptr;
}

static void LoadList()
{
	memset(s_chains, 0xFF, sizeof(s_chains));
	s_listCount = 0;
	s_run = 1;
	s_list = (Listed *)GfxVkPlatform_Alloc(sizeof(Listed) * MAX_RECORDS);
	u64 size = 0;
	void *data = GfxVkPlatform_ReadFile(s_listName, sizeof(ListFile) + sizeof(ListEntry) * MAX_RECORDS, &size);
	ListFile header;
	if (s_list && data && size >= sizeof(header))
	{
		memcpy(&header, data, sizeof(header));
		if (!memcmp(header.magic, s_listMagic, sizeof(s_listMagic)) && header.version == LIST_VERSION
			&& header.entrySize == sizeof(ListEntry) && header.run < 0xFFFFFFFF)
		{
			s_run = header.run + 1;
			const u64 whole = (size - sizeof(header)) / sizeof(ListEntry);
			for (u64 i = 0; i < whole && i < header.count; i++)
			{
				Listed *listed = &s_list[s_listCount];
				memcpy(&listed->entry, (const u8 *)data + sizeof(header) + i * sizeof(ListEntry), sizeof(ListEntry));
				if (listed->entry.check != CheckOf(&listed->entry) || FindListed(&listed->entry.record))
					continue;
				LinkChains(s_listCount++);
			}
		}
	}
	GfxVkPlatform_Free(data);
}

static void NoteDrawn(const GfxVkPipeline *pipeline, void *)
{
	VkPipelineRecord record;
	if (!__atomic_load_n(&pipeline->drawn, __ATOMIC_ACQUIRE) || !VkPipelineRecord_From(pipeline, &record))
		return;
	Listed *listed = FindListed(&record);
	const u32 modes = pipeline->drawn | (listed ? listed->entry.modes : 0);
	if (!listed && s_listCount < MAX_RECORDS)
	{
		listed = &s_list[s_listCount];
		listed->entry.record = record;
		LinkChains(s_listCount++);
	}
	else if (!listed)
	{
		// the one not drawn for longest makes room
		listed = &s_list[0];
		for (u32 i = 1; i < s_listCount; i++)
			if (s_list[i].entry.lastRun < listed->entry.lastRun)
				listed = &s_list[i];
		if (listed->entry.lastRun == s_run)
			return;
		listed->entry.record = record;
		memset(s_chains, 0xFF, sizeof(s_chains));
		for (u32 i = 0; i < s_listCount; i++)
			LinkChains(i);
	}
	listed->entry.lastRun = s_run;
	listed->entry.modes = modes;
	listed->entry.zero = 0;
}

static void SaveList()
{
	if (!s_list)
		return;
	GfxVkPlatform_Lock(&s_listLock);
	GfxVkPipelines_Visit(NoteDrawn, nullptr);
	const u64 size = sizeof(ListFile) + sizeof(ListEntry) * (u64)s_listCount;
	u8 *data = (u8 *)GfxVkPlatform_Alloc(size);
	if (data)
	{
		ListFile header = {};
		memcpy(header.magic, s_listMagic, sizeof(s_listMagic));
		header.version = LIST_VERSION;
		header.entrySize = sizeof(ListEntry);
		header.run = s_run;
		header.count = s_listCount;
		memcpy(data, &header, sizeof(header));
		ListEntry *entries = (ListEntry *)(data + sizeof(header));
		for (u32 i = 0; i < s_listCount; i++)
		{
			ListEntry *entry = &s_list[i].entry;
			entry->check = CheckOf(entry);
			memcpy(&entries[i], entry, sizeof(*entry));
		}
	}
	GfxVkPlatform_Unlock(&s_listLock);
	if (data)
		GfxVkPlatform_WriteFile(s_listName, data, size);
	GfxVkPlatform_Free(data);
}

// With the lock held.
static void QueueListed(const ListEntry *entry)
{
	const VkPipelineRecord *record = &entry->record;
	GfxVkPipelineKey key;
	GfxVkPipelineParts parts;
	if (!(entry->modes & __atomic_load_n(&s_mode, __ATOMIC_ACQUIRE))
		|| (record->samples != 1 && record->samples != s_samples))  // drawn with other settings
		return;
	if (VkPipelineRecord_Resolve(record, &key, &parts))
		GfxVkPipeline_Queue(&key, &parts, URGENCY_DRAWN);
}

void VkPipelines_ShaderMade(const GfxVkShader *shader)
{
	if (!s_started || !s_list || shader->stage > GFXVK_PS)
		return;
	const u32 stage = shader->stage;
	GfxVkPlatform_Lock(&s_listLock);
	for (int i = s_chains[stage][shader->identity[0] % CHAINS]; i >= 0; i = s_list[i].next[stage])
	{
		const u64 *program = s_list[i].entry.record.programs[stage];
		if (program[0] == shader->identity[0] && program[1] == shader->identity[1])
			QueueListed(&s_list[i].entry);
	}
	GfxVkPlatform_Unlock(&s_listLock);
}

// ---- the driver's cache -----------------------------------------------------------------------------------------
// The driver checks that the data is its own, but not that it is whole, and trusts what it reads. So that is checked here.
struct CacheFile
{
	char magic[8];
	u32 version;
	u32 driver;                    // VkPhysicalDeviceProperties::driverVersion, which the driver's own header leaves out
	u64 size;                      // of the data that follows
	u64 check[2];
};

enum { CACHE_VERSION = 1 };
static const char s_cacheMagic[8] = {'I', 'W', '5', 'V', 'K', 'P', 'C', 0};
static char s_cacheName[40];
static u64 s_cacheCheck[2];        // of what the file has

static void CheckCache(const u8 *data, u64 size, u64 check[2])
{
	u64 a = 0x9E3779B97F4A7C15ull ^ size, b = 0xC2B2AE3D27D4EB4Full + size;
	for (u64 i = 0; i < size; i += 8)
	{
		u64 word = 0;
		memcpy(&word, data + i, size - i < 8 ? (size_t)(size - i) : 8);
		a = (a ^ word) * 0xFF51AFD7ED558CCDull;
		a ^= a >> 32;
		b = (b + word) * 0xC4CEB9FE1A85EC53ull;
		b ^= b >> 29;
	}
	check[0] = a;
	check[1] = b;
}

// The data for vkCreatePipelineCache, in a file of its own for each graphics card; null: none that is this GPU's, this
// driver's and whole. *file is to be freed.
static const void *LoadCache(void **file, u64 *size)
{
	const VkPhysicalDeviceProperties *gpu = &gfxVk.properties;
	static const char hex[] = "0123456789abcdef";
	char *at = s_cacheName;
	for (const char *c = "driver_"; *c; c++)
		*at++ = *c;
	const u32 ids[2] = {gpu->vendorID, gpu->deviceID};
	for (u32 id : ids)
	{
		for (int shift = 28; shift >= 0; shift -= 4)
			*at++ = hex[id >> shift & 15];
		*at++ = '_';
	}
	memcpy(at - 1, ".bin", 5);
	memset(s_cacheCheck, 0, sizeof(s_cacheCheck));

	u64 bytes = 0;
	*file = GfxVkPlatform_ReadFile(s_cacheName, sizeof(CacheFile) + (u64)MAX_CACHE, &bytes);
	CacheFile header;
	VkPipelineCacheHeaderVersionOne driver;
	if (!*file || bytes < sizeof(header) + sizeof(driver))
		return nullptr;
	const u8 *data = (const u8 *)*file + sizeof(header);
	memcpy(&header, *file, sizeof(header));
	memcpy(&driver, data, sizeof(driver));
	if (memcmp(header.magic, s_cacheMagic, sizeof(s_cacheMagic)) || header.version != CACHE_VERSION
		|| header.driver != gpu->driverVersion || header.size != bytes - sizeof(header)
		|| driver.headerSize < sizeof(driver) || driver.headerVersion != VK_PIPELINE_CACHE_HEADER_VERSION_ONE
		|| driver.vendorID != gpu->vendorID || driver.deviceID != gpu->deviceID
		|| memcmp(driver.pipelineCacheUUID, gpu->pipelineCacheUUID, VK_UUID_SIZE))
		return nullptr;
	u64 check[2];
	CheckCache(data, header.size, check);
	if (memcmp(check, header.check, sizeof(check)))
		return nullptr;
	memcpy(s_cacheCheck, check, sizeof(check));
	*size = header.size;
	return data;
}

static void SaveCache()
{
	u64 size = 0;
	void *data = GfxVkPipelines_CacheData(&size);
	if (!data)
		return;
	CacheFile header = {};
	memcpy(header.magic, s_cacheMagic, sizeof(s_cacheMagic));
	header.version = CACHE_VERSION;
	header.driver = gfxVk.properties.driverVersion;
	header.size = size;
	CheckCache((const u8 *)data, size, header.check);
	u8 *file = size <= MAX_CACHE && memcmp(header.check, s_cacheCheck, sizeof(s_cacheCheck))
		? (u8 *)GfxVkPlatform_Alloc(sizeof(header) + size) : nullptr;
	if (file)
	{
		memcpy(file, &header, sizeof(header));
		memcpy(file + sizeof(header), data, size);
		if (GfxVkPlatform_WriteFile(s_cacheName, file, sizeof(header) + size))
			memcpy(s_cacheCheck, header.check, sizeof(s_cacheCheck));
	}
	GfxVkPlatform_Free(file);
	GfxVkPlatform_Free(data);
}

// The materials of a zone share a few hundred techniques and a few dozen state words, so nearly every pass of a material was
// asked for already by another: those are passed over. A table of what was, for one zone's materials at a time.
struct Asked
{
	const MaterialPass *pass;
	u32 stateBits0, targets;
	u32 vertexTypes, round;
};
enum { ASKED_TABLE = 16384 };          // a power of two; what finds no place in it is only asked for again
static Asked *s_asked;
static u32 s_round;

// ---- starting, saving, stopping ---------------------------------------------------------------------------------
static u32 s_savedDrawn, s_savedMade;
static double s_savedAt;

static void Save()
{
	const u32 drawn = __atomic_load_n(&gfxVkPipelineStats.drawn, __ATOMIC_ACQUIRE);
	const u32 made = GfxVkPipelines_Count();
	if (drawn != s_savedDrawn)
		SaveList();
	if (made != s_savedMade)
		SaveCache();
	s_savedDrawn = drawn;
	s_savedMade = made;
	s_savedAt = GfxVkPlatform_Milliseconds();
}

// The first thread between two pipelines. A game that ends without a word (or is ended) has lost at most the last seconds.
static void Idle()
{
	if (GfxVkPlatform_Milliseconds() - s_savedAt >= SAVE_MILLISECONDS)
		Save();
}

void VkPipelines_Start(u32 samples, bool hdr)
{
	if (s_started)
		return;
	const double start = GfxVkPlatform_Milliseconds();
	LoadList();
	void *file;
	u64 size = 0;
	const void *cache = LoadCache(&file, &size);
	u32 threads = r_vkPipelineThreads ? (u32)r_vkPipelineThreads->current.integer : 0;
	if (!threads)
	{
		threads = GfxVkPlatform_Processors() / 2;
		threads = threads < 1 ? 1 : threads > 8 ? 8 : threads;
	}
	s_savedDrawn = s_savedMade = 0;
	s_savedAt = start;
	s_samples = samples;
	s_mode = hdr ? GFXVK_DRAWN_HDR : GFXVK_DRAWN_SDR;
	s_started = true;
	GfxVkPipelines_Start(threads, cache, size, Idle);
	GfxVkPlatform_Free(file);
	Line line = {};
	line << "Vulkan pipelines: " << s_listCount << " known from earlier runs, " << (u32)(size >> 10)
		<< " KB of the driver's cache, " << threads << " threads";
	Log(&line);
}

void VkPipelines_Stop()
{
	if (!s_started)
		return;
	s_started = false;
	GfxVkPipelines_StopThreads();
	Save();
	GfxVkPlatform_Free(s_asked);
	s_asked = nullptr;
	GfxVkPlatform_Free(s_list);
	s_list = nullptr;
	s_listCount = 0;
}

// ---- what the materials will be drawn with ------------------------------------------------------------------------
// MaterialTechniqueType (tools/assets/material.py has all 54): what decides the render target.
enum
{
	TECHNIQUE_DEPTH_PREPASS = 0,
	TECHNIQUE_BUILD_FLOAT_Z = 1,
	TECHNIQUE_BUILD_SHADOWMAP_DEPTH = 2,
	TECHNIQUE_BUILD_SHADOWMAP_COLOR = 3,
	TECHNIQUE_UNLIT = 4,
	TECHNIQUE_EMISSIVE = 5,        // to 8, every second one with directional fog
	TECHNIQUE_LIT = 9,             // to 24, likewise
	TECHNIQUE_LIT_INSTANCED = 25,  // to 40, likewise
	TECHNIQUE_LIGHT_SPOT = 41,     // to 44: a dynamic light added
	TECHNIQUE_FAKELIGHT_NORMAL = 45,  // to 53, the developers' views
	TECHNIQUE_THERMAL = 51,        // but for this one
	TECHNIQUE_COUNT = 54,
	// GfxRenderTargetId
	TARGET_FRAME_BUFFER = 1,
	TARGET_SCENE = 2,
	TARGET_FLOAT_Z = 5,
	TARGET_PINGPONG_0 = 6,         // and every other post effect target: the back buffer's format, one sample
	TARGET_SHADOWMAP_LARGE = 10,
	TARGET_SSAO = 12,              // to 14
	TARGET_COUNT = 15,
	// VertexDeclType
	VERTDECL_GENERIC = 0,
	VERTDECL_PACKED = 1,           // models
	VERTDECL_PACKED_INSTANCED = 15,
	TECHNIQUE_LAYERED_WORLD = 0x20,  // MaterialTechnique::flags
	// code images (MaterialShaderArgument::u of a MTL_ARG_CODE_PIXEL_SAMPLER): the shadow maps, the only depth textures
	CODE_IMAGE_SHADOWMAP_SUN = 6,
	CODE_IMAGE_SHADOWMAP_SPOT = 7,
	// and those that are render targets with a second image in HDR: feedback, after the sun, the scene resolved, both post
	// effects', the picture in picture's scene
	CODE_IMAGES_OF_THE_SCENE = 0x1F << 8 | 1 << 27,
};

extern "C" void Vk_R_ChangeState_0(GfxCmdBufState *state, unsigned int stateBits0);

static bool StartsWith(const char *text, const char *start)
{
	return text && !strncmp(text, start, strlen(start));
}

static u32 TargetsOf(const MaterialTechnique *technique, u32 type)
{
	switch (type)
	{
	case TECHNIQUE_BUILD_FLOAT_Z:
		return 1 << TARGET_FLOAT_Z;
	case TECHNIQUE_BUILD_SHADOWMAP_DEPTH:
		return 1 << TARGET_SHADOWMAP_LARGE;
	case TECHNIQUE_UNLIT:  // the 2D drawing and the full screen effects, which have one technique each
		if (StartsWith(technique->name, "build_floatz"))
			return 1 << TARGET_FLOAT_Z;
		if (StartsWith(technique->name, "ssao_"))
			return 7 << TARGET_SSAO | 1 << TARGET_SCENE | 1 << TARGET_PINGPONG_0;
		return 1 << TARGET_FRAME_BUFFER | 1 << TARGET_PINGPONG_0;
	default:
		return 1 << TARGET_SCENE;
	}
}

// The vertex types that can come with a technique, by what the material is for, which its folder tells: wc the world, mc
// models, none effects and 2D.
static u32 VertexTypesOf(const Material *material, const MaterialTechniqueSet *set, const MaterialTechnique *technique, u32 type)
{
	const u32 world = 1u << (technique->flags & TECHNIQUE_LAYERED_WORLD ? VERTDECL_WORLD + (set->worldVertFormat & 7) : VERTDECL_WORLD);
	if (StartsWith(material->name, "wc/"))
		return world;
	if (type >= TECHNIQUE_LIT_INSTANCED && type < TECHNIQUE_LIGHT_SPOT)
		return 1u << VERTDECL_PACKED_INSTANCED;
	const bool depthOnly = type < TECHNIQUE_UNLIT;
	if (StartsWith(material->name, "mc/"))
		return depthOnly ? 1u << VERTDECL_PACKED | 1u << VERTDECL_PACKED_INSTANCED : 1u << VERTDECL_PACKED;
	if (depthOnly)
		return 1u << VERTDECL_PACKED | world | 1u << VERTDECL_PACKED_INSTANCED;
	if (type == TECHNIQUE_UNLIT)
		return 1u << VERTDECL_GENERIC;
	if (type < TECHNIQUE_LIT)
		return 1u << VERTDECL_GENERIC | 1u << VERTDECL_PACKED | 1u << VERTDECL_POS_TEX;
	return 1u << VERTDECL_PACKED | world;
}

static u32 UrgencyOf(u32 type)
{
	const bool lit = type >= TECHNIQUE_LIT && type < TECHNIQUE_LIGHT_SPOT;
	const bool fog = type >= TECHNIQUE_EMISSIVE && type < TECHNIQUE_LIGHT_SPOT && (type - TECHNIQUE_EMISSIVE) & 1;
	// of each 16 lit techniques, 10 and 11 are the spot light's with a pattern, 12 to 15 the omnidirectional light's
	return type >= TECHNIQUE_LIGHT_SPOT || fog || (lit && ((type - TECHNIQUE_LIT) & 15) >= 10) ? URGENCY_RARE : URGENCY_MATERIAL;
}

static bool WasAsked(const MaterialPass *pass, u32 stateBits0, u32 targets, u32 vertexTypes)
{
	if (!s_asked)
		return false;
	const Asked asked = {pass, stateBits0, targets, vertexTypes, s_round};
	u32 slot = ((u32)((size_t)pass >> 3) * 2654435761u ^ stateBits0 * 2246822519u ^ vertexTypes * 3266489917u) >> 7;
	for (u32 i = 0; i < 16; i++, slot++)
	{
		Asked *at = &s_asked[slot & (ASKED_TABLE - 1)];
		if (at->round != s_round)
		{
			*at = asked;
			return false;
		}
		if (at->pass == pass && at->stateBits0 == stateBits0 && at->targets == targets && at->vertexTypes == vertexTypes)
			return true;
	}
	return false;
}

// The same steps a draw takes from the engine's state to a key (vk_draw.cpp, vk_frame.cpp), from the material's.
static u32 QueuePass(const MaterialPass *pass, const GfxStateBits *stateBits, const GfxRenderTarget *target,
	const GfxVkVertexLayout *layout, u32 urgency, bool severalModels)
{
	const VkEngineShader *vertexShader = VkShaderOf(pass->vertexShader->vs);
	if (severalModels && !vertexShader->instanced)
		return 0;
	const VkTexture *color = VkTextureOf(target->color), *depth = VkTextureOf(target->depthStencil);
	const bool drawsColor = color && color->image.image;
	if (!drawsColor && !depth)
		return 0;
	const MaterialPixelShader *pixelShader = pass->pixelShader;
	GfxCmdBufState state;
	memset(&state, 0, sizeof(state));
	Vk_R_ChangeState_0(&state, stateBits->loadBits[0]);
	GfxVkD3d9RenderState asked = {};
	const bool throughTarget = VkDraw_RenderState(state.activeStateBits, stateBits->loadBits[0] & 0x700, pixelShader, color,
		depth, &asked);
	GfxVkBlendState blend;
	GfxVkDepthStencilState depthStencil;
	GfxVkRasterizerState rasterizer;
	GfxVkPixelVariant variant;
	GfxVkD3d9_Describe(&asked, &blend, &depthStencil, &rasterizer, &variant);
	bool readsScene = false;
	for (u32 i = 0; i < (u32)pass->perPrimArgCount + pass->perObjArgCount + pass->stableArgCount; i++)
	{
		const MaterialShaderArgument *arg = &pass->args[i];
		if (arg->type == MTL_ARG_CODE_PIXEL_SAMPLER && arg->dest < 16
			&& (arg->u.nameHash == CODE_IMAGE_SHADOWMAP_SUN || arg->u.nameHash == CODE_IMAGE_SHADOWMAP_SPOT))
			variant.depthTextures |= 1u << arg->dest;
		readsScene |= arg->type == MTL_ARG_CODE_PIXEL_SAMPLER && arg->u.nameHash < 32 && CODE_IMAGES_OF_THE_SCENE >> arg->u.nameHash & 1;
	}
	GfxVkPipelineParts parts = {};
	parts.shaders[GFXVK_VS] = severalModels ? vertexShader->instanced : vertexShader->shader;
	parts.shaders[GFXVK_PS] = pixelShader ? VkShaderOf(pixelShader->ps)->shader : nullptr;
	parts.layout = layout;
	parts.blend = GfxVkD3d9_Blend(&blend);
	if (!parts.blend)
		return 0;
	GfxVkPipelineKey key;
	memset(&key, 0, sizeof(key));
	key.polygonMode = rasterizer.polygonMode;
	key.depthClip = rasterizer.depthClip;
	key.topologyClass = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	GfxVkImage *image = drawsColor ? (GfxVkImage *)&color->image : nullptr;
	// what GfxDevice::StartWide makes of it
	const bool wide = drawsColor && s_mode == GFXVK_DRAWN_HDR && VkHdr_GetsSecond(color);
	const bool twice = wide && readsScene && GfxVkWide_DrawsTwice(&depthStencil);
	const u32 draws[2] = {!wide ? (u32)GFXVK_WIDE_NONE : twice ? (u32)GFXVK_WIDE_FIRST : (u32)GFXVK_WIDE_BOTH, GFXVK_WIDE_SECOND};
	u32 queued = 0;
	for (u32 i = 0; i < (twice ? 2u : 1u); i++)
	{
		GfxVkPipelineKey one = key;
		GfxVkPipeline_SetTargets(&one, drawsColor, &image, depth ? &depth->image : nullptr, throughTarget, draws[i]);
		GfxVkPipeline_FinishKey(&one, &parts, &variant);
		queued += GfxVkPipeline_Queue(&one, &parts, urgency);
	}
	return queued;
}

// severalModels: only as copies of a map model drawn at once are (VkDraw_ModelsBegin), with the variants of the shaders.
u32 VkPipelines_QueueMaterial(const Material *material, bool severalModels)
{
	const MaterialTechniqueSet *set = material->techniqueSet;
	if (!set || !material->stateBitsTable)
		return 0;
	if (set->remappedTechniqueSet)  // what the detail settings make of it: the one draws use
		set = set->remappedTechniqueSet;
	// A software driver draws with the processor the pipelines are made with, and keeps about a megabyte for each: there
	// the rare ones are left for the draws that turn out to need them.
	const bool software = gfxVk.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
	u32 ways = 0;
	for (u32 type = 0; type < TECHNIQUE_COUNT; type++)
	{
		const u32 urgency = UrgencyOf(type);
		if (software && urgency == URGENCY_RARE)
			continue;
		const MaterialTechnique *technique = set->techniques[type];
		if (!technique || material->stateBitsEntry[type] == 0xFF || type == TECHNIQUE_BUILD_SHADOWMAP_COLOR
			|| (type >= TECHNIQUE_FAKELIGHT_NORMAL && type != TECHNIQUE_THERMAL))
			continue;
		const u32 targets = TargetsOf(technique, type);
		u32 vertexTypes = VertexTypesOf(material, set, technique, type);
		if (severalModels && !(vertexTypes &= 1u << VERTDECL_PACKED))
			continue;
		for (u32 passIndex = 0; passIndex < technique->passCount; passIndex++)
		{
			const MaterialPass *pass = &technique->passArray[passIndex];
			// a shader this renderer didn't make, as VkDraw's own check
			if (!pass->vertexDecl || !pass->vertexShader || !pass->vertexShader->vs || (pass->pixelShader && !pass->pixelShader->ps))
				continue;
			const GfxStateBits *stateBits = &material->stateBitsTable[material->stateBitsEntry[type] + passIndex];
			if (WasAsked(pass, stateBits->loadBits[0], targets, vertexTypes | (u32)severalModels << 31))
				continue;
			for (u32 vertexType = 0; vertexType < 16; vertexType++)
			{
				const GfxVkVertexLayout *layout = vertexTypes >> vertexType & 1
					? VkLayoutOf(pass->vertexDecl->routing.decl[vertexType]) : nullptr;
				for (u32 target = 0; layout && target < TARGET_COUNT; target++)
					if (targets >> target & 1)
						ways += QueuePass(pass, stateBits, &gfxRenderTargets[target], layout, urgency, severalModels);
			}
		}
	}
	return ways;
}

static void QueueMaterials(void *header, void *data)
{
	*(u32 *)data += VkPipelines_QueueMaterial((const Material *)header);
}

// The materials of the models a map has more than one of.
static void QueueMapModels(void *header, void *data)
{
	const GfxWorld *world = (const GfxWorld *)header;
	const dvar_t *setting = r_vkModelInstancing;
	if (!world->smodelDrawInsts || !setting || !setting->current.enabled)
		return;
	enum { SEEN = 1024 };  // models told apart, a power of two; a map has a few hundred
	static struct
	{
		const XModel *model;
		bool asked;
	} seen[SEEN];              // under s_materialsLock
	memset(seen, 0, sizeof(seen));
	for (u32 i = 0; i < world->smodelCount; i++)
	{
		const XModel *model = world->smodelDrawInsts[i].model;
		if (!model)
			continue;
		u32 slot = ((u32)((size_t)model >> 3) * 2654435761u) >> 22, tries = 0;
		for (; seen[slot].model && seen[slot].model != model && tries < SEEN; tries++)
			slot = (slot + 1) & (SEEN - 1);
		if (tries == SEEN)
			return;
		if (seen[slot].model && !seen[slot].asked)
		{
			seen[slot].asked = true;
			for (u32 surf = 0; surf < model->numsurfs; surf++)
				if (model->materialHandles[surf])
					*(u32 *)data += VkPipelines_QueueMaterial(model->materialHandles[surf], true);
		}
		seen[slot].model = model;
	}
}

static u32 s_waits;
static bool s_holding;
static double s_heldSince;

static void QueueAllMaterials()
{
	const double start = GfxVkPlatform_Milliseconds();
	const u32 before = GfxVkPipelines_Count();
	u32 ways = 0;
	if (!s_asked)
		s_asked = (Asked *)GfxVkPlatform_Alloc(sizeof(Asked) * ASKED_TABLE);
	s_round++;                         // an earlier zone's techniques may have lain where this one's do
	DB_EnumXAssets_FastFile(5, QueueMaterials, &ways, false);  // ASSET_TYPE_MATERIAL
	DB_EnumXAssets_FastFile(21, QueueMapModels, &ways, false);  // ASSET_TYPE_GFXWORLD
	const u32 added = GfxVkPipelines_Count() - before;
	if (!added)
		return;
	Line line = {};
	line << "Vulkan pipelines: " << added << " new ones for the materials loaded (" << ways << " ways to draw them), "
		<< GfxVkPipelines_Pending(GFXVK_URGENCIES) << " to make (found in " << GfxVkPlatform_Milliseconds() - start << " ms)";
	Log(&line);
}

void VkPipelines_ZoneLoaded()
{
	if (!s_started)
		return;
	GfxVkPipelines_SetPace(GFXVK_PACE_LOADING);
	GfxVkPlatform_Lock(&s_materialsLock);
	QueueAllMaterials();
	GfxVkPlatform_Unlock(&s_materialsLock);
}

void VkPipelines_SetHdr(bool hdr)
{
	const u32 mode = hdr ? GFXVK_DRAWN_HDR : GFXVK_DRAWN_SDR;
	if (!s_started || s_mode == mode)
		return;
	GfxVkPlatform_Lock(&s_materialsLock);
	__atomic_store_n(&s_mode, mode, __ATOMIC_RELEASE);
	GfxVkPlatform_Lock(&s_listLock);
	for (u32 i = 0; i < s_listCount; i++)
		QueueListed(&s_list[i].entry);
	GfxVkPlatform_Unlock(&s_listLock);
	QueueAllMaterials();
	GfxVkPlatform_Unlock(&s_materialsLock);
}

// ---- the end of the loading screen ----------------------------------------------------------------------------------
bool VkPipelines_HoldLoading()
{
	if (!s_started)
		return false;
	const double now = GfxVkPlatform_Milliseconds();
	if (!s_holding)
		s_heldSince = now;
	const u32 left = GfxVkPipelines_Pending(GFXVK_URGENCIES), wanted = GfxVkPipelines_Pending(URGENCY_RARE);
	s_holding = wanted && now - s_heldSince < (double)r_vkPipelineWait->current.integer;
	if (s_holding)
	{
		GfxVkPipelines_SetPace(GFXVK_PACE_AWAITED);
		return true;
	}
	GfxVkPipelines_SetPace(GFXVK_PACE_PLAYING);
	const GfxVkPipelineStats *stats = &gfxVkPipelineStats;
	double shaderMs;
	const u32 shaders = VkShader_Count(&shaderMs);
	Line line = {};
	line << "Vulkan pipelines: " << shaders << " shaders converted in " << shaderMs << " ms, " << stats->ahead << " made ahead in " << stats->aheadMs << " ms of the threads' time, "
		<< wanted << " and " << left - wanted << " rare ones left; the loading screen waited " << now - s_heldSince << " ms. By draws so far: " << stats->byDraws
		<< " made, " << stats->taken << " taken from the queue, " << stats->waited << " waited for";
	Log(&line);
	s_waits = 0;
	return false;
}

void VkPipelines_DrawWaited(const GfxCmdBufState *state, double milliseconds)
{
	if (s_waits++ >= LOGGED_WAITS)
		return;
	const GfxVkPipelineStats *stats = &gfxVkPipelineStats;
	Line line = {};
	line << "Vulkan pipelines: a draw waited " << milliseconds << " ms (" << stats->byDraws << " made by draws, "
		<< stats->taken + stats->waited << " not ready in time): " << (state->material ? state->material->name : "?") << ", "
		<< (state->technique ? state->technique->name : "?") << ", type " << (u32)state->techType << ", vertices "
		<< (u32)state->prim.vertDeclType << ", target " << (u32)state->renderTargetId;
	Log(&line);
}
