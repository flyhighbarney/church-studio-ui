/*
Church Control: the Audio Mixer in a window of its own, opened from the top
bar, with a loudness meter for what goes out and one-click broadcast sound.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QElapsedTimer>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

class QDockWidget;

namespace church {

/* A bar from -48 to 0 LUFS: the short-term loudness as the fill, coloured
   by zone, the target zone behind it and a thin line for the momentary. */
class LoudnessMeter : public QWidget {
public:
	explicit LoudnessMeter(QWidget *parent = nullptr);
	void setLevels(float shortTerm, float momentary);
	QSize sizeHint() const override { return {240, 14}; }

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	float shortTerm_ = -120.0f;
	float momentary_ = -120.0f;
};

/* "Going out": the meter, a word on the level and the Broadcast sound
   button. Reads the audio watch ten times a second while it is on screen. */
class LoudnessStrip : public QWidget {
	Q_OBJECT

public:
	explicit LoudnessStrip(QWidget *parent = nullptr);

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	void tick();

	LoudnessMeter *meter_;
	QLabel *status_;
	QLabel *numbers_;
	QTimer timer_;
	uint32_t clips_ = 0;
	QElapsedTimer sinceClip_;
};

/* The Audio Mixer panel (a window until docked, panel-docks.*). While the
   Studio layout is on, it replaces OBS's own mixer
   dock: the same sources as Console strips (mixer-strips.*), with Hide,
   Unhide all and Advanced Audio Properties on right-click; Docks → Mixer
   opens the window. */
class MixerWindow : public QWidget {
	Q_OBJECT

public:
	static MixerWindow *instance();

	bool isOpen() const { return isVisible(); }
	void setOpen(bool open);
	/* On: hides OBS's mixer dock, this window stands in. Off: shows it again. */
	void adopt(bool on);
	bool adopted() const { return adopted_; }

signals:
	void openChanged(bool open);

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	explicit MixerWindow(QWidget *parent);
	void remember();

	QPointer<QDockWidget> dock_;
	bool adopted_ = false;
	bool quitting_ = false;
};

/* Adds (or removes) noise suppression, a compressor and a limiter, OBS's
   own filters, on one mic. */
void showBroadcastSound(QWidget *parent);

void initMixerWindow();

} // namespace church
