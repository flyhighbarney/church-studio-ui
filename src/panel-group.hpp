/*
Church Control: the layouts' windows. Split and Quad tile the screen with
real windows (a Windows title bar each, so they snap, and any one can be
closed to make room for something else). Panels that belong together stay
together: "Scenes · Sources" holds the two side by side; "Audio Mixer ·
Console" holds the Audio Mixer over the Mixing Console; "Multiview" holds
the Multiview. They borrow the panels' contents from their docks and give
them back when a layout docks them again (or the Studio layout is turned
off).
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QByteArray>
#include <QRect>

#include <initializer_list>

namespace church {

enum class LayoutWindow { Pair, Sound, Multiview };

/* These windows take their panels (their docks stay hidden); the others
   give theirs back. */
void usePanelWindows(std::initializer_list<LayoutWindow> windows);
/* Every panel back in its dock; the windows go. */
void ungroupPanels();
bool panelsGrouped();
/* True while this dock's panel sits in one of the windows. */
bool panelInQuadWindow(const char *dockId);
/* That panel's window: shown (and raised) or hidden. */
void showPanelWindow(const char *dockId, bool open);

void placeLayoutWindow(LayoutWindow which, const QRect &frame);
/* The windows in use, shown again (one closed to make room comes back). */
void showLayoutWindows();
/* Where the windows are, to keep with a preset, and to put back. */
QByteArray layoutWindowsGeometry();
void restoreLayoutWindowsGeometry(const QByteArray &geometry);

} // namespace church
