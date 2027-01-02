#include "TransitionFill.h"
#include "Rng.h"
#include <iterator>
#include <string_view>

namespace drm
{
namespace
{
// Two-beat phrases in Song menu order. The tuplets replace the last
// beat with three or six evenly spaced strokes. Lowercase s is a ghost.
constexpr std::string_view phrases[] {
    "", ".......S", "......SS", "S.S.SHML", "S.HHMMML", "S.LLMHHH",
    "SHSMSLSL", "S.F.S.HF", "S.D.H.MD", "S.BBHHMB", "SHMSSHMS", "SSHHMMLL",
    "SHKMSKLS", "SSSSSSSS", "S.H.S.LC", "S...S..L", "SKKHKKLS",
    "S.O.S.SO", "S.S....."
};

Voice instrument (char symbol)
{
    switch (symbol)
    {
        case 'H': return TomHi;
        case 'M': return TomMid;
        case 'L': return TomFloor;
        case 'K': return Kick;
        case 'C': return Crash1;
        case 'O': return HatOpen;
        default: return Snare;
    }
}
}

const char* fillStyleName (int style)
{
    static constexpr const char* names[] = {
        "Auto", "Single pickup", "Double pickup", "Snare to toms", "Descending", "Ascending",
        "Alternating", "Flams", "Drags", "Doubles", "Triplets", "Sextuplets", "Kick combo",
        "Snare build", "Cymbal accent", "Stop time", "Double kick", "Open hat", "Break"
    };
    static_assert (std::size (names) == kFillStyles + 1 && std::size (phrases) == std::size (names));
    return names[std::clamp (style, 0, kFillStyles)];
}

Performance transitionFill (const Section& section, double bpm)
{
    Performance out;
    const int units = pickupUnits (section);
    const double length = units / 6.0;
    out.lengthBeats = length;
    const uint32_t seed = (uint32_t) section.fillSeed;
    const int detail = std::clamp (section.fillComplexity, 0, 100);
    const int power = std::clamp (section.fillIntensity, 0, 100);
    int style = section.fillStyle;
    if (style < 1 || style > kFillStyles)
    {
        constexpr int choices[] = { 1, 2, 3, 5, 7, 10, 4, 12, 9, 11, 13, 16 };
        style = choices[std::min (9, detail / 10) + seed % 3];
    }
    const auto phrase = phrases[style];
    const bool tuple = style == 10 || style == 11;
    const double tempo = std::clamp (bpm, 30.0, 320.0);

    auto stroke = [&] (double beat, char symbol, int index, bool accent)
    {
        const int nuance = (int) (dice (seed, index, 4) * 13) - 6;
        const int rise = (int) ((style == 13 ? 34 : 13) * (beat / length - 0.5));
        int vel = 30 + power * 3 / 4 + rise + nuance + (accent ? 10 : -9);
        if (symbol == 's') vel = vel * 2 / 3;
        if (symbol == 'M' && dice (seed, index, 7) < 0.45f) symbol = 'L';
        auto add = [&] (double when, int level)
        {
            out.notes.push_back ({ when, 0, (uint8_t) instrument (symbol), (uint8_t) std::clamp (level, 1, 127) });
        };
        // Write ornaments on the timeline so even the shortest regions have
        // no negative offsets. At the left edge, move the accent inwards.
        const int grace = symbol == 'D' ? 2 : symbol == 'F' || symbol == 'B' ? 1 : 0;
        if (grace > 0)
        {
            const double gap = symbol == 'B' ? 0.125 : (symbol == 'F' ? 25 : 18) * tempo / 60000.0;
            const double space = std::min (gap, std::min (length, 0.25) / (grace + 1));
            beat = std::max (beat, grace * space);
            for (int g = grace; g > 0; --g)
                add (beat - g * space, vel * (symbol == 'B' ? 68 : g == 2 ? 36 : 50) / 100);
        }
        add (beat, vel);
    };

    // Right-align to the destination. A short pickup keeps the answering
    // strokes. Stop time and break intentionally leave room before landing.
    const int steps = (units * 2 + 2) / 3;
    const double step = length / steps;
    for (int i = 0; i < steps; ++i)
    {
        const int left = steps - i;
        if (tuple && left <= 4) break;
        const int cell = (8 - left % 8) % 8;
        char symbol = phrase[(size_t) cell];
        if (style == 1 && left != 1) continue;
        if (style == 2 && left > 2) continue;
        if (style == 18)
        {
            if (i > 0 && (i != 2 || steps <= 4)) continue;
            symbol = 'S';
        }
        const bool accent = i == 0 || left == 1 || left % 4 == 0;
        if (symbol == '.' && style > 2 && style != 15 && detail > 60 && dice (seed, i, 5) < (detail - 60) / 70.0f)
            symbol = 's';
        if (symbol == '.') continue;
        if (! accent && left % 2 && detail < 40 && style > 2 && dice (seed, i, 6) >= detail / 40.0f)
            continue;
        stroke (i * step, symbol, i, accent);
    }
    if (tuple)
    {
        const int count = style == 10 ? 3 : 6;
        const double span = std::min (length, 1.0);
        for (int j = 0; j < count; ++j)
            stroke (length - span + j * span / count, "SHML"[j == 0 ? 0 : 1 + j * 3 / count],
                    steps + j, j == 0 || j == count - 1);
    }
    return out;
}
}
