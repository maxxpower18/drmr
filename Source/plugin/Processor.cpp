#include "Processor.h"
#include "KitBalance.h"
#include "../engine/Sessions.h"
#include "Editor.h"
#include <algorithm>
#include <cstring>
using namespace drm;

static bool isStandalone() { return juce::PluginHostType::getPluginLoadedAs() == juce::AudioProcessor::wrapperType_Standalone; }

namespace { uint64_t fnvMix (uint64_t, uint64_t); uint64_t slotHashOf (const drm::Slot&); uint64_t bpmHashOf (double); }   // defined below, near grooveKey

DrmrProcessor::DrmrProcessor()
    : AudioProcessor (isStandalone() ? BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo(), true) : BusesProperties()),
      standalone (isStandalone())
{
    addParameter (onParam = new juce::AudioParameterBool ({ "on", 1 }, "Drummer On", true));
    addParameter (slotParam = new juce::AudioParameterInt ({ "slot", 1 }, "Slot", 1, kNumSlots, 2));
    addParameter (fillParam = new juce::AudioParameterBool ({ "fill", 1 }, "Fill Now", false));
    for (auto* p : getParameters()) p->addListener (this);
    in.reserve (4096);
    carry.reserve (4096);
    out.reserve (8192);
    for (auto& s : soundFor) s = -1;
    others.ensureSize (131072);
    readFavorites();
    // Starting a fresh arrangement later should preserve a musician's kit.
    drmbalance::apply (drums);
    player.setKit (viewOf (drums));
    ++kitVersion;
    defaults();
    startTimerHz (10);
}

DrmrProcessor::~DrmrProcessor()
{
    stopTimer();
    cancelPendingUpdate();
    for (auto* p : getParameters()) p->removeListener (this);
}

void DrmrProcessor::defaults()
{
    struct Start { const char* name; int pattern; float complexity, intensity; int fillEvery; };
    static const Start song[kNumSlots] = {
        { "Intro", 13, .45f, .55f, 4 },      { "Verse 1", 0, .45f, .56f, 8 },   { "Verse 2", 2, .55f, .60f, 8 },  { "Pre-Chorus", 4, .50f, .64f, 4 },
        { "Chorus 1", 6, .50f, .72f, 4 },    { "Chorus 2", 7, .55f, .78f, 4 },  { "Post-Chorus", 8, .5f, .72f, 4 }, { "Bridge", 5, .5f, .62f, 8 },
        { "Breakdown", 9, .45f, .62f, 8 },   { "Solo", 12, .62f, .74f, 4 },     { "Build", 10, .55f, .70f, 4 },   { "Last Chorus", 16, .6f, .84f, 4 },
        { "Outro", 24, .45f, .60f, 8 },      { "Slot 14", 15, .5f, .62f, 4 },   { "Slot 15", 17, .5f, .62f, 4 },  { "Slot 16", 18, .5f, .62f, 4 },
        { "Slot 17", 19, .5f, .62f, 4 },     { "Slot 18", 20, .5f, .62f, 4 },   { "Slot 19", 21, .5f, .62f, 4 },  { "Slot 20", 22, .5f, .62f, 4 } };
    for (int i = 0; i < kNumSlots; ++i)
    {
        Slot s;
        s.name = song[i].name; s.pattern = song[i].pattern; s.complexity = song[i].complexity; s.intensity = song[i].intensity; s.fillEvery = song[i].fillEvery;
        slots[(size_t) i] = s;
        renderSlot (i);
    }
    selected = 1;
    slotFromHost.store (-1);   // same stale-queue clear as restore(): a fresh start must not be overwritten by a queued host slot change
    player.requestSlot = 1;
    for (auto& h : past) h.clear();
    arrangement = suggestSong (slots);
    songBefore.reset();
    player.songStart = 0.0;
    songStale = true;
}

void DrmrProcessor::renderSlot (int i)
{
    const uint64_t h = fnvMix (slotHashOf (slots[(size_t) i]), bpmHashOf (renderedBpm) ^ (uint64_t) renderedMeter.numerator);
    if (slotRendered[(size_t) i] && slotHash[(size_t) i] == h) { stale[(size_t) i] = false; return; }   // unchanged since last render
    slotHash[(size_t) i] = h; slotRendered[(size_t) i] = true;
    auto a = std::make_unique<SlotAudio>();
    const auto& s = slots[(size_t) i];
    a->crash = s.crash;
    a->mutes = s.mutes;
    a->layerSolo = s.layer.enabled && !s.layer.muted && s.layer.solo && ((s.mutes >> PiecePerc) & 1) == 0;
    a->pinnedMask = pinnedMaskOf (s);
    // The performer works in the host's meter: hand it a transient slot stamped with the
    // current numerator. Runtime only — never saved, never hashed, so 4/4 renders exactly
    // as it always did.
    const auto stamped = std::make_unique<Slot> (s);
    stamped->meter = renderedMeter.numerator;
    const int cycles = ! s.session && s.evolve ? 2 : 1;
    a->main = perform (*stamped, cycles * kCycleBars, renderedBpm);
    a->fill = performFills (*stamped, renderedBpm);
    shown[(size_t) i] = a->main;
    player.setSlot (i, std::move (a));
    stale[(size_t) i] = false;
}

void DrmrProcessor::renderSong (bool background)
{
    uint64_t h = bpmHashOf (renderedBpm) ^ (uint64_t) renderedMeter.numerator;
    h = fnvMix (h, (uint64_t) (int) arrangement.ending * 1000003ULL + (uint64_t) (uint32_t) arrangement.startBar);
    for (const auto& x : arrangement.sections)
    {
        h = fnvMix (h, (uint64_t) (uint32_t) (x.slot * 1000 + x.bars * 10 + (int) x.lead));
        h = fnvMix (h, (uint64_t) (uint32_t) x.energy);
        h = fnvMix (h, (uint64_t) (uint32_t) x.density);
        h = fnvMix (h, (uint64_t) (uint32_t) x.entry);
        h = fnvMix (h, (uint64_t) (uint32_t) x.ramp);
        h = fnvMix (h, (uint64_t) (uint32_t) x.transition);
        h = fnvMix (h, (uint64_t) (uint32_t) x.region);
        h = fnvMix (h, (uint64_t) (uint32_t) x.tailUnits);
        h = fnvMix (h, (uint64_t) (uint32_t) x.fillUnits);
        h = fnvMix (h, (uint64_t) (uint32_t) x.fillStyle);
        h = fnvMix (h, (uint64_t) (uint32_t) x.fillIntensity);
        h = fnvMix (h, (uint64_t) (uint32_t) x.fillComplexity);
        h = fnvMix (h, (uint64_t) (uint32_t) x.fillSeed);
        h = fnvMix (h, (uint64_t) (uint32_t) x.fillLocked);
        h = fnvMix (h, (uint64_t) (uint32_t) x.landingCrash);
    }
    for (const auto& s : slots) h = fnvMix (h, slotHashOf (s));
    std::unique_ptr<SlotAudio> a;
    if (songJob.valid() && songJob.wait_for (std::chrono::seconds (0)) == std::future_status::ready)
    {
        auto result = songJob.get();
        if (jobHash == h) a = std::move (result);
    }
    if (songRendered && songHash == h) { songStale = false; return; }
    if (! a)
    {
        // At most one worker. Discard outdated results, coalescing edits until
        // the next timer tick. Explicit restore/export needs a synchronous snapshot.
        if (background && songJob.valid()) return;
        // The bank is ~135k: snapshot it onto the heap once and hand the worker a
        // reference, so no large copy ever sits on a stack. Each slot is stamped with
        // the meter the performer works in (runtime only, never saved or hashed).
        auto bank = std::make_shared<std::array<Slot, kNumSlots>> (slots);
        for (auto& b : *bank) b.meter = renderedMeter.numerator;
        auto build = [song = arrangement, bank, bpm = renderedBpm]
        {
            std::vector<SectionMark> marks;
            auto result = std::make_unique<SlotAudio>();
            result->main = performSong (song, *bank, bpm, &marks);
            for (const auto& m : marks) result->marks.push_back ({ m.beat, m.slot, m.transition });
            return result;
        };
        if (background)
        {
            jobHash = h;
            songJob = std::async (std::launch::async, std::move (build));
            return;
        }
        a = build();
    }
    songHash = h; songRendered = true;
    songNotes = a->main;
    player.setSong (std::move (a));
    songStale = false;
}

