/*
Church Control: a look at one source, over OBS's Preview screen.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "source-look.hpp"

#include "church-style.hpp"
#include "hub.hpp"
#include "multiview.hpp"

#include <QEvent>
#include <QLabel>
#include <QMainWindow>
#include <QPointer>
#include <QShortcut>

#include <obs-frontend-api.h>
#include <obs.hpp>

namespace church {
namespace {

QMainWindow *mainWindow()
{
	return static_cast<QMainWindow *>(obs_frontend_get_main_window());
}

/* OBS's Preview screen (OBSBasic.ui "preview"): Studio Mode's left screen,
   else the one screen. */
QWidget *previewWidget()
{
	return mainWindow()->findChild<QWidget *>(QStringLiteral("preview"));
}

bool hasPicture(obs_source_t *source)
{
	return source && (obs_source_get_output_flags(source) & OBS_SOURCE_VIDEO);
}

class SourceLook : public QObject {
public:
	static SourceLook *instance()
	{
		static QPointer<SourceLook> look;
		if (!look)
			look = new SourceLook(mainWindow());
		return look;
	}

	void toggle(obs_source_t *source)
	{
		if (!hasPicture(source) || source == shown_.Get()) {
			close();
			return;
		}
		QWidget *preview = previewWidget();
		if (!preview || !preview->isVisible()) {
			close();
			return;
		}
		if (!display_ || display_->parentWidget() != preview->parentWidget())
			build(preview);
		close();
		shown_ = source;
		/* Drawn on its own, so make sure it plays (a video in a hidden scene). */
		obs_source_inc_showing(source);
		display_->setSource(source);
		tag_->setText(text("Look.Tag").arg(QString::fromUtf8(obs_source_get_name(source))));
		tag_->adjustSize();
		place();
		display_->show();
		display_->raise();
		tag_->show();
		tag_->raise();
		escape_->setEnabled(true);
	}

	void close()
	{
		if (shown_) {
			obs_source_dec_showing(shown_);
			shown_ = nullptr;
		}
		if (display_) {
			display_->hide();
			display_->setSource(nullptr);
		}
		if (tag_)
			tag_->hide();
		if (escape_)
			escape_->setEnabled(false);
	}

protected:
	bool eventFilter(QObject *, QEvent *event) override
	{
		switch (event->type()) {
		case QEvent::Move:
		case QEvent::Resize:
			if (shown_)
				place();
			break;
		case QEvent::Hide:
			close();
			break;
		default:
			break;
		}
		return false;
	}

private:
	explicit SourceLook(QObject *parent) : QObject(parent)
	{
		escape_ = new QShortcut(QKeySequence(Qt::Key_Escape), mainWindow());
		escape_->setContext(Qt::WindowShortcut);
		escape_->setEnabled(false);
		connect(escape_, &QShortcut::activated, this, [this]() { close(); });
		connect(Hub::instance(), &Hub::frontendEvent, this, [this](int event) {
			switch (event) {
			case OBS_FRONTEND_EVENT_SCENE_CHANGED:
			case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
			case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
			case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
			case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING:
			case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
			case OBS_FRONTEND_EVENT_EXIT:
				close();
				break;
			default:
				break;
			}
		});
	}

	/* Native windows over OBS's (native) preview: Qt's own widgets would be
	   drawn under it. */
	void build(QWidget *preview)
	{
		delete display_;
		delete tag_;
		if (watched_)
			watched_->removeEventFilter(this);
		QWidget *holder = preview->parentWidget();
		display_ = new SceneDisplay(SceneDisplay::Kind::Source, holder);
		display_->setFitToSource(true);
		display_->setToolTip(text("Look.Tip"));
		connect(display_, &SceneDisplay::clicked, this, [this]() { close(); });
		tag_ = new QLabel(holder);
		tag_->setAttribute(Qt::WA_NativeWindow);
		tag_->setStyleSheet(themed(QStringLiteral("QLabel { background: @blue; color: @ink; font-size: @tBody; "
							  "font-weight: 600; padding: 2px 8px; border-radius: 0px; }")));
		preview->installEventFilter(this);
		watched_ = preview;
	}

	void place()
	{
		if (!watched_ || !display_)
			return;
		display_->setGeometry(watched_->geometry());
		tag_->move(watched_->geometry().topLeft() + QPoint(8, 8));
	}

	QPointer<SceneDisplay> display_;
	QPointer<QLabel> tag_;
	QPointer<QWidget> watched_;
	QPointer<QShortcut> escape_;
	OBSSource shown_;
};

} // namespace

void toggleSourceLook(obs_source_t *source)
{
	SourceLook::instance()->toggle(source);
}

void closeSourceLook()
{
	SourceLook::instance()->close();
}

} // namespace church
