/*
Church Control: a look at one source. Picking a visual source (a video, an
image, a camera…) in Church Sources lays that source alone, large, over
OBS's Preview screen with a "Source: name" tag. Pick it again, click the
picture or press Esc, and the Preview is back. It only shows: what goes
Live and the Transition are untouched. It goes away by itself when the
scene changes.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#pragma once

#include <obs.h>

namespace church {

/* Shows `source` over the Preview, or closes the look when it is already
   showing it. Sources with no picture (audio only) close it. */
void toggleSourceLook(obs_source_t *source);
void closeSourceLook();

} // namespace church
