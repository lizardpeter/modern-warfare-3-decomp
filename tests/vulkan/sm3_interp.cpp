// The tests' interpreter (sm3_interp.h).
#include "sm3_interp.h"

#include <float.h>
#include <math.h>
#include <string.h>

#include <vector>

namespace
{
// register types
enum { TEMP, INPUT, CONST, ADDR, RASTOUT, ATTROUT, OUTPUT, CONSTINT, COLOROUT, DEPTHOUT, SAMPLER, BOOL = 14, LOOP,
	MISC = 17, LABEL, PREDICATE };

struct Declared
{
	uint32_t type, reg, usage, index, mask;
};

struct Frame
{
	enum Kind { IF, LOOP, CALL } kind;
	uint32_t saved;       // lanes to go on with after it
	uint32_t other;       // if: the lanes for the else
	uint32_t alive;       // loop: lanes that haven't broken out
	uint32_t start;       // loop: its first instruction; call: where to return
	int left, step, outer;
	bool usesLoopRegister;
};

struct Machine
{
	Sm3Run *run;
	bool pixel;
	uint32_t major;
	uint32_t active;
	uint32_t random;
	float def[256][4];
	bool hasDef[256];
	int defi[16][4];
	bool hasDefi[16];
	uint32_t defb, hasDefb;
	float r[32][SM3_LANES][4], v[16][SM3_LANES][4], t[8][SM3_LANES][4], o[16][SM3_LANES][4];
	float raster[3][SM3_LANES][4], attribute[2][SM3_LANES][4], deep[SM3_LANES][4], misc[2][SM3_LANES][4];
	int a[SM3_LANES][4];
	int aL;
	bool p[SM3_LANES][4];
	uint32_t samplerKind[16];
	uint32_t labels[2048];
	std::vector<Declared> declared;
	std::vector<Frame> frames;

	bool Fail(const char *why)
	{
		run->error = why;
		return false;
	}

	// value * (1 + e), |e| <= relative, or value + e for |e| <= absolute
	float Inexact(float value, float relative, float absolute = 0)
	{
		value = Flush(value);
		if (!run->seed || !isfinite(value))
			return value;
		random = random * 1664525 + 1013904223;
		const float e = (float)(int32_t)random / 2147483648.0f;
		return value + (value * relative + absolute) * e;
	}
	// Direct3D's hardware has no denormal floats: they are zero, read or written.
	static float Flush(float value) { return fabsf(value) < FLT_MIN ? 0.0f : value; }
	float Rounded(float value) { return Inexact(value, 6e-8f); }

	static uint32_t Type(uint32_t token) { return (token >> 28 & 7) | (token >> 11 & 3) << 3; }
	static uint32_t Number(uint32_t token) { return token & 0x7FF; }

	// Direct3D 9's product: zero whenever either factor is
	float Mul(float x, float y) { return x == 0 || y == 0 ? 0.0f : Rounded(x * y); }
	float Add(float x, float y) { return Rounded(x + y); }
	// The order a dot product adds in isn't defined, so half of the seeded runs add backwards.
	float Sum(const float *x, const float *y, int n)
	{
		const bool backwards = run->seed & 1;
		float sum = 0;
		for (int i = 0; i < n; i++)
		{
			const int c = backwards ? n - 1 - i : i;
			const float product = Mul(x[c], y[c]);
			sum = i ? Add(sum, product) : product;
		}
		return sum;
	}
	static float Saturate(float x) { return x > 0 ? (x < 1 ? x : 1.0f) : 0.0f; }  // NaN: 0
	float Rcp(float x) { return x == 0 ? FLT_MAX : Inexact(1.0f / x, 1.2e-7f * 2.5f); }
	float Rsq(float x) { return x == 0 ? FLT_MAX : Inexact(1.0f / sqrtf(fabsf(x)), 1.2e-7f * 2); }
	// the errors Vulkan allows these (its "Precision of GLSL.std.450 Instructions")
	float Log(float x)
	{
		if (x == 0)
			return -FLT_MAX;
		const float value = log2f(fabsf(x));
		return fabsf(x) >= 0.5f && fabsf(x) <= 2 ? Inexact(value, 0, 4.8e-7f) : Inexact(value, 1.2e-7f * 3);
	}
	float Exp(float x) { return Inexact(exp2f(x), 1.2e-7f * (3 + 2 * fabsf(x))); }

