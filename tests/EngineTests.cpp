#include "../Source/engine/Performer.h"
#include "../Source/engine/Player.h"
#include "../Source/engine/Rng.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <map>
#include <set>
#include <algorithm>
#include <tuple>
using namespace drm;

static constexpr int percussionGenre = 11;
static int failures = 0;
#define CHECK(c, ...) do { if (! (c)) { ++failures; std::printf ("FAIL %s:%d  ", __FILE__, __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

static Slot slotFor (int g, int d, int p) { Slot s; s.genre = g; s.drummer = d; s.pattern = p; s.name = "Test"; return s; }

static void content()
{
    std::vector<std::pair<std::string, Lanes>> all;
    int takes = 0;
    for (int g = 0; g < kNumGenres; ++g)
    {
        const auto& G = genre (g);
        auto add = [&] (const PatternDef& d)
        {
            try { all.emplace_back (std::string (G.name) + " / " + d.name, parse (d)); }
            catch (const std::exception& e) { CHECK (false, "%s: %s", G.name, e.what()); }
        };
        for (const auto& p : G.patterns) add (p);
        for (const auto& d : G.drummers)
        {
            for (const auto& p : d.own) add (p);
            for (const char* c : { d.takeCym, d.takeKick, d.takeSnare }) CHECK (std::string (c).size() == 15, "%s take codes: %s", d.name, c);
            CHECK (std::string (d.kickSpots).size() == 16 && std::string (d.ghostSpots).size() == 16, "%s spots", d.name);
        }
        for (int p = 0; p < 15; ++p)
        {
            Lanes a = groove (slotFor (g, 0, p)), b = groove (slotFor (g, 1, p)), c = groove (slotFor (g, 2, p));
            CHECK (! a.sameNotesAs (b) && ! a.sameNotesAs (c) && ! b.sameNotesAs (c), "%s / %s: two drummers play it the same", G.name, G.patterns[(size_t) p].name);
            takes += 3;
        }
    }
    for (size_t i = 0; i < all.size(); ++i)
        for (size_t j = i + 1; j < all.size(); ++j)
            CHECK (! all[i].second.sameNotesAs (all[j].second), "duplicate pattern: %s = %s", all[i].first.c_str(), all[j].first.c_str());
    // the roster shape decides the total: 15 genre patterns + 3 drummers x 10 own patterns, per genre
    const int perGenre = 15 + 3 * 10;
    const int expected = kNumGenres * perGenre;
    CHECK (all.size() == expected, "expected %d written patterns (%d genres x %d), got %d", expected, kNumGenres, perGenre, (int) all.size());
    std::printf ("content: %d written patterns, %d drummer takes, %d fills\n", (int) all.size(), takes, (int) fills().size());
    for (const auto& f : fills())
    {
        const int per = f.grid == 't' ? 3 : (f.grid == 'x' ? 6 : 4);
        for (const char* l : { f.snare, f.cym, f.tom }) CHECK ((int) std::string (l).size() <= per * f.beats, "fill too long: %s", l);
        CHECK (std::string (f.kick).empty() || (per * f.beats) % (int) std::string (f.kick).size() == 0, "fill kick does not tile: %s", f.kick);
    }
}

static void roster()
{
    CHECK (kNumGenres == 12, "kNumGenres is %d, want 12 (EDM = 10, Percussion = 11)", (int) kNumGenres);
    std::set<std::string> names;
    for (int g = 0; g < kNumGenres; ++g)
    {
        const auto& G = genre (g);
        CHECK (G.name != nullptr && G.name[0] != '\0', "genre %d has no name", g);
        CHECK (G.bpm >= 40 && G.bpm <= 300, "%s: bpm %d", G.name, G.bpm);
        CHECK (G.patterns.size() == 15 && G.drummers.size() == 3, "%s: roster shape", G.name);
        for (const auto& d : G.drummers) CHECK (d.name != nullptr && d.name[0] != '\0', "%s: a drummer has no name", G.name);
        names.insert (G.name);
    }
    CHECK ((int) names.size() == kNumGenres, "two genres share a name");
    // explicit named catalog: the roster, in index order, is exactly this — no Punk, nothing renamed
    static const char* const wanted[kNumGenres] = { "Standard Rock", "Indie Rock", "Indie Pop", "Pop", "Black Metal", "Doom Metal",
                                                    "Grunge", "Post Punk", "Synth Pop", "Industrial", "EDM", "Percussion" };
    for (int g = 0; g < kNumGenres; ++g)
        CHECK (std::string (genre (g).name) == wanted[(size_t) g], "genre %d is %s, want %s", g, genre (g).name, wanted[(size_t) g]);
    CHECK (&genre (-1) == &genre (0) && &genre (kNumGenres) == &genre (kNumGenres - 1) && &genre (9999) == &genre (kNumGenres - 1),
           "genre() does not clamp out-of-range indices");
}

static void baselineFacts()
{
    // compatibility fixtures: pattern 0 of three roster genres, quoted straight out of
    // Source/engine/content (Rock, Pop, BlackMetal) so a 3.0 content edit cannot drift silently
    struct Written { int genre; const char* name; const char* kick; const char* snare; const char* cym; };
    static const Written written[] = {
        { 0, "Highway Eight",     "X.......x.x.....", "....X...", "H.h." },
        { 3, "Radio Verse",       "X.......x.......", "....X...", "h.h." },
        { 4, "Traditional Blast", "x.x.", ".x.x", "r.r." },
    };
    auto cycle = [] (const std::string& a, const std::string& b)     // equal, allowing written-lane tiling
    {
        if (a.empty() != b.empty()) return false;
        if (a.empty()) return true;
        const size_t n = std::max (a.size(), b.size());
        for (size_t i = 0; i < n; ++i) if (a[i % a.size()] != b[i % b.size()]) return false;
        return true;
    };
    for (const auto& w : written)
    {
        const auto& d = genre (w.genre).patterns[0];
        CHECK (std::string (d.name) == w.name, "genre %d pattern 0 renamed to %s", w.genre, d.name);
        CHECK (std::string (d.kick) == w.kick && std::string (d.snare) == w.snare && std::string (d.cym) == w.cym,
               "genre %d pattern 0 was rewritten", w.genre);
        const Lanes L = parse (d);
        CHECK (L.perBar == 16 && L.bars == 1, "genre %d pattern 0 shape: perBar %d bars %d", w.genre, L.perBar, L.bars);
        CHECK (cycle (L.k, w.kick) && cycle (L.s, w.snare) && cycle (L.c, w.cym), "genre %d pattern 0 parses differently", w.genre);
    }
    // the note facts a 2.x player would recognise, on the default drummer and take
    auto hasAt = [] (const Performance& p, int voice, double beat, double minVel = 1.0)
    {
        for (const auto& n : p.notes)
            if (n.voice == voice && n.vel >= minVel && std::abs (n.beat - beat) <= 0.02) return true;
        return false;
    };
    {
        Slot s = slotFor (0, 0, 0);                      // Standard Rock / Dale Rourke / Highway Eight
        s.crash = false;                                 // the default beat-0 crash replaces the written hat
        const auto p = perform (s);
        CHECK (std::abs (p.lengthBeats - kCycleBars * 4.0) < 1e-9, "baseline performance length");
        CHECK (hasAt (p, Kick, 0.0, 80) && hasAt (p, Kick, 2.0, 1.0) && hasAt (p, Kick, 2.5, 1.0), "rock kick facts moved");
        CHECK (hasAt (p, Snare, 1.0, 80), "rock backbeat moved");
        CHECK (hasAt (p, HatClosed, 0.0) && hasAt (p, HatClosed, 0.5), "rock hat facts moved");
    }
    {
        const auto p = perform (slotFor (3, 0, 0));      // Pop / Radio Verse
        CHECK (hasAt (p, Kick, 0.0, 80) && hasAt (p, Snare, 1.0, 80) && hasAt (p, HatClosed, 0.5), "pop facts moved");
    }
    {
        Slot s = slotFor (4, 0, 0);                      // Black Metal / Traditional Blast
        s.crash = false;                                 // the default beat-0 crash replaces the written ride
        const auto p = perform (s);
        CHECK (hasAt (p, Kick, 0.0) && hasAt (p, Kick, 0.5), "blast kick facts moved");
        CHECK (hasAt (p, Snare, 0.25) && hasAt (p, Snare, 0.75), "blast snare facts moved");
        CHECK (hasAt (p, Ride, 0.0), "blast ride fact moved");
    }
    const auto f = performFills (slotFor (0, 0, 0));
    CHECK (std::abs (f.lengthBeats - 16.0) < 1e-9 && ! f.notes.empty(), "baseline fill shape");
    for (size_t i = 1; i < f.notes.size(); ++i) CHECK (f.notes[i].beat >= f.notes[i - 1].beat, "baseline fill out of order");
}

