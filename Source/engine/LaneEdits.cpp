#include "LaneEdits.h"
#include "Performer.h"
#include "Sessions.h"
#include "Rng.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace drm
{
namespace
{
constexpr double kEps = 1.0e-9;
constexpr int kNoteCap = 12000;

int meterOf (const Slot& s) { return s.meter == 3 || s.meter == 6 || s.meter == 12 ? s.meter : 4; }
int stepsOf (int meter) { return meter == 4 ? 16 : 12; }

bool stepNeutral (const StepEdit& e)
{
    return e.velocity == -1 && e.probability == 100 && e.offsetMs == 0 && e.repeats == 1 && e.voice == -1 && ! e.flam;
}

bool laneNeutral (const LaneEdit& l)
{
    if (l.pinned || ! l.frozen.empty()) return false;
    if (l.pattern != 0 || l.offsetMs != 0) return false;
    if (l.density != 0.5f || l.accent != 0.5f || l.swing != 0.0f || l.humanize != 0.5f) return false;
    for (const auto& e : l.steps) if (! stepNeutral (e)) return false;
    return true;
}

// The renderer looks for notes no further than 75 ms from their grid line: every micro
// offset lives in Note::ms and stays well inside that window.
float clampMs (float ms) { return std::max (-73.0f, std::min (73.0f, ms)); }

// The same stretch the performer uses (and its inverse). Extra swing moves a note by the
// difference between the two maps, so an edited lane keeps the groove it was played with
// and only leans by what the new swing asks for.
double swung (double beat, float amount, double pair)
{
    if (amount <= 0) return beat;
    const double base = std::floor (beat / pair + kEps) * pair;
    const double x = (beat - base) / pair;
    const double mid = 0.5 + (1.0 / 6.0) * (double) amount;
    return base + pair * (x < 0.5 ? x * mid / 0.5 : mid + (x - 0.5) * (1.0 - mid) / 0.5);
}

double unswung (double beat, float amount, double pair)
{
    if (amount <= 0) return beat;
    const double base = std::floor (beat / pair + kEps) * pair;
    const double x = (beat - base) / pair;
    const double mid = 0.5 + (1.0 / 6.0) * (double) amount;
    return base + pair * (x < mid ? x * 0.5 / mid : 0.5 + (x - mid) * 0.5 / (1.0 - mid));
}

float grooveSwing (const Slot& s, double bpm)
{
    const auto& D = genre (s.genre).drummers[(size_t) s.drummer];
    const float own = D.swing * std::max (0.4f, std::min (1.0f, (float) (1.0 - (bpm - 118.0) / 160.0)));
    return std::clamp (s.swing + own * (1.0f - s.swing), 0.0f, 1.0f);
}

uint32_t slotSeed (const Slot& s)
{
    return mix (mix (mix (0x4C41u, (uint32_t) (s.genre * 31 + s.drummer)), (uint32_t) s.pattern),
                (uint32_t) (s.take[0] * 3 + s.take[1] * 5 + s.take[2] * 7 + s.take[3] * 11));
}

// where a written part goes when the kit has no such drum
uint8_t altOf (int voice, int lane)
{
    switch (voice)
    {
        case Rim: case SideStick: return Snare;
        case HatHalf: return HatOpen;
        case HatPedal: return HatClosed;
        case RideBell: return Ride;
        case Crash2: case China: case Splash: return Crash1;
        case TomLow: return TomMid;
        case Clap: return lane == 1 ? (uint8_t) Snare : kSilent;
        default: return kSilent;
    }
}

// one note in flight through a lane's pipeline
struct W
{
    Note n;
    int bar = 0, step = 0;
    bool grace = false, fresh = false, dead = false;
    int mainOf = -1;
};

// voices and written loudness for the alternative rhythms, one lane at a time
bool laneVoice (int lane, char ch, int& voice, float& level)
{
    auto set = [&] (int v, float l) { voice = v; level = l; return true; };
    switch (lane)
    {
        case 0:
            if (ch == 'X') return set (Kick, 0.92f);
            if (ch == 'x') return set (Kick, 0.80f);
            if (ch == 'o') return set (Kick, 0.58f);
            return false;
        case 1:
            switch (ch)
            {
                case 'X': return set (Snare, 0.92f);
                case 'x': return set (Snare, 0.80f);
                case 'm': return set (Snare, 0.60f);
                case 'g': return set (Snare, 0.30f);
                case 's': return set (SideStick, 0.72f);
                default: return false;
            }
        case 2:
            switch (ch)
            {
                case 'h': return set (HatClosed, 0.59f);
                case 'H': return set (HatClosed, 0.74f);
                case 'i': return set (HatClosed, 0.41f);
                case 'l': return set (HatHalf, 0.66f);
                case 'L': return set (HatHalf, 0.80f);
                case 'o': return set (HatOpen, 0.70f);
                case 'O': return set (HatOpen, 0.81f);
                case 'p': return set (HatPedal, 0.46f);
                default: return false;
            }
        case 3:
            switch (ch)
            {
                case 'r': return set (Ride, 0.58f);
                case 'R': return set (Ride, 0.72f);
                case 'b': return set (RideBell, 0.76f);
                case 'c': return set (Crash1, 0.72f);
                case 'C': return set (Crash1, 0.89f);
                case 'e': return set (Crash2, 0.72f);
                case 'E': return set (Crash2, 0.89f);
                case 'n': return set (China, 0.82f);
                case 'z': return set (Splash, 0.76f);
                default: return false;
            }
        case 4:
            if (ch >= '1' && ch <= '4') return set (TomHi + (ch - '1'), 0.78f);
            if (const char* p = std::strchr ("ABDF", ch); p != nullptr && ch != 0) return set (TomHi + (int) (p - "ABDF"), 0.91f);
            if (const char* p = std::strchr ("auvw", ch); p != nullptr && ch != 0) return set (TomHi + (int) (p - "auvw"), 0.50f);
            return false;
        case 5:
            switch (ch)
            {
                case 't': return set (Tamb, 0.50f);
                case 'T': return set (Tamb, 0.70f);
                case 'k': return set (Clap, 0.70f);
                case 'K': return set (Clap, 0.84f);
                case 'w': return set (Cowbell, 0.60f);
                case 'W': return set (Cowbell, 0.77f);
                case 's': return set (Shaker, 0.38f);
                case 'S': return set (Shaker, 0.56f);
                default: return false;
            }
        default:        // the second percussionist: only drums a basic kit already has
            switch (ch)
            {
                case 'X': return set (Kick, 0.92f);
                case 'x': return set (Kick, 0.75f);
                case 'o': return set (Kick, 0.50f);
                case 'g': return set (Rim, 0.40f);
                case 's': return set (SideStick, 0.62f);
                case 'd': return set (Snare, 0.55f);
                case 'h': return set (HatClosed, 0.50f);
                case 'H': return set (HatClosed, 0.70f);
                case 't': return set (TomMid, 0.62f);
                case 'T': return set (TomHi, 0.75f);
                case 'm': return set (TomFloor, 0.75f);
                default: return false;
            }
    }
}

// The three rhythm alternatives. Wide = 16 steps a bar, narrow = 12 (triplet grids).
const char* rhythm (int pattern, bool wide, int lane, int bar)
{
    static const char* const wideR[3][6][2] =
    {
        {   // sparse
            { "X.......X.......", "X.....o.X.....o." },
            { "....X.......X...", "....X...g...X..." },
            { "x...x...x...x...", "x...x...x...x..x" },
            { "C...............", "r...r...r...r..." },
            { "................", ".............v.." },
            { "t.......t.......", "t.......t.....t." },
        },
        {   // driving
            { "X...x...X...x...", "X...x...X...x.x." },
            { "....X.......X...", "....X.......X..x" },
            { "x.x.x.x.x.x.x.x.", "x.x.x.x.x.x.xxxx" },
            { "C.r.r.r.r.r.r.r.", "C.r.r.r.r.r.r.b." },
            { "x...x...x...x...", "x...x...x...x..x" },
            { "x.x.x.x.x.x.x.x.", "x.x.x.x.x.x.x.x." },
        },
        {   // syncopated
            { "X..x....x..x....", "X..x....x..x...x" },
            { "....X......xx...", "....X......xx..g" },
            { "..x...x...x...x.", "..x...x...x...x." },
            { "C...............", "..c.......r....." },
            { ".....x.....x....", ".....x.....x..w." },
            { "..x..x....x...x.", "..x..x....x...x." },
        },
    };
    static const char* const narrowR[3][6][2] =
    {
        {
            { "X.....X.....", "X.....X...x." },
            { "...X.....X..", "...X.....X.g" },
            { "x..x..x..x..", "x..x..x..x.." },
            { "C...........", "r..r..r..r.." },
            { "............", ".........v.." },
            { "t.....t.....", "t.....t...t." },
        },
        {
            { "X..xX..xX..x", "X..xX..xX..X" },
            { "...X.....X..", "...X.....X.x" },
            { "XxxXxxXxxXxx", "XxxXxxXxxXxx" },
            { "C.r.r.r.r.r.", "C.r.r.r.r.b." },
            { "x..x..x..x..", "x..x..x..x.." },
            { "x.x.x.x.x.x.", "x.x.x.x.xxx." },
        },
        {
            { "X..x..x...x.", "X..x..x...x." },
            { "...X..x...X.", "...X..x...Xg" },
            { "..x..x..x..x", "..x..x..x..x" },
            { "C...........", "..r.....r..." },
            { "....x.....x.", "....x.....x." },
            { "..x..x..x..x", "..x..x..x..x" },
        },
    };
    const int p = std::clamp (pattern, 1, 3) - 1, l = std::clamp (lane, 0, 5), b = bar & 1;
    return (wide ? wideR : narrowR)[(size_t) p][(size_t) l][(size_t) b];
}

// where new notes like to land, per lane
float addWeight (int lane, int step, bool wide, int q)
{
    const bool beat = step % q == 0;
    switch (lane)
    {
        case 0:
            if (wide) return step % 4 == 3 ? 1.0f : (step % 4 == 2 ? 0.75f : (step % 4 == 1 ? 0.55f : 0.0f));
            return step % 3 == 1 ? 0.9f : (step % 3 == 2 ? 0.5f : 0.0f);
        case 1:
            if (wide) return step % 2 == 1 ? 1.0f : (step % 4 == 2 ? 0.45f : 0.0f);
            return step % 3 == 1 ? 0.9f : (step % 3 == 2 ? 0.6f : 0.0f);
        case 2:
            if (wide) return step % 2 == 1 ? 1.0f : 0.6f;
            return step % 3 == 1 ? 1.0f : (step % 3 == 2 ? 0.8f : 0.3f);
        case 3:
            return beat && step > 0 ? 0.8f : 0.05f;
        case 4:
            if (beat) return 0.3f;
            return wide ? (step % 2 == 1 ? 0.9f : 0.4f) : (step % 3 == 1 ? 0.9f : 0.5f);
        default:
            if (wide) return step % 2 == 1 ? 1.0f : 0.7f;
            return step % 3 == 1 ? 1.0f : 0.7f;
    }
}

int laneAddVel (int lane)
{
    static const int v[7] = { 84, 36, 62, 55, 70, 52, 52 };
    return v[(size_t) std::clamp (lane, 0, 6)];
}

int dominantVoiceOf (const std::vector<W>& w)
{
    int best = -1, bestCount = 0;
    for (int v = 0; v < NumVoices; ++v)
    {
        int n = 0;
        for (const auto& x : w) n += (x.n.voice == v) ? 1 : 0;
        if (n > bestCount) { bestCount = n; best = v; }
    }
    return best;
}

// which drum a lane speaks with when there is nothing written to copy
int basicVoiceOf (int lane, bool layer, const std::vector<W>& w, uint32_t seed, int cell)
{
    if (layer)
    {
        const int v = dominantVoiceOf (w);
        return v >= 0 ? v : HatClosed;
    }
    switch (lane)
    {
        case 0: return Kick;
        case 1: return Snare;
        case 2: return HatClosed;
        case 3: return Ride;
        case 4: return TomMid;
        case 5: return dice (seed, 63u, (uint32_t) cell) < 0.25f ? Tamb : Shaker;
        default: return HatClosed;
    }
}

// a voice must make sense on the lane it is asked to play: anything else folds to the
// lane's basic drum (the mapped stand-in), and never to a silent pulse helper
int validVoice (int voice, int lane, bool layer, int dominant)
{
    if (voice >= 0 && voice < PulseBeat)
    {
        if (layer)
        {
            switch (voice)
            {
                case Kick: case Snare: case Rim: case SideStick:
                case HatClosed: case TomHi: case TomMid: case TomFloor: return voice;
                default: break;
            }
        }
        else if (pieceOf (voice) == lane) return voice;
    }
    switch (layer ? 6 : lane)
    {
        case 0: return Kick;
        case 1: return Snare;
        case 2: return HatClosed;
        case 3: return Crash1;
        case 4: return TomMid;
        case 5: return Shaker;
        default: return dominant >= 0 ? dominant : HatClosed;
    }
}

// everything one lane needs, in order: alternative rhythm, density, accent, humanize,
// step overrides, then the lane's own swing and lean
void applyLane (std::vector<Note>& out, const std::vector<Note>& all, const Slot& s, double bpm,
                double lengthBeats, int lane, bool layer, uint32_t seed)
{
    const LaneEdit& L = s.lanes[(size_t) lane];
    const int meter = meterOf (s);
    const int per = stepsOf (meter);
    const double stepBeats = 4.0 / per;
    const int bars = std::max (1, (int) std::floor (lengthBeats / 4.0 + kEps));
    const bool wide = per == 16;
    const int q = per / 4;
    const bool m4 = meter == 4;
    const double pair = m4 ? (s.swing8 ? 1.0 : 0.5) : (2.0 / 3.0);
    const float gAmt = s.session && ! layer ? sessions::swing (s) : grooveSwing (s, bpm);
    const float extra = std::clamp (L.swing, 0.0f, 1.0f);
    const float total = std::clamp (gAmt + extra, 0.0f, std::max (1.0f, gAmt));
    auto beatOf = [&] (double straight) { return m4 ? swung (straight, total, pair) : swung (straight, extra, pair); };

    // gather this lane's notes. The perc lane's silent pulse helpers ride along untouched.
    std::vector<W> w;
    w.reserve (64);
    for (const Note& n : all)
    {
        const bool mine = layer ? n.percussionLayer : (! n.percussionLayer && laneOf (n) == lane);
        if (! mine) continue;
        if (! layer && n.voice >= PulseBeat) { out.push_back (n); continue; }
        W x;
        x.n = n;
        const int bar = std::clamp ((int) std::floor (n.beat / 4.0 + kEps), 0, bars - 1);
        const double u = m4 ? unswung (n.beat, gAmt, pair) : n.beat;
        x.bar = bar;
        x.step = std::clamp ((int) std::lround ((u - bar * 4.0) / stepBeats), 0, per - 1);
        w.push_back (x);
    }

    // ---- a pinned lane plays exactly what was captured, cycle after cycle
    if (L.pinned && ! L.frozen.empty())
    {
        const double period = L.pinLength > kEps ? L.pinLength : 4.0;
        for (int rep = 0; out.size() < kNoteCap; ++rep)
        {
            const double base = rep * period;
            if (base >= lengthBeats - kEps) break;
            for (const Note& f : L.frozen)
            {
                Note n = f;
                n.beat = base + std::fmod (f.beat, period);
                if (n.beat < -kEps || n.beat >= lengthBeats - kEps) continue;
                n.percussionLayer = layer;
                n.protectedHit = true;
                out.push_back (n);
                if (out.size() >= kNoteCap) break;
            }
        }
        return;
    }

    // ---- alternative rhythm: the lane is rebuilt from its template
    if (L.pattern >= 1 && L.pattern <= 3)
    {
        const int phrase = std::clamp (L.bars, 1, 2);
        std::vector<W> t;
        t.reserve (w.size() + 16);
        for (int b = 0; b < bars; ++b)
        {
            const char* row = rhythm (L.pattern, wide, layer ? 5 : lane, phrase == 2 ? b & 1 : 0);
            const int len = std::max (1, (int) std::strlen (row));
            for (int i = 0; i < per; ++i)
            {
                const char ch = row[(size_t) (i % len)];
                int voice; float level;
                if (ch == '.' || ! laneVoice (layer ? 6 : lane, ch, voice, level)) continue;
                W x;
                x.n.beat = beatOf (b * 4.0 + i * stepBeats);
                x.n.ms = 0.0f;
                x.n.voice = (uint8_t) voice;
                x.n.vel = (uint8_t) std::clamp (1 + (int) std::lround (level * 120.0f), 1, 127);
                x.n.alt = altOf (voice, lane);
                x.n.percussionLayer = layer;
                x.bar = b; x.step = i; x.fresh = true;
                t.push_back (x);
            }
        }
        w = std::move (t);
    }

    auto posW = [&] (int step)
    {
        if (step % q == 0) return 1.0f;
        if (wide) return (step & 1) == 0 ? 0.70f : 0.35f;
        return (step % 3) == 2 ? 0.70f : 0.40f;
    };

    // ---- density: below the middle the lane thins, soft and off-beat first, the strongest
    // note of every bar staying put; above it the empty cells that suit the lane fill in
    const float d = std::clamp (L.density, 0.0f, 1.0f);
    if (d < 0.5f - 1.0e-4f && w.size() > 1)
    {
        auto scoreOf = [&] (const W& x) { return posW (x.step) + x.n.vel / 127.0f * 0.4f; };
        std::vector<int> anchor ((size_t) bars, -1);
        std::vector<float> best ((size_t) bars, -1.0f);
        for (size_t i = 0; i < w.size(); ++i)
            if (const float sc = scoreOf (w[i]); sc > best[(size_t) w[i].bar])
                { best[(size_t) w[i].bar] = sc; anchor[(size_t) w[i].bar] = (int) i; }
        std::vector<size_t> order;
        for (size_t i = 0; i < w.size(); ++i)
            if ((int) i != anchor[(size_t) w[i].bar] && ! w[i].n.protectedHit) order.push_back (i);
        const int gone = std::min ((int) order.size(), (int) std::lround ((0.5f - d) * 2.0f * (double) order.size()));
        std::stable_sort (order.begin(), order.end(), [&] (size_t a, size_t b)
        {
            return scoreOf (w[a]) + dice (seed, 51u, (uint32_t) a) * 0.12f
                 < scoreOf (w[b]) + dice (seed, 51u, (uint32_t) b) * 0.12f;
        });
        std::vector<bool> drop (w.size(), false);
        for (int i = 0; i < gone; ++i) drop[order[(size_t) i]] = true;
        for (size_t i = 0; i < w.size(); ++i)
            if (w[i].grace && w[i].mainOf >= 0 && drop[(size_t) w[i].mainOf]) drop[i] = true;
        std::vector<W> keep;
        keep.reserve (w.size());
        for (size_t i = 0; i < w.size(); ++i) if (! drop[i]) keep.push_back (w[i]);
        w = std::move (keep);
    }
    else if (d > 0.5f + 1.0e-4f)
    {
        const float roomF = (lane == 0 ? 4.0f : lane == 1 ? 5.0f : lane == 2 ? 8.0f : lane == 3 ? 2.0f : lane == 4 ? 4.0f : 6.0f) * (wide ? 1.0f : 0.75f);
        int want = (int) std::lround ((d - 0.5f) * 2.0f * roomF * bars);
        std::vector<uint8_t> taken ((size_t) bars * per, 0), busy ((size_t) bars * per, 0);
        for (const W& x : w) taken[(size_t) (x.bar * per + x.step)] = 1;
        if (lane == 0)      // a kick never lands on a backbeat
            for (const Note& n : all)
                if (! n.percussionLayer && laneOf (n) == 1 && n.voice <= SideStick && n.vel >= 85)
                {
                    const int bar = std::clamp ((int) std::floor (n.beat / 4.0 + kEps), 0, bars - 1);
                    const int st = std::clamp ((int) std::lround ((n.beat - bar * 4.0) / stepBeats), 0, per - 1);
                    busy[(size_t) (bar * per + st)] = 1;
                }
        std::vector<std::pair<float, int>> spots;
        for (int b = 0; b < bars; ++b)
            for (int i = 0; i < per; ++i)
            {
                const int cell = b * per + i;
                if (taken[(size_t) cell] || (lane == 0 && busy[(size_t) cell])) continue;
                const float wt = addWeight (lane, i, wide, q);
                if (wt <= 0.0f) continue;
                spots.push_back ({ wt * (0.55f + 0.45f * dice (seed, 61u, (uint32_t) cell)), cell });
            }
        std::stable_sort (spots.begin(), spots.end(), [] (const auto& a, const auto& c) { return a.first > c.first; });
        want = std::min ({ want, (int) spots.size(), kNoteCap - (int) out.size() - (int) w.size() });
        std::vector<int> chosen;
        for (int i = 0; i < want; ++i) chosen.push_back (spots[(size_t) i].second);
        std::sort (chosen.begin(), chosen.end());
        for (int cell : chosen)
        {
            W x;
            const int b = cell / per, i = cell % per;
            const int voice = basicVoiceOf (lane, layer, w, seed, cell);
            x.n.beat = beatOf (b * 4.0 + i * stepBeats);
            x.n.ms = 0.0f;
            x.n.voice = (uint8_t) voice;
            x.n.vel = (uint8_t) std::clamp (laneAddVel (lane) + (int) (dice (seed, 62u, (uint32_t) cell) * 10.0f) - 5, 1, 127);
            x.n.alt = altOf (voice, lane);
            x.n.percussionLayer = layer;
            x.bar = b; x.step = i; x.fresh = true;
            w.push_back (x);
        }
    }

    // ---- accent: above the middle the strong notes lean in and the soft ones back off;
    // below it everything above the lane's own average comes down to meet it
    const float acc = std::clamp (L.accent, 0.0f, 1.0f) - 0.5f;
    if (acc != 0.0f && ! w.empty())
    {
        if (acc > 0)
            for (W& x : w)
            {
                if (x.grace) continue;
                const bool strong = x.step % q == 0 || x.n.vel >= 92;
                const float f = strong ? 1.0f + 0.60f * acc : 1.0f - 0.32f * acc;
                x.n.vel = (uint8_t) std::clamp ((int) std::lround (x.n.vel * f), 1, 127);
            }
        else
        {
            float mean = 0;
            for (const W& x : w) mean += (float) x.n.vel;
            mean /= (float) w.size();
            for (W& x : w)
            {
                if (x.grace || (float) x.n.vel <= mean) continue;
                x.n.vel = (uint8_t) std::clamp ((int) std::lround (x.n.vel + (mean - (float) x.n.vel) * (-acc) * 1.8f), 1, 127);
            }
        }
    }

    // ---- humanize: more means every hit leans its own way, less pulls them to the grid
    const float hum = std::clamp (L.humanize, 0.0f, 1.0f) - 0.5f;
    if (hum != 0.0f)
        for (W& x : w)
        {
            if (x.grace) continue;
            const uint32_t h = mix (seed, (uint32_t) (x.bar * per + x.step) * 8u + x.n.voice);
            if (hum > 0)
            {
                Rng r (h);
                x.n.ms = clampMs (x.n.ms + r.gauss() * 9.0f * hum * 2.0f);
                x.n.vel = (uint8_t) std::clamp ((int) x.n.vel + (int) std::lround (r.gauss() * 4.0f * hum * 2.0f), 1, 127);
            }
            else
                x.n.ms *= 1.0f + hum * 1.6f;
        }

    // ---- step overrides, after the trims: a cell is rewritten, rolled, flammed or silenced
    auto rollOut = [&] (const StepEdit& e, int mainIdx)
    {
        const W m = w[(size_t) mainIdx];            // copied: w may grow while the roll is built
        const int r = std::clamp (e.repeats, 2, 4);
        const double u = m.fresh ? (m.bar * 4.0 + m.step * stepBeats)
                                 : (m4 ? unswung (m.n.beat, gAmt, pair) : m.n.beat);
        const int vel0 = m.n.vel;
        for (int k = 1; k < r; ++k)
        {
            W x = m;
            x.n.beat = beatOf (u + k * stepBeats / r);
            x.n.vel = (uint8_t) std::clamp ((int) std::lround (vel0 * (1.0f - 0.14f * (float) k)), 1, 127);
            x.grace = false; x.fresh = true; x.mainOf = -1;
            x.n.protectedHit = true;
            w.push_back (x);
        }
    };
    auto flamAt = [&] (int mainIdx)
    {
        W g = w[(size_t) mainIdx];
        g.n.vel = (uint8_t) std::clamp ((int) std::lround (g.n.vel * 0.42f), 1, 127);
        g.n.ms = clampMs (g.n.ms - 27.0f);
        g.grace = true; g.fresh = true; g.mainOf = mainIdx;
        g.n.protectedHit = true;
        w.push_back (g);
    };

    // One or two bars of edits, repeating across the whole performance; steps past the
    // phrase stay hidden, on the 16-step grid or the native 12.
    std::vector<int> mains;
    for (int i = 0; i < bars * per; ++i)
    {
        const StepEdit& e = L.steps[(size_t) (i % (per * std::clamp (L.bars, 1, 2)))];
        if (stepNeutral (e)) continue;
        const int bar = i / per, step = i % per;
        const int cell = i;
        mains.clear();
        for (size_t j = 0; j < w.size(); ++j)
            if (! w[j].dead && ! w[j].grace && w[j].bar == bar && w[j].step == step) mains.push_back ((int) j);

        if (mains.empty())      // a rest, or an empty cell, is given something to play
        {
            if (e.velocity == 0) continue;      // a rest stays a rest
            if (e.velocity < 0 && e.repeats <= 1 && ! e.flam && e.voice < 0) continue;
            if (e.probability < 100 && dice (seed, 81u, (uint32_t) cell) * 100.0f >= (float) std::clamp (e.probability, 0, 100)) continue;
            const int voice = validVoice (e.voice, lane, layer, dominantVoiceOf (w));
            W x;
            x.n.beat = beatOf (bar * 4.0 + step * stepBeats);
            x.n.ms = clampMs ((float) std::clamp (e.offsetMs, -40, 40));
            x.n.voice = (uint8_t) voice;
            x.n.vel = (uint8_t) std::clamp (e.velocity > 0 ? e.velocity : laneAddVel (lane), 1, 127);
            x.n.alt = altOf (voice, lane);
            x.n.percussionLayer = layer;
            x.n.protectedHit = true;
            x.bar = bar; x.step = step; x.fresh = true;
            w.push_back (x);
            const int at = (int) w.size() - 1;
            if (e.repeats > 1) rollOut (e, at);
            if (e.flam) flamAt (at);
            continue;
        }

        for (int j : mains)
        {
            if (e.velocity == 0) { w[(size_t) j].dead = true; continue; }
            bool touched = false;
            if (e.velocity > 0) { w[(size_t) j].n.vel = (uint8_t) std::clamp (e.velocity, 1, 127); touched = true; }
            if (e.voice >= 0)
            {
                w[(size_t) j].n.voice = (uint8_t) validVoice (e.voice, lane, layer, dominantVoiceOf (w));
                w[(size_t) j].n.alt = altOf (w[(size_t) j].n.voice, lane);
                touched = true;
            }
            if (e.offsetMs != 0) { w[(size_t) j].n.ms = clampMs (w[(size_t) j].n.ms + (float) std::clamp (e.offsetMs, -40, 40)); touched = true; }
            bool survives = true;
            if (e.probability != 100 && dice (seed, 83u, (uint32_t) cell, (uint32_t) w[(size_t) j].n.voice,
                                              (uint32_t) (int) std::lround (w[(size_t) j].n.beat * 480.0)) * 100.0f
                    >= (float) std::clamp (e.probability, 0, 100))
                { w[(size_t) j].dead = true; survives = false; }
            if (survives && (e.repeats > 1 || e.flam))
            {
                if (e.repeats > 1) rollOut (e, j);
                if (e.flam) flamAt (j);
                touched = true;
            }
            if (touched) w[(size_t) j].n.protectedHit = true;
        }
        for (size_t j = 0; j < w.size(); ++j)   // a grace note dies with its main stroke
            if (w[j].grace && w[j].mainOf >= 0 && w[(size_t) w[j].mainOf].dead) w[j].dead = true;
    }

    {
        std::vector<W> alive;
        alive.reserve (w.size());
        for (auto& x : w) if (! x.dead) alive.push_back (x);
        w = std::move (alive);
    }

    // ---- the lane's own swing, then its lean. Existing hits only ever move by the
    // difference the extra swing asks for, so nothing re-rolls underneath them.
    if (extra > 0)
        for (W& x : w)
        {
            if (x.fresh) continue;
            const double u = m4 ? unswung (x.n.beat, gAmt, pair) : x.n.beat;
            const double from = m4 ? swung (u, gAmt, pair) : u;
            const double to = m4 ? swung (u, total, pair) : swung (u, extra, pair);
            x.n.beat += to - from;
        }
    const int lean = std::clamp (L.offsetMs, -30, 30);
    for (W& x : w)
    {
        if (lean != 0) x.n.ms = clampMs (x.n.ms + (float) lean);
        out.push_back (x.n);
    }
}

} // namespace

void pinLane (Slot& s, int lane, const Performance& p)
{
    if (lane < 0 || lane >= kLaneCount) return;
    LaneEdit& L = s.lanes[(size_t) lane];
    L.frozen.clear();
    L.pinLength = p.lengthBeats > kEps ? std::min (p.lengthBeats, kCycleBars * 4.0) : 4.0;
    for (const Note& n : p.notes)
    {
        const bool mine = lane == 6 ? n.percussionLayer : (! n.percussionLayer && laneOf (n) == lane);
        if (! mine || n.voice >= PulseBeat) continue;      // silent helper voices never join a snapshot
        if (n.beat >= L.pinLength) continue;
        Note f = n;
        f.protectedHit = false;
        L.frozen.push_back (f);
    }
    L.pinned = ! L.frozen.empty();
    if (! L.pinned) L.pinLength = 0;
}

void applyLanes (Performance& p, const Slot& s, double bpm)
{
    if (bpm <= 20.0) bpm = 120.0;
    bool edited = false;
    for (int lane = 0; lane < 6; ++lane) edited = edited || ! laneNeutral (s.lanes[(size_t) lane]);
    if (! edited) return;       // nothing asked for: the performance plays exactly as rendered

    std::vector<Note> out;
    out.reserve (p.notes.size() + 32);
    const uint32_t seed = slotSeed (s);
    for (int lane = 0; lane < 6; ++lane)
        if (((s.mutes >> lane) & 1) == 0)       // mute wins: a muted piece is never heard
            applyLane (out, p.notes, s, bpm, p.lengthBeats, lane, false, mix (seed, 0x501u + (uint32_t) lane));
    for (const Note& n : p.notes)               // layer notes, if any slipped in early, ride along
        if (n.percussionLayer) out.push_back (n);
    std::stable_sort (out.begin(), out.end(), [] (const Note& a, const Note& b) { return a.beat < b.beat; });
    p.notes = std::move (out);
}

void applyLayerLane (Performance& p, const Slot& s, double bpm)
{
    if (bpm <= 20.0) bpm = 120.0;
    const bool silent = ! s.layer.enabled || s.layer.muted || ((s.mutes >> PiecePerc) & 1) != 0;
    if (! silent && laneNeutral (s.lanes[6])) return;

    std::vector<Note> out;
    out.reserve (p.notes.size() + 16);
    for (const Note& n : p.notes)               // the primary is never touched
        if (! n.percussionLayer) out.push_back (n);
    if (! silent)
        applyLane (out, p.notes, s, bpm, p.lengthBeats, 6, true,
                   mix (mix (mix (slotSeed (s), 0x50A7u), (uint32_t) (s.layer.player * 31 + s.layer.pattern)),
                        (uint32_t) s.layer.take));
    std::stable_sort (out.begin(), out.end(), [] (const Note& a, const Note& b) { return a.beat < b.beat; });
    p.notes = std::move (out);
}

} // namespace drm
