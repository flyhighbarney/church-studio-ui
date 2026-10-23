/*
Church Control: chapter marks. Mark the parts of the service while live
(Worship, Sermon, Prayer…); when the stream ends, the marks come out as
YouTube chapters to paste into the video's description.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QStringList>

#include <vector>

namespace church {

class Chapters : public QObject {
	Q_OBJECT

public:
	static Chapters *instance();

	/* A stream or a recording is running, so there is something to mark. */
	bool canMark() const;
	void mark(const QString &name);
	/* The parts of a service offered in the Mark menu. */
	static QStringList presets();
	/* "Sermon at 34:10", for the button's tooltip; empty before any mark. */
	QString last() const { return last_; }

signals:
	void marked();

private:
	struct Mark {
		qint64 ms;
		QString name;
	};

	Chapters();
	void onFrontendEvent(int event);
	qint64 recordMs() const;
	static void add(std::vector<Mark> &marks, qint64 ms, const QString &name);
	void finish(std::vector<Mark> marks);

	std::vector<Mark> streamMarks_;
	std::vector<Mark> recordMarks_;
	QElapsedTimer streamClock_;
	QElapsedTimer recordClock_;
	qint64 recordBanked_ = 0;
	/* A recording that ran alongside a stream gets its chapters from the
	   stream's list, so there is one list to paste, not two. */
	bool streamedDuringRecord_ = false;
	QString last_;
};

/* The Mark hotkey (Settings → Hotkeys), saved with the scene collection. */
void initChapters();
void shutdownChapters();

} // namespace church
