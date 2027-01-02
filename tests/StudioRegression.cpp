#include "Performer.h"
#include "NativeMeter.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace drm;

namespace
{
void check (bool ok, const char* message)
{
    if (! ok)
    {
        std::fprintf (stderr, "Studio regression: %s\n", message);
        std::exit (1);
    }
}

void checkLibrary()
{
    for (int g = 0; g < kNumGenres; ++g)
        for (int d = 0; d < 3; ++d)
            for (int i = 0; i < 25; ++i)
            {
                Slot s;
                s.genre = g;
                s.drummer = d;
                s.pattern = i;
                const auto& def = patternDef (s);
                check (def.name && *def.name, "every groove has a title");
                const auto a = perform (s, 4, 156);
                const auto b = perform (s, 4, 156);
                check (a.lengthBeats == 16 && a.notes.size() == b.notes.size(), "repeatable bar count");
                int heard = 0;
                double last = 0;
                for (size_t j = 0; j < a.notes.size(); ++j)
                {
                    const auto& n = a.notes[j];
                    const auto& m = b.notes[j];
                    check (n.beat == m.beat && n.voice == m.voice && n.vel == m.vel && n.ms == m.ms,
                           "preview and export render identically");
                    check (n.beat >= last && n.beat < 16 && std::isfinite (n.ms) && n.vel > 0 && n.vel < 128,
                           "bounded, sorted output");
                    check (n.percussionPart == (g == 11) && ! n.percussionLayer, "primary instrument ownership");
                    heard += n.voice < PulseBeat;
                    last = n.beat;
                }
                check (heard > 0, "each pattern is audible");
            }
}

void checkMeter (int meter)
{
    Slot s;
    s.meter = meter;
    s.fillEvery = 0;
    s.swing8 = true;
    s.swing = 1;
    s.crash = false;
    const int pulseCount = meter == 3 ? 3 : meter == 6 ? 2 : 4;
    int pulse = 0;
    for (const auto& n : perform (s, 2).notes)
        if (n.voice == PulseBeat)
        {
            check (std::abs (n.beat - 4.0 * pulse / pulseCount) < 1e-7, "swing preserves every meter pulse");
            ++pulse;
        }
    check (pulse == pulseCount * 2, "two bars of native pulses");

    s.ownKick = s.ownSnare = true;
    s.seqBars = 2;
    s.kickSteps[2] = 3;
    s.snareSteps[31] = 2;
    int played = 0;
    for (const auto& n : perform (s, 4).notes)
        if (n.voice == Kick || n.voice == Snare)
        {
            check (n.protectedHit, "manual hits retain their source");
            check (std::abs (std::fmod (n.beat, 8.0) - (n.voice == Kick ? 2.0 / 3.0 : 7.75 + 1.0 / 12.0)) < 1e-6,
                   "two-bar manual sequence follows its own swing grid");
            ++played;
        }
    check (played == 4, "manual hits replace generated parts");
    s.mutes = (1 << PieceKick) | (1 << PieceSnare);
    for (const auto& n : perform (s, 4).notes)
        check (n.voice != Kick && n.voice != Snare, "piece mute includes manual notes");

    Slot layer;
    layer.meter = meter;
    layer.fillEvery = 0;
    layer.layer.enabled = true;
    layer.layer.density = 1;
    layer.ownKick = true;
    layer.kickSteps[0] = 3;
    bool layerKick = false;
    for (const auto& n : perform (layer, 2).notes)
        if (n.percussionLayer)
        {
            const double cell = n.beat * (meter == 4 ? 4 : 3);
            check (std::abs (cell - std::round (cell)) < 1e-6, "layer plays on the meter grid");
            layerKick |= n.voice == Kick && n.beat == 0;
        }
    check (layerKick, "mapped layer bass stroke survives a simultaneous kit kick");

    for (const auto& n : performFills (Slot { .genre = 11, .meter = meter }).notes)
        check (n.percussionPart, "percussion fill bank preserves routing");
}

void checkLockedMeter()
{
    for (int meter : { 3, 6, 12 })
        for (int pattern = 0; pattern < 25; ++pattern)
        {
            Slot s;
            s.pattern = pattern;
            s.meter = meter;
            s.ghosts = 0.85f;
            s.complexity = 0.78f;
            s.locks = 1 << Slot::PartSnare;
            const auto before = groove (s);
            reshuffle (s);
            const auto after = groove (s);
            check (before.s == after.s && before.perBar == native::kSteps, "native snare lock survives shuffle");
        }
}

void checkIntervals()
{
    for (int interval : { 0, 1, 2, 4, 8, 3, 16 })
    {
        Slot s;
        s.fillEvery = interval;
        s.fillStart = 1;
        s.layer.enabled = true;
        s.layer.density = 1;
        const int every = interval == 3 || interval == 16 ? 4 : interval;
        const auto p = perform (s, 8);
        for (int b = 0; b < 8; ++b)
        {
            const bool fill = every != 0 && (b + 1) % every == 0;
            const bool heard = std::any_of (p.notes.begin(), p.notes.end(), [b] (const Note& n)
            {
                return n.percussionLayer && n.beat >= b * 4 && n.beat < (b + 1) * 4;
            });
            check (heard != fill, "percussion leaves the requested fill bars clear");
        }
    }
}
}

int main()
{
    checkLibrary();
    for (int meter : { 4, 3, 6, 12 }) checkMeter (meter);
    checkLockedMeter();
    checkIntervals();
    return 0;
}
