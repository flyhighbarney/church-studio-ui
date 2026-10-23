/*
Church Control: dark title bars on every OBS window.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

namespace church {

/* Adds Tools → Church Studio → Dark title bars (on by default). On Windows 11 each OBS
   window and dialog then gets a black title bar with light text, matching
   the Studio theme, instead of Windows' accent colour. It only asks Windows
   to colour the bar (DwmSetWindowAttribute); turning it off gives the
   windows their normal bar back. Nothing happens on other systems. */
void initTitleBars();
void shutdownTitleBars();

} // namespace church
