/*
Church Control: the Mixing Console, the Audio Mixer and the Multiview as
OBS panels.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "panel-docks.hpp"

#include "church-style.hpp"
#include "hub.hpp"
#include "panel-group.hpp"
#include "protection.hpp"

#include <QAction>
#include <QDockWidget>
#include <QMainWindow>
#include <QTimer>

#include <obs-frontend-api.h>
#include <util/config-file.h>

#include <cstring>

namespace church {
namespace {

constexpr const char *kSection = "StudioUI";

QMainWindow *mainWindow()
{
	return static_cast<QMainWindow *>(obs_frontend_get_main_window());
}

bool studioLayoutOn()
{
	const char *value = config_get_string(obs_frontend_get_user_config(), kSection, "StudioLayout");
	return value && strcmp(value, "on") == 0;
}

void applyFeatures(QDockWidget *dock)
{
	const bool locked = Protection::instance()->locked();
	/* Locked: a docked panel stays where it is; a floating one can still be
	   moved about as a window but not docked. */
	QDockWidget::DockWidgetFeatures features = QDockWidget::DockWidgetClosable;
	if (!locked || dock->isFloating())
		features |= QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable;
	if (dock->features() != features)
		dock->setFeatures(features);
	dock->setAllowedAreas(locked ? Qt::NoDockWidgetArea : Qt::AllDockWidgetAreas);
}

} // namespace

QDockWidget *panelDock(const char *id)
{
	return mainWindow()->findChild<QDockWidget *>(QString::fromLatin1(id));
}

QDockWidget *addPanelDock(const char *id, const char *titleKey, QWidget *content)
{
	obs_frontend_add_dock_by_id(id, obs_module_text(titleKey), content);
	QDockWidget *dock = panelDock(id);
	if (dock) {
		QObject::connect(dock, &QDockWidget::topLevelChanged, dock, [dock](bool) {
			if (studioLayoutOn())
				applyFeatures(dock);
		});
		if (studioLayoutOn())
			applyFeatures(dock);
		/* Shown once by anything (a layout docking it, OBS restoring it), it
		   has a place: showPanel never floats it as a first open after that. */
		const QByteArray placedKey = QByteArray(id) + "-placed";
		QObject::connect(dock, &QDockWidget::visibilityChanged, dock, [placedKey](bool visible) {
			if (visible && !config_get_bool(obs_frontend_get_user_config(), kSection, placedKey.constData()))
				config_set_bool(obs_frontend_get_user_config(), kSection, placedKey.constData(), true);
		});
	}
	return dock;
}

void showPanel(const char *id, bool open, QSize firstSize)
{
	QDockWidget *dock = panelDock(id);
	if (!dock)
		return;
	/* In Quad the panel lives in one of Quad's windows. */
	if (panelInQuadWindow(id)) {
		showPanelWindow(id, open);
		return;
	}
	if (!open) {
		dock->setVisible(false);
		return;
	}
	const QByteArray placedKey = QByteArray(id) + "-placed";
	if (!config_get_bool(obs_frontend_get_user_config(), kSection, placedKey.constData())) {
		/* First time: a window of its own beside OBS's top left. */
		config_set_bool(obs_frontend_get_user_config(), kSection, placedKey.constData(), true);
		dock->setFloating(true);
		dock->resize(firstSize);
		const QRect main = mainWindow()->frameGeometry();
		dock->move(main.left() + 60, main.top() + 60);
	}
	dock->setVisible(true);
	dock->raise();
	if (dock->isFloating())
		dock->activateWindow();
}

void keepPanelsMovable()
{
	/* With the Studio layout on, every panel can be dragged elsewhere in
	   OBS, floated or closed (picking the layout again brings it back): the
	   layout is a starting point, and there is room for a browser dock (the
	   YouTube chat, say). The volunteer lock keeps docked panels where they
	   are. Off, OBS's own Lock Docks decides. */
	if (!studioLayoutOn())
		return;
	for (QDockWidget *dock : mainWindow()->findChildren<QDockWidget *>()) {
		if (dock->objectName().isEmpty())
			continue;
		applyFeatures(dock);
	}
}

void initPanelDocks()
{
	/* OBS's Lock Docks sets every dock's features in its own handler, which
	   runs first; ours puts the panels' back right after. */
	if (QAction *lock = mainWindow()->findChild<QAction *>(QStringLiteral("lockDocks")))
		QObject::connect(lock, &QAction::toggled, lock, []() { QTimer::singleShot(0, keepPanelsMovable); });
	QObject::connect(Protection::instance(), &Protection::lockChanged, Protection::instance(),
			 [](bool) { keepPanelsMovable(); });
	QObject::connect(Hub::instance(), &Hub::frontendEvent, Hub::instance(), [](int event) {
		if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING)
			keepPanelsMovable();
	});
}

} // namespace church
