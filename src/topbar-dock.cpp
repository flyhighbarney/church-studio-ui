/*
Church Control: the top bar. Stream health, Go live, Record, Pause, Mark,
Virtual camera, Replay buffer, Mixer, Studio mode and Settings in one row.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "topbar-dock.hpp"

#include "chapters.hpp"
#include "church-style.hpp"
#include "health.hpp"
#include "hub.hpp"
#include "layout.hpp"
#include "mixer-window.hpp"
#include "mixer-link.hpp"
#include "screens.hpp"
#include "protection.hpp"

#include <QAction>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionButton>
#include <QStylePainter>
#include <QVBoxLayout>

#include <obs-frontend-api.h>
#include <util/bmem.h>
#include <util/config-file.h>

#include <cstring>

using church::icon;
using church::setStyleProp;
using church::text;

namespace {

QString clock(qint64 ms)
{
	const qint64 s = ms / 1000;
	return QStringLiteral("%1:%2:%3")
		.arg(s / 3600, 2, 10, QChar('0'))
		.arg((s / 60) % 60, 2, 10, QChar('0'))
		.arg(s % 60, 2, 10, QChar('0'));
}

/* Between a label and its clock. */
constexpr int kClockGap = 12;
/* The bar style's right padding plus border, kept clear after the clock. */
constexpr int kClockRightEdge = 11;

template<typename Button = QPushButton> Button *barButton(QWidget *parent, const QString &label)
{
	auto *button = new Button(label, parent);
	button->setProperty("role", "bar");
	/* Tab only, so the focus ring is for keyboard use, not left by a click. */
	button->setFocusPolicy(Qt::TabFocus);
	button->setCursor(Qt::PointingHandCursor);
	button->setIconSize(QSize(16, 16));
	return button;
}

QPushButton *iconButton(QWidget *parent, const char *iconName, const QString &label)
{
	auto *button = new QPushButton(parent);
	button->setProperty("role", "iconbtn");
	button->setFocusPolicy(Qt::TabFocus);
	button->setCursor(Qt::PointingHandCursor);
	button->setIcon(icon(iconName, church::kIcon, 16));
	button->setIconSize(QSize(16, 16));
	button->setToolTip(label);
	button->setAccessibleName(label);
	button->setFixedSize(32, 32);
	return button;
}

bool hasReplayBuffer()
{
	obs_output_t *output = obs_frontend_get_replay_buffer_output();
	obs_output_release(output);
	return output != nullptr;
}

/* Live and recording are red: their icons are red at rest, and the button
   fills red while it runs. */
bool isLiveOrRecord(const char *iconName)
{
	return strcmp(iconName, "broadcast") == 0 || strcmp(iconName, "rec") == 0;
}

/* Sets a bar button's "on" colour and repaints its icon to match: black on
   blue and yellow, white on red, grey (red for Go live and Record) when off. */
void setOn(QPushButton *button, const char *iconName, const char *on)
{
	const QString value = QString::fromLatin1(on);
	/* Runs twice a second; only redraw when the state really changed. */
	if (button->property("on").isValid() && button->property("on").toString() == value)
		return;
	setStyleProp(button, "on", value);
	const QColor color = value == "yellow" || value == "blue" ? church::kInk
			     : value == "live"                       ? QColor(Qt::white)
			     : isLiveOrRecord(iconName)              ? church::kLive
								     : church::kIcon;
	button->setIcon(icon(iconName, color, 16));
	button->setAccessibleDescription(value.isEmpty() ? text("Bar.Off") : text("Bar.On"));
}

} // namespace

void ClockButton::setClock(const QString &clock)
{
	if (clock == clock_)
		return;
	const bool resized = clock.size() != clock_.size();
	clock_ = clock;
	if (resized)
		updateGeometry();
	update();
}

QFont ClockButton::clockFont() const
{
	QFont tabular = font();
	tabular.setFeature(QFont::Tag("tnum"), 1);
	return tabular;
}

int ClockButton::clockRoom() const
{
	return clock_.isEmpty() ? 0 : kClockGap + QFontMetrics(clockFont()).horizontalAdvance(clock_);
}

QSize ClockButton::sizeHint() const
{
	QSize size = QPushButton::sizeHint();
	size.rwidth() += clockRoom();
	return size;
}

