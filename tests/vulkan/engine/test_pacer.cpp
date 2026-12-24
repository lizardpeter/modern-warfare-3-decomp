// sources:
// The built-in low latency mode's decision (enhanced/frame_pacer.h, P0042) on MW3's frame, simulated: how long it takes from a
// frame's input to its end on the GPU, and how many frames there are, with and without it. From black-ops-2-decomp's
// tests/vulkan/camera_latch_runner.cpp, whose game waits for the render thread before each frame; MW3's builds a frame while
// the last one is drawn.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "check.h"
#include "enhanced/frame_pacer.h"

enum PresentKind { RETURNS, WAITS_FOR_THE_FRAME, WAITS_FOR_THE_DISPLAY };

struct Load
{
	double front;  // the main thread up to the hand-over
	double tail;   // and after it: the 2D commands, which the render thread waits for before it ends the frame
	double back;   // the render thread
	double gpu;
};

struct Result
{
	double latency, period;  // averages: input to the GPU's finish, frame to frame
};

// ahead: how many frames may be on their way to the GPU when the next one starts (r_latency.cpp, s_framesAhead).
static Result Run(bool paced, int ahead, const Load &load, double noise, PresentKind kind)
{
	std::mt19937 rng(7);
	std::uniform_real_distribution<double> unit(-1, 1);
	const auto vary = [&](double value) { return value * (1 + noise * unit(rng)); };
	FramePacer pacer = {};
	const int frames = 3000, warm = 500;
	const double refresh = 16667;
	// what happens on the render thread and the GPU, told to the pacer when its time has come
	struct Event { double at; int kind; double value; };
	std::vector<Event> events;
	size_t told = 0;
	const auto tell = [&](double now) {
		std::stable_sort(events.begin() + told, events.end(), [](const Event &a, const Event &b) { return a.at < b.at; });
		for (; told < events.size() && events[told].at <= now; ++told)
		{
			const Event &e = events[told];
			if (e.kind == 0)
				pacer.HandedOver(e.value);
			else if (e.kind == 1)
				pacer.Taken(e.at);
			else if (e.kind == 2)
				pacer.Submitted(e.at, e.value), pacer.PresentStarts(e.at);
			else if (e.kind == 3)
				pacer.Finished(e.at);
			else
				pacer.PresentReturned(e.at);
		}
	};
	std::vector<double> taken(frames), sent(frames), finish(frames), shown(frames), presented(frames);
	double mainFree = 1000, latency = 0;
	for (int i = 0; i < frames; ++i)
	{
		const auto before = [&](const std::vector<double> &when, int back) { return i >= back ? when[i - back] : 0.0; };
		// r_latency.cpp, ReadyForFrame: the hand-over free, the frame before the last one drawn, the GPU not too far behind
		double now = std::max({mainFree, before(taken, 1), before(sent, 2), before(finish, 1 + ahead)});
		tell(now);
		while (paced)
		{
			const double start = pacer.NextStart(now);
			if (start <= now)
				break;
			now = std::min(start, now + 500);  // asked again every half millisecond, as the game does
			tell(now);
		}
		const double front = vary(load.front), back = vary(load.back), input = now;
		const double handed = input + front;
		mainFree = handed + vary(load.tail);
		taken[i] = std::max(handed, before(presented, 1));
		const double slot = std::max(taken[i], before(finish, 2)), waited = slot - taken[i];
		sent[i] = std::max(slot + back, mainFree) + 30;
		finish[i] = std::max(sent[i], before(finish, 1)) + vary(load.gpu);
		// on the display at a refresh of its own, one a frame
		shown[i] = std::max((std::floor(finish[i] / refresh) + 1) * refresh, i ? shown[i - 1] + refresh : 0.0);
		presented[i] = kind == RETURNS ? sent[i] + 50 : kind == WAITS_FOR_THE_FRAME ? finish[i] + 50
			: std::max(sent[i], before(shown, 1)) + 50;
		events.push_back({handed, 0, front});
		events.push_back({taken[i], 1, 0});
		events.push_back({sent[i], 2, sent[i] - taken[i] - waited});
		events.push_back({finish[i], 3, 0});
		events.push_back({presented[i], 4, 0});
		if (i >= warm)
			latency += (kind == WAITS_FOR_THE_DISPLAY ? shown[i] : finish[i]) - input;
	}
	const std::vector<double> &last = kind == WAITS_FOR_THE_DISPLAY ? shown : finish;
	return {latency / (frames - warm), (last[frames - 1] - last[warm]) / (frames - 1 - warm)};
}

