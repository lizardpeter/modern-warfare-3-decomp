// enhanced/cgame_mp/cg_draw_fps.cpp: cg_drawFPS draws again (P0027; B0018).
//
// The Store build still registers cg_drawFPS (Off, Simple, SimpleRanges, Verbose, Verbose+Viewpos) and
// cg_drawFPSLabels, but its CG_DrawFPS was left out: nothing reads either. Here, from SCR_UpdateFrame's call hook
// (enhanced/client_mp/cl_scrn_hook.cpp), once per frame:
// - every frame's time is measured on the performance counter, between one frame's draw and the next;
// - the top right corner shows the frames per second over the last half second, updated four times a second:
//   Simple: "333 FPS"; SimpleRanges: and the lowest and highest frame rate of the last second ("290-340"); Verbose
//   (and Verbose+Viewpos): and the average and the longest frame of the last second in milliseconds, which is where a
//   hitch shows. cg_drawFPSLabels off drops the "FPS" and "ms" labels.
// With Vulkan, Verbose has a second line (P0048): the low latency mode in use and the time from reading the mouse to the end of
// the GPU's work (R_LatencyText).
// It's drawn in menus too, not only in a match, and with the console font.
#include <windows.h>

#include "client_mp/client_mp.h"
#include "enhanced/frame_latency.h"
#include "qcommon/dvar.h"

struct Font_s;
struct Material;

void R_AddCmdDrawText(const char *text, int maxChars, Font_s *font, float x, float y, float xScale, float yScale,
                      float rotation, const float *color, int style);
const unsigned char *R_GetCharacterGlyph(Font_s *font, unsigned int letter);

extern const dvar_t *cg_drawFPS;        // enum: 0 Off, 1 Simple, 2 SimpleRanges, 3 Verbose, 4 Verbose+Viewpos
extern const dvar_t *cg_drawFPSLabels;  // bool

#define FPS_FRAMES 2048  // frame times kept: a second at up to 2000 frames per second

struct FpsState
{
	long long frequency;
	long long last;         // the counter at the previous frame's draw, 0 before the first
	long long shownAt;      // when the text was last updated
	int count;              // frame times stored (up to FPS_FRAMES)
	int next;               // where the next one goes
	float frameSeconds[FPS_FRAMES];
	char text[96];
};
static FpsState s_fps;
// the layout tests/enhanced/test_draw_fps.py sets
static_assert(__builtin_offsetof(FpsState, count) == 24, "FpsState::count");
static_assert(__builtin_offsetof(FpsState, frameSeconds) == 32, "FpsState::frameSeconds");
static_assert(__builtin_offsetof(FpsState, text) == 32 + 4 * FPS_FRAMES, "FpsState::text");

static const float s_colorFps[4] = {1.0f, 1.0f, 1.0f, 0.9f};

static void Fps_Add(char *out, int *n, int size, const char *s)
{
	while (*s && *n < size - 1)
		out[(*n)++] = *s++;
	out[*n] = 0;
}

// a non-negative number with `decimals` digits after the point
static void Fps_AddNumber(char *out, int *n, int size, double v, int decimals)
{
	if (!(v >= 0.0) || v > 1e9)
		v = 0.0;
	long long scale = 1;
	for (int i = 0; i < decimals; ++i)
		scale *= 10;
	long long fixed = (long long)(v * (double)scale + 0.5);
	long long whole = fixed / scale;
	char digits[24];
	int d = 0;
	do
		digits[d++] = (char)('0' + whole % 10);
	while ((whole /= 10) && d < 20);
	char text[32];
	int t = 0;
	while (d)
		text[t++] = digits[--d];
	if (decimals)
	{
		text[t++] = '.';
		long long frac = fixed % scale;
		for (long long div = scale / 10; div; div /= 10)
			text[t++] = (char)('0' + frac / div % 10);
	}
	text[t] = 0;
	Fps_Add(out, n, size, text);
}

