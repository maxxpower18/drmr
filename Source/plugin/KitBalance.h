// The factory musical balance for the kit map: per-voice loudness trims plus the
// global velocity window. The engine (Kit.cpp trimmed()) reads a trim as a curve
// dial from -10 to +10, not an additive dB value, so these are the dial readings;
// kick and snare stay full while hats, ride and crash sit back in the mix.
#pragma once
#include "../engine/Types.h"

namespace drmbalance
{
    // kick, snare, closed hat, open hat, ride, crash, high tom, mid tom, floor tom.
    // Each negative notch reduces input velocity by 6.5% before range mapping.
    constexpr std::array<int, drm::kBasics> trims {{ 0, 0, -3, -4, -2, -3, -1, -1, -1 }};
    constexpr int velMin = 8, velMax = 122;     // global MIDI velocity window

    // Applies only the balance: never touches notes (routing), extras or channel.
    inline void apply (drm::Kit& k)
    {
        k.trims = trims;
        k.velMin = velMin;
        k.velMax = velMax;
    }
}
