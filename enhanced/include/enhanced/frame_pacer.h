// enhanced/frame_pacer.h: the built-in low latency mode's decision (P0048; docs/vulkan.md "Low latency"): when a frame may
// start, so that it reaches the GPU just as the GPU finishes the one before, instead of waiting in line with input that is
// getting old. The same aim as the vendors' modes, from what every GPU tells: when each frame was submitted and finished.
// From black-ops-2-decomp's, fitted to MW3's frame, whose main thread builds a frame while the render thread still draws the
// one before.
//
// A frame also waits on the CPU: once handed over, for the render thread to come back from the frame before (its drawing and
// its present call); in the render thread, for a frame slot and an image to draw to. Those waits are left out of the
// measurements, or a frame that queued would look like one that took long to make, and be started early to queue again.
//
// All times are microseconds on one clock. Freestanding: no C library.
#pragma once

struct FramePacer
{
	struct Measure
	{
		double average, spread;  // and the average distance from it
		int count;
		int odd;                 // implausible ones in a row

		// A time of a quarter of a second is loading, not playing, and says nothing about the next frame; unless every frame
		// takes so long.
		void Add(double value)
		{
			if (!(value > 0) || (value >= 250000.0 && ++odd < 4))
				return;
			odd = value >= 250000.0 ? odd : 0;
			if (count == 0)
				average = value;
			const double weight = count < 8 ? 0.4 : 0.1;
			const double distance = value < average ? average - value : value - average;
			spread += (distance - spread) * weight;
			average += (value - average) * weight;
			if (count < 1000)
				++count;
		}
	};

	enum { KEPT = 8 };       // submissions remembered: more than the renderer ever has on their way
	double submitted[KEPT];  // when each of the last frames was submitted
	unsigned submittedCount;
	double finished;         // when the last finished frame finished: the GPU can't have begun the next one before it
	unsigned finishedCount;
	double presentStart, presentEnd;  // the last present call (under way while the start is the later one)
	unsigned handed, recorded;        // frames given to the render thread, and those it has submitted or dropped
	double taken;            // when the render thread began the last one it began
	Measure front;           // a frame's work before it is handed to the render thread
	Measure back;            // the render thread's work on it up to its submission: what it spent waiting left out
	Measure gpu;             // its time on the GPU alone
	Measure present;         // how long the present call holds the render thread

	// Whether the last frames tell when the next one should start.
	bool Knows() const
	{
		const Measure *const needed[] = {&front, &back, &gpu};
		for (const Measure *measure : needed)
			if (measure->count < 4 || (measure->odd != 0 && measure->odd < 4))
				return false;
		return submittedCount - finishedCount <= KEPT && handed - recorded <= 2;
	}

	// The frame is ready for the render thread, `took` after its start (0: not known).
	void HandedOver(double took)
	{
		front.Add(took);
		++handed;
	}

	// The render thread begins the oldest frame handed over that it hasn't begun.
	void Taken(double now) { taken = now; }

	// That frame's work reached the GPU's queue. `took`: how long the render thread worked on it, 0 when that isn't known (one
	// that isn't the game's own, a loading screen's).
	void Submitted(double now, double took)
	{
		back.Add(took);
		if (recorded != handed)
			++recorded;
		submitted[submittedCount++ % KEPT] = now;
	}

	// The render thread is done with a frame it submitted nothing of.
	void Dropped()
	{
		if (recorded != handed)
			++recorded;
	}

	// The oldest submitted frame not yet seen to finish has, at `at`. Frames finish in the order they are submitted.
	void Finished(double at)
	{
		if (finishedCount == submittedCount)
			return;
		if (submittedCount - finishedCount <= KEPT)
		{
			const double sent = submitted[finishedCount % KEPT];
			const double began = sent > finished ? sent : finished;
			gpu.Add(at - began);
		}
		finished = at;
		++finishedCount;
	}

	void PresentStarts(double now) { presentStart = now; }
	void PresentReturned(double now)
	{
		present.Add(now - presentStart);
		presentEnd = now;
	}

	// How much earlier than on average a frame should be ready: the work's times vary independently of each other.
	double Margin(const Measure &last) const
	{
		return 200.0 + 1.5 * __builtin_sqrt(front.spread * front.spread + back.spread * back.spread + last.spread * last.spread);
	}

	// When the next frame should start: now, or later when it would be kept waiting. The margins keep the GPU fed when a frame
	// takes longer than usual to make.
	double NextStart(double now) const
	{
		const unsigned coming = handed - recorded;  // on their way to the GPU: 0 or 1 once the hand-over is free
		if (!Knows())
			return now;
		double start = now;
		double sent = now;  // when the last of those will be submitted
		if (coming != 0)
		{
			sent = (taken > presentStart || presentEnd >= presentStart ? taken : now) + coming * back.average;
			sent = sent > now ? sent : now;
		}
		// so that it is submitted as the GPU finishes everything before it
		if (submittedCount - finishedCount + coming != 0)
		{
			double finish = finished;
			for (unsigned i = finishedCount; i != submittedCount; ++i)
			{
				const double at = submitted[i % KEPT];
				finish = (at > finish ? at : finish) + gpu.average;
			}
			for (unsigned i = 0; i != coming; ++i)
				finish = (sent > finish ? sent : finish) + gpu.average;
			const double at = finish - front.average - back.average - Margin(gpu);
			start = at > start ? at : start;
		}
		// and handed over as the render thread comes back from the last one
		if (present.count >= 4 && (coming != 0 || presentStart > presentEnd))
		{
			const double free = (coming != 0 ? sent : presentStart) + present.average;
			const double at = free - front.average - Margin(present);
			start = at > start ? at : start;
		}
		// never a wait longer than two frames, whatever the averages say
		double longest = gpu.average > present.average ? gpu.average : present.average;
		longest = back.average > longest ? back.average : longest;
		const double latest = now + 2.0 * longest;
		return start > latest ? latest : start;
	}
};
