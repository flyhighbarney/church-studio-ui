/*
Church Control: measures the sound that goes out on the stream.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "audio-watch.hpp"

#include <obs-frontend-api.h>
#include <obs.h>
#include <util/config-file.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace church {
namespace {

/* The audio track (mix) the stream sends: track 1 in Simple output mode,
   the chosen one in Advanced. */
size_t streamMix()
{
	config_t *profile = obs_frontend_get_profile_config();
	if (!profile)
		return 0;
	const char *mode = config_get_string(profile, "Output", "Mode");
	if (mode && strcmp(mode, "Advanced") == 0) {
		const int64_t track = config_get_int(profile, "AdvOut", "TrackIndex");
		if (track >= 1 && track <= MAX_AUDIO_MIXES)
			return size_t(track - 1);
	}
	return 0;
}

float toLufs(double meanSquare)
{
	return meanSquare > 1e-12 ? float(-0.691 + 10.0 * std::log10(meanSquare)) : -120.0f;
}

} // namespace

AudioWatch &AudioWatch::instance()
{
	static AudioWatch watch;
	return watch;
}

void AudioWatch::reset()
{
	for (int ch = 0; ch < 2; ++ch) {
		shelf_[ch] = Biquad{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241,
				    0.73248077421585};
		pass_[ch] = Biquad{1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621};
	}
	energy_ = 0.0;
	peak_ = 0.0f;
	frames_ = 0;
	std::fill(std::begin(ring_), std::end(ring_), 0.0);
	filled_ = 0;
	next_ = 0;
	momentary_ = -120.0f;
	shortTerm_ = -120.0f;
	peakDb_ = -120.0f;
	blocks_ = 0;
}

void AudioWatch::start()
{
	const size_t mix = streamMix();
	if (running_ && mix == mix_)
		return;
	stop();
	/* No callback is attached here, so the audio thread isn't using the state. */
	reset();
	mix_ = mix;
	audio_convert_info conversion{};
	conversion.samples_per_sec = 48000;
	conversion.format = AUDIO_FORMAT_FLOAT_PLANAR;
	conversion.speakers = SPEAKERS_STEREO;
	/* Keep values above full scale, so clipping can be seen. */
	conversion.allow_clipping = true;
	obs_add_raw_audio_callback(mix_, &conversion, onAudio, this);
	running_ = true;
}

void AudioWatch::stop()
{
	if (!running_)
		return;
	/* Returns once the audio thread is out of the callback. */
	obs_remove_raw_audio_callback(mix_, onAudio, this);
	running_ = false;
}

AudioWatch::Reading AudioWatch::read() const
{
	Reading reading;
	reading.momentary = momentary_.load(std::memory_order_relaxed);
	reading.shortTerm = shortTerm_.load(std::memory_order_relaxed);
	reading.peakDb = peakDb_.load(std::memory_order_relaxed);
	reading.blocks = blocks_.load(std::memory_order_relaxed);
	reading.clips = clips_.load(std::memory_order_relaxed);
	return reading;
}

void AudioWatch::onAudio(void *param, size_t, struct audio_data *data)
{
	auto *watch = static_cast<AudioWatch *>(param);
	const auto *left = reinterpret_cast<const float *>(data->data[0]);
	const auto *right = reinterpret_cast<const float *>(data->data[1]);
	if (left && right)
		watch->process(left, right, data->frames);
}

void AudioWatch::process(const float *left, const float *right, uint32_t frames)
{
	for (uint32_t i = 0; i < frames; ++i) {
		const float l = left[i];
		const float r = right[i];
		peak_ = std::max(peak_, std::max(std::fabs(l), std::fabs(r)));
		const double kl = pass_[0].run(shelf_[0].run(l));
		const double kr = pass_[1].run(shelf_[1].run(r));
		energy_ += kl * kl + kr * kr;
		if (++frames_ == kBlockFrames)
			endBlock();
	}
}

void AudioWatch::endBlock()
{
	ring_[next_] = energy_ / kBlockFrames;
	next_ = (next_ + 1) % kShortBlocks;
	filled_ = std::min(filled_ + 1, kShortBlocks);

	double shortSum = 0.0;
	for (int i = 0; i < filled_; ++i)
		shortSum += ring_[i];
	double momentarySum = 0.0;
	const int momentaryCount = std::min(filled_, kMomentaryBlocks);
	for (int i = 1; i <= momentaryCount; ++i)
		momentarySum += ring_[(next_ - i + kShortBlocks) % kShortBlocks];

	momentary_.store(toLufs(momentarySum / momentaryCount), std::memory_order_relaxed);
	shortTerm_.store(toLufs(shortSum / filled_), std::memory_order_relaxed);
	peakDb_.store(peak_ > 1e-6f ? 20.0f * std::log10(peak_) : -120.0f, std::memory_order_relaxed);
	if (peak_ >= 0.944f) /* -0.5 dBFS */
		clips_.fetch_add(1, std::memory_order_relaxed);
	blocks_.fetch_add(1, std::memory_order_relaxed);

	energy_ = 0.0;
	peak_ = 0.0f;
	frames_ = 0;
}

} // namespace church
