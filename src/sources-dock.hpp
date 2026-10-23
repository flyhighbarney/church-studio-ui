/*
Church Control: Sources panel. Each source with its type, name, eye and lock;
the picked one also shows Filters and Properties and opens up to show its
main setting (camera, microphone, file, address…) right there, so OBS's
Properties / Filters bar under the screens isn't needed.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QFrame>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <obs.h>

#include <cstdint>

class SourceRow : public QFrame {
	Q_OBJECT

public:
	SourceRow(int64_t id, QWidget *parent = nullptr);
	int64_t id() const { return id_; }

signals:
	void picked(int64_t id);
	void opened(int64_t id);
	void menuRequested(int64_t id, const QPoint &globalPos);

protected:
	void mousePressEvent(QMouseEvent *event) override;
	void mouseDoubleClickEvent(QMouseEvent *event) override;
	void contextMenuEvent(QContextMenuEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	void paintEvent(QPaintEvent *event) override;

private:
	int64_t id_;
};

class SignalWatch;

class SourcesDock : public QWidget {
	Q_OBJECT

public:
	explicit SourcesDock(QWidget *parent = nullptr);

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	void onFrontendEvent(int event);
	/* Hidden panel or minimised OBS: no refreshes. Skipped work is done once
	   it shows again. */
	bool idle() const;
	void updateIdle();
	void refresh(bool force = false);
	QWidget *buildDetail(obs_source_t *source);

	/* Actions on one item of the scene being worked on. */
	void pick(int64_t id);
	void toggleVisible(int64_t id);
	void toggleLocked(int64_t id);
	void openProperties(int64_t id);
	void openFilters(int64_t id);
	void showMenu(int64_t id, const QPoint &globalPos);
	void rename(int64_t id);
	void move(int64_t id, enum obs_order_movement movement);
	void remove(int64_t id);
	int64_t selectedId() const;

	QVBoxLayout *rows_;
	QWidget *list_;
	QPushButton *add_;
	QPushButton *remove_;
	QPushButton *properties_;
	QPushButton *up_;
	QPushButton *down_;
	QString signature_;
	QTimer timer_;
	bool ready_ = false;
	bool dirty_ = false;
	/* The working scene's item signals, and the picked source's "update". */
	SignalWatch *sceneWatch_;
	SignalWatch *detailWatch_;
	/* The picked source's setting row, kept across rebuilds while the same
	   source stays picked and nothing changed its settings. */
	QPointer<QWidget> detail_;
	QString detailUuid_;
	bool detailStale_ = true;
};
