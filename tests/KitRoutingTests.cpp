#include "Performer.h"
#include "Player.h"
#include <cstdio>
#include <cstdlib>
#include <set>

using namespace drm;
static void check (bool ok, const char* msg)
{
    if (! ok) { std::fprintf (stderr, "FAIL: %s\n", msg); std::exit (1); }
}

static std::multiset<int> heard (const Kit& k, const Performance& p)
{
    Player player;
    auto a = std::make_unique<SlotAudio>();
    a->main = p;
    player.setSong (std::move (a));
    player.setKit (viewOf (k));
    player.songOn = true;
    std::vector<MidiOut> block;
    std::multiset<int> result;
    for (int start = 0; start < p.lengthBeats * 24000; start += 512)
    {
        player.process ({ true, start / 24000.0, 120, 48000 }, 512, {}, block);
        for (const auto& n : block) if (n.velocity > 0) result.insert (n.note);
    }
    return result;
}

int main()
{
    Kit k;
    const char* names[] = { "Darbuka dum", "Janggu high", "Frame drum rim", "Riq" };
    for (int i = 0; i < 4; ++i)
    {
        const int role = guessRole (names[i]);
        check (role == PercLow + i, "articulation guess");
        k.extras[(size_t) i] = { names[i], true, 80 + i, role };
    }
    check (guessRole ("Shaker") == 13 && guessRole ("Tambourine") == 11, "written rhythm by default");
    check (guessRole ("Low tom") == 9 && guessRole ("Ride bell") == 5, "ordinary kit guesses");
    Performance p { 4, { {0, 0, Kick, 100}, {0, 0, Kick, 84, kSilent, true},
                         {1, 0, TomHi, 99, kSilent, true}, {2, 0, SideStick, 99, Snare, true},
                         {3, 0, HatClosed, 70, kSilent, true} } };
    check (heard (k, p) == std::multiset<int>{36,80,81,82,83}, "player routes the percussionist independently of kick");
    check (heard (Kit{}, p) == std::multiset<int>{36,50,38,42}, "bare kit collision and stand-ins");
    auto invalid = k;
    invalid.extras[0].on = false;
    invalid.extras[1].note = -1;
    invalid.extras[2].role = 99;
    invalid.extras[3].note = 128;
    check (heard (invalid, p) == heard (Kit{}, p), "invalid and unassigned mappings fall back");
    auto file = midiFile (p, 1, 120, viewOf (k), "Kit");
    for (int pitch : {36,80,81,82,83})
    {
        bool found = false;
        for (size_t i = 1; i < file.size(); ++i) if (file[i-1] == 0x99 && file[i] == pitch) found = true;
        check (found, "single track MIDI uses the same gestures");
    }
    for (int player = 0; player < 3; ++player)
    {
        Slot s;
        s.genre = 11;
        s.drummer = player;
        s.fillEvery = 0;
        const auto solo = heard (k, perform (s, 2));
        check (solo.count (80) > 0, "main percussion low stroke");
        s.genre = 0;
        const auto regular = perform (s, 2);
        check (heard (k, regular) == heard (Kit{}, regular), "no leakage into normal kit");
        s.layer.enabled = s.layer.solo = true;
        s.layer.player = player;
        s.layer.density = 1;
        const auto layer = heard (k, perform (s, 2));
        check (layer.count (80) > 0 && layer.count (player == 2 ? 81 : 82) > 0, "second player uses mapped articulations");
    }
}