int main()
{
	const Load loads[] = {{800, 300, 1200, 8000}, {1500, 500, 2000, 6900}, {400, 200, 1000, 16000}, {2000, 500, 2500, 5200},
		{3500, 500, 2000, 2000}, {400, 100, 500, 900}, {1500, 500, 1000, 4000}, {900, 200, 900, 3000}, {1000, 300, 2800, 1500},
		{1800, 300, 2000, 2000}};
	const char *const kinds[] = {"returns", "waits for the frame", "waits for the display"};
	for (int kind = 0; kind < 3; ++kind)
		for (const Load &load : loads)
			for (double noise : {0.0, 0.05, 0.15})
			{
				const Result engine = Run(false, 1, load, noise, PresentKind(kind));  // mode 0
				const Result deep = Run(false, 2, load, noise, PresentKind(kind));
				const Result paced = Run(true, 2, load, noise, PresentKind(kind));    // mode 1
				printf("present %-21s main %4.0f+%3.0f render %4.0f gpu %5.0f noise %.2f: latency %6.0f (%6.0f) -> %6.0f us, frame %6.0f (%6.0f) -> %6.0f us\n",
					kinds[kind], load.front, load.tail, load.back, load.gpu, noise, engine.latency, deep.latency, paced.latency, engine.period,
					deep.period, paced.period);
				CHECK(paced.latency <= deep.latency * 1.01, "pacing adds latency: %f, %f", paced.latency, deep.latency);
				CHECK(paced.period <= engine.period * 1.04, "pacing costs frames against the engine's limit: %f, %f", paced.period, engine.period);
				CHECK(paced.period <= deep.period * 1.04, "pacing costs frames: %f, %f", paced.period, deep.period);
				// where the times vary most, the margin against a late frame is worth up to 3 % of latency when nothing else is won
				CHECK(paced.latency <= engine.latency * (noise > 0.1 ? 1.03 : 1.01) || paced.period < engine.period * 0.99,
					"more latency than the engine's limit, and no more frames for it: %f, %f", paced.latency, engine.latency);
				// what a frame spends waiting, and not being worked on
				const double work = load.front + load.back + load.gpu;
				if (load.gpu > (load.front + load.back) * 1.5)
					CHECK(paced.latency - work < (engine.latency - work) * (noise > 0.1 || kind == WAITS_FOR_THE_DISPLAY ? 0.75 : 0.5),
						"the GPU is the limit and the queue isn't cut: %f, %f", paced.latency - work, engine.latency - work);
			}
	// what a frame that loads, or a pause in the game, says nothing about; and a machine where every frame takes long
	FramePacer::Measure measure = {};
	for (double value : {2000.0, 2000.0, 900000.0, 0.0, -5.0, 2000.0, 700000.0, 2000.0})
		measure.Add(value);
	CHECK(measure.count == 4 && measure.average == 2000 && measure.odd == 0, "an odd time counted: %d, %f", measure.count, measure.average);
	for (int i = 0; i < 60; i++)
		measure.Add(300000.0);
	CHECK(measure.average > 290000, "long frames never counted: %f", measure.average);
	// a frame that waited behind another on the GPU took no longer there for it
	FramePacer queued = {};
	for (int i = 0; i < 5; i++)
	{
		queued.HandedOver(500);
		queued.Submitted(1000 + 100 * i, 300);
	}
	for (int i = 0; i < 5; i++)
		queued.Finished(2000 + 1000 * i);
	CHECK(queued.gpu.average > 999 && queued.gpu.average < 1001, "the GPU's time includes the queue: %f", queued.gpu.average);
	const Load slow = {30000, 5000, 10000, 600000};
	const Result engine = Run(false, 1, slow, 0.05, WAITS_FOR_THE_FRAME), paced = Run(true, 2, slow, 0.05, WAITS_FOR_THE_FRAME);
	printf("a software driver: %.0f -> %.0f us, frame %.0f -> %.0f us\n", engine.latency, paced.latency, engine.period, paced.period);
	CHECK(paced.latency < engine.latency * 0.65 && paced.period < engine.period * 1.04, "a software driver isn't paced");
	printf("pacer: %d failure(s)\n", s_failures);
	return s_failures != 0;
}
