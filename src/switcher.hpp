/*
Church Control: the transition row under the screens in Studio Mode. One
slim blue Transition button (a yellow line runs along its foot while the
transition plays) and a line naming the transition and its duration;
clicking that line picks another.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QPushButton>
#include <QVariantAnimation>
#include <QWidget>

class TakeButton : public QPushButton {
	Q_OBJECT

public:
	explicit TakeButton(QWidget *parent = nullptr);
	void playProgress(int durationMs);

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	qreal progress_ = 0.0;
	QVariantAnimation animation_;
};

class Switcher : public QWidget {
	Q_OBJECT

public:
	/* The object name OBS's column is searched for, so it is added once. */
	static constexpr const char *kObjectName = "studioUiSwitcher";
	static constexpr int kButtonWidth = 150;

	explicit Switcher(QWidget *parent = nullptr);

	/* Runs the transition: the button, the T key and double-clicking a scene. */
	static void take();

private:
	void onFrontendEvent(int event);
	void updateInfo();
	void showMenu();

	TakeButton *take_;
	QPushButton *info_;
};