void ClockButton::paintEvent(QPaintEvent *)
{
	QStylePainter painter(this);
	QStyleOptionButton option;
	initStyleOption(&option);
	painter.drawControl(QStyle::CE_PushButtonBevel, option);
	/* The label keeps the button's usual room; the clock takes the extra. */
	const int room = clockRoom();
	option.rect.adjust(0, 0, -room, 0);
	painter.drawControl(QStyle::CE_PushButtonLabel, option);
	if (!room)
		return;
	painter.setFont(clockFont());
	painter.setPen(option.palette.color(QPalette::ButtonText));
	const QRect area(width() - room - kClockRightEdge + kClockGap, 0, room - kClockGap, height());
	painter.drawText(area, Qt::AlignVCenter | Qt::AlignLeft, clock_);
}

TopBar::TopBar(QWidget *parent) : QWidget(parent)
{
	QWidget *root = church::makePanel(this);
	/* It sits in OBS's menu row, so no panel box: just the buttons. */
	setObjectName("studioUiTopBar");
	setStyleSheet("#studioUiTopBar { background: transparent; border: none; }");
	root->setStyleSheet(church::styleSheet() + "#churchRoot { background: transparent; border-radius: 0px; }");

	health_ = new church::HealthLight(root);
	live_ = barButton<ClockButton>(root, text("Bar.GoLive"));
	broadcast_ = barButton(root, QString());
	broadcast_->setVisible(false);
	record_ = barButton<ClockButton>(root, text("Bar.Record"));
	pause_ = iconButton(root, "pause", text("Bar.Pause"));
	saveReplay_ = barButton(root, text("Bar.SaveReplay"));
	saveReplay_->setToolTip(text("Bar.SaveReplayTip"));
	saveReplay_->setVisible(false);
	mark_ = barButton<church::MenuButton>(root, text("Bar.Mark"));
	vcam_ = barButton(root, text("Bar.VirtualCam"));
	replay_ = barButton(root, text("Bar.Replay"));
	layout_ = barButton<church::MenuButton>(root, church::layoutPresetName(church::layoutPreset()));
	/* layout.cpp names the new layout here as soon as it is set. */
	layout_->setObjectName("studioUiLayoutButton");
	layout_->setToolTip(text("Bar.LayoutTip"));
	mixer_ = barButton(root, text("Bar.Mixer"));
	console_ = barButton(root, text("Bar.Console"));
	studio_ = barButton(root, text("Bar.Studio"));
	settings_ = iconButton(root, "gear", text("Bar.Settings"));
	lock_ = iconButton(root, "lock", text("Bar.Locked"));
	lock_->setVisible(false);
	pause_->setVisible(false);
	mark_->setVisible(false);
	mark_->setIcon(icon("flag", church::kIcon, 16));
	mixer_->setToolTip(text("Bar.MixerTip"));
	console_->setToolTip(text("Bar.ConsoleTip"));

	connect(mark_, &QPushButton::clicked, this, &TopBar::showMarkMenu);
	connect(layout_, &QPushButton::clicked, this, &TopBar::showLayoutMenu);
	connect(lock_, &QPushButton::clicked, this, [this]() { church::Protection::instance()->unlock(this); });
	auto showLock = [this](bool locked) {
		lock_->setVisible(locked);
		settings_->setEnabled(!locked);
	};
	connect(church::Protection::instance(), &church::Protection::lockChanged, this, showLock);
	showLock(church::Protection::instance()->locked());
	connect(church::Chapters::instance(), &church::Chapters::marked, this, &TopBar::refreshMark);
	connect(mixer_, &QPushButton::clicked, this, []() {
		church::MixerWindow *window = church::MixerWindow::instance();
		window->setOpen(!window->isOpen());
	});
	connect(church::MixerWindow::instance(), &church::MixerWindow::openChanged, this,
		[this](bool open) { setOn(mixer_, "mixer", open ? "blue" : ""); });
	/* The Sound Desk is the Studio Mixer plugin's: the button shows only
	   while that plugin is loaded. */
	connect(console_, &QPushButton::clicked, this, []() {
		church::MixerLink *link = church::MixerLink::instance();
		link->setOpen(!link->isOpen());
	});
	connect(church::MixerLink::instance(), &church::MixerLink::openChanged, this,
		[this](bool open) { setOn(console_, "console", open ? "blue" : ""); });
	console_->setVisible(church::MixerLink::instance()->available());
	connect(Hub::instance(), &Hub::frontendEvent, this, [this](int event) {
		if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING)
			console_->setVisible(church::MixerLink::instance()->available());
	});

	connect(live_, &QPushButton::clicked, this, &TopBar::toggleLive);
	connect(broadcast_, &QPushButton::clicked, this, [this]() {
		if (QPushButton *obs = obsButton(obsBroadcast_, "broadcastButton"))
			obs->click();
		refresh();
	});
	connect(record_, &QPushButton::clicked, this, &TopBar::toggleRecord);
	connect(saveReplay_, &QPushButton::clicked, this, []() { obs_frontend_replay_buffer_save(); });
	connect(pause_, &QPushButton::clicked, this, []() {
		obs_frontend_recording_pause(!obs_frontend_recording_paused());
	});
	connect(vcam_, &QPushButton::clicked, this, []() {
		if (obs_frontend_virtualcam_active())
			obs_frontend_stop_virtualcam();
		else
			obs_frontend_start_virtualcam();
	});
	connect(replay_, &QPushButton::clicked, this, []() {
		if (obs_frontend_replay_buffer_active())
			obs_frontend_replay_buffer_stop();
		else
			obs_frontend_replay_buffer_start();
	});
	connect(studio_, &QPushButton::clicked, this, []() {
		obs_frontend_set_preview_program_mode(!obs_frontend_preview_program_mode_active());
	});
	/* While a Multiview hides the screens, the Transition row under them is
	   gone too: Take is here instead (in Studio Mode). */
	take_ = barButton(root, text("Bar.Take"));
	take_->setToolTip(text("Bar.TakeTip"));
	take_->setVisible(false);
	connect(take_, &QPushButton::clicked, this, []() { obs_frontend_preview_program_trigger_transition(); });
	connect(church::Screens::instance(), &church::Screens::hiddenChanged, this, [this](bool) { refresh(); });
	connect(settings_, &QPushButton::clicked, this, []() {
		/* OBS's own Settings, the same as File → Settings. */
		auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
		if (QAction *action = main->findChild<QAction *>(QStringLiteral("action_Settings")))
			action->trigger();
	});

	auto *divider = new QFrame(root);
	divider->setProperty("role", "divider");
	divider->setFixedHeight(20);

	/* Just the controls, as tall as the buttons plus a hair. */
	setFixedHeight(38);
	auto *layout = new QHBoxLayout(root);
	layout->setContentsMargins(4, 3, 6, 3);
	layout->setSpacing(4);
	layout->addStretch(1);
	layout->addWidget(health_);
	layout->addSpacing(4);
	layout->addWidget(live_);
	layout->addWidget(broadcast_);
	layout->addWidget(record_);
	layout->addWidget(pause_);
	layout->addWidget(mark_);
	layout->addWidget(vcam_);
	layout->addWidget(replay_);
	layout->addWidget(saveReplay_);
	layout->addSpacing(4);
	layout->addWidget(divider);
	layout->addSpacing(4);
	layout->addWidget(layout_);
	layout->addWidget(mixer_);
	layout->addWidget(console_);
	layout->addWidget(take_);
	layout->addWidget(studio_);
	layout->addWidget(settings_);
	layout->addWidget(lock_);

	/* OBS loads plugins before it has created its outputs, so nothing reads
	   OBS state until it says it has finished loading. */
	connect(Hub::instance(), &Hub::frontendEvent, this, &TopBar::onFrontendEvent);
	connect(Hub::instance(), &Hub::minimizedChanged, this, [this](bool minimized) {
		if (ready_ && !minimized)
			refresh();
	});
	timer_.setTimerType(Qt::PreciseTimer);
	connect(&timer_, &QTimer::timeout, this, &TopBar::tick);

	setOn(live_, "broadcast", "");
	setOn(record_, "rec", "");
	setOn(vcam_, "vcam", "");
	setOn(replay_, "replay", "");
	setOn(layout_, "layout", "");
	setOn(mixer_, "mixer", "");
	setOn(console_, "console", "");
	setOn(studio_, "studio", "");
}

