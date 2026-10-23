/*
Church Control: small, slow-refreshing pictures of each scene.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QImage>
#include <QObject>
#include <QString>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include <obs.h>

/* Renders every scene into a small texture on OBS's graphics thread, the way
   OBS takes a screenshot (render, then stage, then map, one tick each), every
   kIntervalSeconds. That is a few tiny renders every 2 s, far less than one
   frame of the 1080p program, so it never competes with the live output.
   It never makes a hidden scene "showing" (that would start and stop its
   cameras, slideshows and browser sources every cycle): a scene that isn't
   showing is drawn once and then keeps its last picture. While streaming or
   recording it refreshes every kBusyIntervalSeconds; while paused (panel
   hidden, OBS minimised) it does nothing. */
class Thumbnailer : public QObject {
	Q_OBJECT

public:
	static constexpr float kIntervalSeconds = 2.0f;
	static constexpr float kBusyIntervalSeconds = 8.0f;
	static constexpr uint32_t kWidth = 224;

	explicit Thumbnailer(QObject *parent = nullptr);
	~Thumbnailer() override;

	/* Scenes to draw, by uuid. Called on the UI thread. */
	void setScenes(const std::vector<std::string> &uuids);
	/* Removes the tick callback and frees GPU objects; safe to call twice. */
	void stop();
	/* Nothing to show: skip all work. Called on the UI thread. */
	void setPaused(bool paused) { paused_ = paused; }
	/* Streaming or recording: refresh less often. */
	void setBusy(bool busy) { busy_ = busy; }

signals:
	void thumbnailReady(const QString &uuid, const QImage &image);

private:
	struct Slot {
		std::string uuid;
		obs_weak_source_t *weak = nullptr;
		gs_texrender_t *texrender = nullptr;
		gs_stagesurf_t *stagesurf = nullptr;
		uint32_t width = 0;
		uint32_t height = 0;
		bool rendered = false;
		bool hasPicture = false;
	};
	enum class Stage { Wait, Copy, Map };

	static void tick(void *data, float seconds);
	void process();
	void render(Slot &slot);
	void freeSlot(Slot &slot);

	std::mutex mutex_;
	std::vector<Slot> slots_;
	Stage stage_ = Stage::Wait;
	float elapsed_ = kIntervalSeconds; /* draw on the first tick */
	bool running_ = false;
	std::atomic<bool> paused_ = false;
	std::atomic<bool> busy_ = false;
};
