#include "Player.h"
#include <algorithm>
#include <bitset>
#include <cmath>

namespace drm
{
void adaptMeter (Performance& p, Meter meter)
{
    if (meter.numerator == 4) return;
    for (auto& n : p.notes)
    {
        const double bar = std::floor (n.beat / 4.0) * 4.0;
        const double x = n.beat - bar;
        if (meter.numerator == 3)
        {
            // Keep beats one and two and fit the turnaround into beat three.
            n.beat = bar + (x <= 2 ? x : 2 + (x - 2) * 0.5) / meter.scale();
        }
        else
        {
            // Each compound pulse gets three eighths. Move straight offbeats
            // to the last eighth, interpolating subdivisions between anchors.
            const double pulse = meter.numerator == 6 ? 2.0 : 1.0;
            const double base = std::floor (x / pulse) * pulse;
            const double phase = (x - base) / pulse;
            n.beat = bar + base + pulse * (phase < 0.5 ? phase * 4 / 3 : (phase * 2 + 1) / 3);
        }
    }
}

int mapVelocity (int v, int lo, int hi)
{
    if (v <= 0) return 0;
    const float t = (float) (v - 1) / 126.0f;
    return std::max (1, std::min (127, (int) std::lround ((float) lo + t * (float) (hi - lo))));
}

Player::Player()
{
    for (auto& i : incoming) i.store (nullptr);
    for (int v = 0; v < NumVoices; ++v) { hitCount[(size_t) v] = 0; hitVel[(size_t) v] = 0; }
    for (auto& t : kitTrims) t = 0;
    lastPlayed.fill (-1000000);
    noteStart.fill (-1000000);
    setKit (viewOf (Kit()));
    kit = readKit();
}

Player::~Player()
{
    collectGarbage();
    for (auto& i : incoming) delete i.exchange (nullptr);
    for (auto* c : current) delete c;
}

void Player::setSlot (int index, std::unique_ptr<SlotAudio> s)
{
    // Producer side: the whole-song protected-hit scan runs here, off the audio thread. The
    // result travels with the slot in cachedProtection, which process merely copies.
    if (s) s->cachedProtection = protectedFlags (*s);
    delete incoming[(size_t) index].exchange (s.release());     // an unused older render is simply dropped
    collectGarbage();
}

void Player::setKit (const KitView& k)
{
    for (int i = 0; i < kBasics; ++i) kitNotes[(size_t) i].store (k.notes[(size_t) i]);
    for (int i = 0; i < kExtras; ++i) { const auto& x = k.extras[(size_t) i]; kitExtras[(size_t) i].store (x.role > 0 && x.role < RoleCount && x.note >= 0 && x.note < 128 ? x.note * 256 + x.role : 0); }
    for (int i = 0; i < kOutputs; ++i) kitTrims[(size_t) i].store (k.trims[(size_t) i]);
    kitChannel = k.channel; kitMin = k.velMin; kitMax = k.velMax;
}

KitView Player::readKit() const
{
    KitView k;
    for (int i = 0; i < kBasics; ++i) k.notes[(size_t) i] = (int16_t) kitNotes[(size_t) i].load (std::memory_order_relaxed);
    for (int i = 0; i < kExtras; ++i) if (const int x = kitExtras[(size_t) i].load (std::memory_order_relaxed); x > 0) k.extras[(size_t) i] = { (int16_t) (x / 256), (int8_t) (x % 256) };
    for (int i = 0; i < kOutputs; ++i) k.trims[(size_t) i] = (int8_t) kitTrims[(size_t) i].load (std::memory_order_relaxed);
    k.channel = kitChannel.load (std::memory_order_relaxed); k.velMin = kitMin.load (std::memory_order_relaxed); k.velMax = kitMax.load (std::memory_order_relaxed);
    return k;
}

void Player::collectGarbage()
{
    int r = trashRead.load (std::memory_order_relaxed);
    const int w = trashWrite.load (std::memory_order_acquire);
    while (r != w) { delete trash[(size_t) r]; r = (r + 1) % kTrash; }
    trashRead.store (r, std::memory_order_release);
}

double Player::barOf (double p) const { return barOrigin + std::floor ((p - barOrigin) / 4.0 + 1.0e-6) * 4.0; }

// Bit 0 = the main performance keeps a protected hit, bit 1 = the fill does. Called from
// setSlot on the producer side only: the audio thread reads the cached result, never scans.
// A plain linear pass, no allocations.
uint8_t Player::protectedFlags (const SlotAudio& s)
{
    auto any = [] (const Performance& p)
    {
        for (const auto& n : p.notes) if (n.protectedHit) return true;
        return false;
    };
    return (uint8_t) ((any (s.main) ? 1 : 0) | (any (s.fill) ? 2 : 0));
}

void Player::noteOn (int note, int vel, int channel, int sample, std::vector<MidiOut>& out)
{
    if (note < 0 || note > 127) return;
    Active* freeSlot = nullptr;
    for (auto& a : active)
    {
        if (a.note == note && a.channel == channel) { out.push_back ({ sample, note, 0, channel }); a.note = -1; }
        if (a.note < 0 && freeSlot == nullptr) freeSlot = &a;
    }
    if (freeSlot == nullptr) return;
    out.push_back ({ sample, note, vel, channel });
    *freeSlot = { note, channel, sample + (int) (0.07 * sampleRate) };
}

void Player::play (int voice, int alt, int vel, int sample, std::vector<MidiOut>& out, bool grace, bool protect)
{
    const int64_t now = clock + sample;
    const int heard = route (kit, voice, alt, vel, [&] (int note, int v, int output)
    {
        if (note < 0 || note > 127) return;
        // two written parts can share one drum: strike it once. A protected hit is never the
        // one to stand down; a conflicting generated stroke was already suppressed in emit.
        if (! grace && ! protect && now - noteStart[(size_t) note] < (int64_t) (0.004 * sampleRate)) return;
        noteOn (note, finalVelocity (kit, output, v), kit.channel, sample, out);
        noteStart[(size_t) note] = now;
    });
    if (! grace) lastPlayed[(size_t) voice] = now;      // the soft stroke of a flam never blocks the main one
    if (heard < 0) return;
    hitVel[(size_t) heard].store (vel, std::memory_order_relaxed);
    hitCount[(size_t) heard].fetch_add (1, std::memory_order_relaxed);
}

void Player::allOff (std::vector<MidiOut>& out, int sample)
{
    for (auto& a : active)
        if (a.note >= 0) { out.push_back ({ sample, a.note, 0, a.channel }); a.note = -1; }
}

// Panic: the drummer's notes AND any of your own notes we let through are switched off at once.
// The passed notes are remembered in `silenced` so their real note-offs, arriving later, are not echoed twice.
void Player::panicOffs (std::vector<MidiOut>& out, int sample)
{
    allOff (out, sample);
    for (size_t i = 0; i < passed.size(); ++i)
        if (passed[i]) { out.push_back ({ sample, (int) (i % 128), 0, (int) (i / 128) + 1 }); silenced[i] = true; }
    passed.reset();
}

void Player::start (int newSlot, double at, double newOrigin)
{
    slot = newSlot; sounding = true; origin = newOrigin; startPpq = at; pending = -1;
}

// A slot key arrived (or a slot was tapped) at time `at`
void Player::trigger (int newSlot, double at)
{
    const double bar = barOf (at), into = at - bar;
    if (4.0 - into < 0.15)                              // a hair early: it means the next bar
        { pending = newSlot; pendingAt = bar + 4.0; return; }
    if (into < 0.26)                                    // on (or just after) the bar line
        { start (newSlot, at, bar); return; }
    if (sounding && switchOnBar.load (std::memory_order_relaxed))
        { pending = newSlot; pendingAt = bar + 4.0; return; }
    start (newSlot, at, bar);                           // drop in mid-bar, in time
}

// Every drum this stroke lands on once routed, stand-ins included.
void Player::pitchMask (std::bitset<128>& m, int voice, int alt) const
{
    route (kit, voice, alt, 64, [&m] (int note, int, int) { if (note >= 0 && note < 128) m.set ((size_t) note); });
}

// Would the protected stroke `p`, sounding at `performed`, take the drum a generated stroke
// needs at `when`? The same two rules the layer yields by: the 20 ms seat on a shared written
// voice, the 4 ms re-strike on a shared drum once routed, both compared in performed time so
// human offsets count. A grace attack never blocks.
bool Player::protectedSteals (const Note& p, double performed, double when, const std::bitset<128>& mine, int voice) const
{
    if (p.ms < -15.0f && p.vel < 70) return false;
    const double msToBeats = bpm / 60000.0;
    const double jitter = 2000.0 / sampleRate;                 // a couple of samples of scheduler rounding
    const double apart = std::abs (performed - when) / msToBeats;
    const int otherVoice = routedVoice (kit, p);
    if (otherVoice == voice) return apart < 20.0 + jitter;
    std::bitset<128> theirs;
    pitchMask (theirs, otherVoice, p.alt);
    return (mine & theirs).any() && apart < 4.0 + jitter;
}

// Any protected hit of `perf` close enough in performed time to `when` to keep a generated
// stroke off its drum, loop laps around `base` included. Bounded: only the strokes inside the
// collision window are visited, and only those that actually sound from `earliest` on (a
// stroke from before this passage already played, and during a fill the main performance is
// silent below the fill's end). No allocations; the caller skips the whole scan when the
// performance has no protected hits at all.
bool Player::protectedConflict (const Performance& perf, double base, bool loops, double when, int voice, int alt, double earliest) const
{
    if (perf.notes.empty() || perf.lengthBeats <= 0.0) return false;
    const double msToBeats = bpm / 60000.0;
    const double reach = std::max (0.05, 75.0 * msToBeats);    // no note sits further from its grid line
    const double span = 2.0 * reach + 0.05;                    // how far apart two beats can still collide in time
    const double len = perf.lengthBeats;
    std::bitset<128> mine;
    pitchMask (mine, voice, alt);
    const double rel = when - base;                            // where `when` sits in written beats
    int j0 = loops ? (int) std::floor ((rel - span) / len) : 0;
    const int j1 = loops ? (int) std::floor ((rel + span) / len) : 0;
    if (j1 - j0 > 3) j0 = j1 - 3;                              // a degenerate performance length cannot multiply the scan
    for (int j = j0; j <= j1; ++j)
    {
        const double lap = (double) j * len;
        const double lo = rel - span - lap, hi = rel + span - lap;
        for (auto it = std::lower_bound (perf.notes.begin(), perf.notes.end(), lo,
                                         [] (const Note& x, double b) { return x.beat < b; });
             it != perf.notes.end() && it->beat <= hi; ++it)
        {
            if (! it->protectedHit) continue;
            const double performed = base + lap + it->beat + (double) it->ms * msToBeats;
            if (performed < earliest) continue;
            if (protectedSteals (*it, performed, when, mine, voice)) return true;
        }
    }
    return false;
}

// The second percussionist never steals a stroke from the primary drummer. A layer note
// yields when a primary note the scheduler reaches after it sits on the same written voice
// (the 20 ms seat rule) or lands on the same drum once routed, stand-in included (the 4 ms
// re-strike rule), close enough in performed time that the primary would be silenced. The
// performed times are compared absolutely, in both written directions: a primary written
// earlier can still sound later (a bigger human offset) and cross into the next block, while
// a primary that already sounded before this block's start has nothing left to steal. When
// the performance loops, the strokes just across the seam count too.
bool Player::layerYield (const Performance& perf, const Note& n, double base, double when, double from, double notBefore, double notAfter, bool loops) const
{
    constexpr double eps = 1.0e-9;
    const double msToBeats = bpm / 60000.0;
    const double reach = std::max (0.05, 75.0 * msToBeats);    // no note sits further from its grid line
    const double span = 2.0 * reach + 0.05;                    // how far apart two beats can still collide in time
    const double jitter = 2000.0 / sampleRate;                 // a couple of samples of scheduler rounding
    const bool graced = n.ms < -15.0f && n.vel < 70;           // a grace stroke never blocks the main one
    std::bitset<128> mine;                                     // every drum this stroke lands on once routed
    const int voice = routedVoice (kit, n);
    pitchMask (mine, voice, n.alt);

    // Would playing this layer note push the primary x, sounding at `grid`, off its drum?
    auto steals = [&] (const Note& x, double grid) -> bool
    {
        if (grid < notBefore - 0.02 || grid >= notAfter - eps) return false;
        const double other = std::max (grid + (double) x.ms * msToBeats, notBefore);
        if (other < from - eps) return false;                  // behind us: it already sounded, nothing to steal
        if (x.ms < -15.0f && x.vel < 70) return false;         // a grace attack is never suppressed
        const double apart = std::abs (other - when) / msToBeats;
        const int otherVoice = routedVoice (kit, x);
        if (otherVoice == voice) return ! graced && apart < 20.0 + jitter;
        std::bitset<128> theirs;                               // any overlapping routed pitch counts
        pitchMask (theirs, otherVoice, x.alt);
        return (mine & theirs).any() && apart < 4.0 + jitter;
    };
    auto scan = [&] (double lo, double hi, double lap) -> bool
    {
        for (auto it = std::lower_bound (perf.notes.begin(), perf.notes.end(), lo,
                                         [] (const Note& x, double b) { return x.beat < b; });
             it != perf.notes.end() && it->beat <= hi; ++it)
        {
            if (it->percussionLayer) continue;                 // primaries win
            if (steals (*it, base + lap + it->beat)) return true;
        }
        return false;
    };

    if (scan (n.beat - span, n.beat + span, 0.0)) return true;
    if (! loops) return false;
    const double len = perf.lengthBeats;
    if (n.beat + span >= len && scan (0.0, n.beat + span - len, len)) return true;     // the next lap's opening strokes
    if (n.beat - span < 0.0 && scan (len + (n.beat - span), len, -len)) return true;   // the previous lap's closing strokes
    return false;
}

// Everything in `perf` whose performed time falls in [from, to)
void Player::emit (const Performance& perf, double org, bool loops, double from, double to, double notBefore, double notAfter, const Block& block, std::vector<MidiOut>& out, bool mayProtect, const Guard& guard)
{
    if (perf.notes.empty() || perf.lengthBeats <= 0 || to <= from) return;
    constexpr double eps = 1.0e-9;
    const double msToBeats = bpm / 60000.0;
    const double reach = std::max (0.05, 75.0 * msToBeats);     // no note sits further than this from its grid line
    const double len = perf.lengthBeats;
    for (double cycle = loops ? std::max (0.0, std::floor ((from - reach - org) / len)) : 0.0; org + cycle * len < to + reach; cycle += 1.0)
    {
        const double base = org + cycle * len;
        auto it = std::lower_bound (perf.notes.begin(), perf.notes.end(), from - reach - base, [] (const Note& n, double b) { return n.beat < b; });
        for (; it != perf.notes.end() && base + it->beat < to + reach; ++it)
        {
            const double grid = base + it->beat;
            if (grid < notBefore - 0.02 || grid >= notAfter - eps) continue;
            const double when = std::max (grid + (double) it->ms * msToBeats, notBefore);
            if (when < from - eps || when >= to - eps) continue;
            const int sample = std::max (0, std::min (block.samples - 1, (int) ((when - block.start) / block.beatsPerSample)));
            const bool grace = it->ms < -15.0f && it->vel < 70;
            const bool prot = it->protectedHit;
            const int voice = routedVoice (kit, *it);
            if (voice >= routedVoiceCount) continue;
            // Nobody strikes one drum twice within 20 ms: an outgoing slot, or a crash after a fill,
            // may already have played this downbeat. A protected hit is never the one to stand down.
            if (! grace && ! prot && clock + sample - lastPlayed[(size_t) voice] < (int64_t) (0.02 * sampleRate)) continue;
            // a layer stroke steps aside when it would push the primary off a shared drum
            if (! prot && it->percussionLayer && layerYield (perf, *it, base, when, from, notBefore, notAfter, loops)) continue;
            // a generated stroke steps aside when a protected hit is close enough to keep the drum,
            // in this performance or (while a fill plays) in the main one just past the fill's end
            if (! prot && mayProtect && protectedConflict (perf, base, loops, when, voice, it->alt, from)) continue;
            if (! prot && guard.perf != nullptr && guard.protect && protectedConflict (*guard.perf, guard.base, guard.loops, when, voice, it->alt, guard.earliest)) continue;
            play (voice, it->alt, it->vel, sample, out, grace, prot);
        }
        if (! loops) break;
    }
}

// The automatic crash and kick that land after a fill. They stand down when the destination
// slot's percussion layer is soloed, and when a protected
// hit keeps the drum at that moment (`g1`/`g2` carry the performances that sound there).
void Player::crashInto (const SlotAudio* target, double from, double to, const Block& block, std::vector<MidiOut>& out, const Guard& g1, const Guard& g2)
{
    if (crashAt < from - 1.0e-9 || crashAt >= to - 1.0e-9) return;
    if (target != nullptr && target->layerSolo) { crashAt = -1.0e9; return; }   // a soloed layer plays alone: no automatic crash or kick
    const int sample = std::max (0, std::min (block.samples - 1, (int) ((crashAt - block.start) / block.beatsPerSample)));
    for (const auto& hit : { std::pair<int, int> (Crash1, 112), std::pair<int, int> (Kick, 108) })
    {
        if (target == nullptr) break;
        const int lane = pieceOf (hit.first);
        if (hit.first == Crash1 && ! target->crash) continue;
        if (target->mutes & (1 << lane)) continue;
        if (clock + sample - lastPlayed[(size_t) hit.first] <= (int64_t) (0.03 * sampleRate)) continue;
        // a protected hit at the bar line keeps the drum; anything from before it already sounded
        if ((g1.perf != nullptr && g1.protect && protectedConflict (*g1.perf, g1.base, g1.loops, crashAt, hit.first, kSilent, crashAt))
         || (g2.perf != nullptr && g2.protect && protectedConflict (*g2.perf, g2.base, g2.loops, crashAt, hit.first, kSilent, crashAt)))
            continue;
        play (hit.first, kSilent, hit.second, sample, out);
    }
    crashAt = -1.0e9;
}

void Player::render (double t0, double t1, const Block& block, std::vector<MidiOut>& out)
{
    if (! sounding || t1 <= t0) return;
    const SlotAudio* audio = current[(size_t) slot];
    if (audio == nullptr) return;
    const double limit = pending >= 0 ? pendingAt : 1.0e18;
    const bool filling = fillHeld || t0 < fillUntil - 1.0e-9;
    const uint8_t pb = protectedBits[(size_t) slot];
    const Guard mainGuard { audio->main.lengthBeats > 0 ? &audio->main : nullptr, origin, true, (pb & 1) != 0, crashAt };
    const Guard fillGuard { audio->fill.lengthBeats > 0 ? &audio->fill : nullptr, origin, true, (pb & 2) != 0, crashAt };
    crashInto (audio, t0, t1, block, out, mainGuard, fillGuard);
    // while a fill plays the main pattern is silent, so only its protected hits from the fill's
    // end on can take a drum away from the fill; the other way round the usual re-strike rules
    // already let the protected fill stroke win
    if (filling)
        emit (audio->fill, origin, true, t0, t1, startPpq, limit, block, out, (pb & 2) != 0,
              Guard { mainGuard.perf, origin, true, (pb & 1) != 0, fillUntil });
    else
        emit (audio->main, origin, true, t0, t1, startPpq, limit, block, out, (pb & 1) != 0, Guard {});
}

// The arranged song: follows the host's position, ignores the slot keys
void Player::playSong (double t0, double t1, bool jumped, const Block& block, const std::vector<MidiIn>& in, std::vector<MidiOut>& out)
{
    const auto& song = *current[kSong];
    const int base = baseNote.load (std::memory_order_relaxed);
    if (jumped || ! wasSong) { startPpq = t0; fillUntil = crashAt = -1.0e9; }
    origin = preview.load (std::memory_order_relaxed) ? 0.0 : songStart.load (std::memory_order_relaxed);
    sounding = false; pending = -1;

    for (const auto& e : in)
    {
        const int k = e.note - base;
        if (e.on) lastNoteIn.store (e.note, std::memory_order_relaxed);
        if (wasPassed (e) || k < 0 || k > kStopOffset || learning.load (std::memory_order_relaxed)) passOn (e, out);
    }

    const double at = t0 - origin;
    const double until = previewEnd.load();
    const double limit = origin + (preview && until >= 0 ? std::min (until, song.main.lengthBeats) : song.main.lengthBeats);
    if (t1 >= limit - 1.0e-9 && preview) preview = false;
    t1 = std::min (t1, limit);

    int playing = -1;
    double from = 0;
    bool transition = false;
    double fillLimit = limit;
    for (const auto& m : song.marks)
    {
        if (at >= m.beat - 1.0e-9)
        {
            playing = m.slot;
            from = m.beat;
            transition = m.transition;
        }
        else if (m.transition)
        {
            fillLimit = std::min (fillLimit, origin + m.beat);
            break;
        }
    }
    if (t0 >= limit - 1.0e-9 || at < -1.0e-9) playing = -1;

    // A requested fill may span several blocks. Cut it off before any written
    // break, even when both boundaries fall inside the same block.
    if (requestFill.exchange (false) && playing >= 0 && ! transition)
        fillUntil = crashAt = origin + from + std::floor ((at - from) / 4.0 + 1.0e-9) * 4.0 + 4.0;
    if (transition || playing < 0)
        fillUntil = crashAt = -1.0e9;
    else if (fillUntil >= fillLimit - 1.0e-9)
    {
        fillUntil = fillLimit;
        crashAt = -1.0e9;
    }
    double t = t0;
    // Keep the four-bar fill rotation in phase with the section's own bar lines.
    const double fillBase = origin + from - std::fmod (std::floor (from / 4.0), 4.0) * 4.0;
    if (fillUntil > t && playing >= 0 && current[(size_t) playing] != nullptr)
    {
        const double end = std::min (t1, fillUntil);
        const uint8_t pb = protectedBits[(size_t) playing];
        // while the fill plays, the song's own main performance is silent below the fill's end:
        // only its protected hits from there on can take a drum away from the fill
        emit (current[(size_t) playing]->fill, fillBase, true, t, end, startPpq, fillUntil, block, out, (pb & 2) != 0,
              Guard { &song.main, origin, false, (protectedBits[(size_t) kSong] & 1) != 0, fillUntil });
        t = end;
    }
    int destination = playing;
    if (crashAt >= t - 1.0e-9 && crashAt < t1)
        for (const auto& m : song.marks)
            if (m.beat <= crashAt - origin + 1.0e-6) destination = m.slot;
    if (crashAt < origin + song.main.lengthBeats && crashAt < t1)
    {
        Guard fillHit;
        if (playing >= 0 && current[(size_t) playing] != nullptr && current[(size_t) playing]->fill.lengthBeats > 0)
            fillHit = { &current[(size_t) playing]->fill, fillBase, true, (protectedBits[(size_t) playing] & 2) != 0, crashAt };
        crashInto (destination >= 0 ? current[(size_t) destination] : nullptr, t, t1, block, out,
                   Guard { &song.main, origin, false, (protectedBits[(size_t) kSong] & 1) != 0, crashAt }, fillHit);
    }
    emit (song.main, origin, false, t, t1, startPpq, limit, block, out, (protectedBits[(size_t) kSong] & 1) != 0, Guard {});

    playingSlot.store (playing, std::memory_order_relaxed);
    if (playing >= 0) slot = playing;
    queuedSlot.store (-1, std::memory_order_relaxed);
    position.store (-1.0, std::memory_order_relaxed);
    songPosition.store (playing >= 0 ? at : -1.0, std::memory_order_relaxed);
}

// Your own MIDI, untouched — except a note-off for a note a panic already silenced
void Player::passOn (const MidiIn& e, std::vector<MidiOut>& out)
{
    const size_t idx = (size_t) ((e.channel - 1) * 128 + e.note);
    if (! e.on && silenced[idx]) { silenced[idx] = false; return; }
    silenced[idx] = false;
    out.push_back ({ e.sample, e.note, e.on ? e.velocity : 0, e.channel });
    passed[idx] = e.on;
}

void Player::process (const Host& host, int numSamples, const std::vector<MidiIn>& in, std::vector<MidiOut>& out, bool controllerStop)
{
    out.clear();
    sampleRate = host.sampleRate > 0 ? host.sampleRate : 48000.0;
    bpm = host.bpm > 1 ? host.bpm : 120.0;
    if (numSamples <= 0) return;

    if (restoring.load (std::memory_order_acquire))
    {
        allOff (out, 0);
        if (controllerStop || releaseKeys.exchange (false)) panicOffs (out, 0);
        const int base = baseNote.load();
        for (const auto& e : in)
            if (! enabled || wasPassed (e) || e.note < base || e.note > base + kStopOffset) passOn (e, out);
        wasPlaying = wasSong = sounding = fillHeld = false;
        heldCount = 0;
        pending = -1;
        return;
    }
    if (const int restored = restoredSlot.exchange (-1); restored >= 0)
    {
        allOff (out, 0);
        slot = restored;
        wasPlaying = wasSong = sounding = stopped = fillHeld = false;
        heldCount = 0;
        pending = -1;
        fillUntil = crashAt = -1.0e9;
    }
    bool songReplaced = false;
    // pick up freshly rendered slots
    for (int i = 0; i <= kSong; ++i)
    {
        if (incoming[(size_t) i].load (std::memory_order_relaxed) == nullptr) continue;
        const int w = trashWrite.load (std::memory_order_relaxed), next = (w + 1) % kTrash;
        if (next == trashRead.load (std::memory_order_acquire)) break;          // bin is full: next block
        if (auto* fresh = incoming[(size_t) i].exchange (nullptr))
        {
            if (current[(size_t) i] != nullptr) { trash[(size_t) w] = current[(size_t) i]; trashWrite.store (next, std::memory_order_release); }
            if (i == kSong) songReplaced = true;
            current[(size_t) i] = fresh;
            protectedBits[(size_t) i] = fresh->cachedProtection;   // producer already did the scan in setSlot
        }
    }

    const bool on = enabled.load (std::memory_order_relaxed);
    const int base = baseNote.load (std::memory_order_relaxed);
    const bool keys = mode.load (std::memory_order_relaxed) == (int) PlayMode::Keys;

    // A panic is consumed exactly once, whatever mode we are in: anything queued before it goes away with it,
    // so a slot tap, preview jump or audition from just before Stop cannot restart the music in this same block.
    const bool uiStop = releaseKeys.exchange (false, std::memory_order_acq_rel);
    const bool panicked = uiStop || controllerStop;
    if (panicked)
    {
        requestSlot.store (-1, std::memory_order_relaxed);
        previewSeek.store (-1.0, std::memory_order_relaxed);
        auditionNote.store (-1, std::memory_order_relaxed);
        requestFill.store (false, std::memory_order_relaxed);
    }

    // auditions work whether or not the drummer is on
    kit = readKit();
    const int an = auditionNote.exchange (-1);
    if (an >= 0) noteOn (an % 128, std::max (1, std::min (127, an / 128)), kit.channel, 0, out);

    if (! on)
    {
        if (panicked) panicOffs (out, 0);
        else if (wasEnabled) allOff (out, 0);
        for (const auto& e : in)
        {
            if (e.on) lastNoteIn.store (e.note, std::memory_order_relaxed);
            passOn (e, out);                                                            // step aside: your own MIDI plays untouched
        }
        wasEnabled = false; wasPlaying = false; sounding = false; pending = -1; heldCount = 0; fillHeld = false; wasSong = false;
        if (panicked) stopped = true;   // turning the drummer back on does not restart it by itself
        preview.store (false, std::memory_order_relaxed);
        playingSlot.store (-1, std::memory_order_relaxed); queuedSlot.store (-1, std::memory_order_relaxed); position.store (-1.0, std::memory_order_relaxed); songPosition.store (-1.0, std::memory_order_relaxed);
    }
    else
    {
        wasEnabled = true;
        bool prev = preview.load (std::memory_order_relaxed);
        if (host.playing && prev) { preview.store (false); prev = false; }
        const bool running = host.playing || prev;
        const double beatsPerSample = bpm / (60.0 * sampleRate);

        double t0 = host.playing ? host.ppq : previewPpq;
        const bool song = (host.playing ? songOn : previewSong).load (std::memory_order_relaxed) && current[kSong] != nullptr && current[kSong]->main.lengthBeats > 0;
        const double seek = previewSeek.exchange (-1.0);
        const bool seeking = seek >= 0 && song && prev && ! stopped;
        const bool switched = song != wasSong && ! stopped;
        if (seeking) t0 = previewPpq = seek;
        else if (prev && (! wasPlaying || switched))
            t0 = previewPpq = song ? previewFrom.load (std::memory_order_relaxed) : 0.0;
        const bool jumped = running && (! wasPlaying || seeking || switched || std::abs (t0 - expected) > 0.02);
        const double t1 = t0 + numSamples * beatsPerSample;
        const Block block { t0, beatsPerSample, numSamples };
        if (panicked)   // all notes off (yours included): release now, and stay stopped until a slot tap/key or a host jump
        {
            panicOffs (out, 0);
            sounding = false; pending = -1; stopped = true; heldCount = 0; fillHeld = false; fillUntil = crashAt = -1.0e9;
        }
        else if (! running && wasPlaying)
        {
            heldCount = 0;
            fillHeld = false;
            fillUntil = crashAt = -1.0e9;
        }
        barOrigin = host.playing && host.hasBarStart ? host.barStart : 0.0;

        if (jumped && ! panicked)
        {
            stopped = false;
            lastPlayed.fill (-1000000);
            noteStart.fill (-1000000);
        }
        const bool renderSong = running && song && ! stopped;
        if (renderSong)
        {
            if (songReplaced || origin != (prev ? 0.0 : songStart.load (std::memory_order_relaxed)))
                fillUntil = crashAt = -1.0e9;
            fillHeld = false;
            heldCount = 0;
            playSong (t0, t1, jumped, block, in, out);
            requestSlot.store (-1, std::memory_order_relaxed);
        }
        else
        {
        if (wasSong) { sounding = false; fillUntil = crashAt = -1.0e9; }
        songPosition.store (-1.0, std::memory_order_relaxed);
        if (running && jumped)
        {
            pending = -1; fillUntil = crashAt = -1.0e9;
            if (! wasPlaying && ! host.playing) sounding = true;
            const bool shouldSound = ! panicked && (prev || ! keys || heldCount > 0);
            // line the phrase up with the song, so fills land where a song expects them
            if (shouldSound) start (slot, t0, barOf (t0) - std::fmod (std::max (0.0, barOf (t0) - (host.hasBarStart ? barOf (0) : 0.0)), current[(size_t) slot] && current[(size_t) slot]->main.lengthBeats > 0 ? current[(size_t) slot]->main.lengthBeats : kCycleBars * 4.0));
            else sounding = false;
        }
        if (! running && wasPlaying) { sounding = false; pending = -1; allOff (out, 0); }
        if (running && ! jumped && ! keys && ! sounding && ! stopped) start (slot, t0, barOf (t0));

        const int asked = requestSlot.exchange (-1);
        if (asked >= 0 && asked < kNumSlots)
        {
            stopped = false;
            if (running && (sounding || ! keys)) trigger (asked, t0);
            else slot = asked;
        }
        if (requestFill.exchange (false) && running && sounding)
        {
            const double bar = barOf (t0);
            fillUntil = bar + 4.0; crashAt = bar + 4.0;
        }

        double t = t0;
        size_t next = 0;
        while (true)
        {
            double stop = t1;
            int what = 0;                                                           // 0 block end, 1 midi, 2 slot change
            if (next < in.size())
            {
                const double at = t0 + in[next].sample * beatsPerSample;
                if (at < stop) { stop = std::max (t, at); what = 1; }
            }
            if (running && pending >= 0 && pendingAt < stop) { stop = std::max (t, pendingAt); what = 2; }
            if (running)
            {
                if (fillUntil > t && fillUntil < stop) { render (t, fillUntil, block, out); t = fillUntil; continue; }
                render (t, stop, block, out);
            }
            t = stop;
            if (what == 0) break;
            if (what == 2) { start (pending, pendingAt, pendingAt); continue; }

            const auto& e = in[next++];
            const int k = e.note - base;
            if (e.on) lastNoteIn.store (e.note, std::memory_order_relaxed);
            if (wasPassed (e) || k < 0 || k > kStopOffset || learning.load (std::memory_order_relaxed)) { passOn (e, out); continue; }
            if (uiStop) continue;
            if (k < kNumSlots)
            {
                if (e.on)
                {
                    stopped = false;
                    if (heldCount < 32) heldStack[heldCount++] = k;
                    if (running) trigger (k, t); else slot = k;
                }
                else
                {
                    int w = 0;
                    for (int i = 0; i < heldCount; ++i) if (heldStack[i] != k) heldStack[w++] = heldStack[i];
                    heldCount = w;
                    if (keys && ! prev)
                    {
                        if (pending == k) pending = -1;
                        if (heldCount == 0) { if (pending < 0 || slot == k) { sounding = false; pending = -1; } }
                        else if (slot == k && pending < 0 && running) trigger (heldStack[heldCount - 1], t);
                    }
                }
            }
            else if (k == kFillOffset)
            {
                if (e.on) fillHeld = true;
                else if (fillHeld) { fillHeld = false; if (running) crashAt = barOf (t) + (t - barOf (t) < 0.3 ? 0.0 : 4.0); if (crashAt < t) crashAt = t; }
            }
            else if (e.on && k == kStopOffset) { sounding = false; pending = -1; stopped = true; }
        }

        playingSlot.store (running && sounding ? slot : -1, std::memory_order_relaxed);
        queuedSlot.store (pending, std::memory_order_relaxed);
        position.store (running && sounding ? std::max (0.0, t1 - origin) : -1.0, std::memory_order_relaxed);
        }

        wasSong = renderSong;
        wasPlaying = running;
        expected = t1;
        if (! host.playing) previewPpq = t1;
    }

    // finish ringing notes
    for (auto& a : active)
        if (a.note >= 0)
        {
            if (a.left < numSamples) { out.push_back ({ std::max (0, a.left), a.note, 0, a.channel }); a.note = -1; }
            else a.left -= numSamples;
        }
    // already nearly in order; std::stable_sort would ask for memory here
    for (size_t i = 1; i < out.size(); ++i)
    {
        const MidiOut x = out[i]; size_t j = i;
        for (; j > 0 && out[j - 1].sample > x.sample; --j) out[j] = out[j - 1];
        out[j] = x;
    }
    clock += numSamples;
}

// ---------------------------------------------------------------- MIDI file
std::vector<uint8_t> midiFile (const Performance& p, int bars, double bpm, const KitView& kit, const std::string& name, Meter meter)
{
    return midiFileBeats (p, bars * 4.0, bpm, kit, name, meter);
}

std::vector<uint8_t> midiFileBeats (const Performance& p, double beats, double bpm, const KitView& kit, const std::string& name, Meter meter)
{
    constexpr int ppq = 960;
    struct Ev { int tick; bool on; int note, vel; };
    const double end = beats * meter.scale();
    const int endTick = (int) std::lround (end * ppq);
    if (endTick <= 0 || bpm <= 0) return {};
    // Feed a finite clip through the live scheduler. This shares collision, grace,
    // routing, velocity, retrigger and gate rules, even for layered kits.
    Player offline;
    offline.setKit (kit);
    auto song = std::make_unique<SlotAudio>();
    song->main = p;
    song->main.lengthBeats = beats;
    offline.setSong (std::move (song));
    offline.songOn = true;
    Host h { true, 0, bpm / meter.scale(), 48000 };
    const double samplesPerBeat = h.sampleRate * 60.0 / h.bpm;
    const int64_t total = (int64_t) std::ceil (beats * samplesPerBeat);
    std::vector<MidiOut> block;
    std::vector<Ev> ev;
    std::bitset<128> active;
    std::array<int, 128> starts {};
    for (int64_t base = 0; base < total; base += 512)
    {
        h.ppq = base / samplesPerBeat;
        offline.process (h, (int) std::min<int64_t> (512, total - base), {}, block);
        for (const auto& e : block)
        {
            const bool on = e.velocity > 0;
            const auto n = (size_t) e.note;
            int tick = (int) std::lround ((base + e.sample) * (bpm / (60.0 * h.sampleRate)) * ppq);
            if (on) starts[n] = tick = std::min (tick, endTick - 1);
            else tick = std::min (endTick, std::max (tick, starts[n] + 1));
            active[n] = on;
            ev.push_back ({ tick, on, e.note, e.velocity });
        }
    }
    for (int i = 0; i < 128; ++i) if (active[(size_t) i]) ev.push_back ({ endTick, false, i, 0 });
    std::stable_sort (ev.begin(), ev.end(), [] (const Ev& a, const Ev& b) { return a.tick != b.tick ? a.tick < b.tick : (! a.on && b.on); });

    std::vector<uint8_t> t;
    auto var = [&t] (uint32_t v)
    {
        uint8_t buf[5]; int n = 0;
        do { buf[n++] = (uint8_t) (v & 127); v >>= 7; } while (v > 0);
        while (n > 0) { --n; t.push_back ((uint8_t) (buf[n] | (n > 0 ? 128 : 0))); }
    };
    auto put = [&t] (std::initializer_list<int> b) { for (int x : b) t.push_back ((uint8_t) x); };
    put ({ 0, 0xFF, 0x03 }); var ((uint32_t) name.size()); t.insert (t.end(), name.begin(), name.end());
    put ({ 0, 0xFF, 0x58, 4, meter.numerator, meter.denominator == 8 ? 3 : 2, meter.denominator == 8 ? 36 : 24, 8 });
    int last = 0;
    for (const auto& e : ev)
    {
        var ((uint32_t) (e.tick - last)); last = e.tick;
        put ({ (e.on ? 0x90 : 0x80) | (kit.channel - 1), e.note, e.on ? e.vel : 0 });
    }
    var ((uint32_t) (endTick - last));
    put ({ 0xFF, 0x2F, 0 });

    std::vector<uint8_t> f = { 'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, ppq >> 8, ppq & 255, 'M', 'T', 'r', 'k' };
    const uint32_t n = (uint32_t) t.size();
    for (int s = 24; s >= 0; s -= 8) f.push_back ((uint8_t) (n >> s));
    f.insert (f.end(), t.begin(), t.end());
    return f;
}
} // namespace drm
