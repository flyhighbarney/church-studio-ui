/*
Church Control: chapter marks. Mark the parts of the service while live
(Worship, Sermon, Prayer…); when the stream ends, the marks come out as
YouTube chapters to paste into the video's description.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "chapters.hpp"

#include "church-style.hpp"
#include "hub.hpp"

#include <QClipboard>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include <obs-frontend-api.h>
#include <obs.h>
#include <util/bmem.h>

#include <algorithm>

namespace church {
namespace {

/* YouTube only shows chapters of 10 seconds or longer. */
constexpr qint64 kMinChapterMs = 10000;
constexpr const char *kHotkeySave = "studio-ui-mark-hotkey";

obs_hotkey_id hotkey = OBS_INVALID_HOTKEY_ID;

QString stamp(qint64 ms, bool hours)
{
	const qint64 s = ms / 1000;
	if (hours)
		return QStringLiteral("%1:%2:%3")
			.arg(s / 3600)
			.arg((s / 60) % 60, 2, 10, QChar('0'))
			.arg(s % 60, 2, 10, QChar('0'));
	return QStringLiteral("%1:%2").arg(s / 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'));
}

void onHotkey(void *, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (!pressed)
		return;
	/* Hotkeys arrive on libobs's hotkey thread. */
	QMetaObject::invokeMethod(
		Chapters::instance(),
		[]() {
			Chapters *chapters = Chapters::instance();
			if (chapters->canMark())
				chapters->mark(text("Chapters.Marked"));
		},
		Qt::QueuedConnection);
}

void onSave(obs_data_t *data, bool saving, void *)
{
	if (hotkey == OBS_INVALID_HOTKEY_ID)
		return;
	if (saving) {
		obs_data_array_t *keys = obs_hotkey_save(hotkey);
		obs_data_set_array(data, kHotkeySave, keys);
		obs_data_array_release(keys);
	} else {
		obs_data_array_t *keys = obs_data_get_array(data, kHotkeySave);
		obs_hotkey_load(hotkey, keys);
		obs_data_array_release(keys);
	}
}

} // namespace

Chapters *Chapters::instance()
{
	static auto *chapters = new Chapters();
	return chapters;
}

Chapters::Chapters()
{
	connect(Hub::instance(), &Hub::frontendEvent, this, &Chapters::onFrontendEvent);
}

QStringList Chapters::presets()
{
	return {text("Chapters.Welcome"), text("Chapters.Worship"), text("Chapters.Announcements"),
		text("Chapters.Offering"), text("Chapters.Scripture"), text("Chapters.Sermon"),
		text("Chapters.Prayer"),  text("Chapters.Closing")};
}

bool Chapters::canMark() const
{
	return obs_frontend_streaming_active() || obs_frontend_recording_active();
}

qint64 Chapters::recordMs() const
{
	return recordBanked_ + (recordClock_.isValid() ? recordClock_.elapsed() : 0);
}

void Chapters::add(std::vector<Mark> &marks, qint64 ms, const QString &name)
{
	/* A second pick within 10 s corrects the first: same time, new name. */
	if (!marks.empty() && ms - marks.back().ms < kMinChapterMs)
		marks.back().name = name;
	else
		marks.push_back({ms, name});
}

void Chapters::mark(const QString &name)
{
	const QString clean = name.simplified();
	if (clean.isEmpty() || !canMark())
		return;
	qint64 at = -1;
	if (obs_frontend_streaming_active() && streamClock_.isValid()) {
		at = streamClock_.elapsed();
		add(streamMarks_, at, clean);
	}
	if (obs_frontend_recording_active()) {
		const qint64 ms = recordMs();
		add(recordMarks_, ms, clean);
		if (at < 0)
			at = ms;
		/* Also into the file itself, where the format has chapters (Hybrid
		   MP4/MOV); other formats say no, which is fine. */
		obs_frontend_recording_add_chapter(clean.toUtf8().constData());
	}
	last_ = text("Chapters.Last").arg(clean, stamp(at, at >= 3600000));
	blog(LOG_INFO, "[church-control] chapter mark: %s", last_.toUtf8().constData());
	emit marked();
}

