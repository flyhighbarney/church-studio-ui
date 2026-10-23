/*
Studio UI: Tools → Studio, the one submenu that holds all of the plugin's
Tools items.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

class QMenu;

namespace church {

/* Tools → Studio: made on first use, so each part adds its items in the
   order the plugin starts them (layout, scene keys, title bars). */
QMenu *churchMenu();

} // namespace church
