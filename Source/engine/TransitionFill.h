#pragma once
#include "Types.h"

namespace drm
{
constexpr int kFillStyles = 18;
const char* fillStyleName (int style);  // 0 = Auto

// Beat coordinates are relative to the start of the active pickup.
inline int pickupUnits (const Section& section)
{
    return std::clamp (section.fillUnits, 1, std::min (24, section.units()));
}

Performance transitionFill (const Section&, double bpm);
}
