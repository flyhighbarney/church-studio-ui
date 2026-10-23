/*
Church Control: the Studio layout ("Studio — OBS, reimagined").
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <obs-frontend-api.h>

#include <QString>

namespace church {

/* The Studio layout's presets (top bar → Layout, or Ctrl+Alt+1 to 5, in
   this order). Scenes and Sources, and the Audio Mixer and Sound Desk, are
   pairs that stay together.
   Studio ("Full"), Sound, Picture: one OBS window in two rows. On top the
           screens, with Scenes over Sources on the right; along the bottom
           the Audio Mixer beside the Sound Desk. Full balances the two rows,
           Sound gives the sound row most of the height, and Picture keeps
           only a slim Audio Mixer row (the Sound Desk opens from the top bar
           as a window of its own).
   Split:  the screen in halves: OBS (screens, Scenes and Sources) left, the
           Audio Mixer · Sound Desk window right.
   Quad:   the screen in quarters: OBS top left, Scenes · Sources top right,
           the Multiview bottom left, Audio Mixer · Sound Desk bottom right.
   Each keeps the sizes last dragged; Reset puts the preset's own back. */
enum class LayoutPreset { Studio, Sound, Picture, Split, Quad };
LayoutPreset layoutPreset();
QString layoutPresetName(LayoutPreset preset);
/* Turns the Studio layout on too, if it was off. */
void setLayoutPreset(LayoutPreset preset);
void resetLayoutPreset();

/* Adds Tools → Church Studio → Church Studio layout, the 1–9 / T keys
   (Scene keys turns them off) and applies the saved choice once OBS has
   loaded. On: the top bar across the top; Scenes,
   Sources and Audio Mixer along the bottom; the round Transition button
   between Preview and Program; Preview / Program / Live tags; docks locked.
   OBS's own Scenes, Scene Transitions and Controls panels are hidden because
   the Church panels do those jobs. Off: OBS's panels come back. Nothing in
   OBS is removed or changed either way. */
void initLayout();
void shutdownLayout();

} // namespace church
