/*
Studio UI: Church Studio's interface for any OBS: a top bar, scene cards,
Sources with their main setting inline, five layouts, a Multiview panel and
the Audio Mixer as console strips. It only adds panels and a layout; OBS
itself, its settings, YouTube login and NDI are left as they are. The
mixing console is a plugin of its own (Studio Mixer).
Copyright (C) 2026 Glad Tidings Media

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>

#include "audio-watch.hpp"
#include "chapters.hpp"
#include "church-style.hpp"
#include "health.hpp"
#include "hub.hpp"
#include "layout.hpp"
#include "mixer-link.hpp"
#include "mixer-window.hpp"
#include "multiview.hpp"
#include "panel-docks.hpp"
#include "protection.hpp"
#include "scenes-dock.hpp"
#include "screens.hpp"
#include "sources-dock.hpp"
#include "titlebars.hpp"
#include "topbar-dock.hpp"

#include <QMainWindow>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return obs_module_text("Description");
}

bool obs_module_load(void)
{
	/* Church Studio's Church Control already is this interface: two would
	   restyle the same window. OBS loads it first (plugins load by name). */
	if (obs_get_module("church-control")) {
		obs_log(LOG_WARNING, "not loaded: Church Studio (church-control) is installed and has this interface");
		return false;
	}
	Hub::instance()->start();
	church::loadFonts();
	church::installPointer();

	/* OBS owns the docks once added and saves where the user put them. They
	   start hidden; the Studio layout places and shows them. */
	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	/* The top bar is not a dock: the Studio layout puts it in the menu row. */
	auto *topBar = new TopBar(main);
	topBar->hide();
	obs_frontend_add_dock_by_id("studio-ui-scenes", obs_module_text("Dock.Scenes"), new ScenesDock(main));
	obs_frontend_add_dock_by_id("studio-ui-sources", obs_module_text("Dock.Sources"), new SourcesDock(main));

	church::Health::instance();
	church::initMixerWindow();
	church::initMultiview();
	church::initPanelDocks();
	church::initChapters();
	church::initLayout();
	church::initScreens();
	church::initTitleBars();
	church::MixerLink::instance();

	obs_log(LOG_INFO, "plugin loaded (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	church::AudioWatch::instance().stop();
	church::shutdownChapters();
	church::shutdownTitleBars();
	church::shutdownLayout();
	Hub::instance()->stop();
	obs_log(LOG_INFO, "plugin unloaded");
}