	int Offset(uint32_t relative, int lane)
	{
		return Type(relative) == LOOP ? aL : a[lane][relative >> 16 & 3];
	}

	void Read(uint32_t token, uint32_t relative, float out[SM3_LANES][4])
	{
		const uint32_t type = Type(token), modifier = token >> 24 & 0xF;
		for (int lane = 0; lane < SM3_LANES; lane++)
		{
			int n = (int)Number(token);
			if (token >> 13 & 1)
				n += Offset(relative, lane);
			static const float zero[4] = {};
			const float *from = zero;
			switch (type)
			{
			case TEMP: from = r[n][lane]; break;
			case INPUT: from = n >= 0 && n < 16 ? v[n][lane] : v[0][lane]; break;
			case CONST: from = n < 0 || n > 255 ? zero : hasDef[n] ? def[n] : run->c[n]; break;
			case ADDR: from = t[n][lane]; break;
			case MISC: from = misc[n][lane]; break;
			default: Fail("a source register the interpreter doesn't know"); break;
			}
			for (int c = 0; c < 4; c++)
			{
				float x = Flush(from[token >> (16 + 2 * c) & 3]);
				if (modifier == 11 || modifier == 12)
					x = fabsf(x);
				if (modifier == 1 || modifier == 12)
					x = -x;
				out[lane][c] = x;
			}
		}
	}

	bool Test(uint32_t kind, float x, float y)
	{
		switch (kind)
		{
		case 1: return x > y;
		case 2: return x == y;
		case 3: return x >= y;
		case 4: return x < y;
		case 5: return x != y;
		default: return x <= y;
		}
	}

	// the lanes in which a boolean constant or predicate component holds
	uint32_t Holds(uint32_t token)
	{
		uint32_t lanes = 0;
		const bool negated = (token >> 24 & 0xF) == 13;
		for (int lane = 0; lane < SM3_LANES; lane++)
		{
			const uint32_t n = Number(token);
			const bool value = Type(token) == PREDICATE ? p[lane][token >> 16 & 3]
				: ((hasDefb >> n & 1 ? defb : run->b) >> n & 1) != 0;
			if (value != negated)
				lanes |= 1u << lane;
		}
		return lanes;
	}

	uint32_t Alive()
	{
		for (size_t i = frames.size(); i-- > 0;)
			if (frames[i].kind == Frame::LOOP)
				return frames[i].alive;
		return 0xF;
	}

	void BreakLanes(uint32_t lanes)
	{
		lanes &= active;
		for (size_t i = frames.size(); i-- > 0;)
		{
			if (frames[i].kind == Frame::LOOP)
			{
				frames[i].alive &= ~lanes;
				break;
			}
		}
		active &= ~lanes;
	}

	// first pass: declarations, constants and labels
	bool Prepare()
	{
		const uint32_t *w = run->tokens;
		pixel = w[0] >> 16 == 0xFFFF;
		major = w[0] >> 8 & 0xFF;
		for (uint32_t at = 1; w[at] != 0xFFFF;)
		{
			const uint32_t op = w[at] & 0xFFFF;
			if (op == 0xFFFE)
			{
				at += 1 + (w[at] >> 16 & 0x7FFF);
				continue;
			}
			const uint32_t *arg = w + at + 1;
			at += 1 + (w[at] >> 24 & 0xF);
			const uint32_t n = Number(arg[0]);
			if (op == 81)
			{
				memcpy(def[n], arg + 1, 16);
				hasDef[n] = true;
			}
			else if (op == 48)
			{
				memcpy(defi[n], arg + 1, 16);
				hasDefi[n] = true;
			}
			else if (op == 47)
			{
				hasDefb |= 1u << n;
				if (arg[1])
					defb |= 1u << n;
			}
			else if (op == 30)
			{
				labels[n] = at;
			}
			else if (op == 31)
			{
				const uint32_t type = Type(arg[1]), reg = Number(arg[1]);
				if (type == SAMPLER)
					samplerKind[reg] = arg[0] >> 27 & 0xF;
				else if (type != MISC)
				{
					Declared d = {type, reg, arg[0] & 0x1F, arg[0] >> 16 & 0xF, arg[1] >> 16 & 0xF};
					if (pixel && major < 3)
						d = {type, reg, type == INPUT ? 10u : 5u, reg, 0xF};
					declared.push_back(d);
				}
			}
		}
		for (const Declared &d : declared)
		{
			if (d.type == OUTPUT)
				continue;
			for (int lane = 0; lane < SM3_LANES; lane++)
				for (int c = 0; c < 4; c++)
					if (d.mask >> c & 1)
						(d.type == INPUT ? v : t)[d.reg][lane][c] = run->in[d.usage][d.index][lane][c];
		}
		for (int lane = 0; lane < SM3_LANES; lane++)
		{
			misc[0][lane][0] = run->position[lane][0];
			misc[0][lane][1] = run->position[lane][1];
			for (int c = 0; c < 4; c++)
				misc[1][lane][c] = run->face;
		}
		return true;
	}