static void shuffles()
{
    int same = 0, total = 0;
    for (int g = 0; g < kNumGenres; ++g) for (int d = 0; d < 3; ++d) for (int p = 0; p < 25; ++p)
    {
        Slot s = slotFor (g, d, p);
        std::vector<Lanes> seen { groove (s) };
        for (int n = 1; n <= 6; ++n)
        {
            s.take.fill (n);
            Lanes L = groove (s);
            CHECK (! L.sameNotesAs (seen[0]), "%s d%d p%d shuffle %d equals the original", genre (g).name, d, p, n);
            for (size_t i = 1; i < seen.size(); ++i) { ++total; same += L.sameNotesAs (seen[i]); }
            seen.push_back (L);
        }
    }
    std::printf ("shuffles: %d of %d pairs coincide\n", same, total);
    CHECK (same * 100 < total, "shuffles repeat too often");
}

static void playable()
{
    int worst = 0; long notes = 0;
    for (int g = 0; g < kNumGenres; ++g) for (int d = 0; d < 3; ++d) for (int p = 0; p < 25; ++p)
        for (float x : { 0.0f, 0.5f, 1.0f }) for (double bpm : { 70.0, 125.0, 200.0 })
        {
            Slot s = slotFor (g, d, p);
            s.complexity = s.fillComplexity = s.ghosts = x;
            const auto perf = perform (s, kCycleBars, bpm);
            notes += (long) perf.notes.size();
            int real = 0; for (const auto& n : perf.notes) real += n.voice < PulseBeat;
            CHECK (real > 4, "%s d%d p%d nearly empty", genre (g).name, d, p);
            if (genre (g).drummers[(size_t) d].machine) continue;
            std::map<long, std::set<int>> at;
            for (const auto& n : perf.notes)
            {
                CHECK (n.vel >= 1 && n.vel <= 127, "velocity %d", n.vel);
                CHECK (std::abs (n.ms) <= 70.1f, "timing %f", (double) n.ms);
                if (n.voice >= PulseBeat || n.percussionLayer) continue;    // layered percussion is not one of the drummer's hands
                const int piece = pieceOf (n.voice);
                if (piece != PieceKick && piece != PiecePerc && n.voice != HatPedal) at[std::lround (n.beat * 960)].insert (n.voice);
            }
            for (auto& a : at)
            {
                worst = std::max (worst, (int) a.second.size());
                CHECK (a.second.size() <= 2, "%s / %s p%d (%s) needs %d hands at beat %.2f", genre (g).name, genre (g).drummers[(size_t) d].name, p, patternDef (s).name, (int) a.second.size(), (double) a.first / 960.0);
            }
        }
    std::printf ("playable: most hands in use at once = %d (over %ld notes)\n", worst, notes);
}

static void dynamics()
{
    // backbeats loud and steady, ghosts far below, hats alive in between
    double sum[4] = {}, sq[4] = {}; int n[4] = {};
    int repeats = 0, hats = 0, lastHat = -1, pinned = 0, all = 0;
    for (int g : { 0, 1, 6, 7 }) for (int d = 0; d < 3; ++d) for (int p = 0; p < 25; ++p)
    {
        Slot s = slotFor (g, d, p); s.fillEvery = 0;
        for (const auto& note : perform (s).notes)
        {
            int c = -1;
            if (note.voice == Snare) c = note.vel < 60 ? 1 : (note.vel > 88 ? 0 : -1);
            else if (note.voice == HatClosed) { c = 2; ++hats; repeats += note.vel == lastHat; lastHat = note.vel; }
            else if (note.voice == Kick) c = 3;
            ++all; pinned += note.vel >= 126;
            if (c >= 0) { sum[c] += note.vel; sq[c] += note.vel * note.vel; ++n[c]; }
        }
    }
    const char* names[] = { "backbeat", "ghosts", "closed hat", "kick" };
    double mean[4], sd[4];
    for (int i = 0; i < 4; ++i) { mean[i] = sum[i] / n[i]; sd[i] = std::sqrt (sq[i] / n[i] - mean[i] * mean[i]); std::printf ("  %-11s mean %5.1f  spread %4.1f  (%d notes)\n", names[i], mean[i], sd[i], n[i]); }
    std::printf ("  identical neighbouring hats: %.1f%%, notes at the ceiling: %.2f%%\n", 100.0 * repeats / hats, 100.0 * pinned / all);
    CHECK (mean[0] > 100 && mean[1] < 48 && mean[2] > 55 && mean[2] < 88, "balance is off");
    CHECK (repeats < hats / 25, "machine-gun hats");

    Slot s = slotFor (0, 0, 0);
    auto avg = [] (const Performance& p) { double t = 0; for (auto& x : p.notes) t += x.vel; return t / (double) p.notes.size(); };
    s.intensity = 0.1f; const double soft = avg (perform (s)); s.intensity = 0.95f; const double loud = avg (perform (s));
    CHECK (loud - soft > 30, "intensity does little: %.1f to %.1f", soft, loud);
    CHECK (loud - soft > 35, "pad height does too little");
    s.intensity = 0.62f; s.humanize = 0;
    float ms = 0; for (auto& x : perform (s).notes) ms = std::max (ms, std::abs (x.ms));
    CHECK (ms < 6.0f, "humanize 0 still loose: %f ms", (double) ms);
    // complexity adds notes steadily
    s.humanize = 0.5f; size_t before = 0;
    for (float x = 0; x <= 1.01f; x += 0.25f) { s.complexity = x; size_t c = 0; for (auto& n : perform (s).notes) c += n.voice < PulseBeat; std::printf ("  complexity %.2f -> %d notes\n", (double) x, (int) c); CHECK (c + 6 >= before, "complexity went backwards"); before = c; }
    // same settings, same performance
    CHECK (perform (s).notes.size() == perform (s).notes.size() && perform (s).notes[20].vel == perform (s).notes[20].vel, "not repeatable");
}