// Telling the host about every pixel of a knob movement would swamp it, so changes are collected here.
// Drummers also play differently at different tempos: follow the song when it moves.
void DrmrProcessor::timerCallback()
{
    if (const int s = slotFromHost.exchange (-1); s >= 0) { selected = s; ++stateVersion; }

    const auto signature = meter();
    const double bpm = hostBpm / signature.scale();
    if (signature.numerator != renderedMeter.numerator || std::abs (bpm - renderedBpm) > renderedBpm * 0.02)
    {
        renderedMeter = signature;
        renderedBpm = bpm;
        stale.fill (true);
        songStale = true;
        ++stateVersion;
    }
    // what you can hear or see first, the other slots a few at a time
    if (stale[(size_t) selected]) renderSlot (selected);
    if (const int p = player.playingSlot; p >= 0 && stale[(size_t) p]) renderSlot (p);
    if (const int q = player.queuedSlot; q >= 0 && stale[(size_t) q]) renderSlot (q);
    int budget = 4;
    for (int i = 0; i < kNumSlots && budget > 0; ++i) if (stale[(size_t) i]) { renderSlot (i); --budget; }
    if (songStale || songJob.valid()) renderSong (true);
    player.collectGarbage();
    if (standalone)
        for (int n = 0; n < 128; ++n)
        {
            int v = -1;
            for (int e = 0; e < kExtras; ++e) if (const auto& x = drums.extras[(size_t) e]; x.on && x.note == n && x.role > 0) v = roles()[(size_t) x.role].voice;
            for (int b = 0; b < kBasics; ++b) if (drums.notes[(size_t) b] == n) v = basicVoice (b);
            soundFor[(size_t) n] = v >= PulseBeat ? (int) Shaker : v;
        }
    if (dirty) { dirty = false; updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); }
}

// JUCE calls the listener synchronously for our own notification. Suppress only
// this instance on this thread, never a concurrent host automation callback.
static thread_local DrmrProcessor* notifyingSlot = nullptr;
void DrmrProcessor::select (int i, bool cue)
{
    slotFromHost = -1;
    selected = juce::jlimit (0, kNumSlots - 1, i);
    if (cue) player.requestSlot = selected.load();
    if (slotParam->get() != selected + 1)
    {
        const juce::ScopedValueSetter<DrmrProcessor*> scope (notifyingSlot, this);
        slotParam->setValueNotifyingHost (slotParam->convertTo0to1 ((float) (selected + 1)));
    }
}

void DrmrProcessor::setPower (bool on)
{
    player.enabled = on;
    if (onParam->get() != on) onParam->setValueNotifyingHost (on ? 1.0f : 0.0f);
}

// The Stop button: release every sounding note now and stay stopped until a slot is tapped
// (or the host jumps). Preview is halted too, in the standalone app. No locks, no allocation here:
// the engine consumes the flag at the top of its next audio block and emits the note-offs itself.
void DrmrProcessor::panic()
{
    player.allNotesOff();
    player.preview = false;
    player.requestFill = false;
    player.requestSlot = -1;       // a slot tapped just before Stop must not restart the music
    player.previewSeek = -1.0;
    player.auditionNote = -1;
    sounds.allNotesOff();          // and the built-in kit stops ringing too (standalone app)
}


void DrmrProcessor::parameterValueChanged (int index, float value)
{
    if (index == onParam->getParameterIndex()) player.enabled = value > 0.5f;
    else if (index == fillParam->getParameterIndex()) { if (value > 0.5f) player.requestFill = true; }
    else if (index == slotParam->getParameterIndex())
    {
        const int s = juce::jlimit (0, kNumSlots - 1, juce::roundToInt (slotParam->convertFrom0to1 (value)) - 1);
        if (notifyingSlot != this) { player.requestSlot = s; slotFromHost = s; }        // may be the audio thread: the timer picks it up
    }
}

void DrmrProcessor::handleAsyncUpdate()
{
    juce::ValueTree late;
    { const juce::ScopedLock l (stateLock); std::swap (late, incoming); }
    if (late.isValid())
    {
        setupName = late.getProperty ("setup").toString();
        kitPresetName = late.getProperty ("kitName").toString();
        restore (late, true);
        return;
    }
    if (restored.exchange (false))
    {
        for (int i = 0; i < kNumSlots; ++i) renderSlot (i);
        renderSong();
        setPower (player.enabled);
        select (selected, false);
        player.requestSlot = -1;
        player.restoredSlot = selected.load();
        player.restoring = false;
        ++stateVersion;
    }
}

namespace
{
juce::File midiInto (const juce::String& label, const std::vector<uint8_t>& bytes)
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("DRMR");
    dir.createDirectory();
    auto file = dir.getChildFile (juce::File::createLegalFileName (label) + ".mid");
    file.replaceWithData (bytes.data(), bytes.size());
    return file;
}
juce::String barsText (int n) { return juce::String (n) + (n == 1 ? " bar" : " bars"); }
const char* partSuffix (DrmrProcessor::PartExport part)
{
    return part == DrmrProcessor::PartExport::Drums ? " Drums" : part == DrmrProcessor::PartExport::Percussion ? " Perc" : "";
}

// Cheap content hash of everything a render depends on, so re-rendering an unchanged slot
// (tempo wobble, a knob settling back where it was, asking twice) costs nothing.
uint64_t fnvMix (uint64_t h, uint64_t v) { return h ^ (v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2)); }

