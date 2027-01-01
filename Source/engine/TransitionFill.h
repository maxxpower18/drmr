#pragma once
#include "Types.h"

namespace drm
{
// Beat coordinates are relative to the start of the active pickup.
inline int pickupUnits (const Section& section)
{
    return std::clamp (section.fillUnits, 1, std::min (24, section.units()));
}

Performance transitionFill (const Section&, double bpm);
}