struct Rig
{
    Player player; std::vector<MidiOut> out; std::vector<MidiIn> in; Host host; std::vector<std::pair<double, MidiOut>> log;
    Rig() { for (int i = 0; i < kNumSlots; ++i) { auto a = std::make_unique<SlotAudio>(); Slot s = slotFor (i % kNumGenres, i % 3, i); a->main = perform (s); a->fill = performFills (s); player.setSlot (i, std::move (a)); } host.playing = true; }
    void run (double beats, std::vector<std::pair<double, MidiIn>> events = {}, int block = 512)
    {
        const double bps = host.bpm / 60.0 / host.sampleRate; const double end = host.ppq + beats;
        while (host.ppq < end - 1e-9)
        {
            const int n = std::min (block, (int) std::ceil ((end - host.ppq) / bps - 1e-6));
            in.clear();
            for (auto& e : events) if (e.first >= host.ppq - 1e-9 && e.first < host.ppq + n * bps - 1e-9) { auto m = e.second; m.sample = std::min (n - 1, std::max (0, (int) std::lround ((e.first - host.ppq) / bps))); in.push_back (m); }
            player.process (host, n, in, out);
            for (auto& o : out) { CHECK (o.sample >= 0 && o.sample < std::max (n, 1), "sample out of block"); log.push_back ({ host.ppq + o.sample * bps, o }); }
            host.ppq += n * bps;
        }
    }
    int ons() const { int c = 0; for (auto& l : log) c += l.second.velocity > 0; return c; }
};

static void playback()
{
    {   // what you hear is what you drag, whatever the buffer size
        const auto f = midiFile (perform (slotFor (0, 0, 0)), 16, 120, viewOf (Kit()), "x"); int written = 0;
        for (size_t i = 22; i + 2 < f.size(); ++i) if (f[i] == 0x99 && f[i + 1] < 128 && f[i + 2] > 0 && f[i + 2] < 128) { ++written; i += 2; }
        for (int block : { 64, 512, 1024, 4096 })
        {
            Rig r; r.run (64.0, {}, block);
            CHECK (std::abs (r.ons() - written) <= 3, "block %d: played %d of %d notes", block, r.ons(), written);
        }
    }
    {   // every note on gets its note off
        Rig r; r.run (16.0); r.host.playing = false; r.run (1.0);
        std::map<int, int> open; for (auto& l : r.log) open[l.second.note] += l.second.velocity > 0 ? 1 : -1;
        for (auto& o : open) CHECK (o.second == 0, "note %d left hanging (%d)", o.first, o.second);
    }
    {   // all-notes-off / panic: sounding notes released, nothing new starts, a slot request resumes
        Rig r; r.run (6.0); CHECK (r.ons() > 5, "panic test setup: nothing playing");
        r.player.allNotesOff(); const int before = r.ons(); r.run (2.0);
        CHECK (r.ons() == before, "panic: notes started after all-notes-off");
        std::map<int, int> open; for (auto& l : r.log) open[l.second.note] += l.second.velocity > 0 ? 1 : -1;
        for (auto& o : open) CHECK (o.second == 0, "panic left a note hanging");
        r.player.requestSlot = 3; r.run (8.0); CHECK (r.ons() > before, "panic: slot request did not resume playing");
    }
    {   // panic, queued just before it: a pending slot tap / audition must not resurrect the music in the same breath
        Rig r; r.run (6.0); const int before = r.ons();
        r.player.requestSlot = 5; r.player.auditionNote = 36 + 128 * 100; r.player.allNotesOff();
        r.run (8.0);   // many blocks: the panic must hold, not just for one block
        CHECK (r.ons() == before, "panic: a request queued before Stop restarted playing (%d -> %d)", before, r.ons());
        std::map<std::pair<int, int>, int> open; for (auto& l : r.log) open[{ l.second.channel, l.second.note }] += l.second.velocity > 0 ? 1 : -1;
        for (auto& o : open) CHECK (o.second == 0, "panic race left a note hanging");
        r.player.requestSlot = 3; r.run (8.0); CHECK (r.ons() > before, "panic: a slot tapped after Stop did not resume");
    }
    {   // panic while the drummer is off: your own passed-through notes are silenced too, exactly once
        Rig r; r.player.enabled = false;
        r.run (2.0, { { 1.0, { 0, 90, 90, true, 3 } } });
        r.player.allNotesOff(); r.run (1.0);
        int offs = 0; for (auto& l : r.log) if (l.second.channel == 3 && l.second.note == 90 && l.second.velocity == 0) ++offs;
        CHECK (offs == 1, "panic while off: passed note got %d offs, want 1", offs);
        r.run (1.0, { { r.host.ppq, { 0, 90, 0, false, 3 } } });   // the player's real note-off arrives late
        offs = 0; for (auto& l : r.log) if (l.second.channel == 3 && l.second.note == 90 && l.second.velocity == 0) ++offs;
        CHECK (offs == 1, "panic while off: late note-off echoed again (%d offs)", offs);
    }
    {   // same with the drummer on: a passed note (outside the slot keys) is silenced by panic, not left ringing
        Rig r; r.run (2.0, { { 1.0, { 0, 90, 80, true, 3 } } }); CHECK (r.ons() > 3, "passed-notes setup");
        r.player.allNotesOff(); const int before = r.ons(); r.run (2.0);
        int offs = 0; for (auto& l : r.log) if (l.second.channel == 3 && l.second.note == 90 && l.second.velocity == 0) ++offs;
        CHECK (offs == 1, "panic: passed note got %d offs, want 1", offs);
        CHECK (r.ons() == before, "panic: drummer restarted after silencing passed notes");
    }
    {   // keys mode: silent until a slot key is held, stops on release
        Rig r; r.player.mode = 1;
        r.run (12.0, { { 4.0, { 0, 48 + 5, 100, true, 1 } }, { 8.0, { 0, 48 + 5, 0, false, 1 } } });
        for (auto& l : r.log) if (l.second.velocity > 0) CHECK (l.first > 3.99 && l.first < 8.01, "keys mode played at %.2f", l.first);
        CHECK (r.ons() > 5, "keys mode never played");
        for (auto& l : r.log) CHECK (l.second.channel == 10, "trigger key leaked to the kit");
    }
    {   // back-to-back slot clips switch exactly on the bar
        Rig r; r.player.mode = 1;
        r.run (4.0, { { 0.0, { 0, 48, 100, true, 1 } } }); CHECK (r.player.playingSlot == 0, "slot 0");
        r.run (4.0, { { 4.0, { 0, 49, 100, true, 1 } }, { 4.0, { 0, 48, 0, false, 1 } } }); CHECK (r.player.playingSlot == 1, "slot 1, got %d", r.player.playingSlot.load());
    }
    {   // follow mode: a live key press waits for the bar line
        Rig r; r.run (3.0, { { 1.5, { 0, 48 + 7, 100, true, 1 } } }); CHECK (r.player.playingSlot == 0 && r.player.queuedSlot == 7, "queue");
        r.run (2.0); CHECK (r.player.playingSlot == 7, "switch");
    }
    {   // off = your own MIDI passes through untouched, nothing added
        Rig r; r.player.enabled = false;
        r.run (8.0, { { 1.0, { 0, 50, 77, true, 3 } }, { 2.0, { 0, 50, 0, false, 3 } } });
        CHECK (r.log.size() == 2 && r.log[0].second.velocity == 77 && r.log[0].second.channel == 3, "bypass is not clean (%d events)", (int) r.log.size());
    }
    {   // fill key, then a crash on the next bar
        Rig r; r.run (8.0, { { 4.0, { 0, 68, 100, true, 1 } }, { 7.9, { 0, 68, 0, false, 1 } } });
        r.run (0.5); bool crash = false; for (auto& l : r.log) crash = crash || (l.second.note == 49 && l.second.velocity > 0 && std::abs (l.first - 8.0) < 0.05);
        CHECK (crash, "no crash after a triggered fill");
    }
    {   // preview runs with the transport stopped
        Rig r; r.host.playing = false; r.player.preview = true; r.run (8.0); CHECK (r.ons() > 10, "preview silent");
    }
    {   // loop jump
        Rig r; r.run (8.0); r.host.ppq = 0; const int before = r.ons(); r.run (8.0); CHECK (r.ons() > before + 10, "loop");
    }
}