	bool Texture(uint32_t op, uint32_t control, const float s[4][SM3_LANES][4], uint32_t sampler,
		float out[SM3_LANES][4])
	{
		float coord[SM3_LANES][4], lod[SM3_LANES] = {};
		memcpy(coord, s[0], sizeof(coord));
		int mode = 0;
		for (int lane = 0; lane < SM3_LANES; lane++)
		{
			const float w = coord[lane][3];
			if (op == 66 && control == 1)
				for (int c = 0; c < 4; c++)
					coord[lane][c] = Inexact(coord[lane][c] / w, 3e-7f);
			if (op == 95 || (op == 66 && control == 2))
				lod[lane] = w;
		}
		if (op == 95)
			mode = 1;
		else if (op == 93)
			mode = 2;
		// the sampler's own arithmetic on the coordinate
		for (int lane = 0; lane < SM3_LANES; lane++)
			for (int c = 0; c < 3; c++)
				coord[lane][c] = Inexact(coord[lane][c], 2e-7f, 2e-7f);
		// (a cube map's face coordinates are the others over the largest: infinity over infinity, or times a
		// reciprocal too small to be a normal float, past 2^126)
		const uint32_t kind = samplerKind[Number(sampler)];
		const int used = kind == 2 ? 2 : 3;  // D3DSTT_2D: x and y
		for (int lane = 0; lane < SM3_LANES; lane++)
			for (int c = 0; c < used; c++)
				if (active >> lane & 1 && (isnan(coord[lane][c]) || (kind == 3 && fabsf(coord[lane][c]) > 0x1p126f)))
					run->undefined[lane] = true;
		float texel[SM3_LANES][4];
		run->textures->Sample(Number(sampler), samplerKind[Number(sampler)], coord, mode, lod, s[2], s[3], texel);
		for (int lane = 0; lane < SM3_LANES; lane++)
			for (int c = 0; c < 4; c++)
				out[lane][c] = Rounded(texel[lane][sampler >> (16 + 2 * c) & 3]);
		return true;
	}