uint64_t slotHashOf (const Slot& s)
{
    uint64_t h = 1469598103934665603ULL;
    auto mix = [&h] (uint64_t v) { h = fnvMix (h, v); };
    auto mixF = [&mix] (float f) { uint32_t u = 0; std::memcpy (&u, &f, sizeof (u)); mix (u); };
    mix ((uint32_t) s.genre); mix ((uint32_t) s.drummer); mix ((uint32_t) s.pattern); mix (s.locks);
    mix ((uint32_t) s.fillEvery); mix ((uint32_t) s.fillStart); mix ((uint32_t) (int) s.hands);
    mix ((uint32_t) (int) s.time); mix (s.mutes); mix ((uint32_t) s.seqBars);
    mix (s.ownKick ? 1 : 0); mix (s.ownSnare ? 1 : 0); mix (s.crash ? 1 : 0); mix (s.swing8 ? 1 : 0);
    for (int t : s.take) mix ((uint32_t) t);
    for (auto v : s.kickSteps) mix (v);
    for (auto v : s.snareSteps) mix (v);
    mix (s.evolve); mix (s.character); mixF (s.pocket);
    if (s.session)
    {
        mix (s.session);
        mix ((uint32_t) (s.phase + 1));
        mix ((uint32_t) s.fillStyle);
    }
    mix (s.layer.enabled ? 1 : 0);                       // the percussion layer is part of what gets rendered
    mix ((uint32_t) s.layer.player); mix ((uint32_t) s.layer.pattern); mix ((uint32_t) s.layer.mode); mix ((uint32_t) s.layer.take);
    mixF (s.layer.density); mixF (s.layer.intensity);
    mix (s.layer.muted ? 1 : 0); mix (s.layer.solo ? 1 : 0);
    mixF (s.complexity); mixF (s.intensity); mixF (s.swing); mixF (s.feel); mixF (s.humanize);
    mixF (s.dynamics); mixF (s.ghosts); mixF (s.hats); mixF (s.fillComplexity); mixF (s.fillIntensity);
    // the lanes: trims, pins and every step edit change what gets rendered. Slot.meter is
    // deliberately absent: it is stamped at render time and must not trigger re-renders.
    for (const auto& ln : s.lanes)
    {
        mixF (ln.density); mixF (ln.accent); mixF (ln.swing); mixF (ln.humanize);
        mix ((uint64_t) (uint32_t) ln.offsetMs); mix ((uint64_t) (uint32_t) ln.pattern); mix ((uint64_t) (uint32_t) ln.bars);
        mix (ln.pinned ? 1 : 0);
        uint64_t pl = 0; std::memcpy (&pl, &ln.pinLength, sizeof (pl)); mix (pl);
        for (const auto& n : ln.frozen)
        {
            uint64_t b = 0; std::memcpy (&b, &n.beat, sizeof (b)); mix (b);
            uint32_t mf = 0; std::memcpy (&mf, &n.ms, sizeof (mf)); mix (mf);
            mix (n.voice); mix (n.vel); mix (n.alt);
            mix (n.percussionLayer ? 1 : 0); mix (n.protectedHit ? 1 : 0);
        }
        for (const auto& st : ln.steps)
        {
            mix ((uint64_t) (uint32_t) st.velocity); mix ((uint64_t) (uint32_t) st.probability);
            mix ((uint64_t) (uint32_t) st.offsetMs); mix ((uint64_t) (uint32_t) st.repeats);
            mix ((uint64_t) (uint32_t) st.voice); mix (st.flam ? 1 : 0);
        }
    }
    for (unsigned char c : s.name) mix (c);
    return h;
}

uint64_t bpmHashOf (double b) { uint64_t u = 0; std::memcpy (&u, &b, sizeof (u)); return fnvMix (1469598103934665603ULL, u); }

// Cheap identity of a rendered performance, for the collision cache: any re-render
// that changes what is shown changes this digest too.
uint64_t performanceDigest (const Performance& p)
{
    uint64_t h = 1469598103934665603ULL;
    auto mix = [&h] (uint64_t v) { h = fnvMix (h, v); };
    uint64_t len = 0; std::memcpy (&len, &p.lengthBeats, sizeof (len)); mix (len);
    for (const auto& n : p.notes)
    {
        uint64_t b = 0; std::memcpy (&b, &n.beat, sizeof (b)); mix (b);
        uint32_t mf = 0; std::memcpy (&mf, &n.ms, sizeof (mf)); mix (mf);
        mix (n.voice); mix (n.vel); mix (n.alt); mix (n.percussionLayer ? 1 : 0);
        mix ((uint64_t) (uint32_t) laneOf (n));     // which lane the stroke lands on: routing depends on it
    }
    return h;
}

// Two different lanes reaching the same drum (fallback routing included) within a hair
// of the same moment: a flam nobody asked for, and one note will cut the other off.
// Inside a single lane a close pair is a written flam, so only cross-lane pairs count —
// but one event landing on the same pitch through two different kit outputs is a
// conflict too, and so is anything a single event flams by itself via its extras.
constexpr double kCollisionWindow = 0.02;       // beats

bool conflictsIn (const Kit& kit, const Performance& p, double bpm)
{
    if (p.notes.empty()) return false;      // one event alone can still flam itself via its extra drums
    const auto view = viewOf (kit);
    struct Hit { int pitch; double at; int lane; };
    std::vector<Hit> hits;
    hits.reserve (p.notes.size());
    int firstOutputOf[128];                 // per event: output that first hit each pitch, -1 none
    for (const auto& n : p.notes)
    {
        std::fill (std::begin (firstOutputOf), std::end (firstOutputOf), -1);
        const double at = n.beat + (double) n.ms * bpm / 60000.0;
        bool selfConflict = false;
        route (view, n.voice, n.alt, n.vel, [&] (int note, int, int output)
        {
            if (note < 0 || note >= 128) return;        // outside MIDI pitch range
            if (const int prev = firstOutputOf[note]; prev >= 0)
            {
                if (prev != output) selfConflict = true;    // same pitch, two drums of one event
                return;                                     // same drum twice: a written double, not a flam
            }
            firstOutputOf[note] = output;
            hits.push_back ({ note, at, laneOf (n) });      // every drum this stroke lands on
        });
        if (selfConflict) return true;
    }
    std::sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.pitch != b.pitch ? a.pitch < b.pitch : a.at < b.at; });
    for (size_t k = 1; k < hits.size(); ++k)
        if (hits[k].pitch == hits[k - 1].pitch && hits[k].lane != hits[k - 1].lane
            && hits[k].at - hits[k - 1].at < kCollisionWindow)
            return true;
    return false;
}

// which groove this is, whatever the knobs say
Slot load (const juce::ValueTree&, bool allowLayer = true);
juce::String grooveBase (const Slot& s)
{
    juce::String k;
    if (s.session) k << "Sessions/";
    k << s.genre << "/" << s.drummer << "/" << s.pattern;
    for (int t : s.take) k << "/" << t;
    return k;
}

juce::String sessionLabel (const Slot& s)
{
    juce::String label ("Sessions - ");
    label << sessions::genreName (s.genre) << " - " << sessions::title (s) << " - " << sessions::playerName (s.genre, s.drummer);
    if (s.phase >= 0) label << " Pass " << juce::String::charToString ((juce::juce_wchar) ('A' + s.phase));
    else if (s.evolve) label << " Evolve";
    if (s.fillStyle > 0) label << " Fill " << s.fillStyle;
    return label;
}
juce::String grooveKey (Slot s)
{
    s.name.clear(); // a favorite keeps its identity when loaded into a differently named slot
    return grooveBase (s) + "/" + juce::String::toHexString ((juce::int64) slotHashOf (s));
}
}

// One clip, one track, one shared channel — but only the notes of the requested part.
// Splitting happens before the file is written, so length and channel are always identical.
drm::Performance DrmrProcessor::partOf (const drm::Performance& source, PartExport part)
{
    if (part == PartExport::Combined) return source;
    drm::Performance out;
    out.lengthBeats = source.lengthBeats;
    for (const auto& n : source.notes)
        if ((bool) n.percussionLayer == (part == PartExport::Percussion))
            out.notes.push_back (n);
    return out;
}

