// sources: hdr_display.cpp
// What is made of DXGI's answers about the monitor (hdr_display.cpp), on a DXGI of the test's own: two graphics cards, three
// monitors, HDR switched on and off in between.
#include <string.h>

#include "check.h"
#include "vk_hdr.h"

struct Monitor
{
	HMONITOR handle;
	bool describes;   // it has an IDXGIOutput6
	u32 colorSpace;
	float black, peak, fullFrame;
};
static Monitor s_monitors[2][2] = {{{(HMONITOR)1, true, 0, 0.5f, 270, 270}, {(HMONITOR)2, true, 12, 0.01f, 1015, 430}},
	{{(HMONITOR)3, false, 12, 0, 600, 600}}};
static const u32 s_counts[2] = {2, 1};
static HMONITOR s_under = (HMONITOR)1;  // the window
static bool s_current;
static DWORD s_now = 5000;
static int s_alive, s_factories;

struct Fake
{
	void *const *table;
	u32 a, o;
	int references;
};
static Fake *New(void *const *table, u32 a = 0, u32 o = 0)
{
	s_alive++;
	return new Fake{table, a, o, 1};
}
static ULONG Release(Fake *f)
{
	if (--f->references)
		return 1;
	s_alive--;
	delete f;
	return 0;
}
static void *s_factoryTable[14], *s_adapterTable[8], *s_outputTable[28];

static long EnumAdapters(Fake *, u32 a, Fake **out)
{
	if (a >= 2)
		return -1;  // DXGI_ERROR_NOT_FOUND
	*out = New(s_adapterTable, a);
	return 0;
}
static long IsCurrent(Fake *) { return s_current; }
static long EnumOutputs(Fake *f, u32 o, Fake **out)
{
	if (o >= s_counts[f->a])
		return -1;
	*out = New(s_outputTable, f->a, o);
	return 0;
}
static long Query(Fake *f, const u32 *id, Fake **out)
{
	CHECK(id[0] == 0x068346E8 && id[1] == 0x4B84AAEC && id[2] == 0x7F13D7AD && id[3] == 0xA1773F51, "another interface");
	if (!s_monitors[f->a][f->o].describes)
		return -1;
	f->references++;
	*out = f;
	return 0;
}
static long Describe(Fake *f, u8 *out)
{
	const Monitor *m = &s_monitors[f->a][f->o];
	memcpy(out + 88, &m->handle, 8);
	memcpy(out + 100, &m->colorSpace, 4);
	memcpy(out + 136, &m->black, 4);
	memcpy(out + 140, &m->peak, 4);
	memcpy(out + 144, &m->fullFrame, 4);
	return 0;
}
static long CreateFactory(const u32 *id, Fake **out)
{
	CHECK(id[0] == 0x770AAE78 && id[1] == 0x4DBAF26F && id[2] == 0x3C2529A8 && id[3] == 0x87B3D183, "another factory");
	s_factories++;
	s_current = true;
	*out = New(s_factoryTable);
	return 0;
}
extern "C" HMODULE LoadLibraryA(const char *name) { return strcmp(name, "dxgi.dll") ? nullptr : (HMODULE)1; }
extern "C" FARPROC GetProcAddress(HMODULE, const char *name)
{
	return strcmp(name, "CreateDXGIFactory1") ? nullptr : (FARPROC)CreateFactory;
}
extern "C" DWORD GetTickCount() { return s_now; }
extern "C" HMONITOR MonitorFromWindow(HWND, DWORD) { return s_under; }

static VkHdrMonitor Look()
{
	s_now += 600;
	VkHdrMonitor_Update((void *)7);
	return VkHdrMonitor_Get();
}

int main()
{
	s_factoryTable[2] = s_adapterTable[2] = s_outputTable[2] = (void *)Release;
	s_factoryTable[12] = (void *)EnumAdapters;
	s_factoryTable[13] = (void *)IsCurrent;
	s_adapterTable[7] = (void *)EnumOutputs;
	s_outputTable[0] = (void *)Query;
	s_outputTable[27] = (void *)Describe;
	CHECK(!VkHdrMonitor_Get().hdr, "HDR before anyone looked");
	VkHdrMonitor m = Look();
	CHECK(!m.hdr && m.peak == 270, "an SDR monitor");
	s_under = (HMONITOR)2;
	VkHdrMonitor_Update((void *)7);
	CHECK(!VkHdrMonitor_Get().hdr, "looked again at once");
	m = Look();
	CHECK(m.hdr && m.peak == 1015 && m.black == 0.01f && m.fullFrame == 430, "an HDR monitor: %d, %f", m.hdr, m.peak);
	CHECK(s_factories == 1 && s_alive == 1, "%d factories, %d objects left", s_factories, s_alive);
	s_monitors[0][1].colorSpace = 0;
	CHECK(Look().hdr, "nothing said that it changed");
	s_current = false;
	CHECK(!Look().hdr && s_factories == 2 && s_alive == 1, "switched off: %d factories, %d objects left", s_factories, s_alive);
	s_under = (HMONITOR)3;
	m = Look();
	CHECK(!m.hdr && !m.peak, "a monitor that can't be described");
	printf("the monitor's HDR: %d failure(s)\n", s_failures);
	return s_failures != 0;
}