	// one vector instruction for one lane; x, y, z its operands
	bool Compute(uint32_t op, const float *x, const float *y, const float *z, float *d)
	{
		const auto dot = [&](int n) {
			return Sum(x, y, n);
		};
		float scalar;
		bool isScalar = true;
		switch (op)
		{
		case 6: scalar = Rcp(x[0]); break;
		case 7: scalar = Rsq(x[0]); break;
		case 8: scalar = dot(3); break;
		case 9: scalar = dot(4); break;
		case 14: case 78: scalar = Exp(x[0]); break;
		case 15: case 79: scalar = Log(x[0]); break;
		case 32: scalar = Exp(Mul(y[0], Log(x[0]))); break;
		case 90: scalar = Add(dot(2), z[0]); break;
		default: isScalar = false; scalar = 0; break;
		}
		if (isScalar)
		{
			d[0] = d[1] = d[2] = d[3] = scalar;
			return true;
		}
		switch (op)
		{
		case 16:
		{
			float power = x[3];
			power = power < -127.9961f ? -127.9961f : power > 127.9961f ? 127.9961f : power;
			d[0] = d[3] = 1;
			d[1] = x[0] > 0 ? x[0] : 0;
			d[2] = x[0] > 0 && x[1] > 0 ? Exp(Mul(power, Log(x[1]))) : 0;
			return true;
		}
		case 17:
			d[0] = 1;
			d[1] = Mul(x[1], y[1]);
			d[2] = x[2];
			d[3] = y[3];
			return true;
		case 33:
			d[0] = Add(Mul(x[1], y[2]), -Mul(x[2], y[1]));
			d[1] = Add(Mul(x[2], y[0]), -Mul(x[0], y[2]));
			d[2] = Add(Mul(x[0], y[1]), -Mul(x[1], y[0]));
			d[3] = 0;
			return true;
		case 36:
		{
			const float squared = Add(Add(Mul(x[0], x[0]), Mul(x[1], x[1])), Mul(x[2], x[2]));
			const float scale = Rsq(squared);
			for (int c = 0; c < 4; c++)
				d[c] = Mul(x[c], scale);
			return true;
		}
		case 37:
			d[0] = Inexact(cosf(x[0]), 0, 1e-6f);
			d[1] = Inexact(sinf(x[0]), 0, 1e-6f);
			d[2] = d[3] = 0;
			return true;
		default:
			break;
		}
		for (int c = 0; c < 4; c++)
		{
			switch (op)
			{
			case 1: d[c] = x[c]; break;
			case 2: d[c] = Add(x[c], y[c]); break;
			case 3: d[c] = Add(x[c], -y[c]); break;
			case 4: d[c] = Add(Mul(x[c], y[c]), z[c]); break;
			case 5: d[c] = Mul(x[c], y[c]); break;
			case 10: d[c] = x[c] < y[c] ? x[c] : y[c]; break;
			case 11: d[c] = x[c] >= y[c] ? x[c] : y[c]; break;
			case 12: d[c] = x[c] < y[c] ? 1.0f : 0.0f; break;
			case 13: d[c] = x[c] >= y[c] ? 1.0f : 0.0f; break;
			case 18: d[c] = Add(Mul(x[c], Add(y[c], -z[c])), z[c]); break;
			case 19: d[c] = Rounded(x[c] - floorf(x[c])); break;
			case 34: d[c] = x[c] < 0 ? -1.0f : x[c] == 0 ? 0.0f : 1.0f; break;
			case 35: d[c] = fabsf(x[c]); break;
			case 88: d[c] = x[c] >= 0 ? y[c] : z[c]; break;
			default: return Fail("an opcode the interpreter doesn't know");
			}
		}
		return true;
	}

