/*
Church Control: measures the sound that goes out on the stream.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

struct audio_data;

namespace church {

/* Loudness (EBU R128 / ITU BS.1770: momentary 400 ms, short-term 3 s, in
   LUFS) and sample peak of the audio track the stream sends. libobs hands
   the mixed track over on its audio thread; the measurement runs there with
   no locks and leaves its results in atomics, which the UI reads on its own
   timers. About 50 multiply-adds per sample, so it can stay on. */
class AudioWatch {
public:
	static AudioWatch &instance();

	/* After OBS has finished loading. Re-reads which track the stream uses,
	   so it is also called when the profile changes or a stream starts. */
	void start();
	void stop();

	/* Below this the track counts as silent. */
	static constexpr float kSilent = -50.0f;

	struct Reading {
		float momentary = -120.0f; /* LUFS */
		float shortTerm = -120.0f; /* LUFS */
		float peakDb = -120.0f;    /* highest sample of the last 100 ms, dBFS */
		uint32_t blocks = 0;       /* 100 ms blocks measured since start */
		uint32_t clips = 0;        /* blocks whose peak reached -0.5 dBFS */
	};
	Reading read() const;

private:
	AudioWatch() = default;
	static void onAudio(void *param, size_t mix, struct audio_data *data);
	void process(const float *left, const float *right, uint32_t frames);
	void endBlock();

	/* Two biquads per channel: the K-weighting "head" shelf, then the
	   high-pass (BS.1770 coefficients for 48 kHz, which the callback asks
	   libobs to convert to). */
	struct Biquad {
		double b0, b1, b2, a1, a2;
		double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
		double run(double x)
		{
			const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
			x2 = x1;
			x1 = x;
			y2 = y1;
			y1 = y;
			return y;
		}
	};
	void reset();

	static constexpr int kBlockFrames = 4800; /* 100 ms at 48 kHz */
	static constexpr int kShortBlocks = 30;   /* 3 s */
	static constexpr int kMomentaryBlocks = 4; /* 400 ms */

	/* Audio thread only. */
	Biquad shelf_[2]{};
	Biquad pass_[2]{};
	double energy_ = 0.0;
	float peak_ = 0.0f;
	int frames_ = 0;
	double ring_[kShortBlocks]{};
	int filled_ = 0;
	int next_ = 0;

	/* Written by the audio thread, read by the UI. */
	std::atomic<float> momentary_{-120.0f};
	std::atomic<float> shortTerm_{-120.0f};
	std::atomic<float> peakDb_{-120.0f};
	std::atomic<uint32_t> blocks_{0};
	std::atomic<uint32_t> clips_{0};

	bool running_ = false;
	size_t mix_ = 0;
};

} // namespace church
