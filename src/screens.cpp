/*
Studio UI: OBS's two screens step aside while a Multiview is open.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "screens.hpp"

#include "hub.hpp"
#include "multiview.hpp"
#include "options.hpp"

#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QEvent>
#include <QLayout>
#include <QMainWindow>
#include <QMenu>
#include <QWidget>

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>

#include <cstring>

namespace church {
namespace {

constexpr const char *kSection = "StudioUI";
constexpr const char *kKey = "ScreensFollowMultiview";

QMainWindow *mainWindow()
{
	return static_cast<QMainWindow *>(obs_frontend_get_main_window());
}

config_t *config()
{
	return obs_frontend_get_user_config();
}

/* Studio UI's Multiview panel on screen (docked and in front, floating, or
   in Quad's window), not minimised. */
bool panelOpen()
{
	QWidget *w = multiviewPanel();
	return w && w->isVisible() && !w->window()->isMinimized();
}

/* OBS's own Multiview projector (View → Multiview, windowed or full screen).
   OBS's projector windows are OBSProjector, titled in OBS's language as
   "Projector - Multiview" (OBSProjector::UpdateProjectorTitle); a scene
   projector reads "Projector - Scene: <name>", so the whole title is
   compared, not a word in it. */
QString multiviewTitle()
{
	return QString::fromUtf8(obs_frontend_get_locale_string("Projector.Title")) + QStringLiteral(" - ") +
	       QString::fromUtf8(obs_frontend_get_locale_string("Projector.Title.Multiview"));
}

bool projectorOpen()
{
	QString title;
	for (QWidget *w : QApplication::topLevelWidgets()) {
		if (!w->isVisible() || w->isMinimized() || strcmp(w->metaObject()->className(), "OBSProjector") != 0)
			continue;
		if (title.isEmpty())
			title = multiviewTitle();
		if (w->windowTitle() == title)
			return true;
	}
	return false;
}

} // namespace

Screens *Screens::instance()
{
	static auto *screens = new Screens();
	return screens;
}

Screens::Screens()
{
	config_set_default_bool(config(), kSection, kKey, true);
	/* Once a second, as cheap as a few flag reads. A Multiview opened or
	   closed shows in at most that. */
	timer_.setInterval(1000);
	connect(&timer_, &QTimer::timeout, this, &Screens::check);
	connect(Hub::instance(), &Hub::frontendEvent, this, [this](int event) {
		if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING) {
			timer_.start();
			check();
		} else if (event == OBS_FRONTEND_EVENT_EXIT) {
			quitting_ = true;
			timer_.stop();
			apply(false, true);
		}
	});
	/* OBS saves its docks (and Studio UI its layout) before it sends EXIT,
	   so the screens come back as the main window is asked to close. If the
	   close is cancelled, the next check hides them again. */
	mainWindow()->installEventFilter(this);
}

bool Screens::eventFilter(QObject *watched, QEvent *event)
{
	if (event->type() == QEvent::Close && watched == mainWindow())
		apply(false, true);
	return QObject::eventFilter(watched, event);
}

bool Screens::followMultiview() const
{
	return config_get_bool(config(), kSection, kKey);
}

void Screens::setFollowMultiview(bool on)
{
	config_set_bool(config(), kSection, kKey, on);
	config_save_safe(config(), "tmp", nullptr);
	check();
}

void Screens::check()
{
	/* Not while a modal dialog runs: OBS's "really quit?" question comes
	   after the screens were brought back for the close. */
	if (quitting_ || QApplication::activeModalWidget())
		return;
	apply(followMultiview() && (panelOpen() || projectorOpen()));
}

void Screens::apply(bool hide, bool now)
{
	if (hide == hidden_)
		return;
	QMainWindow *main = mainWindow();
	QWidget *central = main->centralWidget();
	if (!central)
		return;
	if (hide) {
		sizes_.clear();
		for (QDockWidget *d : main->findChildren<QDockWidget *>()) {
			if (!d->isVisible() || d->isFloating())
				continue;
			const Qt::DockWidgetArea area = main->dockWidgetArea(d);
			const bool across = area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea;
			sizes_.push_back({d, across, across ? d->width() : d->height()});
		}
	}
	/* Only shown or hidden: OBS keeps drawing its program as always, and the
	   stream and recording never depend on these screens. */
	central->setVisible(!hide);
	hidden_ = hide;
	if (!hide && !sizes_.empty()) {
		auto sizes = std::move(sizes_);
		sizes_.clear();
		auto restore = [main, sizes]() {
			for (bool across : {true, false}) {
				QList<QDockWidget *> docks;
				QList<int> values;
				for (const DockSize &s : sizes)
					if (s.dock && s.across == across && s.dock->isVisible() && !s.dock->isFloating()) {
						docks << s.dock.data();
						values << s.size;
					}
				if (!docks.isEmpty())
					main->resizeDocks(docks, values, across ? Qt::Horizontal : Qt::Vertical);
			}
		};
		if (now) {
			/* Closing: OBS saves the docks right after, so lay out now. */
			if (main->layout())
				main->layout()->activate();
			restore();
			if (main->layout())
				main->layout()->activate();
		} else {
			/* Once the window has laid the screens out again. */
			QTimer::singleShot(0, main, restore);
		}
	}
	blog(LOG_INFO, "[studio-ui] screens %s (Multiview %s)", hide ? "hidden" : "shown", hide ? "open" : "closed");
	emit hiddenChanged(hide);
}

void initScreens()
{
	Screens *screens = Screens::instance();
	QAction *action = churchMenu()->addAction(obs_module_text("Screens.Menu"));
	action->setCheckable(true);
	action->setChecked(screens->followMultiview());
	QObject::connect(action, &QAction::toggled, screens, [screens](bool on) { screens->setFollowMultiview(on); });
}

} // namespace church
