// Turns written patterns into a performance: a drummer's own take, reshuffles, macros,
// fills, touch (velocity) and pocket (timing). Fully deterministic, so the MIDI you drag
// out is exactly what you heard.
#pragma once
#include "Types.h"

namespace drm
{
struct Lanes
{
    std::string k, s, c, t, p;
    int perBar = 16, bars = 1;
    bool sameNotesAs (const Lanes&) const;      // ignores accents
};

const PatternDef& patternDef (const Slot&);
Lanes parse (const PatternDef&);                // throws std::runtime_error if badly written
Lanes groove (const Slot&);                     // the pattern as this drummer plays it, after shuffles
std::vector<uint8_t> grooveToSteps (const Slot&, bool snare, int seqBars);  // for "copy from pattern"

Performance perform (const Slot&, int bars = kCycleBars, double bpm = 120.0);      // tempo shapes sticking, swing and touch
// Rolls the parts that aren't locked until something you can hear changes. False if nothing can.
bool reshuffle (Slot&);

Performance performFills (const Slot&, double bpm = 120.0);         // 4 bars, each one a full-bar fill

// Snapshots one lane of an actual rendered performance into the slot's LaneEdit: the lane
// becomes pinned and plays exactly these captured note events, repeated every pinLength
// beats for the whole performance, and every other edit on that lane is ignored. Pulse
// helper voices never join a snapshot. Clearing a pin: lane.pinned = false;
// lane.frozen.clear(); lane.pinLength = 0.
void pinLane (Slot&, int lane, const Performance&);

struct SectionMark { double beat; int slot; bool transition = false; };
Lead resolveLead (const Song&, int section, const std::array<Slot, kNumSlots>&);     // what "Auto" decides
Performance performSong (const Song&, const std::array<Slot, kNumSlots>&, double bpm, std::vector<SectionMark>* marks = nullptr);
Song suggestSong (const std::array<Slot, kNumSlots>&);          // a typical arrangement, using the slots' names
} // namespace drm
