#include "Sessions.h"
#include "session/Engine.h"
#include <algorithm>
#include <cmath>
#include <memory>

namespace drm::sessions
{
namespace
{
constexpr const char* genres[] = { "Rock", "Heavy Rock", "Indie Rock", "Indie Pop", "Post Punk",
    "Pop Rock", "Grunge", "Black Metal", "Gothic Metal", "Synthpop", "Industrial", "EDM", "Percussion" };
constexpr const char* players[][3] = {
    { "Ash", "Jett", "Cole" }, { "Rex", "Storm", "Axel" }, { "June", "Kit", "Milo" },
    { "Luna", "Iris", "Sol" }, { "Grey", "Lux", "Vex" }, { "Sky", "Remy", "Finn" },
    { "Fern", "Wade", "Glen" }, { "Frost", "Rune", "Nyx" }, { "Vale", "Raven", "Thorn" },
    { "Neon", "Nova", "Echo" }, { "Hex", "Volt", "Rust" }, { "Kai", "Flux", "Jet" },
    { "Nour", "Eira", "Ren" }
};
constexpr uint8_t voices[] = { Kick, Snare, HatOpen, HatClosed, HatPedal, Crash1, Ride, TomHi, TomMid, TomFloor };
constexpr int ticksPerBeat = DRBarTicks / 4;

// Keep the original chart at the host knob's home position, with both ends reachable.
int relative (int home, float value, float centre = 0.5f)
{
    value = std::clamp (value, 0.0f, 1.0f);
    const float delta = value < centre ? home * (value - centre) / centre
                                       : (100 - home) * (value - centre) / (1 - centre);
    return (int) std::lround (home + delta);
}

int swingAmount (const Slot& s, int home)
{
    return home + (int) std::lround ((100 - home) * std::clamp (s.swing, 0.0f, 1.0f));
}

DRSlot nativeSlot (const Slot& s, double bpm)
{
    DRSlot d {};
    d.genre = std::clamp (s.genre, 0, 12);
    d.player = std::clamp (s.drummer, 0, 2);
    d.pattern = std::clamp (s.pattern, 0, 29);
    drDefaults (d.genre, d.player, d.pattern, d.controls);
    auto& c = d.controls;
    c[0] = relative (c[0], s.humanize);
    if (s.character) c[0] = std::min (100, c[0] + 20);
    c[1] = swingAmount (s, c[1]);
    c[3] = relative (c[3], s.fillComplexity);
    c[4] = relative (c[4], s.ghosts);
    c[5] = relative (c[5], s.complexity);
    c[6] = relative (c[6], s.intensity, 0.62f);
    d.eighths = s.swing8;
    d.evolution = s.evolve || s.phase >= 0 ? 100 : 0;
    d.frozen = s.phase >= 0;
    d.phase = std::clamp (s.phase, 0, 3);
    d.seed = (uint32_t) s.take[Slot::PartKick];
    const int length = s.fillStart == 0 ? 75 : (s.fillStart >= 4 ? 43 : 100);
    d.feel = { 2, (int) std::lround (std::clamp (bpm, 30.0, 320.0)),
               relative (50, s.feel) * 2 - 100, relative (65, s.fillIntensity, 0.6f),
               length, 60, 50, 35, std::clamp (s.fillStyle, 0, 18), (uint32_t) s.take[Slot::PartToms] };
    d.locked = (s.locks & (1 << Slot::PartToms)) != 0;
    for (int lane = 0; lane < 16; ++lane)
    {
        // The original 1.8.1 kit uses its first ten parts. Lane 15 supplies ghost notes.
        const auto part = lane == 0 ? Slot::PartKick : lane == 1 || lane == 15 ? Slot::PartSnare
                        : lane < 7 ? Slot::PartHands : Slot::PartToms;
        drLane (&d, lane, (uint32_t) s.take[part], (s.locks & (1 << part)) != 0);
        if (lane < 10 && (s.mutes & (1 << pieceOf (voices[lane])))) d.mute |= 1u << lane;
    }
    for (int step = 0; step < 64; ++step)
    {
        const size_t cell = (size_t) (step % (s.seqBars == 2 ? 32 : 16));
        if (s.ownKick) drEdit (&d, step * 2, s.kickSteps[cell] != 0);
        if (s.ownSnare) drEdit (&d, step * 2 + 1, s.snareSteps[cell] != 0);
    }
    return d;
}

using Score = std::unique_ptr<DRScore, decltype (&drRelease)>;
}

const char* genreName (int g) { return genres[std::clamp (g, 0, 12)]; }
const char* playerName (int g, int p) { return players[std::clamp (g, 0, 12)][std::clamp (p, 0, 2)]; }
const char* title (const Slot& s) { return drTitle (s.genre, s.drummer, s.pattern); }
const char* info (const Slot& s) { return drInfo (s.genre, s.drummer, s.pattern); }

float swing (const Slot& s)
{
    int controls[7] {};
    drDefaults (s.genre, s.drummer, s.pattern, controls);
    return drDelay (swingAmount (s, controls[1]), false, 1) / 80.0f;
}

Lanes preview (const Slot& s)
{
    Lanes lanes;
    lanes.bars = 2;
    for (auto* line : { &lanes.k, &lanes.s, &lanes.c, &lanes.t, &lanes.p }) line->assign (32, '.');
    auto d = nativeSlot (s, 120);
    d.controls[2] = 0;
    d.mute = 0;
    Score score (drPattern (&d, 4, false), drRelease);
    if (! score) return lanes;
    size_t count = 0;
    const auto* hits = drHits (score.get(), &count);
    for (size_t i = 0; i < count; ++i)
    {
        const auto& h = hits[i];
        if (h.tick < 0 || h.tick >= 2 * DRBarTicks || h.part < 0 || h.part >= 10) continue;
        const size_t cell = (size_t) (16 * (h.tick / DRBarTicks) + drCell (d.controls[1], d.eighths, h.tick));
        if (cell >= lanes.k.size()) continue;
        const char symbol = "xxohpcr124"[h.part];
        if (h.part < 2)
        {
            auto& ch = (h.part ? lanes.s : lanes.k)[cell];
            if (ch == '.' || ch == 'g' || ch == 'o') ch = h.velocity >= 105 ? 'X' : h.velocity < 55 ? (h.part ? 'g' : 'o') : 'x';
        }
        else if (h.part < 7) lanes.c[cell] = symbol;
        else lanes.t[cell] = symbol;
    }
    return lanes;
}

namespace
{
Note convert (const Slot& s, const DRSlot& d, const DRHit& hit, bool swapBars)
{
    const int cell = std::clamp (drCell (d.controls[1], d.eighths, hit.tick), 0, 15);
    const int bar = hit.tick / DRBarTicks;
    const int subdivision = cell * DRBarTicks / 16 + drDelay (d.controls[1], d.eighths, cell);
    const int inBar = hit.tick % DRBarTicks;
    // Recover the played grid for lane edits, preserving off-grid rolls and grace notes.
    const int residual = std::abs (inBar - subdivision) <= 20 ? inBar - subdivision : 0;
    const double beat = (hit.tick - residual) / (double) ticksPerBeat;
    float ms = residual * (60000.0f / (ticksPerBeat * d.feel.bpm));
    int voice = voices[hit.part];
    if (hit.part == 1) ms += (s.pocket - 0.5f) * 30;
    if (voice == HatOpen && s.hats < 0.3f) voice = HatClosed;
    if (voice == HatClosed && s.hats > 0.7f && (cell % 4 == 2 || s.hats > 0.9f)) voice = HatOpen;
    if (hit.part == 2 || hit.part == 3 || hit.part == 6)
    {
        switch (s.hands)
        {
            case Hands::Hat: voice = HatClosed; break;
            case Hands::Open: voice = HatOpen; break;
            case Hands::Ride: voice = Ride; break;
            case Hands::Crash: voice = Crash1; break;
            case Hands::Toms: voice = TomFloor; break;
            default: break;
        }
    }
    int velocity = hit.velocity;
    if ((s.ownKick && hit.part == 0) || (s.ownSnare && hit.part == 1))
    {
        const size_t step = (size_t) ((s.seqBars == 2 ? (bar % 2) ^ (int) swapBars : 0) * 16 + cell);
        const auto level = hit.part ? s.snareSteps[step] : s.kickSteps[step];
        velocity += level == 1 ? -32 : level == 3 ? 20 : 0;
    }
    velocity += (int) std::lround ((velocity - 80) * (s.dynamics - 0.5f) * 1.2f);
    return { beat, ms, (uint8_t) voice, (uint8_t) std::clamp (velocity, 1, 127),
             (uint8_t) (voice == HatPedal ? HatClosed : kSilent) };
}

// Cache only the distinct four-bar phrases for this render. Long arrangements reuse
// identical takes, and held passes never drift even across the sixteen-bar boundary.
struct Phrase
{
    int phase, amount;
    bool start, swapBars;
    std::array<std::vector<Note>, 4> bars;
};

Phrase phrase (const Slot& s, DRSlot d, bool swapBars)
{
    Phrase result { d.phase, d.controls[2], d.crashes.start, swapBars, {} };
    if (swapBars)
        for (int i = 0; i < 128; i += 64)
            std::swap_ranges (d.edits + i, d.edits + i + 32, d.edits + i + 32);
    Score score (drPattern (&d, 4, false), drRelease);
    if (! score) return result;
    size_t count = 0;
    const auto* hits = drHits (score.get(), &count);
    for (size_t i = 0; i < count; ++i)
    {
        const auto& h = hits[i];
        if (h.part < 0 || h.part >= 10 || h.tick < 0 || h.tick >= 4 * DRBarTicks) continue;
        auto n = convert (s, d, h, swapBars);
        if (s.mutes & (1 << pieceOf (n.voice))) continue;
        // Keep the timekeeper and the user's drawn lines at their written speed.
        const bool changeTime = (h.part == 0 && ! s.ownKick) || (h.part == 1 && ! s.ownSnare);
        const auto time = changeTime ? s.time : TimeFeel::Normal;
        if (time == TimeFeel::Half) n.beat *= 2;
        if (time == TimeFeel::Double) n.beat *= 0.5;
        for (int pass = 0; pass < (time == TimeFeel::Double ? 2 : 1); ++pass)
        {
            const int bar = (int) (n.beat / 4);
            if (bar >= 4) break;
            auto local = n;
            local.beat -= 4 * bar;
            result.bars[(size_t) bar].push_back (local);
            n.beat += 8;
        }
    }
    for (auto& notes : result.bars)
        std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.beat < b.beat; });
    return result;
}
}

