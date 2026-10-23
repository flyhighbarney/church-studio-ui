/*
Studio UI: OBS's two screens (Preview and Live) step aside while a Multiview
is open, either Studio UI's Multiview panel or OBS's own Multiview projector.
The Multiview already shows every scene, the Preview and Live, so the main
window keeps only what is worked with: Scenes, Sources and the mixers.
Closing the Multiview brings the screens back.

Tools → Studio → "Hide the screens while Multiview is open" (default on,
config StudioUI/ScreensFollowMultiview). In Studio Mode the Transition row
goes with the screens, so the top bar shows a Take button meanwhile.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>

#include <vector>

class QDockWidget;

namespace church {

class Screens : public QObject {
	Q_OBJECT

public:
	static Screens *instance();
	/* The screens are hidden now (a Multiview is open and the option on). */
	bool hidden() const { return hidden_; }
	bool followMultiview() const;
	void setFollowMultiview(bool on);

signals:
	void hiddenChanged(bool hidden);

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	Screens();
	void check();
	/* now: resize the docks back at once (closing), not after a layout pass. */
	void apply(bool hide, bool now = false);

	QTimer timer_;
	bool hidden_ = false;
	bool quitting_ = false;
	/* Each docked panel's size when the screens went, so they come back at
	   the size they had (the panels grow into their place meanwhile). */
	struct DockSize {
		QPointer<QDockWidget> dock;
		bool across; /* left or right: its width; top or bottom: its height */
		int size;
	};
	std::vector<DockSize> sizes_;
};

void initScreens();

} // namespace church
