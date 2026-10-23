/*
Church Control: the Multiview panel, laid out as OBS's own Multiview is
(Settings → General → Multiview): Preview and Live with 8, 18 or 24 scenes
beside them, or scenes only (4, 9, 16 or 25), names and safe areas as set
there, and scenes marked "Hide in Multiview" left out. Drawn in the Console's
look: each picture is a card with its name, outlined blue in Preview and red
Live. Click a scene for Preview (when OBS's "click to switch" is on),
double-click to take it Live. Each picture is an OBS display of its own,
drawn only while the panel is on screen.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QFrame>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <obs.hpp>

#include <atomic>
#include <mutex>
#include <vector>

class QGridLayout;
class QLabel;

namespace church {

/* One OBS picture in a native child window: the program output, or a
   source (which can change, for Preview). */
class SceneDisplay : public QWidget {
	Q_OBJECT

public:
	enum class Kind { Program, Source };
	SceneDisplay(Kind kind, QWidget *parent);
	~SceneDisplay() override;
	void setSource(obs_source_t *source);
	/* Fit the source's own size, not the canvas (a single source shown alone). */
	void setFitToSource(bool fit) { fitToSource_ = fit; }
	/* OBS's safe-area guides over the picture, as its Multiview draws them. */
	void setSafeAreas(bool on) { safeAreas_ = on; }
	QPaintEngine *paintEngine() const override { return nullptr; }

signals:
	void clicked();
	void doubleClicked();

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void paintEvent(QPaintEvent *) override {}
	void mouseReleaseEvent(QMouseEvent *event) override;
	void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
	/* Graphics thread. */
	static void draw(void *param, uint32_t cx, uint32_t cy);
	void create();
	/* Draws only while it is on screen and OBS isn't minimised. */
	void enable();

	Kind kind_;
	bool fitToSource_ = false;
	std::atomic<bool> safeAreas_ = false;
	obs_display_t *display_ = nullptr;
	/* The safe-area guides in a 1×1 square, made on the first draw that
	   needs them (graphics thread), then scaled to the picture. */
	gs_vertbuffer_t *safeLines_[6] = {};
	std::mutex mutex_;
	OBSWeakSource source_;
};

/* A picture card: the picture, then its name (or a tag for Preview / Live). */
class MultiviewTile : public QFrame {
	Q_OBJECT

public:
	MultiviewTile(SceneDisplay::Kind kind, obs_source_t *scene, QWidget *parent);
	obs_source_t *scene() const { return scene_; }
	SceneDisplay *display() const { return display_; }
	void setState(bool preview, bool program, bool live);
	void setName(const QString &name);
	void setNameShown(bool shown);
	void setPictureWidth(int width);
	/* Preview and Live wear a tag instead of a scene name. */
	void setTag(const QString &text, const char *kind);

private:
	OBSSource scene_;
	SceneDisplay *display_;
	QLabel *name_;
	QString stateKey_;
};

class Multiview : public QWidget {
	Q_OBJECT

public:
	explicit Multiview(QWidget *parent);

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;

private:
	/* OBS's Multiview settings, as last read. */
	struct Settings {
		int layout = 0;
		bool names = true;
		bool areas = true;
		bool mouse = true;
		bool operator==(const Settings &o) const
		{
			return layout == o.layout && names == o.names && areas == o.areas && mouse == o.mouse;
		}
	};
	static Settings readSettings();

	void rebuild();
	void place();
	void updateStates();
	void clear();

	QWidget *root_;
	QWidget *area_;
	QGridLayout *grid_;
	MultiviewTile *preview_ = nullptr;
	MultiviewTile *program_ = nullptr;
	std::vector<MultiviewTile *> tiles_;
	Settings settings_;
	QTimer settingsTimer_;
};

void initMultiview();
/* The Multiview panel's content (wherever it is: docked, floating, Quad). */
QWidget *multiviewPanel();

} // namespace church