// The frames that ended in the last `seconds`: their count, total, shortest and longest.
static void Fps_Window(double seconds, int *frames, double *total, double *shortest, double *longest)
{
	*frames = 0;
	*total = 0.0;
	*shortest = 1e9;
	*longest = 0.0;
	for (int i = 0; i < s_fps.count && *total < seconds; ++i)
	{
		double t = s_fps.frameSeconds[(s_fps.next - 1 - i + FPS_FRAMES) % FPS_FRAMES];
		++*frames;
		*total += t;
		if (t < *shortest)
			*shortest = t;
		if (t > *longest)
			*longest = t;
	}
}

static void Fps_UpdateText(int mode, bool labels)
{
	int frames;
	double total, shortest, longest;
	char *out = s_fps.text;
	const int size = (int)sizeof(s_fps.text);
	int n = 0;
	out[0] = 0;
	Fps_Window(0.5, &frames, &total, &shortest, &longest);
	if (!frames || total <= 0.0)
		return;
	Fps_AddNumber(out, &n, size, frames / total, 0);
	if (labels)
		Fps_Add(out, &n, size, " FPS");
	if (mode < 2)
		return;
	Fps_Window(1.0, &frames, &total, &shortest, &longest);
	Fps_Add(out, &n, size, "  ");
	Fps_AddNumber(out, &n, size, 1.0 / longest, 0);
	Fps_Add(out, &n, size, "-");
	Fps_AddNumber(out, &n, size, 1.0 / shortest, 0);
	if (mode < 3)
		return;
	Fps_Add(out, &n, size, "  ");
	Fps_AddNumber(out, &n, size, total / frames * 1000.0, 2);
	Fps_Add(out, &n, size, labels ? " ms avg  " : " / ");
	Fps_AddNumber(out, &n, size, longest * 1000.0, 2);
	if (labels)
		Fps_Add(out, &n, size, " ms max");
}

// A line that ends `margin` from the right edge.
static void Fps_DrawLine(Font_s *font, const char *text, float margin, float y, float scale)
{
	int width = 0;
	for (const char *c = text; *c; ++c)
	{
		const unsigned char *glyph = R_GetCharacterGlyph(font, (unsigned char)*c);
		if (glyph)
			width += glyph[4];  // Glyph::dx
	}
	R_AddCmdDrawText(text, 0x7FFFFFFF, font, (float)cls.displayWidth - margin - (float)width * scale, y, scale, scale, 0.0f,
	                 s_colorFps, 3);
}

void CG_DrawFPS()
{
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	if (!s_fps.frequency)
	{
		LARGE_INTEGER frequency;
		QueryPerformanceFrequency(&frequency);
		s_fps.frequency = frequency.QuadPart;
	}
	if (s_fps.last && s_fps.frequency > 0)
	{
		s_fps.frameSeconds[s_fps.next] = (float)((double)(now.QuadPart - s_fps.last) / (double)s_fps.frequency);
		s_fps.next = (s_fps.next + 1) % FPS_FRAMES;
		if (s_fps.count < FPS_FRAMES)
			++s_fps.count;
	}
	s_fps.last = now.QuadPart;

	const int mode = cg_drawFPS ? cg_drawFPS->current.integer : 0;
	if (mode <= 0)
		return;
	if (!s_fps.text[0] || now.QuadPart - s_fps.shownAt >= s_fps.frequency / 4)
	{
		Fps_UpdateText(mode, !cg_drawFPSLabels || cg_drawFPSLabels->current.enabled);
		s_fps.shownAt = now.QuadPart;
	}
	Font_s *font = cls.consoleFont;
	if (!font || !s_fps.text[0] || cls.displayWidth <= 0 || cls.displayHeight <= 0)
		return;
	const int pixelHeight = *(const int *)((const char *)font + 8);  // Font_s::pixelHeight
	if (pixelHeight <= 0)
		return;
	float lineHeight = (float)(int)((float)cls.displayHeight / 48.0f);
	if (lineHeight < 14.0f)
		lineHeight = 14.0f;
	const float scale = lineHeight / (float)pixelHeight;
	const float margin = (float)(int)(lineHeight * 0.6f);
	Fps_DrawLine(font, s_fps.text, margin, margin + lineHeight, scale);
	char latency[128];
	if (mode >= 3 && R_LatencyText(latency, sizeof(latency)))
		Fps_DrawLine(font, latency, margin, margin + 2.0f * lineHeight, scale);
}
