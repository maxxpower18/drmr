// The optional second percussionist. Three players, three original patterns each, and a
// small hand-played instrument that lives on drums every basic kit already has, so the
// layer is always audible and the channel never has to change:
//
//   0  Layla  - Egyptian darbuka + riq: dum (bass head, kick), tek (high rim tone, rim ->
//               snare when there is no rim), ka (open slap, side-stick -> snare) and the
//               riq's jingles (closed hat).
//   1  Liv    - Nordic frame drum: boom (deep centre, floor tom), tone (mid, mid tom),
//               knock (wooden rim, rim -> snare) and the stick's click (side-stick -> snare).
//   2  Min    - Korean janggu: gungchae on the buk side (low, kick), yongchae on the chae
//               side (high, high tom), the soft roll tap (mid tom) and the hoop click
//               (rim -> snare).
//
// ------------------------------------------------------------- how the two players interact
//
// The layer is generated once, inside performPart, after the primary performance is
// finished and sorted. perform(), performFills() and every section of performSong() go
// through it, so song section offsets, evolve copies and the fills screen all carry the
// layer automatically, and a note's percussionLayer flag marks where it came from.
//
// Primary first, always. The layer only ever appends notes; it never edits, moves or
// removes a primary note. The one exception to "louder wins": if the layer's strike would
// land on the same drum as a primary strike at the same moment, the layer yields and the
// primary note stands untouched. The layer also never hits its own drum twice at once -
// the louder of two strokes that close wins.
//
// What the layer watches. Like a real second player, it listens:
//  - fills: performPart hands over the beat each bar's fill starts at, and the layer lays
//    out for the length of the fill;
//  - Lead::Stop: the primary stops after beat 2 of the last bar, so does the layer, and
//    the next section lands in the gap;
//  - mutes: the slot's piece mute for PiecePerc silences the whole layer; any other muted
//    piece silences the layer strikes that live on it (a muted kick also hushes the dums);
//  - the layer's own muted/solo: muted silences it entirely. solo bypasses only the mode's
//    restraint (the two listening behaviours of modes 1 and 2 below); the layer still lays
//    out during fills, stops with a Lead::Stop and respects mutes and collisions - solo
//    means "stand out", not "override the kit".
//
// The three modes, with density and intensity as written knobs:
//  - 0 independent: the pattern plays as written, thinned only by density, no matter what
//    the primary does.
//  - 1 leave space: any strike that would land on or beside (a 16th of) a loud primary
//    attack (vel >= 70) is dropped, so the primary's accents always poke through.
//  - 2 answer: leave space, plus - in the phrase's last bar - the layer only plays where
//    the primary is sparse (no primary note in the surrounding half beat), and each empty
//    half beat that survives gets one answering strike from the player's own hands. The
//    phrase is the passage being rendered: a slot loop, a fill screen or one song section.
//
// Density thins soft strokes first (accents keep the pattern's skeleton at every setting);
// intensity scales every velocity. Both are deterministic knobs: each one moves notes
// one by one, nothing re-rolls the bar.
//
// Determinism. One seed stream of the layer's own, mixed from player, pattern, take
// (0..99999), and the occasion inside a song. It never touches the primary's seeds and is
// never touched by them, so primary knobs and layer knobs are fully independent, the same
// settings always produce the same performance, and the MIDI export matches the audio.
//
// Everything here runs where the rest of a performance is rendered (no allocation on the
// audio thread: the render path allocates one scratch buffer, like the rest of it).
#pragma once
#include "Types.h"

namespace drm
{
namespace ensemble
{
constexpr int kPlayers = 3, kLayerPatterns = 3;     // 3 original patterns per player

const char* playerName (int player);
const char* patternName (int player, int pattern);

// Everything the layer needs to know about where it is being played. The second
// percussionist watches the main drummer, so performPart hands over what the primary is
// doing: which bars hold a fill and when it starts, and whether the section ends early.
struct LayerPlan
{
    int bars = 0;                                   // the length of this passage, 1..kMaxBars
    int occasion = 0;                               // which pass through this slot the song is on
    bool stopHalf = false;                          // Lead::Stop: the last bar ends after beat 2
    const std::array<float, Song::kMaxBars>* fillFrom = nullptr;   // per bar, the beat a fill starts at (99 = none)
};

// Appends the layer's notes to `p` (whose primary notes must already be sorted) and
// re-sorts. No allocation on the audio thread: this runs where the rest of a performance
// is rendered, and it allocates one scratch buffer, like the rest of the render path.
void addLayer (Performance& p, const Slot& slot, const LayerPlan& at);
} // namespace ensemble
} // namespace drm