	bool Execute()
	{
		const uint32_t *w = run->tokens;
		active = 0xF;
		uint32_t steps = 0;
		for (uint32_t at = 1; w[at] != 0xFFFF;)
		{
			if (++steps > 200000)
				return Fail("runs too long");
			const uint32_t token = w[at];
			const uint32_t op = token & 0xFFFF, control = token >> 16 & 0xFF;
			if (op == 0xFFFE)
			{
				at += 1 + (token >> 16 & 0x7FFF);
				continue;
			}
			const uint32_t *arg = w + at + 1;
			const uint32_t *const end = arg + (token >> 24 & 0xF);
			at = (uint32_t)(end - w);
			const bool flow = (op >= 25 && op <= 30) || (op >= 38 && op <= 45) || op == 96;
			if (op == 0 || op == 31 || op == 47 || op == 48 || op == 81)
				continue;
			uint32_t dst = 0, dstRelative = 0, predicate = 0;
			if (!flow)
			{
				dst = *arg++;
				if (dst >> 13 & 1)
					dstRelative = *arg++;
				if (token >> 28 & 1)
					predicate = *arg++;
			}
			uint32_t src[4] = {}, relative[4] = {};
			int sources = 0;
			while (arg < end && sources < 4)
			{
				src[sources] = *arg++;
				if (src[sources] >> 13 & 1)
					relative[sources] = *arg++;
				sources++;
			}
			if (flow)
			{
				if (!Flow(op, control, src, relative, &at))
					return run->error == nullptr;
				continue;
			}
			float s[4][SM3_LANES][4] = {};
			const bool texture = op == 66 || op == 93 || op == 95;
			for (int i = 0; i < sources; i++)
				if (!(texture && i == 1))
					Read(src[i], relative[i], s[i]);
			float d[SM3_LANES][4] = {};
			if (texture)
			{
				Texture(op, control, s, src[1], d);
			}
			else if (op == 91 || op == 92)
			{
				// a gradient where only some of the quad's pixels are running is made from values that aren't there
				for (int lane = 0; lane < SM3_LANES; lane++)
					if (active != 0xF && active >> lane & 1)
						run->undefined[lane] = true;
				for (int lane = 0; lane < SM3_LANES; lane++)
				{
					const int from = op == 91 ? lane & 2 : lane & 1, to = op == 91 ? lane | 1 : lane | 2;
					for (int c = 0; c < 4; c++)
						d[lane][c] = Rounded(s[0][to][c] - s[0][from][c]);
				}
			}
			else if (op >= 20 && op <= 24)
			{
				const int columns = op <= 21 ? 4 : 3, rows = op == 20 || op == 22 ? 4 : op == 24 ? 2 : 3;
				for (int row = 0; row < rows; row++)
				{
					float m[SM3_LANES][4];
					Read(src[1] + (uint32_t)row, relative[1], m);
					for (int lane = 0; lane < SM3_LANES; lane++)
					{
						d[lane][row] = Sum(s[0][lane], m[lane], columns);
					}
				}
			}
			else if (op == 65 || op == 46 || op == 94)
			{
				// written below
			}
			else
			{
				for (int lane = 0; lane < SM3_LANES; lane++)
					if (!Compute(op, s[0][lane], s[1][lane], s[2][lane], d[lane]))
						return false;
			}
			if (op == 65)
			{
				Read((dst & ~0x0FFF0000u) | 0xE40000, dstRelative, s[0]);
			}
			for (int lane = 0; lane < SM3_LANES; lane++)
			{
				if (!(active >> lane & 1))
					continue;
				for (int c = 0; c < 4; c++)
				{
					if (!(dst >> (16 + c) & 1))
						continue;
					if (predicate && p[lane][predicate >> (16 + 2 * c) & 3] == ((predicate >> 24 & 0xF) == 13))
						continue;
					if (op == 65)
					{
						if (s[0][lane][c] < 0)
							run->killed[lane] = true;
						continue;
					}
					if (op == 46)
					{
						const float x = s[0][lane][c];
						a[lane][c] = (int)nearbyintf(x > -32768 ? (x < 32767 ? x : 32767) : -32768);
						continue;
					}
					if (op == 94)
						continue;
					float value = Flush(d[lane][c]);
					if (dst >> 20 & 1)
						value = Saturate(value);
					int n = (int)Number(dst);
					if (dst >> 13 & 1)
						n += Offset(dstRelative, lane);
					switch (Type(dst))
					{
					case TEMP: r[n][lane][c] = value; break;
					case RASTOUT: raster[n][lane][c] = value; break;
					case ATTROUT: attribute[n][lane][c] = value; break;
					case OUTPUT: o[n >= 0 && n < 12 ? n : 0][lane][c] = value; break;
					case COLOROUT: run->color[n][lane][c] = value; break;
					case DEPTHOUT: deep[lane][c] = value; break;
					default: return Fail("a destination the interpreter doesn't know");
					}
				}
				if (op == 94)
				{
					bool now[4];
					for (int c = 0; c < 4; c++)
						now[c] = Test(control, s[0][lane][c], s[1][lane][c]);
					bool before[4];
					memcpy(before, p[lane], sizeof(before));
					for (int c = 0; c < 4; c++)
						if (dst >> (16 + c) & 1 && !(predicate
							&& before[predicate >> (16 + 2 * c) & 3] == ((predicate >> 24 & 0xF) == 13)))
							p[lane][c] = now[c];
				}
			}
		}
		return true;
	}

