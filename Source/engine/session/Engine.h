#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { DRBarTicks = 3840, DRVoiceCount = 15, DRSlotCount = 20 };
typedef struct { int32_t tick; uint8_t status, note, value, loopOnly; } DrumEvent;
typedef struct { int32_t tick, part, velocity; } DRHit;
typedef struct { int32_t note, low, high, level; } DRVoice;
typedef struct { bool start, after, chorus, change; } DRRules;
typedef struct { int32_t slot, bars; bool chorus; int32_t entry, transition; } DRSection;
typedef struct {
    int32_t mode, bpm, pocket, power, length, variety, toms, kick, family;
    uint32_t fillSeed;
} DRFeel;
typedef struct {
    DRFeel feel;
    int32_t genre, player, pattern;
    uint32_t seed, mute;
    uint32_t lane[16], held;
    int32_t phase, evolution;
    bool frozen;
    DRRules crashes;
    bool eighths, locked, customPercussion;
    int32_t controls[7];
    int8_t edits[256]; // 0 untouched, +1 drawn, -1 erased
} DRSlot;
typedef struct DRScore DRScore;

// Static catalog strings. No allocation or release is required.
const char *drTitle(int32_t genre, int32_t player, int32_t pattern);
const char *drInfo(int32_t genre, int32_t player, int32_t pattern);
void drDefaults(int32_t genre, int32_t player, int32_t pattern, int32_t *controls);
bool drEighths(int32_t genre);
int32_t drDelay(int32_t amount, bool eighths, int32_t cell);
int32_t drCell(int32_t amount, bool eighths, int32_t tick);
int32_t drCadence(int32_t amount, int32_t bars);
int32_t drVelocity(int32_t velocity, DRVoice voice);
uint32_t drRegenerate(uint32_t previous);
void drSetControls(DRSlot *slot, const int32_t *controls);
void drEdit(DRSlot *slot, int32_t index, bool on);

// All score building and conversion run off the render thread.
// The caller owns a score until drRelease. Returned views are borrowed.
void drLane(DRSlot *s,int32_t index,uint32_t seed,bool locked);
DRScore *drCycle(const DRSlot *slot,int32_t bars);
DRScore *drPattern(const DRSlot *slot, int32_t bars, bool lift);
DRScore *drSong(const DRSlot *slots, size_t slotCount, const DRSection *sections,
                size_t count, DRRules rules);
void drRelease(DRScore *score);
const DRHit *drHits(const DRScore *score, size_t *count);
bool drLoopHit(const DRScore *score, DRHit *hit);
int32_t drLength(const DRScore *score);
const DrumEvent *drEvents(DRScore *score, const DRVoice *kit, size_t voices, size_t *count);
const uint8_t *drMidi(DRScore *score, const DRVoice *kit, size_t voices, size_t *count);
#ifdef DR_TEST
bool drUsesToms(int32_t genre, int32_t player, int32_t pattern);
DRScore *drTestScore(const DRHit *hits, size_t count, int32_t bars, const DRHit *loop);
#endif

#ifdef __cplusplus
}
#endif
