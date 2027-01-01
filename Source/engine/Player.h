// Real-time side: follows the host, switches slots from MIDI keys, never allocates or locks.
#pragma once
#include "Types.h"
#include <atomic>
#include <bitset>
#include <memory>

namespace drm
{
struct SlotAudio
{
    Performance main, fill;
    uint8_t mutes = 0;
    uint8_t pinnedMask = 0;             // bit per lane: 0..5 the pieces (kick, snare, hats, cymbals, toms, perc), 6 the percussion layer.
                                        // A pinned lane owns its drums: the automatic post-fill crash/kick stands down on them.
    bool crash = true;
    bool layerSolo = false;             // the slot's percussion layer is soloed: no automatic crash/kick on top
    uint8_t cachedProtection = 0;       // bit 0 main / bit 1 fill: does the performance keep a protected hit.
                                        // Computed once by the producer in setSlot, so the audio thread never scans the notes.
    struct Mark { double beat; int slot; bool transition = false; };
    std::vector<Mark> marks;            // songs only: which slot plays from where
};

struct MidiIn  { int sample; int note; int velocity; bool on; int channel; };
struct MidiOut { int sample; int note; int velocity; int channel; };      // velocity 0 = note off

// Internal coordinates always span four units per bar. Convert at the host and SMF boundaries.
struct Meter
{
    int numerator = 4, denominator = 4;
    double scale() const { return (double) numerator / denominator; }
    static Meter supported (int n, int d)
    {
        if ((n == 3 && d == 4) || ((n == 6 || n == 12) && d == 8)) return { n, d };
        return {};
    }
};

void adaptMeter (Performance&, Meter);

struct Host
{
    bool playing = false;
    double ppq = 0, bpm = 120, sampleRate = 48000;
    double barStart = 0;            // ppq of the current bar line, if the host tells us
    bool hasBarStart = false;
};

enum class PlayMode : int { Follow, Keys };     // Follow: slot loops with the song. Keys: only while a slot note is held.

class Player
{
public:
    Player();
    ~Player();

    // ---- message thread
    void setSlot (int index, std::unique_ptr<SlotAudio>);
    void setSong (std::unique_ptr<SlotAudio> s) { setSlot (kSong, std::move (s)); }
    void collectGarbage();

    std::atomic<bool> enabled { true }, switchOnBar { true }, learning { false };
    std::atomic<int> mode { 0 }, baseNote { 48 };
    void setKit (const KitView&);
    std::atomic<int> requestSlot { -1 };        // from the screen
    std::atomic<bool> requestFill { false }, preview { false };
    std::atomic<int> auditionNote { -1 };       // note + 128 * velocity
    std::atomic<bool> songOn { false }, previewSong { false };  // follow the song in the DAW / with the Preview button
    std::atomic<double> songStart { 0.0 };      // where the song sits in the project, in beats
    std::atomic<double> previewSeek { -1.0 };   // jump there, if Preview is playing the song
    std::atomic<double> previewFrom { 0.0 };    // where Preview starts in the song
    std::atomic<double> previewEnd { -1.0 };
    std::atomic<bool> restoring { false };
    std::atomic<int> restoredSlot { -1 };
    void allNotesOff() { releaseKeys.store (true, std::memory_order_release); }  // host CC120/123 or the Stop button: next block releases everything and stays stopped

    // ---- for the screen
    std::atomic<int> playingSlot { -1 }, queuedSlot { -1 }, lastNoteIn { -1 };
    std::atomic<double> position { -1.0 };      // beats into the slot, -1 when silent
    std::atomic<double> songPosition { -1.0 };  // beats into the song, -1 when it isn't playing
    std::array<std::atomic<uint32_t>, NumVoices> hitCount {};
    std::array<std::atomic<int>, NumVoices> hitVel {};

    // ---- audio thread
    void process (const Host&, int numSamples, const std::vector<MidiIn>& in, std::vector<MidiOut>& out, bool controllerStop = false);
    int currentSlot() const { return slot; }

    static constexpr int kSong = kNumSlots;     // the song sits behind the last slot
    static constexpr int kFillOffset = kNumSlots, kStopOffset = kNumSlots + 1;

private:
    struct Active { int note = -1, channel = 10, left = 0; };

    // A second performance the emitted notes must not collide with: the main pattern while a
    // fill plays. `earliest` is the first performed time the guard's protected notes actually
    // sound (during a fill the main performance is silent below the fill's end).
    struct Guard { const Performance* perf = nullptr; double base = 0.0; bool loops = false; bool protect = false; double earliest = -1.0e9; };

