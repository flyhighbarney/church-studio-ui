/*
Church Control: Scenes panel as a wall of shots, the way Wirecast shows
them. A live picture of each scene, its name, its 1–9 key, and an outline
for its state: blue in Preview, red for what goes out ("Live": outlined,
filled while streaming).
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QFrame>
#include <QGridLayout>
#include <QHash>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

#include <obs.h>

#include <vector>

class QMenu;
class Thumbnailer;

class SceneTile : public QFrame {
	Q_OBJECT

public:
	/* Cards fill the row, each at least this wide (the design's
	   minmax(170px, 1fr)). */
	static constexpr int kMinWidth = 150;

	SceneTile(const QString &uuid, int index, const QString &name, const QColor &colour, QWidget *parent = nullptr);

	const QString &uuid() const { return uuid_; }
	void setState(bool preview, bool program, bool live, bool studioMode);
	void setThumbnail(const QImage &image);
	/* The scene's group colour, shown in the swatch by its name. */
	void setColour(const QColor &colour);
	/* Sets the card's width; the picture keeps 16:9 inside it. */
	void setTileWidth(int width);

signals:
	void picked(const QString &uuid);
	void doubleClicked(const QString &uuid);
	void menuRequested(const QString &uuid, const QPoint &globalPos);
	void colourRequested(const QString &uuid, const QPoint &globalPos);

protected:
	void mouseReleaseEvent(QMouseEvent *event) override;
	void mouseDoubleClickEvent(QMouseEvent *event) override;
	void contextMenuEvent(QContextMenuEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	void paintEvent(QPaintEvent *event) override;

private:
	QString uuid_;
	QLabel *thumb_;
	QLabel *tag_;
	QPushButton *swatch_;
	QFrame *bar_;
	QString name_;
	int stateKey_ = -1;
};

class ScenesDock : public QWidget {
	Q_OBJECT

public:
	explicit ScenesDock(QWidget *parent = nullptr);

	/* The scene with this 0-based position in OBS's scene list: Preview in
	   Studio Mode, otherwise straight to Program. Used by the 1–9 keys. */
	static void pick(int index);
	static void pickUuid(const QString &uuid);

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	void onFrontendEvent(int event);
	/* Hidden panel or minimised OBS: no refreshes, no thumbnails. Work
	   skipped meanwhile is done once it shows again. */
	bool idle() const;
	void updateIdle();
	void updateBusy();
	void refresh();
	void updateStates();
	void placeTiles();
	void addScene();
	/* The scene the − button removes: Preview in Studio Mode, else the
	   current one. Returns a new reference. */
	static obs_source_t *removeTarget();
	void removeScene(obs_source_t *target);
	void showMenu(const QString &uuid, const QPoint &globalPos);
	/* Fills a menu with the group colours for one scene. */
	void addColourActions(QMenu *menu, const QString &uuid);
	void setColour(const QString &uuid, const QColor &colour);

	QWidget *grid_;
	QGridLayout *gridLayout_;
	QWidget *viewport_ = nullptr;
	QPushButton *remove_;
	std::vector<SceneTile *> tiles_;
	QHash<QString, SceneTile *> byUuid_;
	QString signature_;
	int columns_ = 0;
	QTimer timer_;
	Thumbnailer *thumbnailer_;
	bool ready_ = false;
	bool dirty_ = false;
};