void Chapters::onFrontendEvent(int event)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		streamMarks_.clear();
		streamClock_.start();
		last_.clear();
		if (obs_frontend_recording_active())
			streamedDuringRecord_ = true;
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		streamClock_.invalidate();
		if (!streamMarks_.empty())
			finish(std::move(streamMarks_));
		streamMarks_.clear();
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STARTED:
		recordMarks_.clear();
		recordBanked_ = 0;
		recordClock_.start();
		streamedDuringRecord_ = obs_frontend_streaming_active();
		if (!streamedDuringRecord_)
			last_.clear();
		break;
	case OBS_FRONTEND_EVENT_RECORDING_PAUSED:
		recordBanked_ = recordMs();
		recordClock_.invalidate();
		break;
	case OBS_FRONTEND_EVENT_RECORDING_UNPAUSED:
		recordClock_.start();
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
		recordClock_.invalidate();
		if (!recordMarks_.empty() && !streamedDuringRecord_)
			finish(std::move(recordMarks_));
		recordMarks_.clear();
		break;
	default:
		return;
	}
	emit marked();
}

void Chapters::finish(std::vector<Mark> marks)
{
	std::stable_sort(marks.begin(), marks.end(), [](const Mark &a, const Mark &b) { return a.ms < b.ms; });
	/* YouTube's first chapter must start at 0:00. */
	if (marks.front().ms >= kMinChapterMs)
		marks.insert(marks.begin(), Mark{0, text("Chapters.Start")});
	else
		marks.front().ms = 0;
	const bool hours = marks.back().ms >= 3600000;
	QString list;
	for (const Mark &mark : marks)
		list += stamp(mark.ms, hours) + ' ' + mark.name + '\n';

	/* Kept next to the recordings, so the list is there after a restart. */
	QString savedTo;
	if (char *folder = obs_frontend_get_current_record_output_path()) {
		const QString name = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH-mm")) +
				     text("Chapters.FileSuffix");
		const QString path = QDir(QString::fromUtf8(folder)).filePath(name);
		bfree(folder);
		QFile file(path);
		if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
			file.write(list.toUtf8());
			savedTo = QDir::toNativeSeparators(path);
		}
	}

	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	auto *dialog = new QDialog(main);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->setWindowTitle(text("Chapters.Title"));
	dialog->setMinimumWidth(460);
	auto *intro = new QLabel(text("Chapters.Intro"), dialog);
	intro->setWordWrap(true);
	auto *edit = new QPlainTextEdit(list.trimmed(), dialog);
	edit->setAccessibleName(text("Chapters.Title"));
	edit->setMinimumHeight(200);
	auto *saved = new QLabel(savedTo.isEmpty() ? QString() : text("Chapters.Saved").arg(savedTo), dialog);
	saved->setWordWrap(true);
	saved->setTextInteractionFlags(Qt::TextSelectableByMouse);
	auto *copy = new QPushButton(text("Chapters.Copy"), dialog);
	auto *close = new QPushButton(text("Chapters.Close"), dialog);
	copy->setDefault(true);
	QObject::connect(copy, &QPushButton::clicked, dialog, [edit, copy]() {
		QGuiApplication::clipboard()->setText(edit->toPlainText());
		copy->setText(text("Chapters.Copied"));
	});
	QObject::connect(close, &QPushButton::clicked, dialog, &QDialog::close);
	auto *buttons = new QHBoxLayout();
	buttons->addStretch(1);
	buttons->addWidget(close);
	buttons->addWidget(copy);
	auto *layout = new QVBoxLayout(dialog);
	layout->setSpacing(12);
	layout->addWidget(intro);
	layout->addWidget(edit, 1);
	layout->addWidget(saved);
	layout->addLayout(buttons);
	dialog->show();
}

void initChapters()
{
	Chapters::instance();
	hotkey = obs_hotkey_register_frontend("StudioUI.Mark", obs_module_text("Chapters.Hotkey"), onHotkey,
					      nullptr);
	obs_frontend_add_save_callback(onSave, nullptr);
}

void shutdownChapters()
{
	obs_frontend_remove_save_callback(onSave, nullptr);
	if (hotkey != OBS_INVALID_HOTKEY_ID) {
		obs_hotkey_unregister(hotkey);
		hotkey = OBS_INVALID_HOTKEY_ID;
	}
}

} // namespace church
