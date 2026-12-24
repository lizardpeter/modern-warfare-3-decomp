// What Windows says about the monitor's HDR (vk_hdr.h). Vulkan offers HDR formats on monitors that are shown SDR too, and says
// nothing about how bright a monitor is; DXGI's IDXGIOutput6 answers both. Nothing is drawn with it, and its functions are found
// at run time: without them there is no HDR.

#include <string.h>

#include "vk_hdr.h"
#include "vk_platform.h"

// dxgi.h, dxgi1_6.h: the methods used, by their place in each interface's table.
struct Guid { u32 a; u16 b, c; u8 d[8]; };
static const Guid IID_FACTORY1 = {0x770AAE78, 0xF26F, 0x4DBA, {0xA8, 0x29, 0x25, 0x3C, 0x83, 0xD1, 0xB3, 0x87}};
static const Guid IID_OUTPUT6 = {0x068346E8, 0xAAEC, 0x4B84, {0xAD, 0xD7, 0x13, 0x7F, 0x51, 0x3F, 0x77, 0xA1}};
enum
{
	QUERY_INTERFACE = 0, RELEASE = 2,
	FACTORY_ENUM_ADAPTERS1 = 12, FACTORY_IS_CURRENT = 13,
	ADAPTER_ENUM_OUTPUTS = 7,
	OUTPUT6_GET_DESC1 = 27,
	COLOR_SPACE_HDR10 = 12,  // DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020
};
struct OutputDesc1  // DXGI_OUTPUT_DESC1
{
	unsigned short name[32];
	RECT area;
	BOOL attached;
	u32 rotation;
	HMONITOR monitor;
	u32 bits, colorSpace;
	float red[2], green[2], blue[2], white[2];
	float minNits, maxNits, maxFullFrameNits;
};
static_assert(sizeof(OutputDesc1) == 152 && __builtin_offsetof(OutputDesc1, minNits) == 136, "DXGI_OUTPUT_DESC1");
struct Object
{
	void *const *table;
};
#define METHOD(object, index, ...) ((long(WINAPI *)(Object *, ##__VA_ARGS__))(object)->table[index])

WINUSERAPI HMONITOR WINAPI MonitorFromWindow(HWND hwnd, DWORD flags);

static Object *s_factory;
static HMONITOR s_monitor;
static DWORD s_looked;
static bool s_ever;
static VkHdrMonitor s_found[2];
static u32 s_current;

static void Release(Object *object)
{
	((ULONG(WINAPI *)(Object *))object->table[RELEASE])(object);
}

static Object *MakeFactory()
{
	typedef long(WINAPI *CreateFactory)(const Guid *, Object **);
	static CreateFactory create;
	static bool looked;
	if (!looked)
	{
		looked = true;
		if (HMODULE dxgi = LoadLibraryA("dxgi.dll"))
			create = (CreateFactory)GetProcAddress(dxgi, "CreateDXGIFactory1");
	}
	Object *factory = nullptr;
	return create && create(&IID_FACTORY1, &factory) >= 0 ? factory : nullptr;
}

static VkHdrMonitor Look(Object *factory, HMONITOR monitor)
{
	VkHdrMonitor found = {};
	Object *adapter, *output, *output6;
	for (u32 a = 0; METHOD(factory, FACTORY_ENUM_ADAPTERS1, u32, Object **)(factory, a, &adapter) >= 0; a++)
	{
		for (u32 o = 0; METHOD(adapter, ADAPTER_ENUM_OUTPUTS, u32, Object **)(adapter, o, &output) >= 0; o++)
		{
			if (METHOD(output, QUERY_INTERFACE, const Guid *, Object **)(output, &IID_OUTPUT6, &output6) >= 0)
			{
				OutputDesc1 desc;
				memset(&desc, 0, sizeof(desc));
				if (METHOD(output6, OUTPUT6_GET_DESC1, OutputDesc1 *)(output6, &desc) >= 0 && desc.monitor == monitor)
					found = {desc.colorSpace == COLOR_SPACE_HDR10, desc.maxNits, desc.minNits, desc.maxFullFrameNits};
				Release(output6);
			}
			Release(output);
		}
		Release(adapter);
	}
	return found;
}

void VkHdrMonitor_Update(void *window)
{
	const DWORD now = GetTickCount();
	if (s_ever && now - s_looked < 500)
		return;
	s_looked = now;
	const HMONITOR monitor = MonitorFromWindow((HWND)window, 2);
	// a factory stays as it was made: when it isn't current any more a display was changed, HDR switched on or off included
	const bool current = s_factory && METHOD(s_factory, FACTORY_IS_CURRENT)(s_factory);
	if (s_ever && current && monitor == s_monitor)
		return;
	s_ever = true;
	if (!current)
	{
		if (s_factory)
			Release(s_factory);
		s_factory = MakeFactory();
	}
	s_monitor = monitor;
	const u32 next = s_current ^ 1;
	s_found[next] = s_factory ? Look(s_factory, monitor) : VkHdrMonitor{};
	__atomic_store_n(&s_current, next, __ATOMIC_RELEASE);
}

VkHdrMonitor VkHdrMonitor_Get()
{
	return s_found[__atomic_load_n(&s_current, __ATOMIC_ACQUIRE)];
}