juce::File DrmrProcessor::writeSong (PartExport part)
{
    renderSong();
    const int units = arrangement.units();
    auto length = barsText (units / 24);
    if (units % 24 != 0)
    {
        const auto fraction = juce::String (units % 24) + " of 24";
        length = units >= 24 ? length + " plus " + fraction : fraction + " bar units";
    }
    return midiInto ("DRMR Song " + length + partSuffix (part),
                     midiFileBeats (partOf (songNotes, part), arrangement.beatLength(), hostBpm, viewOf (drums), "DRMR Song", renderedMeter));
}

// What the pattern grid shows the drummer doing: one public truth for the screen. Reads
// the last rendered performance (the timer renders within a tick of any edit), cached on
// the performance digest plus the kit stamp, so scrolling over it costs nothing.
bool DrmrProcessor::hasCollisions() const
{
    const int i = juce::jlimit (0, kNumSlots - 1, selected.load());
    const uint64_t key = fnvMix (performanceDigest (shown[(size_t) i]), (uint64_t) (uint32_t) kitVersion * 2654435761ULL + (uint64_t) (uint32_t) renderedMeter.numerator + bpmHashOf (renderedBpm));
    if (collisionCached.load (std::memory_order_relaxed) && collisionKey.load (std::memory_order_relaxed) == key)
        return collisionHit.load (std::memory_order_relaxed);
    const bool hit = conflictsIn (drums, shown[(size_t) i], renderedBpm);
    collisionKey.store (key, std::memory_order_relaxed);
    collisionHit.store (hit, std::memory_order_relaxed);
    collisionCached.store (true, std::memory_order_relaxed);
    return hit;
}

// ---------------------------------------------------------------- shuffling and favorites
bool DrmrProcessor::shuffle()
{
    Slot next = current();
    if (! reshuffle (next)) return false;
    auto& h = past[(size_t) selected];
    h.push_back ({ false, current() });
    if (h.size() > 64) h.erase (h.begin());
    edit ([&next] (Slot& s) { s.take = next.take; });
    return true;
}

void DrmrProcessor::goBack()
{
    auto& h = past[(size_t) selected];
    if (! h.empty())
    {
        const auto p = h.back(); h.pop_back();
        edit ([&p] (Slot& s) { if (p.whole) { const auto n = s.name; s = p.slot; s.name = n; } else s.take = p.slot.take; });
    }
    else    // a project reopened after shuffling: step towards the groove as written
        edit ([] (Slot& s) { const int top = *std::max_element (s.take.begin(), s.take.end()); for (auto& t : s.take) if (t == top) t = top > 1000 || top <= 1 ? 0 : top - 1; });
}

void DrmrProcessor::readFavorites()
{
    starredKeys.clear(); starredNames.clear(); starredBases.clear();
    for (const auto& n : favorites.names())
        if (const auto t = favorites.load (n); t.hasType ("SLOT"))
        {
            const auto s = load (t);
            starredNames.add (n);
            starredKeys.add (grooveKey (s));
            starredBases.add (grooveBase (s));
        }
}
bool DrmrProcessor::isStarred() const { return starredKeys.contains (grooveKey (current())); }


juce::File DrmrProcessor::writeMidi (int i, int bars, PartExport part)
{
    const auto& s = slots[(size_t) i];
    auto track = juce::String::fromUTF8 (s.name.c_str());
    if (s.session) track << " - " << sessionLabel (s);
    const auto label = juce::String ("DRMR ") + track + partSuffix (part) + " " + barsText (bars);
    if (bars > kCycleBars && (s.session || ! s.evolve))
    {
        auto repeated = performance (i);
        for (auto n : performance (i).notes) { n.beat += repeated.lengthBeats; repeated.notes.push_back (n); }
        repeated.lengthBeats *= 2;
        return midiInto (label, midiFile (partOf (repeated, part), bars, hostBpm, viewOf (drums), track.toStdString(), renderedMeter));
    }
    return midiInto (label, midiFile (partOf (performance (i), part), bars, hostBpm, viewOf (drums), track.toStdString(), renderedMeter));
}

void DrmrProcessor::prepareToPlay (double sr, int) { if (standalone) sounds.prepare (sr); }

void DrmrProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals nd;
    audio.clear();
    const int n = audio.getNumSamples();

    if (n <= 0) return;
    Host h;
    h.sampleRate = getSampleRate();
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm(); b && *b > 1.0) h.bpm = *b;
            if (auto sig = pos->getTimeSignature())
            {
                hostTimeNum.store (sig->numerator, std::memory_order_relaxed);
                hostTimeDen.store (sig->denominator, std::memory_order_relaxed);
            }
            if (auto q = pos->getPpqPosition())
            {
                h.ppq = *q;
                // some hosts move the playhead without ever saying "playing"
                const double moved = h.ppq - lastPpq, block = n * h.bpm / (60.0 * juce::jmax (1.0, h.sampleRate));
                h.playing = pos->getIsPlaying() || (moved > 0 && moved < block * 4.0);
                lastPpq = h.ppq;
            }
            if (auto bar = pos->getPpqPositionOfLastBarStart()) { h.barStart = *bar; h.hasBarStart = std::abs (h.ppq - *bar) < 8.0; }
        }
    hostBpm = h.bpm;
    hostPlaying = h.playing;
    if (standalone) h.playing = false;      // no transport in the app: the play button runs it

    const double scale = meter().scale();
    h.bpm /= scale;
    h.ppq /= scale;
    h.barStart /= scale;
    in.clear();
    others.clear();
    int start = 0;
    bool stop = false;
    auto flush = [&] (int end)
    {
        if (end <= start) return;
        auto part = h;
        part.ppq += start * h.bpm / (60.0 * juce::jmax (1.0, h.sampleRate));
        player.process (part, end - start, in, out, stop);
        if (standalone) sounds.beginSegment (stop);
        for (const auto& e : out)
        {
            const juce::uint8 b[3] = { (juce::uint8) ((e.velocity > 0 ? 0x90 : 0x80) | (e.channel - 1)), (juce::uint8) e.note, (juce::uint8) e.velocity };
            others.addEvent (b, 3, start + e.sample);
            if (standalone && e.velocity > 0)
                if (const int v = soundFor[(size_t) e.note]; v >= 0) sounds.hit (v, e.velocity, e.sample);
        }
        if (standalone && audio.getNumChannels() > 0) sounds.render (audio, start, end - start);
        start = end;
        in.clear();
        stop = false;
    };
    for (const auto m : midi)
    {
        if (m.numBytes < 1) continue;
        const auto* d = m.data;
        const int at = juce::jlimit (0, n - 1, m.samplePosition);
        const int type = d[0] & 0xf0;
        const bool panicCC = type == 0xb0 && m.numBytes == 3 && (d[1] == 120 || d[1] == 123);
        if (panicCC || in.size() == in.capacity())
        {
            // If capacity runs out in the middle of a chord, carry the whole
            // chord over to sample zero of the next segment. Only a single
            // timestamp overflowing the entire buffer needs a safety release.
            carry.clear();
            const bool overflow = ! panicCC && in.front().sample == at - start;
            if (! panicCC && ! overflow)
            {
                auto first = in.end();
                while (first != in.begin() && (first - 1)->sample == at - start) --first;
                for (auto it = first; it != in.end(); ++it)
                {
                    carry.push_back (*it);
                    carry.back().sample = 0;
                }
            }
            while (! in.empty() && in.back().sample == at - start) in.pop_back();
            flush (at);
            in.swap (carry);
            stop = stop || panicCC || overflow;
        }
        if (m.numBytes == 3 && (type == 0x90 || type == 0x80) && d[1] < 128 && d[2] < 128)
            in.push_back ({ at - start, d[1], d[2], type == 0x90 && d[2] > 0, (d[0] & 15) + 1 });
        else
            others.addEvent (d, m.numBytes, at);
    }
    flush (n);
    midi.clear();
    midi.addEvents (others, 0, -1, 0);
}

