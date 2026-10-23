/*
Church Control: the Mixing Console, the Audio Mixer and the Multiview as
OBS panels. Each opens as a window of its own the first time; dragged by its
title onto an edge of OBS it docks there, dragged out it floats again, and
OBS saves where it is. They stay draggable when OBS's docks are locked (the
Studio layout locks them), but not while the volunteer lock is on.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <QSize>

class QDockWidget;
class QWidget;

namespace church {

constexpr const char *kConsoleDockId = "studio-mixer-console";
constexpr const char *kMixerDockId = "studio-ui-mixer";
constexpr const char *kMultiviewDockId = "studio-ui-multiview";

/* Adds `content` to OBS as a panel (in Docks, saved with OBS's layout). */
QDockWidget *addPanelDock(const char *id, const char *titleKey, QWidget *content);
QDockWidget *panelDock(const char *id);

/* Shows (or hides) a panel. The first time ever it opens as a window of
   `firstSize` near OBS's top left; after that where it was left. Docked
   behind a tab, it comes to the front. */
void showPanel(const char *id, bool open, QSize firstSize);

/* The panels' drag features, again: after OBS locks or unlocks its docks,
   and when the volunteer lock changes. */
void keepPanelsMovable();

void initPanelDocks();

} // namespace church
