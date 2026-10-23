/*
Church Control: small, slow-refreshing pictures of each scene.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "thumbnails.hpp"

#include <QMetaObject>

#include <algorithm>
#include <cstring>

/* Lock order everywhere: graphics context first, then mutex_. The tick runs on
   the graphics thread and enters graphics before locking; the UI thread must
   do the same or the two could wait on each other. */

Thumbnailer::Thumbnailer(QObject *parent) : QObject(parent)
{
	obs_add_tick_callback(tick, this);
	running_ = true;
}

Thumbnailer::~Thumbnailer()
{
	stop();
}

void Thumbnailer::stop()
{
	if (!running_)
		return;
	obs_remove_tick_callback(tick, this);
	running_ = false;

	obs_enter_graphics();
	{
		std::lock_guard lock(mutex_);
		for (Slot &slot : slots_)
			freeSlot(slot);
		slots_.clear();
	}
	obs_leave_graphics();
}

void Thumbnailer::freeSlot(Slot &slot)
{
	gs_texrender_destroy(slot.texrender);
	gs_stagesurface_destroy(slot.stagesurf);
	obs_weak_source_release(slot.weak);
	slot = Slot{};
}

void Thumbnailer::setScenes(const std::vector<std::string> &uuids)
{
	if (!running_)
		return;

	obs_enter_graphics();
	{
		std::lock_guard lock(mutex_);
		std::vector<Slot> next;
		next.reserve(uuids.size());
		for (const std::string &uuid : uuids) {
			auto it = std::find_if(slots_.begin(), slots_.end(),
					       [&](const Slot &s) { return s.uuid == uuid; });
			if (it != slots_.end()) {
				next.push_back(*it);
				*it = Slot{}; /* moved: don't free below */
				continue;
			}
			obs_source_t *source = obs_get_source_by_uuid(uuid.c_str());
			if (!source)
				continue;
			Slot slot;
			slot.uuid = uuid;
			slot.weak = obs_source_get_weak_source(source);
			obs_source_release(source);
			next.push_back(slot);
		}
		for (Slot &old : slots_)
			freeSlot(old);
		slots_ = std::move(next);
		/* Start a fresh cycle soon, so new cards get a picture quickly. */
		stage_ = Stage::Wait;
		elapsed_ = kIntervalSeconds;
		for (Slot &slot : slots_)
			slot.rendered = false;
	}
	obs_leave_graphics();
}

void Thumbnailer::tick(void *data, float seconds)
{
	auto *self = static_cast<Thumbnailer *>(data);
	{
		/* Most ticks only count time: do that without the graphics context
		   (holding only the mutex keeps the lock order safe). */
		std::lock_guard lock(self->mutex_);
		if (self->stage_ == Stage::Wait) {
			if (self->paused_ || self->slots_.empty())
				return;
			self->elapsed_ += seconds;
			if (self->elapsed_ < (self->busy_ ? kBusyIntervalSeconds : kIntervalSeconds))
				return;
		}
	}
	obs_enter_graphics();
	self->process();
	obs_leave_graphics();
}

void Thumbnailer::process()
{
	std::lock_guard lock(mutex_);

	switch (stage_) {
	case Stage::Wait:
		/* Still due? setScenes may have run between the check and here. */
		if (slots_.empty())
			return;
		elapsed_ = 0.0f;
		for (Slot &slot : slots_)
			render(slot);
		stage_ = Stage::Copy;
		return;

	case Stage::Copy:
		for (Slot &slot : slots_) {
			if (slot.rendered)
				gs_stage_texture(slot.stagesurf, gs_texrender_get_texture(slot.texrender));
		}
		stage_ = Stage::Map;
		return;

	case Stage::Map:
		for (Slot &slot : slots_) {
			if (!slot.rendered)
				continue;
			slot.rendered = false;

			uint8_t *data = nullptr;
			uint32_t linesize = 0;
			if (!gs_stagesurface_map(slot.stagesurf, &data, &linesize))
				continue;

			QImage image(int(slot.width), int(slot.height), QImage::Format_RGBX8888);
			const size_t rowBytes = size_t(slot.width) * 4;
			for (uint32_t y = 0; y < slot.height; ++y)
				std::memcpy(image.scanLine(int(y)), data + size_t(y) * linesize, rowBytes);
			gs_stagesurface_unmap(slot.stagesurf);
			slot.hasPicture = true;

			const QString uuid = QString::fromStdString(slot.uuid);
			QMetaObject::invokeMethod(
				this, [this, uuid, image]() { emit thumbnailReady(uuid, image); }, Qt::QueuedConnection);
		}
		stage_ = Stage::Wait;
		return;
	}
}

void Thumbnailer::render(Slot &slot)
{
	slot.rendered = false;
	obs_source_t *source = obs_weak_source_get_source(slot.weak);
	if (!source)
		return;
	/* A scene that isn't showing keeps its last picture: drawn now, its
	   cameras and screen captures (off while hidden) would come out black. */
	if (slot.hasPicture && !obs_source_showing(source)) {
		obs_source_release(source);
		return;
	}

	obs_video_info ovi;
	if (!obs_get_video_info(&ovi) || !ovi.base_width || !ovi.base_height) {
		obs_source_release(source);
		return;
	}

	const uint32_t width = kWidth;
	const uint32_t height = std::max<uint32_t>(1, kWidth * ovi.base_height / ovi.base_width);
	if (slot.width != width || slot.height != height) {
		gs_texrender_destroy(slot.texrender);
		gs_stagesurface_destroy(slot.stagesurf);
		slot.texrender = nullptr;
		slot.stagesurf = nullptr;
		slot.width = width;
		slot.height = height;
	}
	/* Always SDR: these are small previews, not a colour reference. */
	if (!slot.texrender)
		slot.texrender = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	if (!slot.stagesurf)
		slot.stagesurf = gs_stagesurface_create(width, height, GS_RGBA);

	gs_texrender_reset(slot.texrender);
	if (gs_texrender_begin_with_color_space(slot.texrender, width, height, GS_CS_SRGB)) {
		vec4 black;
		vec4_set(&black, 0.0f, 0.0f, 0.0f, 1.0f);
		gs_clear(GS_CLEAR_COLOR, &black, 0.0f, 0);

		gs_viewport_push();
		gs_projection_push();
		gs_ortho(0.0f, float(ovi.base_width), 0.0f, float(ovi.base_height), -100.0f, 100.0f);
		gs_set_viewport(0, 0, int(width), int(height));

		gs_blend_state_push();
		gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);

		/* Drawn as it is: no inc/dec_showing, which would switch the scene's
		   sources on and off each cycle. */
		obs_source_video_render(source);

		gs_blend_state_pop();
		gs_projection_pop();
		gs_viewport_pop();
		gs_texrender_end(slot.texrender);
		slot.rendered = true;
	}
	obs_source_release(source);
}
