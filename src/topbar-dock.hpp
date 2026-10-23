/*
Church Control: the top bar. Stream health, Go live, Record, Pause, Mark,
Virtual camera, Replay buffer, Mixer, Studio mode and Settings in one row.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QElapsedTimer>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

/* A bar button with a running clock after its label. The clock is painted,
   not part of the text, so the button's accessible name doesn't change every
   second, and its digits are tabular, so the width holds still. */
class ClockButton : public QPushButton {
public:
	using QPushButton::QPushButton;
	/* Empty hides the clock. */
	void setClock(const QString &clock);
	QSize sizeHint() const override;

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	QFont clockFont() const;
	int clockRoom() const;

	QString clock_;
};

class TopBar : public QWidget {
	Q_OBJECT

public:
	explicit TopBar(QWidget *parent = nullptr);

private:
	void onFrontendEvent(int event);
	void refresh();
	void tick();
	/* Once a second while a clock runs (streaming, recording), else a slow
	   check for what OBS sends no event about (replay buffer turned on in
	   Settings). Every state change also arrives as an event. */
	void pace();
	void toggleLive();
	void toggleRecord();
	void showMarkMenu();
	void showLayoutMenu();
	void refreshMark();
	/* OBS's own button in its (hidden) Controls panel, found once. Going
	   through it keeps all of OBS's checks before a start or stop: no stream
	   key offers Settings, no sources asks, Warn before starting/stopping. */
	QPushButton *obsButton(QPointer<QPushButton> &cache, const char *name);
	bool connecting();

	QPushButton *health_;
	ClockButton *live_;
	/* OBS's YouTube broadcast button (Set up / Start / Stop broadcast),
	   mirrored while OBS shows it. */
	QPushButton *broadcast_;
	ClockButton *record_;
	QPushButton *pause_;
	/* Only while the replay buffer runs. */
	QPushButton *saveReplay_;
	QPushButton *mark_;
	QPushButton *layout_;
	QPushButton *mixer_;
	QPushButton *console_;
	QPushButton *vcam_;
	QPushButton *replay_;
	QPushButton *studio_;
	QPushButton *take_;
	QPushButton *settings_;
	/* Shown only while the setup is locked; a click asks for the PIN. */
	QPushButton *lock_;
	QPointer<QPushButton> obsStream_;
	QPointer<QPushButton> obsRecord_;
	QPointer<QPushButton> obsPause_;
	QPointer<QPushButton> obsBroadcast_;
	QTimer timer_;
	QElapsedTimer liveClock_;
	/* Recording time leaves out paused stretches. */
	QElapsedTimer recordClock_;
	qint64 recordBanked_ = 0;
	/* While recording is paused Record blinks, as OBS's status bar dot does:
	   each tick of the 1 s timer flips it between red and dark. */
	bool blinkDark_ = false;
	bool ready_ = false;
};