void TopBar::showMarkMenu()
{
	/* The main window owns it: the bar sits inside OBS's menu row, which
	   is no window a menu can belong to. */
	QMenu menu(window());
	for (const QString &name : church::Chapters::presets())
		menu.addAction(name, this, [name]() { church::Chapters::instance()->mark(name); });
	menu.addSeparator();
	menu.addAction(text("Bar.MarkOther"), this, [this]() {
		bool ok = false;
		const QString name = QInputDialog::getText(this, text("Bar.Mark"), text("Bar.MarkName"),
							   QLineEdit::Normal, QString(), &ok);
		if (ok)
			church::Chapters::instance()->mark(name);
	});
	menu.exec(church::menuPos(mark_));
}

void TopBar::showLayoutMenu()
{
	/* The main window owns it: the bar sits inside OBS's menu row, which
	   is no window a menu can belong to. */
	QMenu menu(window());
	const church::LayoutPreset now = church::layoutPreset();
	for (church::LayoutPreset preset : {church::LayoutPreset::Studio, church::LayoutPreset::Sound,
					    church::LayoutPreset::Picture, church::LayoutPreset::Split,
					    church::LayoutPreset::Quad}) {
		/* The keys shown, not set: the layout's own shortcuts (layout.cpp)
		   already answer them. */
		const QString keys = QKeySequence(Qt::CTRL | Qt::ALT | (Qt::Key_1 + static_cast<int>(preset)))
					     .toString(QKeySequence::NativeText);
		QAction *action = menu.addAction(church::layoutPresetName(preset) + QStringLiteral("\t") + keys);
		action->setCheckable(true);
		action->setChecked(preset == now);
		connect(action, &QAction::triggered, this, [preset]() {
			/* After the menu has closed: the move rebuilds what is under it.
			   setLayoutPreset names the new layout on this button itself. */
			QTimer::singleShot(0, [preset]() { church::setLayoutPreset(preset); });
		});
	}
	menu.addSeparator();
	menu.addAction(text("Layout.Reset"), this, []() { QTimer::singleShot(0, church::resetLayoutPreset); });
	menu.exec(church::menuPos(layout_));
}

