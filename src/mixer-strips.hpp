/*
Church Control: the Audio Mixer's strips, in the Mixing Console's look. One
strip per audio source OBS's own mixer would show (active and not hidden):
OBS's volume, mute and monitoring on a Console fader and round buttons, a
meter, and the source's Filters and Properties.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QFrame>
#include <QTimer>

#include <obs.h>

#include <atomic>
#include <vector>

class QBoxLayout;
class QScrollArea;
class QLabel;
class QPushButton;

namespace church {

namespace console {
class Fader;
}

class SourceStrip : public QFrame {
	Q_OBJECT

public:
	/* `flat`: one row with the fader lying down; else an upright strip. */
	SourceStrip(obs_source_t *source, bool flat, QWidget *parent);
	~SourceStrip() override;
	obs_source_t *source() const { return source_; }
	/* Every frame: the meter. With `sync`: the values OBS may have changed
	   elsewhere (its Advanced Audio Properties, a hotkey, a rename). */
	void tick(bool sync);

protected:
	void contextMenuEvent(QContextMenuEvent *event) override;

private:
	/* Audio thread: keeps each side's highest peak (dB) until the UI reads it. */
	static void levels(void *param, const float magnitude[MAX_AUDIO_CHANNELS], const float peak[MAX_AUDIO_CHANNELS],
			   const float inputPeak[MAX_AUDIO_CHANNELS]);

	obs_source_t *source_;
	obs_volmeter_t *meter_;
	std::atomic<float> peak_[2];
	console::Fader *fader_;
	QLabel *name_;
	QLabel *db_;
	QPushButton *mute_;
	QPushButton *monitor_;
};

class MixerStrips : public QFrame {
	Q_OBJECT

public:
	explicit MixerStrips(QWidget *parent);

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void contextMenuEvent(QContextMenuEvent *event) override;

private:
	void tick();
	/* Matches the strips to the sources OBS's mixer shows, keeping the ones
	   that stay (so their meters don't jump). */
	void refreshList();

	QTimer timer_;
	QScrollArea *scroll_;
	QBoxLayout *row_;
	bool flat_ = false;
	QLabel *empty_;
	std::vector<SourceStrip *> strips_;
	int ticks_ = 0;
};

/* OBS's Advanced Audio Properties, and putting back every source hidden from
   the mixer: the mixer menu's own actions. */
void openAdvancedAudio();
void unhideAllInMixer();

} // namespace church