	// Returns false when the program is over.
	bool Flow(uint32_t op, uint32_t control, const uint32_t *src, const uint32_t *relative, uint32_t *at)
	{
		uint32_t lanes = 0;
		if (op == 41 || op == 45)
		{
			float x[SM3_LANES][4], y[SM3_LANES][4];
			Read(src[0], relative[0], x);
			Read(src[1], relative[1], y);
			for (int lane = 0; lane < SM3_LANES; lane++)
				if (Test(control, x[lane][0], y[lane][0]))
					lanes |= 1u << lane;
		}
		switch (op)
		{
		case 40:
			lanes = Holds(src[0]);
			[[fallthrough]];
		case 41:
			frames.push_back({Frame::IF, active, active & ~lanes, 0, 0, 0, 0, 0, false});
			active &= lanes;
			return true;
		case 42:
			active = frames.back().other & Alive();
			return true;
		case 43:
			active = frames.back().saved;
			frames.pop_back();
			active &= Alive();
			return true;
		case 27: case 38:  // loop aL, i#; rep i#
		{
			const uint32_t n = Number(src[op == 27 ? 1 : 0]);
			const int *i = hasDefi[n] ? defi[n] : run->i[n];
			Frame f = {Frame::LOOP, active, 0, active, *at, i[0] > 255 ? 255 : i[0], i[2], aL, op == 27};
			if (op == 27)
				aL = i[1];
			if (f.left <= 0)
			{
				// no iteration: on to the matching end
				int depth = 1;
				const uint32_t *w = run->tokens;
				while (depth)
				{
					const uint32_t next = w[*at] & 0xFFFF;
					depth += next == 27 || next == 38 ? 1 : next == 29 || next == 39 ? -1 : 0;
					*at += 1 + (next == 0xFFFE ? w[*at] >> 16 & 0x7FFF : w[*at] >> 24 & 0xF);
				}
				aL = f.outer;
				return true;
			}
			frames.push_back(f);
			return true;
		}
		case 29: case 39:
		{
			Frame &f = frames.back();
			f.left--;
			if (f.usesLoopRegister)
				aL += f.step;
			active = f.alive;
			if (f.left > 0 && active)
			{
				*at = f.start;
				return true;
			}
			active = f.saved;
			aL = f.outer;
			frames.pop_back();
			return true;
		}
		case 44:
			BreakLanes(0xF);
			return true;
		case 45:
			BreakLanes(lanes);
			return true;
		case 96:
			BreakLanes(Holds(src[0]));
			return true;
		case 25: case 26:
			// the called code's own loops keep their breaks to themselves: Alive() stops at them
			frames.push_back({Frame::CALL, active, 0, 0, *at, 0, 0, 0, false});
			if (op == 26)
				active &= Holds(src[1]);
			*at = labels[Number(src[0])];
			return true;
		case 28:
			if (frames.empty())
				return false;
			*at = frames.back().start;
			active = frames.back().saved;
			frames.pop_back();
			return true;
		default:
			return Fail("flow control the interpreter doesn't know");
		}
	}

	void Finish()
	{
		for (int lane = 0; lane < SM3_LANES; lane++)
		{
			run->depth[lane] = Saturate(deep[lane][0]);
			if (pixel)
				continue;
			for (int c = 0; c < 4; c++)
			{
				if (major < 3)
				{
					run->out[0][0][lane][c] = raster[0][lane][c];
					run->out[11][0][lane][c] = c ? 0 : raster[1][lane][0];
					run->out[4][0][lane][c] = raster[2][lane][0];
					for (int n = 0; n < 2; n++)
						run->out[10][n][lane][c] = Saturate(attribute[n][lane][c]);
					for (int n = 0; n < 8; n++)
						run->out[5][n][lane][c] = o[n][lane][c];
				}
			}
			for (const Declared &d : declared)
				for (int c = 0; c < 4; c++)
					if (d.type == OUTPUT && d.mask >> c & 1)
						run->out[d.usage][d.index][lane][c] = o[d.reg][lane][c];
		}
	}
};
}

bool Sm3_Interpret(Sm3Run *run)
{
	static Machine machine;  // large; the tests run one at a time
	machine = Machine();
	machine.run = run;
	machine.random = run->seed * 2654435761u;
	run->error = nullptr;
	memset(run->out, 0, sizeof(run->out));
	memset(run->color, 0, sizeof(run->color));
	memset(run->killed, 0, sizeof(run->killed));
	memset(run->undefined, 0, sizeof(run->undefined));
	if (!machine.Prepare() || !machine.Execute())
		return false;
	machine.Finish();
	return true;
}