void TopBar::refreshMark()
{
	mark_->setVisible(church::Chapters::instance()->canMark());
	const QString last = church::Chapters::instance()->last();
	mark_->setToolTip(last.isEmpty() ? text("Bar.MarkTip") : text("Bar.MarkTip") + "\n" + last);
}

void TopBar::onFrontendEvent(int event)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		ready_ = true;
		if (obs_frontend_streaming_active())
			liveClock_.start();
		if (obs_frontend_recording_active())
			recordClock_.start();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		ready_ = false;
		timer_.stop();
		return;
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		liveClock_.start();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		liveClock_.invalidate();
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STARTED:
		recordBanked_ = 0;
		recordClock_.start();
		break;
	case OBS_FRONTEND_EVENT_RECORDING_PAUSED:
		if (recordClock_.isValid())
			recordBanked_ += recordClock_.elapsed();
		recordClock_.invalidate();
		break;
	case OBS_FRONTEND_EVENT_RECORDING_UNPAUSED:
		recordClock_.start();
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
		recordBanked_ = 0;
		recordClock_.invalidate();
		break;
	default:
		break;
	}
	if (ready_) {
		pace();
		refresh();
	}
}

void TopBar::pace()
{
	/* Connecting sends no event when it fails, so check each second then too. */
	const int interval =
		obs_frontend_streaming_active() || obs_frontend_recording_active() || connecting() ? 1000 : 5000;
	if (timer_.interval() != interval || !timer_.isActive())
		timer_.start(interval);
}

void TopBar::tick()
{
	/* Nobody sees the bar while OBS is minimised; it catches up on restore. */
	if (Hub::instance()->minimized())
		return;
	blinkDark_ = !blinkDark_;
	refresh();
}

