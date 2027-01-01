#include "Ensemble.h"
#include "Rng.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace drm
{
namespace ensemble
{
namespace
{
struct Strike { char ch; int voice; uint8_t alt; float level; };

// The hands of each player. Every strike lands on a voice the basic kit has, or carries a
// stand-in (`alt`) that folds onto one, so nothing is ever lost to a missing drum and no
// channel is touched. level is the written loudness; level >= 0.70 counts as an accent.
const Strike* strikesOf (int player)
{
    static const Strike layla[] =        // darbuka: dum / tek / ka, plus the riq
    {
        { 'D', Kick,      kSilent,  0.88f },
        { 'T', Rim,       Snare,    0.80f },
        { 't', Rim,       Snare,    0.55f },
        { 'K', SideStick, Snare,    0.74f },
        { 'k', SideStick, Snare,    0.50f },
        { 'r', HatClosed, kSilent,  0.42f },
        { 0, 0, kSilent, 0 }
    };
    static const Strike liv[] =          // frame drum: mallet centre, mid tone, rim and stick
    {
        { 'B', TomFloor,  kSilent,  0.90f },
        { 'M', TomMid,    kSilent,  0.78f },
        { 'm', TomMid,    kSilent,  0.52f },
        { 'k', Rim,       Snare,    0.66f },
        { 's', SideStick, Snare,    0.58f },
        { 0, 0, kSilent, 0 }
    };
    static const Strike minTable[] =     // janggu: buk side, chae side, roll tap, hoop
    {
        { 'G', Kick,   kSilent, 0.90f },
        { 'Y', TomHi,  kSilent, 0.78f },
        { 'y', TomHi,  kSilent, 0.55f },
        { 'r', TomMid, kSilent, 0.46f },
        { 'h', Rim,    Snare,   0.55f },
        { 0, 0, kSilent, 0 }
    };
    return player == 1 ? liv : (player == 2 ? minTable : layla);
}

// The players' own material, 16 steps per bar (a bar may be 32 steps = two bars).
// Written so no hand has to do the impossible: strikes alternate enough for two hands,
// accents lead and soft strokes answer.
const char* patternLane (int player, int pattern)
{
    static const char* const lanes[kPlayers][kLayerPatterns] =
    {
        {   // Layla
            "D.T...T.D.k.T...",                       // maqsum, the riq staying out of the way
            "D..T.D..T.D.T...D..T.D..T.TkT...",       // masmudi pair, ka answering the second bar
            "D.....D.T..k.T.."                        // ayoub, slow and wide
        },
        {   // Liv
            "B.k.B.k.B...B.k.",                       // springar pulse, stick against the mallet
            "B..M.B..k.M.B...",                       // pols, tones rolling over the knock
            "B...m...B...k.m."                        // ritual, left mostly to the room
        },
        {   // Min
            "G..Y.G..Y..G.Y..",                       // gut breath, buk and chae in turn
            "G.Y.G.rr.G..Y.Y.",                       // heem roll, the soft double answering
            "G.....Y.G...Y.h."                        // slow, hoop click leading home
        }
    };
    return lanes[std::clamp (player, 0, kPlayers - 1)][std::clamp (pattern, 0, kLayerPatterns - 1)];
}

constexpr float kLoud = 70.0f;                      // a primary attack above this clears the room
constexpr float kSameMoment = 0.02f;               // two strikes this close are one stroke

float lerpOf (float a, float b, float t) { return a + (b - a) * t; }

// The pulse voices (>= PulseBeat) are the steady click/shaker parts: usually silent until an
// extra drum asks for them, so they never count as the main drummer playing.
bool loudAttackNear (const std::vector<Note>& primary, double beat)
{
    auto it = std::lower_bound (primary.begin(), primary.end(), beat - 0.06,
                                [] (const Note& n, double b) { return n.beat < b; });
    for (; it != primary.end() && it->beat <= beat + 0.06; ++it)
        if (it->vel >= kLoud && it->voice < PulseBeat) return true;
    return false;
}

bool primaryIn (const std::vector<Note>& primary, double from, double to)
{
    auto it = std::lower_bound (primary.begin(), primary.end(), from,
                                [] (const Note& n, double b) { return n.beat < b; });
    for (; it != primary.end() && it->beat < to; ++it)
        if (it->voice < PulseBeat) return true;
    return false;
}

// True when `p` already has a primary strike on the same drum at the same moment. The
// primary wins: the layer yields, so the main drummer's notes are never changed.
bool primaryOwns (const std::vector<Note>& primary, const Note& n)
{
    auto it = std::lower_bound (primary.begin(), primary.end(), n.beat - kSameMoment,
                                [] (const Note& x, double b) { return x.beat < b; });
    for (; it != primary.end() && it->beat <= n.beat + kSameMoment; ++it)
        if (it->voice == n.voice && std::abs (it->beat - n.beat) <= kSameMoment) return true;
    return false;
}
} // namespace

const char* playerName (int player)
{
    static const char* const names[kPlayers] = { "Layla", "Liv", "Min" };
    return names[std::clamp (player, 0, kPlayers - 1)];
}

const char* patternName (int player, int pattern)
{
    static const char* const names[kPlayers][kLayerPatterns] =
    {
        { "Maqsum", "Masmudi pair", "Ayoub" },
        { "Springar", "Pols", "Ritual" },
        { "Gut breath", "Heem roll", "Slow breath" }
    };
    return names[std::clamp (player, 0, kPlayers - 1)][std::clamp (pattern, 0, kLayerPatterns - 1)];
}

void addLayer (Performance& p, const Slot& slot, const LayerPlan& at)
{
    const PercussionLayer& pl = slot.layer;
    if (! pl.enabled || pl.muted) return;
    if (((slot.mutes >> PiecePerc) & 1) != 0) return;          // the percussion mute silences the whole layer
    const int bars = std::max (1, std::min (at.bars, Song::kMaxBars));
    if (p.lengthBeats <= 0.0) return;

    const int player = std::clamp (pl.player, 0, kPlayers - 1);
    const int pattern = std::clamp (pl.pattern, 0, kLayerPatterns - 1);
    const Strike* table = strikesOf (player);
    const char* lane = patternLane (player, pattern);
    const int laneLen = (int) std::strlen (lane);
    if (laneLen <= 0) return;

    // One deterministic stream of the layer's own: player, pattern, take (0..99999) and the
    // occasion inside a song. Independent of every primary seed.
    const uint32_t seed = mix (mix (mix (0x5EED5Eu, (uint32_t) (player * 97 + pattern)),
                               (uint32_t) std::max (0, std::min (pl.take, 99999))),
                          (uint32_t) std::max (0, at.occasion) * 7u + 3u);
    const float gain = lerpOf (0.62f, 1.25f, std::clamp (pl.intensity, 0.0f, 1.0f));
    const float keep = std::clamp (pl.density, 0.0f, 1.0f);
    const int perBar = 16, total = bars * perBar;
    // answer mode answers every four bars - the last bar of each group of four - and always
    // the passage's own last bar, so a short passage still gets its answer.
    const auto isAnswerBar = [bars] (int b) { return (b + 1) % 4 == 0 || b == bars - 1; };

    std::vector<Note> add;
    for (int i = 0; i < total; ++i)
    {
        const Strike* st = table;
        const char ch = lane[(size_t) (i % laneLen)];
        while (st->ch != 0 && st->ch != ch) ++st;
        if (st->ch == 0) continue;

        const int bar = i / perBar;
        const double base = (double) bar * 4.0;
        double beat = base + (double) (i % perBar) * 0.25;
        // During the main drummer's fill the second percussionist lays out; their ears are on
        // it. fillFrom counts from the bar's own downbeat, so it is compared with the
        // bar-local beat, never with the absolute one.
        const float fillFrom = at.fillFrom != nullptr ? (*at.fillFrom)[(size_t) std::min (bar, Song::kMaxBars - 1)] : 99.0f;
        const bool stopBar = at.stopHalf && bar == bars - 1;   // Lead::Stop: the last bar ends after beat 2
        if (beat - base >= (double) fillFrom - 1.0e-6) continue;
        if (stopBar && beat - base > 2.01) continue;

        const bool accent = st->level >= 0.70f;
        // Density thins the soft strokes first; the pattern's accents keep the skeleton.
        const float keepProb = accent ? 0.70f + 0.30f * keep : 0.22f + 0.78f * keep;
        if (dice (seed, 1u, (uint32_t) i) > keepProb) continue;
        // A piece the user muted stays silent for the layer too: the layer plays pieces of the same kit.
        if (((slot.mutes >> pieceOf (st->voice)) & 1) != 0) continue;

        // leave space / answer: duck out of the way of the primary's loud attacks. A stroke
        // that would land on one is not simply dropped: it looks for the nearest free 16th
        // inside the same bar and lands there as a soft offbeat ornament, so even a
        // four-on-the-floor groove never hushes the layer completely. If there is no free
        // 16th - or the fill or the stop leaves no room - the stroke yields. Solo listens
        // too: the soloed layer is exactly the layer the mix heard.
        float soft = 1.0f;
        if (pl.mode != 0 && loudAttackNear (p.notes, beat))
        {
            bool placed = false;
            for (const double nudge : { 0.25, -0.25, 0.5 })
            {
                const double cand = beat + nudge;
                if (cand - base < -1.0e-6 || cand - base >= 4.0 - 1.0e-6) continue;
                if (cand - base >= (double) fillFrom - 1.0e-6) continue;
                if (stopBar && cand - base > 2.01) continue;
                if (loudAttackNear (p.notes, cand)) continue;
                beat = cand;
                soft = 0.72f;
                placed = true;
                break;
            }
            if (! placed) continue;
        }
        // in answer mode the answer bars are played only where the primary is sparse
        if (pl.mode == 2 && isAnswerBar (bar) && primaryIn (p.notes, beat - 0.25, beat + 0.5)) continue;

        Note n;
        n.beat = beat;
        n.voice = (uint8_t) st->voice;
        n.alt = st->alt;
        n.ms = (dice (seed, 2u, (uint32_t) i) - 0.5f) * 9.0f;   // their own seat, a little apart from the kit's clock
        n.vel = (uint8_t) (1 + (int) std::lround (std::clamp (st->level * soft * gain * (0.92f + 0.16f * dice (seed, 3u, (uint32_t) i)), 0.0f, 1.0f) * 126.0f));
        n.percussionLayer = true;
        add.push_back (n);
    }

    // answer: in the gaps of each answer bar, play something that fits - one strike per empty
    // half beat, chosen from this player's own hands. Solo keeps it listening, like the rest.
    if (pl.mode == 2)
    {
        for (int bar = 0; bar < bars; ++bar)
        {
            if (! isAnswerBar (bar)) continue;
            const float fillFrom = at.fillFrom != nullptr ? (*at.fillFrom)[(size_t) std::min (bar, Song::kMaxBars - 1)] : 99.0f;
            const bool stopBar = at.stopHalf && bar == bars - 1;
            const int windows = 8;                                 // half beats in the bar
            for (int w = 0; w < windows; ++w)
            {
                const double local = w * 0.5;                      // bar-local, like fillFrom
                if (local >= (double) fillFrom - 1.0e-6) continue; // the fill keeps the floor
                if (stopBar && local > 2.01) continue;
                const double from = (double) bar * 4.0 + local;
                if (primaryIn (p.notes, from, from + 0.5)) continue;
                if (loudAttackNear (p.notes, from)) continue;
                const uint32_t wick = (uint32_t) (bar * 8 + w);
                if (dice (seed, 4u, wick) < 0.30f) continue;
                int strikes = 0;
                while (table[strikes].ch != 0) ++strikes;
                const Strike& st = table[(size_t) std::min (strikes - 1, (int) (dice (seed, 5u, wick) * (float) strikes))];
                if (((slot.mutes >> pieceOf (st.voice)) & 1) != 0) continue;
                Note n;
                n.beat = from;
                if (dice (seed, 6u, wick) < 0.5f)                  // answer off the beat half the time
                {
                    const double cand = from + 0.25;
                    if (cand - (double) bar * 4.0 < (double) fillFrom - 1.0e-6
                        && (! stopBar || cand - (double) bar * 4.0 <= 2.01))
                        n.beat = cand;
                }
                n.voice = (uint8_t) st.voice;
                n.alt = st.alt;
                n.ms = (dice (seed, 7u, wick) - 0.5f) * 9.0f;
                n.vel = (uint8_t) (1 + (int) std::lround (std::clamp (st.level * gain * 0.95f, 0.0f, 1.0f) * 126.0f));
                n.percussionLayer = true;
                add.push_back (n);
            }
        }
    }

    if (add.empty()) return;
    std::stable_sort (add.begin(), add.end(), [] (const Note& a, const Note& b) { return a.beat < b.beat; });

    // Yield to the primary on the same drum at the same moment, and don't hit the layer's
    // own drum twice at once either (the louder stroke wins).
    std::vector<Note> clean;
    for (const auto& n : add)
    {
        if (primaryOwns (p.notes, n)) continue;
        bool merged = false;
        for (size_t i = clean.size(); i-- > 0 && n.beat - clean[i].beat < kSameMoment;)
            if (clean[i].voice == n.voice)
            {
                if (n.vel > clean[i].vel) clean[i] = n;
                merged = true;
                break;
            }
        if (! merged) clean.push_back (n);
    }

    p.notes.insert (p.notes.end(), clean.begin(), clean.end());
    std::stable_sort (p.notes.begin(), p.notes.end(), [] (const Note& a, const Note& b) { return a.beat < b.beat; });
}
} // namespace ensemble
} // namespace drm
