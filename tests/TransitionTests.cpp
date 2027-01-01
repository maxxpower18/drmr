#include "Performer.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

using namespace drm;

namespace
{
void check (bool ok, const char* what)
{
    if (! ok)
    {
        std::fprintf (stderr, "Transition test failed: %s\n", what);
        std::exit (1);
    }
}

bool same (const Performance& a, const Performance& b)
{
    if (a.lengthBeats != b.lengthBeats || a.notes.size() != b.notes.size()) return false;
    for (size_t i = 0; i < a.notes.size(); ++i)
    {
        const auto& x = a.notes[i];
        const auto& y = b.notes[i];
        if (x.beat != y.beat || x.ms != y.ms || x.voice != y.voice || x.vel != y.vel) return false;
    }
    return true;
}

void checkFill()
{
    std::array<Slot, kNumSlots> slots {};
    Song song;
    song.ending = Ending::None;
    auto& sec = song.sections.emplace_back();
    sec.region = Region::FillOnly;
    sec.setUnits (24);
    auto run = [&] { return performSong (song, slots, 120); };
    sec.fillStyle = 13;
    const auto baseline = run();
    check (! baseline.notes.empty() && baseline.notes.front().beat == 3, "three silent beats and one beat of fill");
    auto& s = slots[0];
    s.fillEvery = 1;
    s.layer.enabled = true;
    s.ownKick = true;
    s.kickSteps.fill (3);
    s.lanes[0].pinned = true;
    s.lanes[0].pinLength = 1;
    s.lanes[0].frozen.push_back ({ 0, 23, Kick, 88 });
    s.lanes[PieceHats].steps[12].velocity = 123;
    for (bool session : { false, true })
    {
        s.session = session;
        check (same (baseline, run()), "pickup is independent of groove, pins, layer and manual steps");
    }
    sec.fillLocked = true;
    check (same (baseline, run()) && same (run(), run()), "locking keeps the written take");
    sec.fillLocked = false;
    ++sec.fillSeed;
    check (! same (baseline, run()), "regeneration changes the take");
    sec.fillIntensity = 0;
    const auto soft = run();
    sec.fillIntensity = 100;
    const auto hard = run();
    check (soft.notes.size() == hard.notes.size() && soft.notes.back().vel < hard.notes.back().vel,
           "intensity controls power independently");
    sec.fillComplexity = 0;
    check (run().notes.size() < hard.notes.size(), "complexity controls density");

    sec.fillComplexity = 55;
    std::set<std::vector<std::pair<double, int>>> styles;
    for (int style = 0; style <= 18; ++style)
    {
        sec.fillStyle = style;
        for (int units = 1; units <= 24; ++units)
        {
            sec.fillUnits = units;
            const auto p = run();
            check (! p.notes.empty(), "even the shortest pickup speaks");
            std::vector<std::pair<double, int>> phrase;
            for (const auto& n : p.notes)
            {
                const double t = n.beat + n.ms / 500.0;
                check (t >= (24 - units) / 6.0 && t < 4 && ! n.percussionLayer, "exclusive active fill window");
                phrase.emplace_back (n.beat, n.voice);
            }
            if (units == 12 && style > 0) styles.insert (phrase);
            if (units == 6 && (style == 10 || style == 11))
                check (phrase.size() == (style == 10 ? 3 : 6), "triplet and sextuplet counts");
            if (units == 6 && style == 7)
                check (phrase.size() == 4 && std::abs (phrase.back().first - phrase[2].first - 0.05) < 1e-8,
                       "flams use real-time grace spacing");
        }
    }
    check (styles.size() == 18, "all named styles have distinct sticking or timing");
}

void checkSong (bool session)
{
    std::array<Slot, kNumSlots> slots {};
    auto& s = slots[0];
    s.session = session;
    s.fillEvery = 1;
    s.layer.enabled = true;
    s.lanes[0].pinned = true;
    s.lanes[0].pinLength = 4;
    s.lanes[0].frozen = { { 0, -35, Kick, 110 }, { 3.49, 35, Kick, 100 } };
    Song song;
    song.ending = Ending::None;
    Section groove, rest, fill;
    groove.setUnits (21);
    groove.transition = 4;
    rest.region = Region::Silence;
    rest.setUnits (18);
    fill.region = Region::FillOnly;
    fill.setUnits (3);
    fill.fillUnits = 6;
    fill.fillStyle = 13;
    song.sections = { groove, fill, groove, rest, groove };
    check (resolveLead (song, 0, slots) == Lead::Straight, "the explicit transition owns the exit");
    std::vector<SectionMark> marks;
    const auto p = performSong (song, slots, 180, &marks);
    check (p.lengthBeats == 14 && marks.size() == 5 && marks[1].beat == 3.5 && marks[2].beat == 4
           && marks[3].beat == 7.5 && marks[4].beat == 10.5 && marks[1].transition
           && marks[3].transition && ! marks[2].transition, "partial bars, rests and transition marks");
    int pickup = 0;
    for (const auto& n : p.notes)
    {
        const double t = n.beat + n.ms * 180 / 60000.0;
        check (t >= 0 && t < 14 && (t < 7.5 || t >= 10.5), "neither offset can invade a rest");
        if (t >= 3.5 && t < 4)
        {
            ++pickup;
            check (n.voice == Snare && ! n.percussionLayer, "short fill has only its own notes");
        }
    }
    check (pickup == 2, "half-beat pickup answers the 3.5 beat groove");
    auto crashes = [&]
    {
        const auto take = performSong (song, slots, 180);
        return std::count_if (take.notes.begin(), take.notes.end(), [] (const Note& n)
        {
            return n.beat >= 4 && n.beat < 4.05 && n.voice >= Crash1 && n.voice <= Splash;
        });
    };
    s.crash = false;
    check (crashes() == 1, "single landing with slot crash disabled");
    s.crash = true;
    check (crashes() == 1, "one landing with slot crash enabled");
    song.sections[1].landingCrash = false;
    check (crashes() == 0, "landing disabled");
    song.sections[1].landingCrash = true;
    s.mutes |= 1 << PieceCymbals;
    check (crashes() == 0, "landing respects cymbal mute");
    song.ending = Ending::Hit;
    marks.clear();
    check (performSong (song, slots, 180, &marks).lengthBeats == 18 && marks.back().beat == 14,
           "ending starts on the exact cut");
    song.sections = { rest };
    song.ending = Ending::None;
    check (performSong (song, slots, 180).notes.empty(), "a standalone rest is silent");
}
}

int main()
{
    checkFill();
    checkSong (false);
    checkSong (true);
    return 0;
}