// ---------------------------------------------------------------- saving
namespace
{
const juce::Identifier tRoot ("DRMR"), tSlot ("SLOT"), tMap ("MAP"), tKit ("KIT"), tExtra ("EXTRA"), tSong ("SONG"), tPart ("PART"), tPerc ("PERC"),
                     tLanes ("LANES"), tLane ("LANE"), tFrozen ("FROZEN");

bool isRootTree (const juce::ValueTree& t) { return t.hasType (tRoot); }

juce::String stepsToText (const std::array<uint8_t, kSeqSteps>& s) { juce::String t; for (auto v : s) t << (int) v; return t; }
void textToSteps (const juce::String& t, std::array<uint8_t, kSeqSteps>& s) { for (int i = 0; i < kSeqSteps; ++i) s[(size_t) i] = (uint8_t) juce::jlimit (0, 3, i < t.length() ? (int) (t[i] - '0') : 0); }

// Lane step edits: sparse text, "step:velocity,probability,offsetMs,repeats,voice,flam",
// steps that differ from the default only. Exact and round-trip stable.
static const StepEdit defaultStep {};

juce::String laneStepsToText (const std::array<StepEdit, 32>& steps)
{
    juce::String t;
    for (size_t i = 0; i < steps.size(); ++i)
    {
        const auto& s = steps[i];
        if (s.velocity == defaultStep.velocity && s.probability == defaultStep.probability && s.offsetMs == defaultStep.offsetMs
         && s.repeats == defaultStep.repeats && s.voice == defaultStep.voice && s.flam == defaultStep.flam) continue;
        t << (int) i << ":" << s.velocity << "," << s.probability << "," << s.offsetMs << "," << s.repeats << "," << s.voice << "," << (s.flam ? 1 : 0) << ";";
    }
    return t;
}

void laneStepsFromText (const juce::String& text, std::array<StepEdit, 32>& steps)
{
    for (const auto& token : juce::StringArray::fromTokens (text, ";", ""))
    {
        if (! token.contains (":")) continue;
        const auto head = token.upToFirstOccurrenceOf (":", false, true);
        if (head.isEmpty() || ! head.containsOnly ("0123456789")) continue;
        const int index = head.getIntValue();
        if (index < 0 || index >= 32) continue;
        const auto fields = juce::StringArray::fromTokens (token.fromFirstOccurrenceOf (":", false, true), ",", "");
        if (fields.size() < 6) continue;
        StepEdit s;
        s.velocity = fields[0].getIntValue();
        s.probability = fields[1].getIntValue();
        s.offsetMs = fields[2].getIntValue();
        s.repeats = fields[3].getIntValue();
        s.voice = fields[4].getIntValue();
        s.flam = fields[5].getIntValue() != 0;
        sanitize (s);
        steps[(size_t) index] = s;
    }
}

juce::ValueTree save (const Slot& s)
{
    juce::ValueTree t (tSlot);
    auto put = [&t] (const char* k, juce::var v) { t.setProperty (k, v, nullptr); };
    put ("name", juce::String::fromUTF8 (s.name.c_str())); put ("genre", s.genre); put ("drummer", s.drummer); put ("pattern", s.pattern); put ("shuffle", s.take[0]); { juce::String t4; for (int x : s.take) t4 << x << " "; put ("takes", t4.trim()); } put ("locks", (int) s.locks);
    put ("evolve", s.evolve); put ("character", s.character); put ("pocket", s.pocket);
    put ("session", s.session); put ("phase", s.phase); put ("fillStyle", s.fillStyle);
    put ("complexity", s.complexity); put ("intensity", s.intensity); put ("swing", s.swing); put ("feel", s.feel); put ("humanize", s.humanize);
    put ("dynamics", s.dynamics); put ("ghosts", s.ghosts); put ("hats", s.hats); put ("swing8", s.swing8);
    put ("fillEvery", s.fillEvery); put ("fillStart", s.fillStart); put ("fillComplexity", s.fillComplexity); put ("fillIntensity", s.fillIntensity); put ("crash", s.crash);
    put ("hands", (int) s.hands); put ("time", (int) s.time); put ("mutes", (int) s.mutes);
    put ("ownKick", s.ownKick); put ("ownSnare", s.ownSnare); put ("seqBars", s.seqBars); put ("kickSteps", stepsToText (s.kickSteps)); put ("snareSteps", stepsToText (s.snareSteps));
    juce::ValueTree perc (tPerc);                       // the percussion layer, as its own optional child
    auto pp = [&perc] (const char* k, juce::var v) { perc.setProperty (k, v, nullptr); };
    pp ("on", s.layer.enabled); pp ("player", s.layer.player); pp ("pattern", s.layer.pattern); pp ("mode", s.layer.mode);
    pp ("take", s.layer.take); pp ("density", s.layer.density); pp ("intensity", s.layer.intensity);
    pp ("muted", s.layer.muted); pp ("solo", s.layer.solo);
    t.appendChild (perc, nullptr);
    juce::ValueTree lanesTree (tLanes);                 // the lane edits, all seven, defaults included
    for (int l = 0; l < kLaneCount; ++l)
    {
        const auto& ln = s.lanes[(size_t) l];
        juce::ValueTree lane (tLane);
        lane.setProperty ("density", ln.density, nullptr);
        lane.setProperty ("accent", ln.accent, nullptr);
        lane.setProperty ("swing", ln.swing, nullptr);
        lane.setProperty ("humanize", ln.humanize, nullptr);
        lane.setProperty ("offsetMs", ln.offsetMs, nullptr);
        lane.setProperty ("pattern", ln.pattern, nullptr);
        lane.setProperty ("bars", ln.bars, nullptr);
        lane.setProperty ("pinned", ln.pinned, nullptr);
        lane.setProperty ("pinLength", ln.pinLength, nullptr);
        lane.setProperty ("steps", laneStepsToText (ln.steps), nullptr);
        for (const auto& n : ln.frozen)                 // a pin replays these verbatim: every field, exact
        {
            juce::ValueTree f (tFrozen);
            f.setProperty ("b", n.beat, nullptr);
            f.setProperty ("ms", n.ms, nullptr);
            f.setProperty ("v", (int) n.voice, nullptr);
            f.setProperty ("vel", (int) n.vel, nullptr);
            f.setProperty ("alt", (int) n.alt, nullptr);
            f.setProperty ("p", n.percussionLayer, nullptr);
            f.setProperty ("ph", n.protectedHit, nullptr);
            lane.appendChild (f, nullptr);
        }
        lanesTree.appendChild (lane, nullptr);
    }
    t.appendChild (lanesTree, nullptr);
    return t;
}

Slot load (const juce::ValueTree& t, bool allowLayer)
{
    Slot s;
    auto f = [&t] (const char* k, float d) { return juce::jlimit (0.0f, 1.0f, (float) t.getProperty (k, d)); };
    auto i = [&t] (const char* k, int d, int lo, int hi) { return juce::jlimit (lo, hi, (int) t.getProperty (k, d)); };
    s.name = t.getProperty ("name", "Slot").toString().toStdString();
    s.session = t.getProperty ("session", false);
    s.phase = i ("phase", -1, -1, 3);
    s.fillStyle = i ("fillStyle", 0, 0, 18);
    s.genre = i ("genre", 0, 0, s.session ? 12 : kNumGenres - 1);
    s.drummer = i ("drummer", 0, 0, 2);
    s.pattern = i ("pattern", 0, 0, s.session ? 29 : 24);
    s.take.fill (i ("shuffle", 0, 0, 100000));
    if (const auto takes = juce::StringArray::fromTokens (t.getProperty ("takes", "").toString(), " ", ""); takes.size() == Slot::NumParts)
        for (int k = 0; k < Slot::NumParts; ++k) s.take[(size_t) k] = juce::jlimit (0, 100000, takes[k].getIntValue());
    s.locks = (uint8_t) i ("locks", 0, 0, 15);
    s.evolve = t.getProperty ("evolve", false); s.character = t.getProperty ("character", false); s.pocket = f ("pocket", .5f);
    s.complexity = f ("complexity", .5f); s.intensity = f ("intensity", .62f); s.swing = f ("swing", 0); s.feel = f ("feel", .5f); s.humanize = f ("humanize", .5f);
    s.dynamics = f ("dynamics", .5f); s.ghosts = f ("ghosts", .5f); s.hats = f ("hats", .5f); s.swing8 = t.getProperty ("swing8", false);
    s.fillEvery = i ("fillEvery", 4, 0, 16); s.fillStart = i ("fillStart", 0, 0, 4); s.fillComplexity = f ("fillComplexity", .5f); s.fillIntensity = f ("fillIntensity", .6f);
    s.crash = t.getProperty ("crash", true);
    s.hands = (Hands) i ("hands", 0, 0, (int) Hands::Count - 1); s.time = (TimeFeel) i ("time", 1, 0, (int) TimeFeel::Count - 1); s.mutes = (uint8_t) i ("mutes", 0, 0, 63);
    s.ownKick = t.getProperty ("ownKick", false); s.ownSnare = t.getProperty ("ownSnare", false); s.seqBars = i ("seqBars", 1, 1, 2);
    textToSteps (t.getProperty ("kickSteps", "").toString(), s.kickSteps); textToSteps (t.getProperty ("snareSteps", "").toString(), s.snareSteps);
    if (allowLayer)                                     // absent in v4 projects and older: the layer stays off
        if (const auto perc = t.getChildWithName (tPerc); perc.isValid())
        {
            auto pf = [&perc] (const char* k, float d) { return juce::jlimit (0.0f, 1.0f, (float) perc.getProperty (k, d)); };
            auto pi = [&perc] (const char* k, int d, int lo, int hi) { return juce::jlimit (lo, hi, (int) perc.getProperty (k, d)); };
            s.layer.enabled = (bool) perc.getProperty ("on", false);
            s.layer.player = pi ("player", 0, 0, 2);
            s.layer.pattern = pi ("pattern", 0, 0, 2);
            s.layer.mode = pi ("mode", 0, 0, 2);
            s.layer.take = pi ("take", 0, 0, 99999);
            s.layer.density = pf ("density", 0.5f);
            s.layer.intensity = pf ("intensity", 0.6f);
            s.layer.muted = (bool) perc.getProperty ("muted", false);
            s.layer.solo = (bool) perc.getProperty ("solo", false);
        }
    if (const auto lanesTree = t.getChildWithName (tLanes); lanesTree.isValid())   // absent before v6: every lane stays neutral
    {
        int l = 0;
        for (const auto& lane : lanesTree)
        {
            if (! lane.hasType (tLane)) continue;
            if (l >= kLaneCount) break;
            auto& ln = s.lanes[(size_t) l++];
            auto lf = [&lane] (const char* k, float d) { return juce::jlimit (0.0f, 1.0f, (float) (double) lane.getProperty (k, d)); };
            ln.density = lf ("density", 0.5f);
            ln.accent = lf ("accent", 0.5f);
            ln.swing = lf ("swing", 0.0f);
            ln.humanize = lf ("humanize", 0.5f);
            ln.offsetMs = juce::jlimit (-kLaneOffsetMax, kLaneOffsetMax, (int) lane.getProperty ("offsetMs", 0));
            ln.pattern = juce::jlimit (0, 3, (int) lane.getProperty ("pattern", 0));
            ln.bars = juce::jlimit (1, 2, (int) lane.getProperty ("bars", 1));
            ln.pinned = (bool) lane.getProperty ("pinned", false);
            ln.pinLength = (double) lane.getProperty ("pinLength", 0.0);
            laneStepsFromText (lane.getProperty ("steps", "").toString(), ln.steps);
            for (const auto& f : lane)
                if (f.hasType (tFrozen))
                {
                    Note n;
                    n.beat = (double) f.getProperty ("b", 0.0);
                    n.ms = (float) (double) f.getProperty ("ms", 0.0);
                    n.voice = (uint8_t) juce::jlimit (0, NumVoices - 1, (int) f.getProperty ("v", 0));
                    n.vel = (uint8_t) juce::jlimit (1, 127, (int) f.getProperty ("vel", 100));
                    n.alt = (uint8_t) juce::jlimit (0, 255, (int) f.getProperty ("alt", kSilent));   // a voice index, or kSilent
                    n.percussionLayer = (bool) f.getProperty ("p", false);
                    n.protectedHit = (bool) f.getProperty ("ph", false);
                    ln.frozen.push_back (n);
                }
            sanitize (ln);      // last word on legality, so a hand-edited file can never wedgie the engine
        }
    }
    return s;
}

juce::ValueTree saveDrums (const Kit& k)
{
    juce::ValueTree t (tKit);
    for (int i = 0; i < kBasics; ++i) { t.setProperty ("n" + juce::String (i), k.notes[(size_t) i], nullptr); t.setProperty ("t" + juce::String (i), k.trims[(size_t) i], nullptr); }
    t.setProperty ("channel", k.channel, nullptr); t.setProperty ("velMin", k.velMin, nullptr); t.setProperty ("velMax", k.velMax, nullptr);
    for (const auto& x : k.extras)
    {
        juce::ValueTree e (tExtra);
        e.setProperty ("name", juce::String::fromUTF8 (x.name.c_str()), nullptr); e.setProperty ("on", x.on, nullptr); e.setProperty ("note", x.note, nullptr); e.setProperty ("role", x.role, nullptr); e.setProperty ("trim", x.trim, nullptr);
        t.appendChild (e, nullptr);
    }
    return t;
}
Kit loadDrums (const juce::ValueTree& t)
{
    Kit k;
    for (int i = 0; i < kBasics; ++i) { k.notes[(size_t) i] = juce::jlimit (0, 127, (int) t.getProperty ("n" + juce::String (i), k.notes[(size_t) i])); k.trims[(size_t) i] = juce::jlimit (-kTrimMax, kTrimMax, (int) t.getProperty ("t" + juce::String (i), 0)); }
    k.channel = juce::jlimit (1, 16, (int) t.getProperty ("channel", 10));
    k.velMin = juce::jlimit (1, 126, (int) t.getProperty ("velMin", 1)); k.velMax = juce::jlimit (k.velMin + 1, 127, (int) t.getProperty ("velMax", 127));
    int i = 0;
    for (const auto& e : t)
        if (e.hasType (tExtra) && i < kExtras)
            k.extras[(size_t) i++] = { e.getProperty ("name").toString().toStdString(), (bool) e.getProperty ("on", false), juce::jlimit (-1, 127, (int) e.getProperty ("note", -1)),
                                       juce::jlimit (0, (int) roles().size() - 1, (int) e.getProperty ("role", 0)), juce::jlimit (-kTrimMax, kTrimMax, (int) e.getProperty ("trim", 0)) };
    return k;
}

juce::ValueTree saveArrangement (const Song& s)
{
    juce::ValueTree t (tSong);
    t.setProperty ("ending", (int) s.ending, nullptr); t.setProperty ("startBar", s.startBar, nullptr);
    for (const auto& x : s.sections)
    {
        juce::ValueTree e (tPart);
        e.setProperty ("slot", x.slot, nullptr); e.setProperty ("bars", x.bars, nullptr); e.setProperty ("lead", (int) x.lead, nullptr);
        e.setProperty ("energy", x.energy, nullptr); e.setProperty ("density", x.density, nullptr);
        e.setProperty ("entry", x.entry, nullptr); e.setProperty ("ramp", x.ramp, nullptr); e.setProperty ("transition", x.transition, nullptr);
        e.setProperty ("region", (int) x.region, nullptr);
        e.setProperty ("tailUnits", x.tailUnits, nullptr);
        e.setProperty ("fillUnits", x.fillUnits, nullptr);
        e.setProperty ("fillStyle", x.fillStyle, nullptr);
        e.setProperty ("fillIntensity", x.fillIntensity, nullptr);
        e.setProperty ("fillComplexity", x.fillComplexity, nullptr);
        e.setProperty ("fillSeed", x.fillSeed, nullptr);
        e.setProperty ("fillLocked", x.fillLocked, nullptr);
        e.setProperty ("landingCrash", x.landingCrash, nullptr);
        t.appendChild (e, nullptr);
    }
    return t;
}
Song loadArrangement (const juce::ValueTree& t)
{
    Song s;
    s.ending = (Ending) juce::jlimit (0, (int) Ending::Count - 1, (int) t.getProperty ("ending", (int) Ending::Big));
    s.startBar = juce::jlimit (1, 999, (int) t.getProperty ("startBar", 1));
    for (const auto& e : t)
        if (e.hasType (tPart) && (int) s.sections.size() < Song::kMaxSections)
        {
            Section x;
            x.slot = juce::jlimit (0, kNumSlots - 1, (int) e.getProperty ("slot", 0));
            const int bars = juce::jlimit (0, Song::kMaxBars, (int) e.getProperty ("bars", 8));
            const int tail = juce::jlimit (0, 23, (int) e.getProperty ("tailUnits", 0));
            x.setUnits (std::max (1, bars * 24 + tail));
            x.lead = (Lead) juce::jlimit (0, (int) Lead::Count - 1, (int) e.getProperty ("lead", 0));
            x.energy = juce::jlimit (-50, 50, (int) e.getProperty ("energy", 0));
            x.density = juce::jlimit (-50, 50, (int) e.getProperty ("density", 0));
            x.entry = juce::jlimit (-1, 64, (int) e.getProperty ("entry", -1));
            switch ((int) e.getProperty ("ramp", 0))        // 0 immediate, else a ramp of 1, 2, 4 or 8 bars
            {
                case 1: x.ramp = 1; break;
                case 2: x.ramp = 2; break;
                case 4: x.ramp = 4; break;
                case 8: x.ramp = 8; break;
                default: x.ramp = 0; break;
            }
            x.transition = juce::jlimit (0, 4, (int) e.getProperty ("transition", 0));
            const int region = (int) e.getProperty ("region", 0);
            if (region == (int) Region::Silence || region == (int) Region::FillOnly) x.region = (Region) region;
            x.fillUnits = juce::jlimit (1, 24, (int) e.getProperty ("fillUnits", x.fillUnits));
            x.fillStyle = juce::jlimit (0, 18, (int) e.getProperty ("fillStyle", x.fillStyle));
            x.fillIntensity = juce::jlimit (0, 100, (int) e.getProperty ("fillIntensity", x.fillIntensity));
            x.fillComplexity = juce::jlimit (0, 100, (int) e.getProperty ("fillComplexity", x.fillComplexity));
            x.fillSeed = juce::jlimit (0, 99999, (int) e.getProperty ("fillSeed", x.fillSeed));
            x.fillLocked = (bool) e.getProperty ("fillLocked", false);
            x.landingCrash = (bool) e.getProperty ("landingCrash", true);
            s.sections.push_back (x);
        }
    return s;
}
}

