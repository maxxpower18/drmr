// Per-lane edits, applied to a finished performance: the six written pieces (0 kick .. 5
// perc) and, on its own pass, the second percussionist (lane 6). Runs where the rest of a
// performance is rendered, off the audio thread. Fully deterministic, so the MIDI you drag
// out is exactly what you heard.
#pragma once
#include "Types.h"

namespace drm
{
// The primary lanes 0..5, before the ensemble is added. Muted pieces stay silent whatever
// the lanes say. A lane with every knob at its neutral setting leaves the notes untouched,
// so the old 4/4 output plays exactly as it did.
void applyLanes (Performance&, const Slot&, double bpm);

// Lane 6 only, after the ensemble has been added. Mute wins for the layer too: a disabled,
// muted or percussion-muted layer is silent, whatever the lane says. Primary notes are
// never touched.
void applyLayerLane (Performance&, const Slot&, double bpm);
} // namespace drm
