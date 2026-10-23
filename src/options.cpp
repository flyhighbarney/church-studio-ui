/*
Studio UI: Tools → Studio, the one submenu that holds the plugin's Tools items.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "options.hpp"

#include <QAction>
#include <QMainWindow>
#include <QMenu>

#include <obs-frontend-api.h>
#include <obs-module.h>

namespace church {

QMenu *churchMenu()
{
	static QMenu *menu = nullptr;
	if (!menu) {
		auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
		auto *studio = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction(obs_module_text("Options.Menu")));
		menu = new QMenu(main);
		studio->setMenu(menu);
	}
	return menu;
}

} // namespace church