juce::StringArray DrmrProcessor::relatedFavorites() const
{
    juce::StringArray names;
    const auto base = grooveBase (current());
    for (int i = 0; i < starredBases.size(); ++i)
        if (starredBases[i] == base) names.add (starredNames[i]);
    return names;
}

juce::String DrmrProcessor::updateFavorite (const juce::String& name)
{
    if (! relatedFavorites().contains (name)) return "Favorite unavailable.";
    auto t = save (current());
    t.setProperty ("groove", grooveKey (current()), nullptr);
    if (! favorites.save (name, t)) return "Couldn't update favorite.";
    readFavorites();
    return name + " updated.";
}

juce::String DrmrProcessor::toggleStar()
{
    const auto key = grooveKey (current());
    if (const int i = starredKeys.indexOf (key); i >= 0)
    {
        const auto name = starredNames[i];
        if (! favorites.remove (name)) return "Couldn't change favorites here.";
        readFavorites(); return name + " removed from favorites.";
    }
    const auto& s = current();
    const auto base = s.session ? sessionLabel (s)
                                : juce::String (patternDef (s).name) + " - " + genre (s.genre).drummers[(size_t) s.drummer].name;
    auto name = base;
    for (int i = 2; starredNames.contains (name, true); ++i) name = base + " " + juce::String (i);
    auto t = save (s); t.setProperty ("groove", key, nullptr);
    if (! favorites.save (name, t)) return "Couldn't save favorites here.";
    readFavorites(); return "Starred. Find it under Favorites.";
}

