// Exercise the Sessions catalogue through the same performer used by the plugin.
#include "../Source/engine/Sessions.h"
#include "../Source/engine/Player.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string_view>
#include <tuple>

namespace
{
using namespace drm;
int failures = 0;

void check (bool ok, const char* message, const Slot& s)
{
    if (ok) return;
    ++failures;
    std::fprintf (stderr, "FAIL %s [genre %d, player %d, pattern %d, pass %d, fill %d, meter %d]\n",
        message, s.genre, s.drummer, s.pattern, s.phase, s.fillStyle, s.meter);
}

bool valid (const Performance& p, int bars)
{
    if (p.notes.empty() || p.lengthBeats != bars * 4.0) return false;
    double previous = 0;
    for (const auto& n : p.notes)
    {
        if (! std::isfinite (n.beat) || ! std::isfinite (n.ms) || n.beat < previous || n.beat >= p.lengthBeats
            || n.voice >= NumVoices || n.vel < 1 || n.vel > 127) return false;
        previous = n.beat;
    }
    return true;
}

// Compare beats at MIDI resolution to avoid subtraction noise in later passes.
using Hits = std::vector<std::tuple<long long, float, int, int>>;
Hits hits (const Performance& p, double from = 0, double duration = 64, int lane = -1)
{
    Hits result;
    for (const auto& n : p.notes)
        if (n.beat >= from && n.beat < from + duration && (lane < 0 || laneOf (n) == lane))
            result.emplace_back (std::llround ((n.beat - from) * 960), n.ms, n.voice, n.vel);
    return result;
}

void catalogue()
{
    Slot s;
    s.session = true;
    for (s.genre = 0; s.genre < 13; ++s.genre)
        for (s.drummer = 0; s.drummer < 3; ++s.drummer)
            for (s.pattern = 0; s.pattern < 30; ++s.pattern)
            {
                for (const char* text : { sessions::genreName (s.genre), sessions::playerName (s.genre, s.drummer),
                                          sessions::title (s), sessions::info (s) })
                    check (text && *text, "missing catalogue metadata", s);
                const auto* name = patternDef (s).name;
                check (name && std::string_view (name) == sessions::title (s), "wrong chart title in pattern selector", s);
                const auto grid = groove (s);
                check (grid.bars == 2 && grid.perBar == 16, "expected two 16-step bars", s);
                bool written = false;
                for (const auto* line : { &grid.k, &grid.s, &grid.c, &grid.t, &grid.p })
                {
                    check (line->size() == 32, "wrong preview lane length", s);
                    written |= line->find_first_not_of ('.') != std::string::npos;
                }
                check (written, "empty pattern grid", s);
                check (valid (perform (s, 4), 4), "silent, unsorted or out-of-range performance", s);
                // Isolate the XY sweep from ghost notes, fills and timing jitter.
                auto clean = s;
                clean.fillEvery = 0;
                clean.crash = false;
                clean.humanize = clean.ghosts = clean.complexity = 0;
                const auto simple = perform (clean, 4);
                clean.complexity = 1;
                const auto busy = perform (clean, 4);
                check (! simple.notes.empty() && busy.notes.size() > simple.notes.size(),
                       "each Session chart must respond across the complexity axis", s);
            }
}

void controls()
{
    Slot s;
    s.session = true;
    s.fillEvery = 0;
    s.crash = false;
    for (int genreIndex = 0; genreIndex < 13; ++genreIndex)
    {
        s.genre = genreIndex;
        s.pattern = 1;
        size_t previousCount = 0;
        double previousVelocity = 0;
        s.complexity = .5f;
        for (float level : { 0.0f, 0.5f, 1.0f })
        {
            s.intensity = level;
            const auto clip = perform (s, 4);
            check (valid (clip, 4), "invalid dynamics sweep", s);
            double total = 0;
            for (const auto& n : clip.notes) total += n.vel;
            const double mean = total / std::max<size_t> (1, clip.notes.size());
            check (mean > previousVelocity, "intensity must increase mean velocity", s);
            previousVelocity = mean;
        }
        s.intensity = .62f;
        for (float level : { 0.0f, 0.5f, 1.0f })
        {
            s.complexity = level;
            size_t count = 0;
            for (s.drummer = 0; s.drummer < 3; ++s.drummer)
                count += perform (s, 4).notes.size();
            // Sparse scores may already be at their minimum at the home position.
            check (count >= previousCount, "complexity decreased stroke density across players", s);
            previousCount = count;
            s.drummer = 0;
        }
    }
}

void passes()
{
    Slot s;
    s.session = true; s.pattern = 1; s.evolve = true; s.crash = false;
    const auto cycle = perform (s, 16);
    check (valid (cycle, 16) && hits (cycle) == hits (perform (s, 16)), "Evolve must be deterministic", s);
    std::set<Hits> variations;
    for (s.phase = 0; s.phase < 4; ++s.phase)
    {
        const auto pass = hits (cycle, s.phase * 16, 16);
        variations.insert (pass);
        const auto held = perform (s, 16);
        for (int block = 0; block < 4; ++block)
            check (hits (held, block * 16, 16) == pass, "held pass differs from its place in the cycle", s);
    }
    s.phase = -1;
    check (variations.size() > 1, "Evolve never varies the four passes", s);
    s.locks = 1 << Slot::PartKick;
    const auto kick = s.take[Slot::PartKick];
    check (reshuffle (s) && s.take[Slot::PartKick] == kick && s.shuffled(), "Shuffle must respect a held kick", s);
    s.locks = 15;
    const auto takes = s.take;
    check (! reshuffle (s) && s.take == takes, "fully held parts must keep their takes", s);
}

void edits()
{
    Slot s;
    s.session = true; s.fillEvery = 0;
    s.lanes[PieceKick].steps[0].velocity = 117;
    s.lanes[PieceKick].steps[4].velocity = 0;
    const auto edited = perform (s, 4);
    int accents = 0;
    for (const auto& n : edited.notes)
        if (laneOf (n) == PieceKick)
        {
            const auto cell = std::lround (n.beat * 4) % 16;
            if (cell == 0 && n.vel == 117) ++accents;
            check (cell != 4, "kick rest was ignored", s);
        }
    check (accents == 4, "manual kick accent must repeat each bar", s);
    pinLane (s, PieceKick, edited);
    s.lanes[PieceKick].steps[0].velocity = 0;
    s.pattern = 17; s.complexity = 1;
    const auto pinned = perform (s, 8);
    for (int start : { 0, 16 })
        check (hits (pinned, start, 16, PieceKick) == hits (edited, 0, 16, PieceKick), "pinned cycle changed", s);
    s.layer.enabled = s.layer.solo = true;
    const auto solo = perform (s, 4);
    check (valid (solo, 4) && std::all_of (solo.notes.begin(), solo.notes.end(),
        [] (const Note& n) { return n.percussionLayer; }), "percussion solo leaked primary notes", s);
}

void fillsAndSong()
{
    Slot s;
    s.session = true; s.fillEvery = 4; s.fillStart = 1; s.fillComplexity = 1;
    std::set<Hits> tails;
    for (s.fillStyle = 1; s.fillStyle <= 18; ++s.fillStyle)
    {
        const auto clip = perform (s, 4);
        check (valid (clip, 4) && ! hits (clip, 12, 4).empty(), "missing fourth-bar fill", s);
        tails.insert (hits (clip, 12, 4));
    }
    check (tails.size() >= 8, "manual fill styles collapse to too few orchestrations", s);
    s.fillStyle = 0;
    std::array<Slot, kNumSlots> band {};
    band[1] = s;
    band[1].genre = 12; band[1].drummer = 2; band[1].pattern = 29;
    Song song;
    song.sections = { { 0, 4, Lead::Straight }, { 1, 4, Lead::Build }, { 0, 4, Lead::Straight } };
    song.ending = Ending::None;
    std::vector<SectionMark> marks;
    const auto mixed = performSong (song, band, 124, &marks);
    check (valid (mixed, 12) && marks.size() == song.sections.size() && marks[1].slot == 1 && marks[1].beat == 16
        && marks[2].slot == 0 && marks[2].beat == 32 && ! hits (mixed, 16, 16).empty(), "mixed song section routing", band[1]);
    for (int numerator : { 4, 3, 6, 12 })
    {
        s.meter = numerator;
        const auto slow = perform (s, 4, 65);
        const auto fast = perform (s, 4, 210);
        check (valid (slow, 4) && valid (fast, 4), "tempo or meter broke the normalized timeline", s);
        auto host = fast;
        const Meter meter { numerator, numerator > 4 ? 8 : 4 };
        adaptMeter (host, meter);
        check (valid (host, 4) && host.notes.size() == fast.notes.size(), "host meter conversion lost strokes or bars", s);
    }
}
}

int main()
{
    catalogue();
    controls();
    passes();
    edits();
    fillsAndSong();
    std::printf ("Sessions: 1170 selections, %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
