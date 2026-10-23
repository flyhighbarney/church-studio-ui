/*
Church Control: is the stream all right? A health light for the top bar
and a check before going live.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPushButton>
#include <QStringList>
#include <QTimer>

#include <cstdint>
#include <deque>

namespace church {

/* Watches the stream once a second while it runs (and the sound while
   recording): the internet (reconnecting, dropped frames, congestion), the
   computer (frames it could not render or encode in time) and the sound
   (silence, clipping). Reads only counters OBS keeps anyway. */
class Health : public QObject {
	Q_OBJECT

public:
	enum class Level { Off, Good, Warn, Bad };

	static Health *instance();

	Level level() const { return level_; }
	/* One short line for the light ("Weak internet"). */
	QString headline() const { return headline_; }
	/* A line per part, for the light's details. */
	QStringList details() const { return details_; }
	/* The last (or current) stream dropped no frames and the light never
	   went yellow or red: a "Good Sunday" for the backups. */
	bool streamWasClean() const { return streamClean_; }

signals:
	void changed();

private:
	Health();
	void onFrontendEvent(int event);
	void tick();
	void set(Level level, const QString &headline, const QStringList &details);

	struct Sample {
		qint64 at;
		int frames;
		int dropped;
		uint64_t bytes;
		uint32_t skipped;
		uint32_t lagged;
		uint32_t rendered;
		uint32_t encoded;
	};

	QTimer timer_;
	std::deque<Sample> samples_;
	QElapsedTimer clock_;
	/* Since when the sound has been silent (invalid: it isn't). */
	QElapsedTimer silentSince_;
	std::deque<std::pair<qint64, uint32_t>> clips_;
	bool streamClean_ = false;
	Level level_ = Level::Off;
	QString headline_;
	QStringList details_;
	bool ready_ = false;
};

/* The light: hidden until a stream or recording runs, then green, yellow
   or red with a few words; a click shows the details. */
class HealthLight : public QPushButton {
	Q_OBJECT

public:
	explicit HealthLight(QWidget *parent = nullptr);

private:
	void refresh();
	void showDetails();
};

/* The things that most often go wrong at the start of a stream: no sound,
   a camera with no picture, no stream key, auto-reconnect off. Returns
   true to go live: straight away when nothing is wrong, otherwise when
   the volunteer chooses "Go live anyway". */
bool preflight(QWidget *parent);

/* The same checks without asking anyone (the schedule's own start). */
QStringList preflightProblems();

} // namespace church
