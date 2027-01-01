// Native meters: 3/4, 6/8 and 12/8, composed in the engine's own timeline. One bar is
// always four normalized units, whatever the meter, so slot loops, songs and fills keep
// a single coordinate system and the host converts at its boundary. A native bar keeps
// twelve steps - sixteenths in 3/4 and 6/8, eighths in 12/8 - and the meters differ in
// where their pulses sit on those steps. The grooves, fills and steady pulse parts here
// are authored around those pulses, so a native meter reads as one, not as a squeezed 4/4.
#pragma once
#include "Performer.h"

namespace drm
{
namespace native
{
constexpr int kSteps = 12;                      // steps in every native bar
constexpr int kMaxPulses = 48;                  // room for one bar's steady pulse parts

bool isNative (const Slot& s);                  // the slot's meter is 3, 6 or 12

// Where a step sits in the bar: 0 on the main pulse (the quarter in 3/4, the dotted
// quarter in 6/8 and 12/8), 1 on the next subdivision (the eighth), 2 on the finest
// grid (the sixteenths of 3/4 and 6/8).
int pulseClass (int meter, int step);

// The authored native groove for a slot: twelve steps per bar, one or two bars, shaped
// by the slot's genre family, pattern, take and primary knobs.
Lanes groove12 (const Slot& s);

// A native fill, authored for one meter. The strings cover exactly the steps they play,
// counted back from the last step of the bar.
struct Fill { const char* kick, * snare, * cym, * tom; int length; };
const Fill& pickFill (const Slot& s, int beats, uint32_t seed, const Fill* avoid);

struct PulseNote { double beat; int voice; float level; };
// The steady pulse parts of one native bar, in that meter. Returns how many.
int pulseNotes (int meter, std::array<PulseNote, kMaxPulses>& out);
} // namespace native
} // namespace drm