static void kits()
{
    // a bare kit plays every groove using only its nine drums
    const Kit bare; std::set<int> have (bare.notes.begin(), bare.notes.end());
    for (int g = 0; g < kNumGenres; ++g) for (int d = 0; d < 3; ++d) for (int p = 0; p < 25; ++p)
    {
        int heard = 0;
        for (const auto& n : perform (slotFor (g, d, p)).notes) route (viewOf (bare), n.voice, n.alt, n.vel, [&] (int note, int v, int) { ++heard; CHECK (have.count (note) == 1, "stray note %d", note); CHECK (v >= 1 && v <= 127, "vel %d", v); });
        CHECK (heard > 8, "%s d%d p%d (%s) nearly silent on the basic kit: %d", genre (g).name, d, p, patternDef (slotFor (g, d, p)).name, heard);
    }
    // extras: off = silent; a shaker on 16ths plays in every groove; layers double the snare; claps go to a clap once there is one
    Kit k; k.extras[0] = { "Shaker", true, 70, 20 }; k.extras[1] = { "Noise snare", true, 71, guessRole ("Noise snare") }; k.extras[2] = { "Claps", false, 39, guessRole ("Claps") };
    auto count = [&] (int g, int p, int note) { int c = 0; Slot s = slotFor (g, 0, p); s.fillEvery = 0; for (const auto& n : perform (s).notes) route (viewOf (k), n.voice, n.alt, n.vel, [&] (int x, int, int) { c += x == note; }); return c; };
    CHECK (count (0, 0, 70) == 256, "shaker 16ths: %d", count (0, 0, 70));
    CHECK (count (0, 0, 71) == count (0, 0, 38), "snare layer");
    CHECK (count (3, 1, 39) == 0, "an extra that is off made a sound"); const int before = count (3, 1, 38); k.extras[2].on = true;
    CHECK (count (3, 1, 39) > 16, "claps"); CHECK (count (3, 1, 38) == before, "snare lost to the clap");
    CHECK (std::string (roles()[(size_t) guessRole ("Cowbell")].name) == "Cowbell parts" && std::string (roles()[(size_t) guessRole ("Ride Bell")].name) == "Ride bell parts" && guessRole ("Bob") == 0
           && std::string (roles()[(size_t) guessRole ("Side Stick")].name) == "Side stick parts", "name guessing");
    CHECK (guessRole ("Shaker") == 13, "Shaker follows the written part");
    CHECK (roles().size() == 25, "roles table");
    for (int i = 0; i < (int) roles().size(); ++i) CHECK (i == 0 || (roles()[(size_t) i].voice >= 0 && roles()[(size_t) i].voice < NumVoices), "role %d voice out of range", i);
    // the percussion layer stays audible on the bare kit too: a perc voice with no drum folds to one you own
    int layerHeard = 0;
    for (int g = 0; g < kNumGenres; ++g)
    {
        Slot s = slotFor (g, 0, 0); s.fillEvery = 0; s.layer.enabled = true;
        int heard = 0;
        for (const auto& n : perform (s).notes) if (n.percussionLayer)
            route (viewOf (bare), n.voice, n.alt, n.vel, [&] (int note, int v, int)
            {
                ++heard;
                CHECK (have.count (note) == 1, "%s layer stray note %d", genre (g).name, note);
                CHECK (v >= 1 && v <= 127, "%s layer vel %d", genre (g).name, v);
            });
        CHECK (heard > 0, "%s: the layer is silent on the basic kit", genre (g).name);
        layerHeard += heard;
    }
    CHECK (layerHeard > kNumGenres, "the layer barely sounds on the basic kit: %d", layerHeard);
}