    struct Block { double start = 0, beatsPerSample = 0; int samples = 0; };
    void emit (const Performance&, double origin, bool loops, double from, double to, double notBefore, double notAfter, const Block&, std::vector<MidiOut>&, bool mayProtect, const Guard& guard);
    bool layerYield (const Performance&, const Note& n, double base, double when, double from, double notBefore, double notAfter, bool loops) const;
    void pitchMask (std::bitset<128>&, int voice, int alt) const;               // every drum a stroke lands on once routed
    bool protectedSteals (const Note& p, double performed, double when, const std::bitset<128>& mine, int voice) const;
    bool protectedConflict (const Performance&, double base, bool loops, double when, int voice, int alt, double earliest) const;
    void crashInto (const SlotAudio* target, double from, double to, const Block&, std::vector<MidiOut>&, const Guard& g1, const Guard& g2);
    void playSong (double t0, double t1, bool jumped, const Block&, const std::vector<MidiIn>&, std::vector<MidiOut>&);
    void passOn (const MidiIn&, std::vector<MidiOut>&);
    bool wasPassed (const MidiIn& e) const { return ! e.on && passed[(size_t) ((e.channel - 1) * 128 + e.note)]; }
    void render (double t0, double t1, const Block&, std::vector<MidiOut>&);
    void play (int voice, int alt, int vel, int sample, std::vector<MidiOut>&, bool grace = false, bool protect = false);
    static uint8_t protectedFlags (const SlotAudio&);       // bit 0 main / bit 1 fill: does the performance keep a protected hit. Runs on the producer side only.
    KitView readKit() const;
    void noteOn (int note, int vel, int channel, int sample, std::vector<MidiOut>&);
    void allOff (std::vector<MidiOut>&, int sample);
    void panicOffs (std::vector<MidiOut>&, int sample);   // generated notes + your own passed-through notes, now
    void start (int newSlot, double at, double origin);
    void trigger (int newSlot, double at);
    double barOf (double ppq) const;

    std::array<std::atomic<SlotAudio*>, kNumSlots + 1> incoming;
    std::array<SlotAudio*, kNumSlots + 1> current {};
    std::array<uint8_t, kNumSlots + 1> protectedBits {};    // copied from the slot's cachedProtection when a fresh render is picked up: keeps the per-note scan off performances without protected hits
    static constexpr int kTrash = 256;
    std::array<SlotAudio*, kTrash> trash {};
    std::atomic<int> trashWrite { 0 }, trashRead { 0 };

    std::array<Active, 64> active;
    std::bitset<16 * 128> passed;    // your own notes currently sounding: their note-offs must always get through
    std::bitset<16 * 128> silenced;  // passed notes a panic already switched off: swallow their late note-offs
    std::atomic<bool> releaseKeys { false };
    bool wasSong = false;
    int heldStack[32] = {}; int heldCount = 0;

    int slot = 0;                   // what plays (Follow) / last triggered (Keys)
    bool sounding = false, stopped = false;
    double origin = 0, startPpq = 0, barOrigin = 0;
    int pending = -1; double pendingAt = 0;
    double fillUntil = -1.0e9, crashAt = -1.0e9; bool fillHeld = false;
    bool wasPlaying = false, wasEnabled = true;
    double expected = 0, previewPpq = 0;
    double bpm = 120, sampleRate = 48000;
    // the kit crosses to the audio thread as plain numbers
    std::array<std::atomic<int>, kBasics> kitNotes;
    std::array<std::atomic<int>, kOutputs> kitTrims;
    std::array<std::atomic<int>, kExtras> kitExtras;    // note * 256 + role, 0 = off
    std::atomic<int> kitChannel { 10 }, kitMin { 1 }, kitMax { 127 };
    KitView kit;
    std::array<int64_t, 128> noteStart {};
    int64_t clock = 0;
    std::array<int64_t, NumVoices> lastPlayed {};
};

// Standard MIDI file (type 0, 960 ticks per quarter) of the first `bars` bars
std::vector<uint8_t> midiFile (const Performance&, int bars, double bpm, const KitView&, const std::string& name, Meter meter = {});
std::vector<uint8_t> midiFileBeats (const Performance&, double beats, double bpm, const KitView&, const std::string& name, Meter meter = {});
} // namespace drm