Performance render (const Slot& s, int bars, double bpm, int occasion, bool fillOnly)
{
    Performance out;
    if (bars <= 0 || ! std::isfinite (bpm)) return out;
    out.lengthBeats = bars * 4.0;
    out.notes.reserve ((size_t) bars * 32);
    auto d = nativeSlot (s, bpm);
    const int home = d.controls[2];
    const int cadence = fillOnly ? 1 : s.fillEvery;
    const bool crash = s.crash && (d.mute & (1u << 5)) == 0;
    std::vector<Phrase> cache;
    for (int bar = 0; bar < bars; ++bar)
    {
        const int pos = bar % 4;
        const bool due = cadence > 0 && (bar + 1) % cadence == 0;
        const bool landing = crash && (bar == 0 || (cadence > 0 && bar % cadence == 0));
        if (s.evolve && ! d.frozen) d.phase = ((std::max (0, occasion) % 4) + bar / 4) % 4;
        // The native generator puts a fill on bar 4, and also on bar 2 above 70.
        // For custom cadences borrow the final bar only when a fill is requested.
        int source = pos;
        d.controls[2] = 0;
        if (cadence == 2 || cadence == 4)
            d.controls[2] = cadence == 2 ? std::max (71, home) : std::clamp (home, 1, 70);
        else if (due)
        {
            source = 3;
            d.controls[2] = fillOnly ? 100 : std::max (1, home);
        }
        d.crashes.start = landing && source == 0;
        d.crashes.after = crash && d.controls[2] > 0;
        const bool swapBars = s.seqBars == 2 && (s.ownKick || s.ownSnare) && source % 2 != pos % 2;
        auto it = std::find_if (cache.begin(), cache.end(), [&] (const Phrase& p)
        {
            return p.phase == d.phase && p.amount == d.controls[2] && p.start == d.crashes.start && p.swapBars == swapBars;
        });
        if (it == cache.end())
        {
            cache.push_back (phrase (s, d, swapBars));
            it = cache.end() - 1;
        }
        const auto& notes = it->bars[(size_t) source];
        const double offset = bar * 4.0;
        if (landing && source != 0 && ! (cadence == 2 && source == 2))
            out.notes.push_back ({ offset, 0, Crash1, (uint8_t) std::min (127, 68 + d.controls[6] * 3 / 5) });
        for (auto n : notes)
        {
            n.beat += offset;
            out.notes.push_back (n);
        }
    }
    return out;
}
}
