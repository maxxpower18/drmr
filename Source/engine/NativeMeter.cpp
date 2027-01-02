// Native meters: authored 3/4, 6/8 and 12/8. The engine's timeline is four normalized
// units per bar whatever the meter, so these grooves, fills and pulse parts are written
// on a twelve-step bar whose pulses depend on the meter: quarter-note pulses on steps
// 0/4/8 in 3/4, dotted-quarter pulses on steps 0/6 in 6/8 (eighths on the even steps),
// and dotted-quarter pulses on steps 0/3/6/9 in 12/8, where every step is an eighth.
// Nothing here is a re-mapped 4/4: each meter has its own backbeats, its own fills and
// its own steady pulse parts, flavoured by the slot's genre family, pattern and take.
#include "NativeMeter.h"
#include "Rng.h"

#include <algorithm>
#include <cstring>

namespace drm
{
namespace native
{

bool isNative (const Slot& s) { return s.meter == 3 || s.meter == 6 || s.meter == 12; }

int pulseClass (int meter, int step)
{
    step %= kSteps;
    if (step < 0) step += kSteps;
    if (meter == 3)  return step % 4 == 0 ? 0 : (step % 4 == 2 ? 1 : 2);
    if (meter == 6)  return (step & 1) != 0 ? 2 : (step % 6 == 0 ? 0 : 1);
    if (meter == 12) return step % 3 == 0 ? 0 : 1;
    return step % 4 == 0 ? 0 : (step % 2 == 0 ? 1 : 2);
}

namespace
{
bool has (const char* set, char c) { return c != 0 && std::strchr (set, c) != nullptr; }
bool blank (const std::string& s) { return s.find_first_not_of ('.') == std::string::npos; }
bool backbeat (char c) { return has ("XxRKkfds", c); }
int digit (const char* spots, int i) { return spots != nullptr && i < (int) std::strlen (spots) ? spots[i] - '0' : 0; }

std::string fix (const char* src, int n)
{
    std::string out (src != nullptr ? src : "");
    out.resize ((size_t) std::max (0, n), '.');
    return out;
}

// Which kind of music this genre's drummers play, as far as the native meters care.
enum Fam { FamRock, FamPop, FamMetal, FamMachine, FamHands };
Fam family (int g)
{
    static const Fam f[kNumGenres] = { FamRock, FamRock, FamPop, FamPop, FamMetal, FamMetal,
                                       FamRock, FamRock, FamPop, FamMetal, FamMachine, FamHands };
    return g >= 0 && g < kNumGenres ? f[g] : FamRock;
}

// ---------------------------------------------------------------- authored grooves
struct Bar { const char* k, * s, * c, * t, * p; };
struct Groove { int bars; Bar b1, b2; };

// 3/4: quarter pulses on steps 0, 4, 8; twelve sixteenths in the bar.
static const Groove g3[] =
{
    // waltz: ride on one, pedal hat carrying two and three, comping snare, turn at the double bar
    { 2, { "X.........x.", "....g.g.....", "R...p...p...", "", "" },
         { "X...........", "....g.g...f.", "r...p...p.R.", "", "" } },
    // straight 3/4 rock: hats on the quarters, backbeat on three, kick answering
    { 2, { "X.....x.....", "........X...", "H...H...H...", "", "" },
         { "X.....x...x.", "........X.f.", "H...H...H...", "", "" } },
    // 3/4 ballad: side stick on two, snare on three, hats just keeping the quarter
    { 1, { "X.........x.", "....s...X...", "h...h...h...", "", "" }, {} },
    // tresillo: the 3+3+2 kick across the bar, shaker on the eighths, clap closing the phrase
    { 2, { "X.....x...x.", "........x...", "r...r...r...", "", "S.s.s.S.s.s." },
         { "X.....x...x.", "........X...", "r...r...r...", "", "S.s.s.S.k.s." } },
};

// 6/8: eighths on the even steps, dotted-quarter pulses on steps 0 and 6.
static const Groove g6[] =
{
    // 6/8 blues: ride eighths, kick on the pulses, snare on two, ghost leaning in
    { 2, { "X.....x.....", "....g.X.....", "R.r.r.p.r.r.", "", "" },
         { "X.....x...x.", "....g.X...g.", "R.r.r.p.r.r.", "", "" } },
    // straight 6/8 rock: eighth hats, kick stating the bar, backbeat on two, flam turn
    { 2, { "X...x.....x.", "......X.....", "H.h.H.h.H.h.", "", "" },
         { "X...x...x...", "......X...f.", "H.h.H.h.H.h.", "", "" } },
    // 6/8 ballad: pedal hat under the pulses, side stick on two, kick pushing the "and" of two
    { 1, { "X.......x...", "......s.....", "p.h.h.h.p.h.", "", "" }, {} },
    // 6/8 with a cowbell clave and a tresillo kick
    { 2, { "X..x.....x..", "......X.....", "r.r.r.r.r.r.", "", "W..w..W..w.." },
         { "X..x.....x..", "......X...g.", "r.r.r.r.r.r.", "", "W..w..W..w.." } },
};

// 12/8: every step is an eighth; dotted-quarter pulses on steps 0, 3, 6, 9.
static const Groove g12[] =
{
    // 12/8 shuffle: ride through all twelve eighths, accents on the pulses
    { 2, { "X.....x.....", "...X.....X..", "RrrRrrRrrRrr", "", "" },
         { "X.....x...x.", "...X..g..X.g", "RrrRrrRrrRrr", "", "" } },
    // gospel 12/8: hats on the eighths, pedal hat on two and four, ghosts answering
    { 2, { "X.....x...x.", "...X..g..X.g", "HhhphhHhhphh", "", "" },
         { "X.....x...x.", "...X..g..X.g", "HhhphhHhhphh", "", "" } },
    // doom 12/8: crash on one, ride quarter pulses, the kick and snare far apart
    { 2, { "X.....x.....", ".........X..", "C..r..r..r..", "", "" },
         { "X.....x...x.", ".........X..", "C..r..r..r..", "", "" } },
    // fatback 12/8: kick on the first three pulses, ghosts under the backbeat, drag turn
    { 2, { "X..x..x.....", "...X.g...X..", "H.h.H.h.H.h.", "", "" },
         { "X..x..x...x.", "...X.g...X.f", "H.h.H.h.H.h.", "", "" } },
};

// Take- and knob-flavour on top of the authored base: the drummer's own ghost and kick
// spots, the complexity knob thinning or filling, ride bells and hat openings, and a
// turn at the double bar. Every move is a stable dice, so knob turns add or remove
// notes one by one instead of re-rolling the bar.
void flavor (Lanes& L, const Slot& s, const DrummerDef& D)
{
    const int n = kSteps, total = n * L.bars;
    const auto writtenSnare = L.s;
    const auto base = mix (mix (0xD3A3Eu, (uint32_t) s.genre * 31u + (uint32_t) s.drummer), (uint32_t) s.pattern);
    const auto kick = mix (base, (uint32_t) s.take[Slot::PartKick]);
    const auto snare = mix (base, (uint32_t) s.take[Slot::PartSnare]);
    const auto hands = mix (base, (uint32_t) s.take[Slot::PartHands]);
    const auto toms = mix (base, (uint32_t) s.take[Slot::PartToms]);
    const float c = std::clamp (s.complexity, 0.0f, 1.0f);
    for (int i = 1; i < total; ++i)
    {
        auto& sn = L.s[(size_t) i];
        auto& k = L.k[(size_t) i];
        const float ghostSpot = (float) digit (D.ghostSpots, i % 16) / 9.0f;
        const float kickSpot = (float) digit (D.kickSpots, i % 16) / 9.0f;
        if (sn == 'g' && (D.machine || c < 0.45f)
            && dice (snare, 2u, (uint32_t) i) < (D.machine ? 1.0f : (0.45f - c) * 2.4f)) sn = '.';
        else if (sn == '.' && ! D.machine && D.ghosty > 0.15f && s.ghosts > 0.35f && ghostSpot > 0.0f
                 && dice (snare, 1u, (uint32_t) i) < (s.ghosts - 0.35f) * 2.4f * ghostSpot * (0.35f + D.ghosty))
            sn = 'g';
        if (k == 'o' && c < 0.45f && dice (kick, 4u, (uint32_t) i) < (0.45f - c) * 2.2f) k = '.';
        else if (k == '.' && c > 0.55f && ! backbeat (writtenSnare[(size_t) i]) && kickSpot > 0.15f
                 && L.k[(size_t) (i - 1)] == '.' && (i + 1 >= total || L.k[(size_t) (i + 1)] == '.')
                 && dice (kick, 3u, (uint32_t) i) < (c - 0.55f) * 2.0f * kickSpot * (0.5f + D.busy))
            k = kickSpot > 0.55f ? 'x' : 'o';
    }
    if (! blank (L.c))
    {
        int ride = 0, hats = 0;
        for (char ch : L.c) { if (has ("rRb", ch)) ++ride; else if (has ("hHilL", ch)) ++hats; }
        for (int i = 0; i < total; ++i)
        {
            auto& ch = L.c[(size_t) i];
            if (ch == '.' || ch == 'p') continue;
            if (ride > hats && has ("rR", ch) && pulseClass (s.meter, i % n) == 0
                && dice (hands, 5u, (uint32_t) i, (uint32_t) (i / n)) < (0.18f + (s.character ? 0.22f : 0.0f)) * s.intensity)
                ch = 'b';
            else if (hats > 0 && has ("hH", ch) && i % n == n - 2 && (i / n) % 2 == 1
                     && dice (hands, 6u, (uint32_t) (i / n)) < (s.hats - 0.5f) * 2.0f * D.openy)
                ch = 'O';
        }
    }
    if (L.bars >= 2)        // the second bar turns the phrase around
    {
        const int last = total - 1;
        const float roll = dice (snare, 7u);
        const float turn = dice (toms, 7u);
        if (L.s[(size_t) last] == '.')
            L.s[(size_t) last] = roll < 0.30f ? 'f' : (roll < 0.50f ? 'd' : (roll < 0.72f ? 'm' : '.'));
        if (L.t[(size_t) last] == '.' && turn >= 0.72f) L.t[(size_t) last] = turn < 0.86f ? 'F' : '4';
    }
}

} // namespace

// The authored groove: the genre family starts its own reading of the meter's grooves
// and the pattern rotates through them; the take seeds the flavour on top.
Lanes groove12 (const Slot& s)
{
    static const Groove* const tables[3] = { g3, g6, g12 };
    static const uint8_t start[5][3] = { { 1, 1, 0 },   // rock
                                         { 2, 2, 1 },   // pop
                                         { 1, 1, 2 },   // metal
                                         { 1, 1, 3 },   // machine
                                         { 0, 3, 1 } }; // hands
    const int mi = s.meter == 3 ? 0 : (s.meter == 6 ? 1 : 2);
    const size_t fam = (size_t) family (s.genre);
    const Groove& g = tables[mi][(start[fam][mi] + s.pattern) % 4];
    Lanes L;
    L.perBar = kSteps;
    L.bars = std::max (1, g.bars);
    const int total = kSteps * L.bars;
    auto lane = [total] (const char* a, const char* b)
    {
        std::string out = fix (a, kSteps);
        if (total > kSteps) out += fix (b, kSteps);
        out.resize ((size_t) total, '.');
        return out;
    };
    L.k = lane (g.b1.k, g.b2.k);
    L.s = lane (g.b1.s, g.b2.s);
    L.c = lane (g.b1.c, g.b2.c);
    L.t = lane (g.b1.t, g.b2.t);
    L.p = lane (g.b1.p, g.b2.p);
    const DrummerDef& D = genre (s.genre).drummers[(size_t) s.drummer];
    flavor (L, s, D);
    return L;
}

// ---------------------------------------------------------------- authored fills
// 3/4 fills: sixteenth runs and tom descents onto the floor tom.
static const Fill f3one[] =    // the last beat: four sixteenths
{
    { "", "x.x.", "", "...F", 4 },
    { "x...", "", "", ".1DF", 4 },
    { "", "g.xX", "", "..c.", 4 },
};
static const Fill f3two[] =    // the last two beats
{
    { "", "x.x.xXx.", "", ".......F", 8 },
    { "x.......", "", "", "....ABDF", 8 },
    { "", "x.g.x.x.", "......c.", ".......F", 8 },
};
static const Fill f3full[] =   // the whole bar
{
    { "", "x.x.x.x.xXx.", "", "...........F", 12 },
    { "..x...x...x.", "x.x.....xX..", "", "", 12 },
    { "", "xffg.x.g.xX.", "", "..1.2.3.4F..", 12 },
    { "", "x.x.x.x.x.xX", "", ".1.2.3.4F...", 12 },
};

// 6/8 fills: triplet-feeling runs that land on the last pulse.
static const Fill f6one[] =    // the last dotted quarter: six steps
{
    { "", "x.x.x.", "", ".....F", 6 },
    { "x.....", "", "", "...ABF", 6 },
    { "", "g...x.", "", ".....F", 6 },
};
static const Fill f6full[] =   // the whole bar
{
    { "", "x.x.x.x.x.x.", "", "...........F", 12 },
    { "..x.....x...", "x.x.....xX..", "", "", 12 },
    { "", "x.g.x.g.x.xX", "", "..1.2.3.4F..", 12 },
    { "x.....x...x.", "x.x.x.x.x.xX", "", "", 12 },
};

// 12/8 fills: even eighths, accents and drags on the pulses.
static const Fill f12one[] =   // the last dotted quarter: three eighths
{
    { "", "xxX", "", "", 3 },
    { "x..", "", "", "12F", 3 },
    { "", "gxX", "", "", 3 },
};
static const Fill f12two[] =   // the last two dotted quarters: six eighths
{
    { "", "x.x.xX", "", "", 6 },
    { "x....x", "....xX", "", "", 6 },
    { "", "g.x.xX", "", "..234F", 6 },
};
static const Fill f12full[] =  // the whole bar
{
    { "", "x.x.x.x.x.xX", "", "", 12 },
    { "x...x...x...", "x.x.....xX..", "", "", 12 },
    { "", "x.g.x.g.x.xX", "", "1.2.3.4.F...", 12 },
    { "", "x.x.x.x.x.xX", "C.........n.", "", 12 },
};

// One native pulse is a whole number of the bar's own beats; the fill covers it counted
// back from the last step.
const Fill& pickFill (const Slot& s, int beats, uint32_t seed, const Fill* avoid)
{
    struct Set { const Fill* fills; int count; };
    static const Set s3a = { f3one, 3 }, s3b = { f3two, 3 }, s3c = { f3full, 4 };
    static const Set s6a = { f6one, 3 }, s6b = { f6full, 4 };
    static const Set s12a = { f12one, 3 }, s12b = { f12two, 3 }, s12c = { f12full, 4 };
    const int beatLen = s.meter == 3 ? 4 : (s.meter == 6 ? 6 : 3);
    const int length = std::min (kSteps, std::max (1, beats) * beatLen);
    const Set* set = nullptr;
    if (s.meter == 3)      set = length <= 4 ? &s3a : (length <= 8 ? &s3b : &s3c);
    else if (s.meter == 6) set = length <= 6 ? &s6a : &s6b;
    else                   set = length <= 3 ? &s12a : (length <= 6 ? &s12b : &s12c);

    const float want = 1.0f + 4.0f * std::clamp (s.fillComplexity, 0.0f, 1.0f);
    const Fill* best = &set->fills[0];
    float bestScore = -1.0e9f;
    for (int i = 0; i < set->count; ++i)
    {
        if (avoid != nullptr && &set->fills[(size_t) i] == avoid) continue;
        const float tier = 1.0f + 4.0f * (float) i / (float) std::max (1, set->count - 1);
        const float score = dice (seed, (uint32_t) i) * 1.6f - std::abs (tier - want) * 0.9f;
        if (score > bestScore) { bestScore = score; best = &set->fills[(size_t) i]; }
    }
    return *best;
}

// ---------------------------------------------------------------- steady pulse parts
// The same reference tracks the 4/4 engine keeps (every beat, eighths, off-beats and
// sixteenths), written where this meter's pulses actually are.
int pulseNotes (int meter, std::array<PulseNote, kMaxPulses>& out)
{
    int k = 0;
    auto put = [&] (double beat, int voice, float level) { if (k < kMaxPulses) out[(size_t) k++] = { beat, voice, level }; };
    if (meter == 3)          // quarter pulses, eighths in between, sixteenths underneath
    {
        static const float s16[] = { 0.58f, 0.34f, 0.48f, 0.37f };
        for (int q = 0; q < 3; ++q)
        {
            const double b = q * (4.0 / 3.0);
            const float back = q % 2 == 1 ? 1.10f : 1.0f;
            put (b, PulseBeat, 0.66f * back);
            put (b, Pulse8, 0.62f * back);
            put (b + 2.0 / 3.0, Pulse8, 0.48f);
            put (b + 2.0 / 3.0, PulseOff, 0.66f);
            for (int i = 0; i < 4; ++i) put (b + i / 3.0, Pulse16, s16[i] * (i == 0 ? back : 1.0f));
        }
        return k;
    }
    if (meter == 6)          // two dotted-quarter pulses, eighths between, sixteenths underneath
    {
        static const float s16[] = { 0.58f, 0.34f, 0.48f, 0.37f, 0.42f, 0.36f };
        for (int q = 0; q < 2; ++q)
        {
            const double b = q * 2.0;
            put (b, PulseBeat, q == 1 ? 0.72f : 0.66f);
            for (int i = 0; i < 3; ++i)
            {
                const double at = b + i * (2.0 / 3.0);
                put (at, Pulse8, i == 0 ? 0.62f : 0.48f);
                if (i == 2) put (at, PulseOff, 0.66f);
            }
            for (int i = 0; i < 6; ++i) put (b + i / 3.0, Pulse16, s16[i]);
        }
        return k;
    }
    // 12/8: dotted-quarter pulses every three eighths; every step is an eighth
    for (int q = 0; q < 4; ++q)
    {
        put ((double) q, PulseBeat, q % 2 == 1 ? 0.72f : 0.66f);
        put (q + 2.0 / 3.0, PulseOff, 0.66f);
    }
    static const float l8[] = { 0.62f, 0.48f, 0.52f, 0.48f, 0.60f, 0.48f, 0.62f, 0.48f, 0.52f, 0.48f, 0.60f, 0.46f };
    static const float l16[] = { 0.58f, 0.34f, 0.44f, 0.37f, 0.55f, 0.34f, 0.58f, 0.34f, 0.44f, 0.37f, 0.55f, 0.34f };
    for (int i = 0; i < 12; ++i) { const double at = i / 3.0; put (at, Pulse8, l8[i]); put (at, Pulse16, l16[i]); }
    return k;
}

} // namespace native
} // namespace drm