bool DrmrProcessor::loadFavorite (const juce::String& name)
{
    const auto t = favorites.load (name);
    if (! t.hasType (tSlot)) return false;
    past[(size_t) selected].push_back ({ true, current() });
    edit ([&t] (Slot& s) { const auto n = s.name; s = load (t); s.name = n; });
    return true;
}

juce::ValueTree DrmrProcessor::everything()
{
    juce::ValueTree root (tRoot);
    root.setProperty ("version", 6, nullptr);
    {
        const juce::ScopedLock l (stateLock);
        for (const auto& s : slots) root.appendChild (save (s), nullptr);
        const int automated = slotFromHost.load();
        root.setProperty ("selected", automated >= 0 ? automated : selected.load(), nullptr);
        root.appendChild (saveDrums (drums), nullptr);
        root.appendChild (saveArrangement (arrangement), nullptr);
    }
    root.setProperty ("on", player.enabled.load(), nullptr);
    root.setProperty ("songOn", player.songOn.load(), nullptr);
    root.setProperty ("mode", player.mode.load(), nullptr);
    root.setProperty ("onBar", player.switchOnBar.load(), nullptr);
    root.setProperty ("base", player.baseNote.load(), nullptr);
    root.setProperty ("c3", noteNamesC3, nullptr);
    root.setProperty ("bars", dragBars, nullptr);
    root.setProperty ("uiPage", uiPageState.load(), nullptr);
    root.setProperty ("favTab", favTabState.load(), nullptr);
    root.setProperty ("setup", setupName, nullptr);
    root.setProperty ("kitName", kitPresetName, nullptr);
    return root;
}