static void feel()
{
    // the pad never goes backwards or stalls for long, and both ends are worth going to
    int stuck = 0;
    for (int g = 0; g < kNumGenres; ++g) for (int d = 0; d < 3; ++d) for (int p = 0; p < 25; ++p)
    {
        Slot s = slotFor (g, d, p); s.fillEvery = 0; int last = -1, first = 0;
        for (float x : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
        {
            s.complexity = x; int c = 0; for (auto& n : perform (s).notes) c += n.voice < PulseBeat;
            if (last >= 0) CHECK (c + 10 >= last, "%s d%d p%d: moving right to %.2f lost notes (%d to %d)", genre (g).name, d, p, (double) x, last, c);
            if (last < 0) first = c;
            last = c;
        }
        stuck += last - first < 16;
    }
    CHECK (stuck < 25, "%d grooves ignore the pad", stuck);
    // a small move on the pad must not re-roll the notes that stay
    Slot s = slotFor (0, 2, 3); s.complexity = 0.60f; const auto a = perform (s); s.complexity = 0.66f; const auto b = perform (s);
    int kept = 0, moved = 0;
    for (auto& x : a.notes) for (auto& y : b.notes) if (x.voice == y.voice && std::abs (x.beat - y.beat) < 1e-6 && std::abs (x.ms - y.ms) < 30) { ++kept; moved += std::abs (x.ms - y.ms) > 0.01f || std::abs (x.vel - y.vel) > 6; }
    CHECK (moved * 12 < kept, "moving the pad re-rolled %d of %d notes", moved, kept);
}

static std::array<Slot, kNumSlots> band()
{
    std::array<Slot, kNumSlots> b;
    static const char* const names[] = { "Intro", "Verse 1", "Verse 2", "Pre-Chorus", "Chorus 1", "Chorus 2", "Post-Chorus", "Bridge", "Breakdown", "Solo", "Build", "Last Chorus", "Outro" };
    for (int i = 0; i < kNumSlots; ++i) { b[(size_t) i] = slotFor (i % kNumGenres, i % 3, i); b[(size_t) i].name = i < 13 ? names[i] : "Slot"; b[(size_t) i].intensity = i == 4 || i == 5 || i == 11 ? 0.8f : 0.5f; }
    return b;
}
static double loudness (const Performance& p, double from, double to) { double v = 0; int n = 0; for (auto& x : p.notes) if (x.beat >= from - 0.01 && x.beat < to - 0.01 && x.voice < PulseBeat) { v += x.vel; ++n; } return n ? v / n : 0; }
static int notesIn (const Performance& p, double from, double to) { int n = 0; for (auto& x : p.notes) n += x.beat >= from - 0.01 && x.beat < to - 0.01 && x.voice < PulseBeat; return n; }

static void parts()
{
    // Shuffle leaves a locked part exactly as it was, down to touch and timing, and changes something else
    int changed = 0, total = 0; double kept = 0, all = 0;
    for (int g = 0; g < kNumGenres; ++g) for (int d = 0; d < 3; ++d) for (int p = 0; p < 25; p += 4) for (int part = 0; part < Slot::NumParts; ++part)
    {
        Slot s = slotFor (g, d, p); s.fillEvery = 0; reshuffle (s); s.locks = (uint8_t) (1 << part);
        const Lanes before = groove (s); const auto was = perform (s); const Slot old = s;
        ++total; if (! reshuffle (s)) { CHECK (s.take == old.take, "a failed shuffle changed the groove"); continue; }
        ++changed; const Lanes now = groove (s); const auto is = perform (s);
        CHECK (now.sameNotesAs (before) == false, "nothing changed");
        const std::string Lanes::* lane[] = { &Lanes::k, &Lanes::s, &Lanes::c, &Lanes::t };
        const auto& a = before.*lane[part]; const auto& b = now.*lane[part];
        for (size_t i = 0; i < std::max (a.size(), b.size()); ++i) CHECK (a[i % a.size()] == b[i % b.size()], "%s d%d p%d: locked part %d moved", genre (g).name, d, p, part);
        if (part == Slot::PartKick) for (auto& x : was.notes) if (x.voice == Kick) { ++all; for (auto& y : is.notes) if (y.voice == Kick && std::abs (x.beat - y.beat) < 1e-6 && std::abs (x.ms - y.ms) < 0.01f && std::abs (x.vel - y.vel) < 3) { ++kept; break; } }
    }
    std::printf ("locks: %d of %d shuffles found something new, %.1f%% of locked kicks untouched\n", changed, total, 100.0 * kept / all);
    CHECK (changed * 100 > total * 97, "locked shuffles run dry"); CHECK (kept > all * 0.96, "locked kicks drift");
    Slot s = slotFor (0, 0, 0); s.locks = 15; CHECK (! reshuffle (s), "everything is locked");
}

static void ownParts()
{
    // (a) only the kick is unlocked, but the kick is yours: there is nothing audible left to shuffle
    {
        Slot s = slotFor (0, 0, 0); s.locks = (uint8_t) ~1; s.ownKick = true;       // every part locked except kick
        const auto take = s.take;
        CHECK (! reshuffle (s), "reshuffle with own kick as the only unlocked part should fail");
        CHECK (s.take == take, "a failed own-kick reshuffle changed the take");
        s.ownKick = false; s.mutes = (uint8_t) (1 << PieceKick);                    // same story when the kick is merely muted
        CHECK (! reshuffle (s), "reshuffle with muted kick as the only unlocked part should fail");
        CHECK (s.take == take, "a failed muted-kick reshuffle changed the take");
        s.mutes = 0; CHECK (reshuffle (s), "reshuffle with an audible unlocked kick should succeed");
    }
    // (b) your own snare replaces the drummer's everywhere, fills included: no generated snare in fill bars
    {
        int controls = 0;
        for (int g = 0; g < kNumGenres; ++g) for (int d = 0; d < 3; ++d) for (int p = 0; p < 15; ++p)
        {
            Slot s = slotFor (g, d, p);
            int generated = 0; for (auto& n : performFills (s).notes) generated += n.voice == Snare;
            if (generated == 0) continue;
            ++controls;
            s.ownSnare = true;
            int leaked = 0; for (auto& n : performFills (s).notes) leaked += n.voice == Snare;
            CHECK (leaked == 0, "%s d%d p%d: %d generated snares in fills despite own snare", genre (g).name, d, p, leaked);
        }
        CHECK (controls > 20, "own-snare fill test has no controls (%d)", controls);
        std::printf ("own parts: %d fill controls had generated snares, all silenced by own snare\n", controls);
    }
    // (c) a crash that lands after a fill bar really has a fill in that bar's last beat
    // (kick / snare / toms / crash — the parts a fill plays there; the groove lane is masked off in a fill)
    {
        int checked = 0;
        for (int g : { 0, 1, 2, 6 }) for (int d = 0; d < 3; ++d) for (int p = 0; p < 10; ++p)
        {
            Slot s = slotFor (g, d, p); s.fillEvery = 2; s.crash = true;
            const auto perf = perform (s, 16, 120.0);
            for (auto& n : perf.notes)
            {
                const bool crashy = n.voice == Crash1 || n.voice == Crash2 || n.voice == China || n.voice == Splash;
                const long bar = std::lround (n.beat / 4.0);
                if (! crashy || bar < 1 || std::abs (n.beat - bar * 4.0) > 0.08) continue;
                ++checked;
                bool fill = false;
                for (auto& m : perf.notes)
                {
                    if (m.beat < (bar - 1) * 4.0 + 3.0 - 0.08 || m.beat >= bar * 4.0 - 0.01) continue;
                    if (m.voice == Kick || m.voice == Snare || m.voice == Clap || (m.voice >= Crash1 && m.voice <= TomFloor)) fill = true;
                }
                CHECK (fill, "%s d%d p%d: crash into bar %ld with no fill in the bar before", genre (g).name, d, p, bar);
            }
        }
        CHECK (checked > 20, "crash-after-fill test checked only %d crashes", checked);
        std::printf ("own parts: %d post-fill crashes checked\n", checked);
    }
}

using Touch = std::tuple<double, float, int, int, int>;      // beat, ms, voice, vel, alt: a note including its touch
static std::vector<Touch> touches (const Performance& p, bool layer)
{
    std::vector<Touch> t;
    for (const auto& n : p.notes) if (n.percussionLayer == layer) t.emplace_back (n.beat, n.ms, n.voice, n.vel, n.alt);
    std::sort (t.begin(), t.end());
    return t;
}
using Hit = std::pair<double, int>;                          // beat, voice: an audible note, touch aside
static std::vector<Hit> hits (const Performance& p, bool layer)
{
    std::vector<Hit> h;
    for (const auto& n : p.notes) if (n.percussionLayer == layer && n.vel > 0) h.emplace_back (n.beat, n.voice);
    std::sort (h.begin(), h.end());
    return h;
}

static void percussionLayer()
{
    // (a) shipped defaults: a slot that never mentions the layer is exactly a 2.x slot
    {
        Slot s;
        CHECK (! s.layer.enabled && s.layer.player == 0 && s.layer.pattern == 0 && s.layer.mode == 0 && s.layer.take == 0
               && s.layer.density == 0.5f && s.layer.intensity == 0.6f && ! s.layer.muted && ! s.layer.solo, "layer defaults moved");
        CHECK (Note {}.percussionLayer == false, "note layer flag default");
    }

    // (b) enabling the layer never touches the groove: primary notes identical note for note,
    //     layer rides on top, sorted, inside the velocity range, and fully repeatable
    int layerAll = 0;
    std::vector<int> perGenre ((size_t) kNumGenres, 0);
    for (int g = 0; g < kNumGenres; ++g) for (int d = 0; d < 3; ++d) for (int p : { 0, 5, 7, 16, 24 })
    {
        Slot base = slotFor (g, d, p); base.fillEvery = 0;
        Slot on = base; on.layer.enabled = true;
        const auto a = perform (base), b = perform (on);
        CHECK (touches (a, false) == touches (b, false), "%s d%d p%d: enabling the layer changed the groove", genre (g).name, d, p);
        for (size_t i = 1; i < b.notes.size(); ++i) CHECK (b.notes[i].beat >= b.notes[i - 1].beat, "%s d%d p%d: layer notes out of order", genre (g).name, d, p);
        for (const auto& n : b.notes) CHECK (n.vel >= 1 && n.vel <= 127, "%s d%d p%d: velocity %d out of range", genre (g).name, d, p, n.vel);
        const int n = (int) touches (b, true).size();
        perGenre[(size_t) g] += n; layerAll += n;
        const auto c = perform (on);       // deterministic percussion: same slot, same layer
        CHECK (c.notes.size() == b.notes.size(), "%s d%d p%d: layer not repeatable", genre (g).name, d, p);
        for (size_t i = 0; i < std::min (c.notes.size(), b.notes.size()); ++i)
            CHECK (c.notes[i].beat == b.notes[i].beat && c.notes[i].ms == b.notes[i].ms && c.notes[i].voice == b.notes[i].voice
                   && c.notes[i].vel == b.notes[i].vel && c.notes[i].alt == b.notes[i].alt,
                   "%s d%d p%d: layer note %d re-rolled", genre (g).name, d, p, (int) i);
    }
    CHECK (layerAll > 0, "the layer never plays");
    for (int g = 0; g < kNumGenres; ++g) CHECK (perGenre[(size_t) g] > 0, "%s: the layer has nothing to say", genre (g).name);
    const int percussionNotes = perGenre[percussionGenre];
    CHECK (percussionNotes >= 10, "the percussion genre's layer is nearly empty: %d notes", percussionNotes);

    // (c) mute and solo are about the layer only. Muted silences the layer entirely. Solo
    //     isolates the second percussionist: every primary event is removed and what is
    //     left is exactly the layer as the corresponding mixed version played it
    for (int g : { 0, 5, percussionGenre }) for (int p : { 0, 7 })
    {
        Slot on = slotFor (g, 0, p); on.fillEvery = 0; on.layer.enabled = true;
        Slot muted = on; muted.layer.muted = true;
        Slot solo = on; solo.layer.solo = true;
        const auto both = perform (on), quiet = perform (muted), lone = perform (solo);
        CHECK (hits (quiet, true).empty(), "%s p%d: a muted layer still sounds", genre (g).name, p);
        CHECK (touches (quiet, false) == touches (both, false), "%s p%d: muting the layer touched the groove", genre (g).name, p);
        CHECK (! hits (lone, true).empty(), "%s p%d: a soloed layer is silent", genre (g).name, p);
        CHECK (touches (lone, false).empty() && hits (lone, false).empty(), "%s p%d: solo keeps primary notes", genre (g).name, p);
        CHECK (hits (lone, true) == hits (both, true), "%s p%d: solo changed the mixed layer", genre (g).name, p);
        // the same under the listening modes: solo isolates the layer it played in the mix
        for (int m : { 1, 2 })
        {
            Slot shy = on; shy.layer.mode = m;
            Slot proud = shy; proud.layer.solo = true;
            const auto a = perform (shy), b = perform (proud);
            CHECK (! hits (b, true).empty(), "%s p%d: a soloed layer (mode %d) is silent", genre (g).name, p, m);
            CHECK (touches (b, false).empty() && hits (b, false).empty(), "%s p%d: solo (mode %d) keeps primary notes", genre (g).name, p, m);
            CHECK (hits (b, true) == hits (a, true), "%s p%d: solo (mode %d) changed the mixed layer", genre (g).name, p, m);
        }
    }

    // (d) takes, patterns, modes and players belong to the layer: whatever they are set to,
    //     the groove is byte-for-byte what it was without the layer
    int variedPattern = 0, variedMode = 0, variedPlayer = 0;
    for (int g = 0; g < kNumGenres; ++g) for (int p : { 0, 7 })
    {
        Slot base = slotFor (g, 0, p); base.fillEvery = 0; base.layer.enabled = true;
        const auto groove = touches (perform (base), false);
        std::vector<std::vector<Hit>> byTake, byPattern, byMode, byPlayer;
        for (int v = 0; v < 3; ++v)
        {
            auto ordered = [] (const std::vector<Hit>& h)
            {
                for (size_t i = 1; i < h.size(); ++i) if (h[i].first < h[i - 1].first) return false;
                return true;
            };
            Slot s = base; s.layer.take = v;      byTake.push_back (hits (perform (s), true));
            CHECK (touches (perform (s), false) == groove, "%s p%d: layer take %d moved the groove", genre (g).name, p, v);
            CHECK (ordered (byTake.back()), "%s p%d: layer take %d out of order", genre (g).name, p, v);
            s = base; s.layer.pattern = v; byPattern.push_back (hits (perform (s), true));
            CHECK (touches (perform (s), false) == groove, "%s p%d: layer pattern %d moved the groove", genre (g).name, p, v);
            CHECK (ordered (byPattern.back()), "%s p%d: layer pattern %d out of order", genre (g).name, p, v);
            s = base; s.layer.mode = v;    byMode.push_back (hits (perform (s), true));
            CHECK (touches (perform (s), false) == groove, "%s p%d: layer mode %d moved the groove", genre (g).name, p, v);
            CHECK (ordered (byMode.back()), "%s p%d: layer mode %d out of order", genre (g).name, p, v);
            s = base; s.layer.player = v;  byPlayer.push_back (hits (perform (s), true));
            CHECK (touches (perform (s), false) == groove, "%s p%d: layer player %d moved the groove", genre (g).name, p, v);
            CHECK (ordered (byPlayer.back()), "%s p%d: layer player %d out of order", genre (g).name, p, v);
        }
        if (byPattern[0] != byPattern[1] || byPattern[1] != byPattern[2]) ++variedPattern;
        if (byMode[0] != byMode[1] || byMode[1] != byMode[2]) ++variedMode;
        if (byPlayer[0] != byPlayer[1] || byPlayer[1] != byPlayer[2]) ++variedPlayer;
    }
    CHECK (variedPattern * 2 >= kNumGenres, "the layer pattern choice rarely matters (%d of %d genres)", variedPattern, kNumGenres);
    CHECK (variedMode > 0, "the layer mode never changes anything");
    CHECK (variedPlayer > 0, "the layer player never changes anything");

    // (e) density thins from the top, intensity lifts the whole layer
    long thin = 0, thick = 0; double soft = 0, loud = 0; int softN = 0, loudN = 0;
    for (int g = 0; g < kNumGenres; ++g)
    {
        Slot base = slotFor (g, 0, 0); base.fillEvery = 0; base.layer.enabled = true;
        Slot s = base; s.layer.density = 0.0f; thin += (long) hits (perform (s), true).size();
        s = base; s.layer.density = 1.0f; thick += (long) hits (perform (s), true).size();
        s = base; s.layer.intensity = 0.05f;
        for (const auto& t : touches (perform (s), true)) { soft += std::get<3> (t); ++softN; }
        s = base; s.layer.intensity = 0.95f;
        for (const auto& t : touches (perform (s), true)) { loud += std::get<3> (t); ++loudN; }
    }
    CHECK (thick >= thin, "density runs backwards: %ld thin vs %ld thick", thin, thick);
    CHECK (thick > thin, "density does nothing: %ld thin vs %ld thick", thin, thick);
    if (softN > 0 && loudN > 0)
        CHECK (loud / loudN > soft / softN + 4, "layer intensity does little: %.1f vs %.1f", soft / softN, loud / loudN);

    // (f) fills layer too, and the fill's groove part is untouched
    int fillLayer = 0;
    for (int g = 0; g < kNumGenres; ++g) for (int p : { 0, 7 })
    {
        Slot base = slotFor (g, 0, p);
        const auto plain = performFills (base);
        Slot on = base; on.layer.enabled = true;
        const auto with = performFills (on);
        CHECK (touches (plain, false) == touches (with, false), "%s p%d: the layer changed the fills", genre (g).name, p);
        for (size_t i = 1; i < with.notes.size(); ++i) CHECK (with.notes[i].beat >= with.notes[i - 1].beat, "%s p%d: fill layer out of order", genre (g).name, p);
        fillLayer += (int) hits (with, true).size();
    }
    CHECK (fillLayer > 0, "fills never layer");

    // (g) the song carries the layer: marks untouched, grooves untouched, percussion where the sections ask for it
    const auto b = band();
    const Song song = suggestSong (b);
    std::vector<SectionMark> marks;
    const auto plain = performSong (song, b, 124, &marks);
    auto layered = b;
    for (auto& s : layered) s.layer.enabled = true;
    std::vector<SectionMark> marks2;
    const auto full = performSong (song, layered, 124, &marks2);
    CHECK (marks.size() == marks2.size(), "song marks moved");
    for (size_t i = 0; i < std::min (marks.size(), marks2.size()); ++i)
        CHECK (marks[i].beat == marks2[i].beat && marks[i].slot == marks2[i].slot, "song mark %d moved", (int) i);
    CHECK (touches (plain, false) == touches (full, false), "the layer changed the song's grooves");
    for (size_t i = 1; i < full.notes.size(); ++i) CHECK (full.notes[i].beat >= full.notes[i - 1].beat, "song layer out of order");
    CHECK (! hits (full, true).empty(), "the song never layers");
    auto audibleIn = [] (const Performance& p, bool layer, double from, double to)
    {
        for (const auto& n : p.notes)
            if (n.percussionLayer == layer && n.vel > 0 && n.beat >= from - 1e-9 && n.beat < to - 1e-9) return true;
        return false;
    };
    bool anySection = false;
    for (size_t i = 0; i + 1 < marks2.size() && i < song.sections.size(); ++i)
        anySection = anySection || audibleIn (full, true, marks2[i].beat, marks2[i + 1].beat);
    CHECK (anySection, "no section of the song carries the layer");
    auto mutedBand = layered;
    for (auto& s : mutedBand) s.layer.muted = true;
    const auto hushed = performSong (song, mutedBand, 124);
    CHECK (hits (hushed, true).empty(), "a song of muted layers still sounds");
    CHECK (touches (hushed, false) == touches (plain, false), "muting the layer changed the song's grooves");
}

static void trims()
{
    int last = 0; for (int t = -10; t <= 10; ++t) { const int v = trimmed (40, t); CHECK (v >= last, "trim goes backwards"); last = v; }
    CHECK (trimmed (34, 0) == 34 && trimmed (34, 6) > 50 && trimmed (120, 10) <= 127 && trimmed (110, -10) < 45 && trimmed (1, -10) == 1, "trim range");
    Kit k; k.trims[1] = 5; k.extras[0] = { "Clap", true, 39, guessRole ("Clap"), -4 }; const auto v = viewOf (k);
    CHECK (finalVelocity (v, 1, 40) > 52 && finalVelocity (v, 0, 40) == 40 && finalVelocity (v, kBasics, 100) < 80, "trim reaches the drum");
}

static void songs()
{
    const auto b = band(); const Song song = suggestSong (b);
    CHECK (song.sections.size() == 10 && song.sections[0].slot == 0 && song.sections[4].slot == 2 && song.sections[8].slot == 11 && song.sections.back().slot == 12, "suggested song");
    std::vector<SectionMark> marks; const auto p = performSong (song, b, 124, &marks);
    CHECK (std::abs (p.lengthBeats - song.bars() * 4.0) < 1e-9 && marks.size() == song.sections.size() + 1, "song length");
    for (size_t i = 1; i < p.notes.size(); ++i) CHECK (p.notes[i].beat >= p.notes[i - 1].beat, "song out of order");
    // pre-chorus (bars 21-24) builds into the chorus; the chorus (25-32) hands over gently to the verse
    CHECK (resolveLead (song, 2, b) == Lead::Build && resolveLead (song, 3, b) == Lead::PullBack, "auto hand-overs");
    CHECK (loudness (p, 92, 96) > loudness (p, 80, 84), "no build: %.1f then %.1f", loudness (p, 80, 84), loudness (p, 92, 96));
    CHECK (loudness (p, 126, 128) < loudness (p, 112, 124) - 8, "no pull-back: %.1f then %.1f", loudness (p, 112, 124), loudness (p, 126, 128));
    int first = 0, second = 0; Song twice; twice.sections = { { 4, 8, Lead::Straight }, { 4, 8, Lead::Straight } }; twice.ending = Ending::None; const auto q = performSong (twice, b, 124);
    int sameFeel = 0; for (auto& x : q.notes) if (x.beat < 32) { ++first; for (auto& y : q.notes) if (y.voice == x.voice && std::abs (y.beat - 32 - x.beat) < 1e-6 && y.vel == x.vel && std::abs (y.ms - x.ms) < 0.05f) { ++sameFeel; break; } } else ++second;
    CHECK (std::abs (first - second) < first / 6 && sameFeel * 4 < first, "the second chorus is a photocopy: %d of %d", sameFeel, first);
    Song stop; stop.sections = { { 1, 4, Lead::Stop }, { 4, 4, Lead::Straight } }; stop.ending = Ending::Hit; const auto t = performSong (stop, b, 124);
    CHECK (notesIn (t, 14.1, 16) == 0 && notesIn (t, 12, 14.1) > 0 && notesIn (t, 32, 33) >= 2 && notesIn (t, 33, 36) == 0 && std::abs (t.lengthBeats - 36) < 1e-9, "stop and final hit");
    CHECK (performSong (Song(), b, 120).notes.empty() && Song().bars() == 0, "empty song");
    Song one; one.sections = { { 0, 1, Lead::Build } }; CHECK (performSong (one, b, 120).notes.size() > 4, "one-bar song");
    std::array<Slot, kNumSlots> plain; for (auto& s : plain) s.name = "Slot"; CHECK (suggestSong (plain).sections.size() == 7, "song without names");
}

static long allocations = 0; static bool counting = false;
static void songPlayback()
{
    const auto b = band(); const Song song = suggestSong (b);
    auto put = [&] (Rig& r) { std::vector<SectionMark> m; auto a = std::make_unique<SlotAudio>(); a->main = performSong (song, b, 120, &m); for (auto& x : m) a->marks.push_back ({ x.beat, x.slot }); r.player.setSong (std::move (a)); r.player.songOn = true; };
    const auto file = midiFile (performSong (song, b, 120), song.bars(), 120, viewOf (Kit()), "Song"); int written = 0;
    for (size_t i = 22; i + 2 < file.size(); ++i) if (file[i] == 0x99 && file[i + 1] < 128 && file[i + 2] > 0 && file[i + 2] < 128) { ++written; i += 2; }
    for (int block : { 64, 1024 }) { Rig r; put (r); r.run (song.bars() * 4 + 16, {}, block); CHECK (std::abs (r.ons() - written) < 8, "song at block %d: played %d of %d", block, r.ons(), written); CHECK (r.player.playingSlot == -1, "song never ends"); }
    { Rig r; put (r); r.host.ppq = 82; r.run (1); CHECK (r.player.playingSlot == 3 && std::abs (r.player.songPosition - 83) < 0.2, "joining mid-song: slot %d", r.player.playingSlot.load());
      r.player.songOn = false; r.run (4); CHECK (r.player.playingSlot >= 0 && r.player.songPosition < 0, "back to slots"); }
    { Rig r; put (r); r.player.songStart = 8; r.run (7.5); CHECK (r.ons() == 0, "started early"); r.run (4); CHECK (r.ons() > 4, "late start"); }
    { Rig r; put (r); r.host.playing = false; r.player.previewSong = true; r.player.previewFrom = 96; r.player.preview = true; r.run (2); CHECK (r.player.playingSlot == 4, "preview from the chorus"); }
    {   // tapping another part while previewing jumps there, and leaves nothing hanging
        Rig r; put (r); r.host.playing = false; r.player.previewSong = true; r.player.preview = true; r.run (1.1); CHECK (r.player.playingSlot == song.sections[0].slot, "preview from the top");
        for (double to : { 96.0, 20.0, 97.3, 0.0, 96.0 }) { r.player.previewSeek = to; r.run (1.1); CHECK (std::abs (r.player.songPosition - (to + 1.1)) < 0.2, "jump to %.1f landed on %.2f", to, r.player.songPosition.load()); }
        CHECK (r.player.playingSlot == 4, "jump to the chorus"); r.player.preview = false; r.run (1);
        std::map<int, int> open; for (auto& l : r.log) open[l.second.note] += l.second.velocity > 0 ? 1 : -1; for (auto& o : open) CHECK (o.second <= 0, "note %d left on after jumping", o.first);
        r.player.previewSeek = 96; r.run (1); const int before = r.ons(); r.player.previewFrom = 0.0; r.player.preview = true; r.run (1); CHECK (r.player.playingSlot == song.sections[0].slot && r.ons() > before, "an old jump must not come back");
    }
    { Rig r; put (r); r.run (2, { { 1, { 0, 50, 90, true, 1 } }, { 1.5, { 0, 30, 90, true, 1 } }, { 1.8, { 0, 30, 0, false, 1 } } }); int own = 0; for (auto& l : r.log) own += l.second.channel == 1; CHECK (own == 2, "keys during a song"); }
    {   // panic in song mode: the song must stay silent for many blocks, not resume on the next one;
        // a preview jump queued before the panic must not bring it back either
        Rig r; put (r); r.run (8); CHECK (r.ons() > 10, "song panic setup"); const int before = r.ons();
        r.player.allNotesOff(); r.run (8);
        CHECK (r.ons() == before, "song panic: song resumed %d notes after Stop", r.ons() - before);
        CHECK (r.player.songPosition < 0, "song panic: song position still running");
        std::map<std::pair<int, int>, int> open; for (auto& l : r.log) open[{ l.second.channel, l.second.note }] += l.second.velocity > 0 ? 1 : -1;
        for (auto& o : open) CHECK (o.second == 0, "song panic left a note hanging");
        r.player.requestSlot = 3; r.run (8); CHECK (r.ons() > before, "song panic: tapping a slot did not resume");
    }
    {   // panic while previewing the song, with a jump line up before it
        Rig r; put (r); r.host.playing = false; r.player.previewSong = true; r.player.preview = true; r.run (2);
        CHECK (r.ons() > 5, "song preview panic setup"); const int before = r.ons();
        r.player.previewSeek = 96; r.player.allNotesOff(); r.run (4);
        CHECK (r.ons() == before, "preview panic: queued jump restarted the song");
    }
}

static void oldBugs()
{
    {   // the fill button must not double the next downbeat
        Rig r; int doubled = 0;
        for (int k = 0; k < 40; ++k)
        {
            r.host.ppq = std::floor (r.host.ppq / 4) * 4 + 4; r.player.requestSlot = k % kNumSlots; r.run (5); r.player.requestFill = true; r.log.clear(); r.run (7);
            double last = -9; for (auto& l : r.log) if (l.second.note == 36 && l.second.velocity > 0) { doubled += l.first - last < 0.04; last = l.first; }
        }
        CHECK (doubled == 0, "%d doubled kicks", doubled);
    }
    {   // switching on mid-note must not strand it
        Rig r; r.player.enabled = false; r.run (1, { { 0, { 0, 50, 100, true, 10 } } }); r.player.enabled = true; r.host.playing = false; r.log.clear(); r.run (1, { { r.host.ppq, { 0, 50, 0, false, 10 } } });
        CHECK (r.log.size() == 1 && r.log[0].second.velocity == 0, "stranded note");
    }
    {   // hosts that stop without note-offs
        Rig r; r.player.mode = 1; r.run (4, { { 0, { 0, 48, 100, true, 1 } } }); r.host.playing = false; r.run (1); r.host.playing = true; r.host.ppq = 0; r.log.clear(); r.run (4); CHECK (r.ons() == 0, "phantom slot");
    }
    {   // never ask for memory on the audio thread
        Rig r; r.out.reserve (4096); r.in.reserve (64); r.run (1); std::vector<MidiIn> none; none.reserve (8);
        allocations = 0; for (int i = 0; i < 6000; ++i) { counting = true; r.player.process (r.host, 256, none, r.out); counting = false; r.host.ppq += 256 * 2.0 / 48000; }
        CHECK (allocations == 0, "%ld allocations while playing", allocations);
    }
}

static void fileOutput()
{
    const Slot s = slotFor (0, 2, 0);
    const auto f = midiFile (perform (s), 4, 120, viewOf (Kit()), "Verse");
    CHECK (f.size() > 200 && f[0] == 'M' && f[12] == 3 && f[13] == 0xC0, "bad header");
    if (FILE* o = std::fopen ("test.mid", "wb")) { std::fwrite (f.data(), 1, f.size(), o); std::fclose (o); }
}

void* operator new (size_t n) { if (counting) ++allocations; if (void* p = std::malloc (n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new (size_t n, const std::nothrow_t&) noexcept { if (counting) ++allocations; return std::malloc (n ? n : 1); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, const std::nothrow_t&) noexcept { std::free (p); }
void operator delete (void* p, size_t) noexcept { std::free (p); }

int main()
{
    content(); roster(); baselineFacts(); if (failures) { std::printf ("%d failures\n", failures); return 1; }
    shuffles(); playable(); dynamics(); feel(); kits(); parts(); ownParts(); percussionLayer(); trims(); songs(); playback(); songPlayback(); oldBugs(); fileOutput();
    std::printf (failures ? "%d failures\n" : "all good\n", failures);
    return failures != 0;
}