void TopBar::refresh()
{
	const bool live = obs_frontend_streaming_active();
	/* OBS keeps its Start button off from preparing until the stream is up
	   or has failed; Go live does the same, so a second click can't start
	   another stream. */
	const bool waiting = connecting();
	live_->setText(live ? text("Bar.EndStream") : waiting ? text("Bar.Connecting") : text("Bar.GoLive"));
	live_->setEnabled(!waiting);
	live_->setClock(live ? clock(liveClock_.isValid() ? liveClock_.elapsed() : 0) : QString());
	setOn(live_, "broadcast", live ? "live" : "");
	if (timer_.isActive())
		pace();

	/* YouTube's Set up / Start / Stop broadcast: shown, worded and enabled
	   just as OBS has its own button, which sits in the hidden Controls. */
	QPushButton *obsBroadcast = obsButton(obsBroadcast_, "broadcastButton");
	const bool showBroadcast = obsBroadcast && !obsBroadcast->isHidden();
	broadcast_->setVisible(showBroadcast);
	if (showBroadcast) {
		if (broadcast_->text() != obsBroadcast->text())
			broadcast_->setText(obsBroadcast->text());
		broadcast_->setEnabled(obsBroadcast->isEnabled());
	}

	const bool recording = obs_frontend_recording_active();
	const bool paused = recording && obs_frontend_recording_paused();
	const qint64 recordMs = recordBanked_ + (recordClock_.isValid() ? recordClock_.elapsed() : 0);
	record_->setText(recording ? text("Bar.StopRecord") : text("Bar.Record"));
	record_->setClock(recording ? clock(recordMs) : QString());
	setOn(record_, "rec", recording ? "live" : "");
	/* Paused: the red fill blinks. Only the look changes, so a screen reader
	   still hears "on" (and Pause says Resume). */
	const bool dark = paused && blinkDark_;
	if (record_->property("dark").toBool() != dark) {
		setStyleProp(record_, "dark", dark);
		record_->setIcon(icon("rec", dark || !recording ? church::kLive : QColor(Qt::white), 16));
	}
	/* OBS shows Pause only for formats that can pause; so does the bar. */
	QPushButton *obsPause = obsButton(obsPause_, "pauseRecordButton");
	pause_->setVisible(recording && (!obsPause || !obsPause->isHidden()));
	if (pause_->property("paused").toBool() != paused || pause_->property("paused").isNull()) {
		pause_->setProperty("paused", paused);
		/* Paused, it offers to resume recording: the red record dot. */
		pause_->setIcon(icon(paused ? "rec" : "pause", paused ? church::kLive : church::kIcon, 16));
	}
	const QString pauseLabel = paused ? text("Bar.Resume") : text("Bar.Pause");
	pause_->setToolTip(pauseLabel);
	pause_->setAccessibleName(pauseLabel);
	mark_->setVisible(live || recording);

	setOn(vcam_, "vcam", obs_frontend_virtualcam_active() ? "blue" : "");

	const bool replayReady = hasReplayBuffer();
	replay_->setEnabled(replayReady);
	replay_->setToolTip(replayReady ? QString() : text("Bar.ReplayOff"));
	const bool replaying = replayReady && obs_frontend_replay_buffer_active();
	setOn(replay_, "replay", replaying ? "yellow" : "");
	saveReplay_->setVisible(replaying);

	setOn(studio_, "studio", obs_frontend_preview_program_mode_active() ? "blue" : "");
	take_->setVisible(church::Screens::instance()->hidden() && obs_frontend_preview_program_mode_active());

	const QString layoutName = church::layoutPresetName(church::layoutPreset());
	if (layout_->text() != layoutName)
		layout_->setText(layoutName);
}

QPushButton *TopBar::obsButton(QPointer<QPushButton> &cache, const char *name)
{
	if (!cache) {
		auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
		cache = main ? main->findChild<QPushButton *>(QLatin1String(name)) : nullptr;
	}
	return cache;
}

bool TopBar::connecting()
{
	if (!ready_ || obs_frontend_streaming_active())
		return false;
	QPushButton *obs = obsButton(obsStream_, "streamButton");
	return obs && !obs->isEnabled();
}

void TopBar::toggleLive()
{
	QPushButton *obs = obsButton(obsStream_, "streamButton");
	/* With a stream delay OBS's button opens a menu instead of acting. */
	const bool viaObs = obs && !obs->menu();
	if (!obs_frontend_streaming_active()) {
		if (connecting())
			return;
		/* Straight away when all is well; a word first when it isn't. */
		if (!church::preflight(this))
			return;
		if (viaObs)
			obs->click();
		else
			obs_frontend_streaming_start();
		refresh();
		return;
	}
	/* Ending by accident cuts off everyone watching at home. OBS asks itself
	   when Warn before stopping is on; one question is enough. */
	const bool obsAsks = viaObs &&
			     config_get_bool(obs_frontend_get_user_config(), "BasicWindow", "WarnBeforeStoppingStream");
	if (!obsAsks &&
	    !church::confirm(this, text("Bar.ConfirmTitle"), text("Bar.ConfirmText"), text("Bar.EndStream")))
		return;
	if (viaObs)
		obs->click();
	else
		obs_frontend_streaming_stop();
}

void TopBar::toggleRecord()
{
	/* OBS's own button, so its checks and Warn before starting/stopping
	   recording apply. */
	if (QPushButton *obs = obsButton(obsRecord_, "recordButton")) {
		obs->click();
		return;
	}
	if (obs_frontend_recording_active())
		obs_frontend_recording_stop();
	else
		obs_frontend_recording_start();
}
