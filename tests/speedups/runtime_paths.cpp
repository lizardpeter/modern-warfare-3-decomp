// Exercise the actual capture queue and model-lighting writer, with local
// substitutes for the encoder, networking and texture lock boundary.
#include <cassert>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <vector>
#include "engine.h"
#include "enhanced/cpu.h"
#include "enhanced/voice.h"
#include "gfx_d3d/r_model_lighting.h"
#include "groupvoice/dsound.h"
#include "groupvoice/groupvoice.h"
#include "qcommon/dvar.h"

static dvar_t mute;
const dvar_t *winvoice_mic_mute = &mute, *sv_voiceQuality;
float voice_current_scaler, voice_current_voicelevel;
static std::vector<short> encoded;
static int starts, packets, flushes;
static bool held = true;
bool Voice_SendVoiceData() { return true; }
bool IN_IsTalkKeyHeld() { return held; }
void VoiceCodec_StartTalking() { ++starts; }
void VoiceCodec_SetQuality(int) { abort(); }
int VoiceCodec_Encode(const short *samples, unsigned char *packet)
{
	encoded.insert(encoded.end(), samples, samples + VOICE_FRAME_SAMPLES);
	packet[0] = 42;
	return 1;
}
int Client_SendVoiceData(int n, const unsigned char *data)
{
	assert(n == 1 && data[0] == 42);
	++packets;
	return n;
}
void CL_SendQueuedVoice() { ++flushes; }

static void Voice()
{
	std::vector<short> expected;
	voice_current_scaler = 1.375f;
	unsigned int seed = 37;
	auto queue = [&](int count, int frames) {
		std::vector<short> pcm(count);
		float level = 0;
		for (short &v : pcm)
		{
			seed = 1664525 * seed + 1013904223;
			v = (short)(seed >> 16);
			float value = v * voice_current_scaler;
			short clipped = (short)(value < -32768 ? -32768 : value > 32767 ? 32767 : value);
			level += (float)__builtin_abs((int)clipped);
			if (held && !mute.current.enabled)
				expected.push_back(clipped);
		}
		audioSample_t sample = {};
		sample.samples = count;
		sample.bytesPerSample = 2;
		sample.data = pcm.data();
		assert(Record_QueueAudioDataForEncoding(&sample) == frames);
		assert(voice_current_voicelevel == level / count);
	};
	queue(17, 0);
	queue(943, 1);
	queue(1925, 2);
	assert(starts == 1 && packets == 3 && flushes == 3);
	mute.current.enabled = true;
	queue(960, 0);
	mute.current.enabled = false;
	expected.resize(encoded.size());  // the five pending samples were discarded
	queue(960, 1);
	queue(127, 0);
	held = false;
	queue(33, 0);
	expected.resize(encoded.size());
	held = true;
	queue(960, 1);
	assert(encoded == expected && starts == 3 && packets == 5 && flushes == 6);
}

extern "C" void Vk_RB_PatchModelLighting(const GfxModelLightingPatch *, unsigned int);
static bool alt, locked, updated;
static VkTexture gpu, systemCopy;
static GfxImage images[2];
GfxImage *data_144440698 = images, *data_1444406A0 = images + 1;
D3DLOCKED_BOX data_144440728;
int data_144436490[64];
static constexpr u32 row = 1040, slice = 16 * row + 64;
static u8 pixels[slice * 4], expectedPixels[slice * 4];
static std::vector<VkTextureBox> changes;
bool Dvar_GetBool(const char *) { return alt; }
void sub_1401B54D0(int r, int s) { assert(r == row && s == slice); }
void sub_1401B2930(const GfxModelLightingPatch *patch, unsigned char *dst)
{
	assert(locked && data_144440728.pBits == pixels);
	for (int i = 0; i < 64; ++i)
	{
		unsigned int color = patch->groundLighting + i;
		memcpy(dst + data_144436490[i], &color, 4);
	}
}
u8 *VkTexture_Lock(VkTexture *t, u32, u32, u32 *r, u32 *s)
{
	assert(!locked && t == (alt ? &systemCopy : &gpu));
	locked = true;
	*r = row;
	*s = slice;
	return pixels;
}
void VkTexture_Unlock(VkTexture *, u32, u32, bool changed)
{
	assert(locked && !changed);
	locked = false;
}
void VkTexture_AddDirtyBox(VkTexture *, const VkTextureBox *box)
{
	assert(locked && !box->face && !box->level && !box->z && box->depth == 4 && box->height == 4);
	changes.push_back(*box);
}
bool VkTexture_Update(VkTexture *a, VkTexture *b)
{
	assert(!locked && a == &systemCopy && b == &gpu);
	updated = true;
	return true;
}

static void Lighting()
{
	images[0].texture = (IDirect3DBaseTexture9 *)&gpu;
	images[1].texture = (IDirect3DBaseTexture9 *)&systemCopy;
	for (bool useCopy : {false, true})
	{
		alt = useCopy;
		updated = false;
		changes.clear();
		memset(pixels, 0xDA, sizeof(pixels));
		memcpy(expectedPixels, pixels, sizeof(pixels));
		std::vector<GfxModelLightingPatch> patches;
		for (int index : {64, 63, 3, 1, 2, 2, 64, 65, 255, 63})
		{
			GfxModelLightingPatch p = {};
			p.modelLightingIndex = index;
			p.colorsCount = patches.size() % 2;
			p.groundLighting = 0x30102000 + 128 * patches.size();
			patches.push_back(p);
			for (int i = 0; i < 64; ++i)
			{
				u32 color = p.groundLighting + (p.colorsCount ? i : 0);
				u32 at = (index / 64 * 4 + i / 4 % 4) * row + (index % 64 * 4 + i % 4) * 4 + i / 16 * slice;
				memcpy(expectedPixels + at, &color, 4);
			}
		}
		Vk_RB_PatchModelLighting(patches.data(), patches.size());
		assert(!locked && !data_144440728.pBits && updated == alt && changes.size() == 4);
		assert(!memcmp(pixels, expectedPixels, sizeof(pixels)));
		assert(changes[0].x == 4 && changes[0].width == 12 && changes[0].y == 0);
		assert(changes[1].x == 252 && changes[1].width == 4 && changes[1].y == 0);
		assert(changes[2].x == 0 && changes[2].width == 8 && changes[2].y == 4);
		assert(changes[3].x == 252 && changes[3].width == 4 && changes[3].y == 12);
	}
}

int main()
{
	if (!Enhanced_CpuHasAVX2())
		return 1;
	Voice();
	Lighting();
	puts("Voice queue, mute/restart, direct and alternate volume updates passed");
}