void DrmrProcessor::getStateInformation (juce::MemoryBlock& block)
{
    juce::MemoryOutputStream o (block, false);
    {
        const juce::ScopedLock l (stateLock);
        if (incoming.isValid()) { incoming.writeToStream (o); return; }
    }
    everything().writeToStream (o);
}

void DrmrProcessor::restore (const juce::ValueTree& root, bool withKit)
{
    player.restoring = true;
    player.requestFill = false;
    player.previewSeek = player.previewEnd = -1.0;
    player.preview = false;
    slotFromHost.store (-1);   // a host slot change queued before this restore must not land after it: the timer would overwrite `selected` (below, from the blob) with the stale slot
    const int savedVersion = juce::jlimit (1, 6, (int) root.getProperty ("version", 4));
    const bool withLayer = savedVersion >= 5;   // legacy projects: the percussion layer did not exist yet, so it stays off
    {
        const juce::ScopedLock l (stateLock);
        int i = 0;
        for (const auto& c : root)
            if (c.hasType (tSlot) && i < kNumSlots) slots[(size_t) i++] = load (c, withLayer);
        selected = juce::jlimit (0, kNumSlots - 1, (int) root.getProperty ("selected", 0));
        arrangement = loadArrangement (root.getChildWithName (tSong));     // projects from before songs simply have none
        if (withKit)
        {
            if (const auto k = root.getChildWithName (tKit); k.isValid()) drums = loadDrums (k);
            else if (const auto m = root.getChildWithName (tMap); m.isValid())      // projects saved with version 1.0
            {
                drums = Kit();
                for (int b = 0; b < kBasics; ++b)
                {
                    static const int old[kBasics] = { 0, 1, 4, 6, 8, 10, 14, 15, 17 };
                    drums.notes[(size_t) b] = juce::jlimit (0, 127, (int) m.getProperty ("v" + juce::String (old[b]), drums.notes[(size_t) b]));
                }
                drums.channel = juce::jlimit (1, 16, (int) root.getProperty ("channel", 10));
                drums.velMin = juce::jlimit (1, 126, (int) root.getProperty ("velMin", 1));
                drums.velMax = juce::jlimit (drums.velMin + 1, 127, (int) root.getProperty ("velMax", 127));
            }
            player.setKit (viewOf (drums));
        }
    }
    player.enabled = (bool) root.getProperty ("on", true);
    songBefore.reset();
    for (auto& h : past) h.clear();
    player.songStart = (arrangement.startBar - 1) * 4.0;
    songStale = true;
    player.songOn = (bool) root.getProperty ("songOn", false);
    player.mode = juce::jlimit (0, 1, (int) root.getProperty ("mode", 0));
    player.switchOnBar = (bool) root.getProperty ("onBar", true);
    player.baseNote = juce::jlimit (0, 127 - Player::kStopOffset, (int) root.getProperty ("base", 48));
    noteNamesC3 = root.getProperty ("c3", true);
    dragBars = juce::jlimit (1, 32, (int) root.getProperty ("bars", 8));
    uiPageState = juce::jlimit (0, 3, (int) root.getProperty ("uiPage", 0));   // absent in v3 projects: main page
    favTabState = (bool) root.getProperty ("favTab", false);

    // rendering touches what the screen reads, so it happens on the message thread
    restored = true;
    cancelPendingUpdate();
    handleAsyncUpdate();
}

void DrmrProcessor::setStateInformation (const void* data, int size)
{
    const auto root = juce::ValueTree::readFromData (data, (size_t) size);
    if (! isRootTree (root)) return;
    if (! juce::MessageManager::existsAndIsCurrentThread())
    {
        { const juce::ScopedLock l (stateLock); player.restoring = true; incoming = root; }
        triggerAsyncUpdate();
        return;
    }
    { const juce::ScopedLock l (stateLock); incoming = {}; }
    setupName = root.getProperty ("setup").toString();
    kitPresetName = root.getProperty ("kitName").toString();
    restore (root, true);
}

// ---------------------------------------------------------------- presets
bool DrmrProcessor::saveKit (const juce::String& name)
{
    if (! kitPresets.save (name, saveDrums (drums))) return false;
    kitPresetName = name; changed(); return true;
}
bool DrmrProcessor::loadKit (const juce::String& name)
{
    const auto t = kitPresets.load (name);
    if (! t.hasType (tKit)) return false;
    kitPresetName = name;
    editKit ([&t] (Kit& k) { k = loadDrums (t); });
    return true;
}
bool DrmrProcessor::saveSetup (const juce::String& name)
{
    const auto before = setupName;
    setupName = name;
    if (! setups.save (name, everything())) { setupName = before; return false; }
    ++stateVersion; changed(); return true;
}
bool DrmrProcessor::loadSetup (const juce::String& name, bool withKit)
{
    const auto t = setups.load (name);
    if (! isRootTree (t)) return false;
    setupName = name;
    if (withKit) kitPresetName = t.getProperty ("kitName").toString();
    const bool on = player.enabled;
    restore (t, withKit);
    setPower (on);                  // loading sounds never turns the drummer on or off behind your back
    changed(); return true;
}
void DrmrProcessor::loadBuiltInKit (bool pads)
{
    editKit ([pads] (Kit& k)
    {
        k.notes = Kit().notes;
        if (pads)
            for (int i = 0; i < kBasics; ++i)
                k.notes[(size_t) i] = 36 + i;
        drmbalance::apply (k);
    });
}

void DrmrProcessor::resetKitBalance()
{
    // Loudness balance only: trims and the global velocity window. Notes (routing),
    // extras and channel belong to the user and are left exactly as they are.
    editKit ([] (Kit& k) { drmbalance::apply (k); });
}

void DrmrProcessor::startFresh()
{
    player.restoring = true;
    { const juce::ScopedLock l (stateLock); defaults(); }
    renderSong();
    player.restoredSlot = 1;
    player.restoring = false;
    setupName.clear(); select (1, true); ++stateVersion; changed();
}

juce::AudioProcessorEditor* DrmrProcessor::createEditor() { return new DrmrEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DrmrProcessor(); }
