// Lane (grid editor) state helpers, plugin side: clamping for anything that arrives
// from a session, a favorite or the screen, and the pinned-lane bitmask the player
// uses to hold back its automatic kick/crash. The engine owns the musical meaning;
// here we only keep the state honest and exact.
#pragma once
#include "../engine/Types.h"
#include <cmath>
#include <cstdint>

namespace drm
{
constexpr int kLaneOffsetMax = 30;          // lane timing trim, ms
constexpr int kStepOffsetMax = 40;          // per-step timing trim, ms
constexpr double kPinLengthMax = 4096.0;    // beats; a pin always sits inside the loop

template <typename T> constexpr T clipped (T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

// A step edit survives a restore exactly as it was typed: clamp, never reinterpret.
inline void sanitize (StepEdit& s)
{
    s.velocity = s.velocity < -1 ? -1 : s.velocity > 127 ? 127 : s.velocity;
    s.probability = clipped (s.probability, 0, 100);
    s.offsetMs = clipped (s.offsetMs, -kStepOffsetMax, kStepOffsetMax);
    s.repeats = clipped (s.repeats, 1, 4);
    s.voice = s.voice < -1 ? -1 : s.voice >= NumVoices ? NumVoices - 1 : s.voice;
}

// A frozen (pinned) hit is replayed verbatim, so every field must stay finite and legal.
inline void sanitize (Note& n)
{
    if (! (n.beat >= 0.0)) n.beat = 0.0;                        // NaN and negatives alike
    else if (n.beat > 1.0e7) n.beat = 1.0e7;
    if (! (n.ms >= -1000.0f && n.ms <= 1000.0f)) n.ms = clipped (n.ms, -1000.0f, 1000.0f);   // NaN lands on the low edge
    n.voice = (uint8_t) clipped<int> (n.voice, 0, NumVoices - 1);
    n.vel = n.vel < 1 ? (uint8_t) 1 : n.vel > 127 ? (uint8_t) 127 : n.vel;
    if (n.alt != kSilent) n.alt = (uint8_t) clipped<int> (n.alt, 0, NumVoices - 1);   // a voice index, or "no fallback"
}

inline void sanitize (LaneEdit& l)
{
    l.density = clipped (l.density, 0.0f, 1.0f);
    l.accent = clipped (l.accent, 0.0f, 1.0f);
    l.swing = clipped (l.swing, 0.0f, 1.0f);
    l.humanize = clipped (l.humanize, 0.0f, 1.0f);
    l.offsetMs = clipped (l.offsetMs, -kLaneOffsetMax, kLaneOffsetMax);
    l.pattern = clipped (l.pattern, 0, 3);
    l.bars = l.bars < 1 ? 1 : l.bars > 2 ? 2 : l.bars;
    l.pinLength = std::isfinite (l.pinLength) ? clipped (l.pinLength, 0.0, kPinLengthMax) : 0.0;
    for (auto& n : l.frozen) sanitize (n);
    for (auto& s : l.steps) sanitize (s);
}

inline void sanitizeLanes (Slot& s) { for (auto& l : s.lanes) sanitize (l); }

// One bit per lane, for SlotAudio: where a pin holds the automatic kick/crash back.
inline uint8_t pinnedMaskOf (const Slot& s)
{
    uint8_t m = 0;
    for (int l = 0; l < kLaneCount; ++l)
        if (s.lanes[(size_t) l].pinned)
            m = (uint8_t) (m | (1 << l));
    return m;
}
} // namespace drm
