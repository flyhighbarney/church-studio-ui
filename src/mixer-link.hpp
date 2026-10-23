/*
Studio UI: the link to the Studio Mixer plugin (the DAW-style mixing console,
a plugin of its own). The top bar's Sound desk button and the layouts open
and start it through OBS's global procedures, so Studio UI works without it:
then the button is hidden and the layouts leave its place to the Audio Mixer.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QObject>
#include <QPointer>

#include <obs.h>

class QDockWidget;

namespace church {

class MixerLink : public QObject {
	Q_OBJECT

public:
	static MixerLink *instance();

	/* The Studio Mixer plugin is loaded. */
	bool available() const;
	bool isOpen() const;
	void setOpen(bool open);
	/* Starts its engine for this collection (a layout shows it). */
	void ensureRunning();
	/* Listen on one of its outputs, through the mixer's own checks and route.
	   Returns whether Listen is on afterwards. */
	bool requestListen(obs_source_t *out, bool on);
	/* Whether an output's Listen is on: -1 if the mixer doesn't know `out`. */
	int listening(obs_source_t *out) const;

signals:
	void openChanged(bool open);

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	MixerLink();
	void watchDock();

	QPointer<QDockWidget> dock_;
	QPointer<QWidget> content_;
};

} // namespace church
