// Exercise the actual JUCE MIDI wrapper, independently of UI gestures.
#include "../Source/plugin/Processor.h"
#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <cmath>
#include <functional>
#include <set>
#include <thread>
#include <vector>

// The render timer is private and normally driven by the message thread, so the test
// invokes the real timerCallback() itself: deterministic, no sleeps, no public API.
struct DrmrPump
{
    static void pump (DrmrProcessor& p) { p.timerCallback(); }
    static void deliver (DrmrProcessor& p) { p.handleUpdateNowIfNeeded(); }
};

namespace
{
int failures = 0;
void check (bool ok, const char* name)
{
    std::printf ("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (! ok) ++failures;
}

bool released (const juce::MidiBuffer& midi, int note, int at)
{
    for (const auto m : midi)
        if (m.samplePosition == at && m.getMessage().isNoteOff() && m.getMessage().getNoteNumber() == note) return true;
    return false;
}

// Enough of a MIDI reader to see what an export really contains: tracks, channels,
// note-ons and the tick where the clip ends.
struct MidiInfo { bool valid = false; int tracks = 0, noteOns = 0, endTick = -1; std::set<int> channels; };

MidiInfo inspect (const std::vector<uint8_t>& b)
{
    MidiInfo info;
    if (b.size() < 22 || b[0] != 'M' || b[1] != 'T' || b[2] != 'h' || b[3] != 'd') return info;
    info.valid = true;
    size_t i = 14;
    while (i + 8 <= b.size() && b[i] == 'M' && b[i + 1] == 'T' && b[i + 2] == 'r' && b[i + 3] == 'k')
    {
        ++info.tracks;
        const uint32_t len = ((uint32_t) b[i + 4] << 24) | ((uint32_t) b[i + 5] << 16) | ((uint32_t) b[i + 6] << 8) | (uint32_t) b[i + 7];
        i += 8;
        const size_t end = juce::jmin (i + (size_t) len, b.size());
        uint32_t tick = 0;
        while (i < end)
        {
            uint32_t delta = 0; uint8_t c = 0;
            do { c = b[i++]; delta = (delta << 7) | (uint32_t) (c & 127); } while ((c & 128) != 0 && i < end);
            tick += delta;
            const uint8_t status = b[i++];
            if (status == 0xFF)
            {
                const uint8_t type = b[i++];
                uint32_t l = 0;
                do { c = b[i++]; l = (l << 7) | (uint32_t) (c & 127); } while ((c & 128) != 0 && i < end);
                if (type == 0x2F) info.endTick = (int) tick;
                i += l;
            }
            else if (status == 0xF0 || status == 0xF7)
            {
                uint32_t l = 0;
                do { c = b[i++]; l = (l << 7) | (uint32_t) (c & 127); } while ((c & 128) != 0 && i < end);
                i += l;
            }
            else
            {
                const int n = ((status & 0xF0) == 0xC0 || (status & 0xF0) == 0xD0) ? 1 : 2;
                if ((status & 0xF0) == 0x90 && i + 1 < end && b[i + 1] > 0) { ++info.noteOns; info.channels.insert (status & 15); }
                i += (size_t) n;
            }
        }
        i = end;
    }
    return info;
}

std::vector<uint8_t> bytesOf (const juce::File& f)
{
    juce::MemoryBlock b;
    f.loadFileAsData (b);
    return { (const uint8_t*) b.getData(), (const uint8_t*) b.getData() + b.getSize() };
}

juce::ValueTree nthSlot (const juce::ValueTree& root, int n)
{
    int i = 0;
    for (const auto& c : root) if (c.hasType ("SLOT") && i++ == n) return c;
    return {};
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    PresetFolder::useTemporaryStorageForTests();
    // A later hat stroke should begin choking the first hat at its own timestamp,
    // independent of whether the host divides this segment in two.
    {
        constexpr int split = 768, count = 2048;
        auto renderHats = [] (bool splitBlock)
        {
            PreviewKit kit;
            kit.prepare (48000);
            juce::AudioBuffer<float> buffer (2, count);
            buffer.clear();
            kit.beginSegment (false);
            kit.hit (drm::HatOpen, 127, 0);
            if (splitBlock)
            {
                kit.render (buffer, 0, split);
                kit.beginSegment (false);
                kit.hit (drm::HatClosed, 100, 0);
                kit.render (buffer, split, count - split);
            }
            else
            {
                kit.hit (drm::HatClosed, 100, split);
                kit.render (buffer, 0, count);
            }
            return buffer;
        };
        const auto single = renderHats (false);
        const auto divided = renderHats (true);
        bool equal = single.getMagnitude (0, split) > 0.001f && single.getMagnitude (split, count - split) > 0.001f;
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < count; ++i)
                equal = equal && std::abs (single.getSample (channel, i) - divided.getSample (channel, i)) < 1.0e-6f;
        check (equal, "A late closed hat chokes at the same sample across block boundaries");

        PreviewKit kit;
        kit.prepare (48000);
        juce::AudioBuffer<float> stacked (2, count);
        stacked.clear();
        kit.beginSegment (false);
        for (int i = 0; i < 40; ++i) kit.hit (drm::Kick, 127, 0);
        kit.render (stacked, 0, count);
        bool bounded = stacked.getMagnitude (0, count) > 0.9f;
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < count; ++i)
                bounded = bounded && std::abs (stacked.getSample (channel, i)) <= 1.0f;
        check (bounded, "Loud stacked hits stay within full scale in the standalone kit");
    }
    DrmrProcessor p;
    const auto hasDefaultBalance = [] (const drm::Kit& k)
    {
        const std::array<int, drm::kBasics> trims {{ 0, 0, -3, -4, -2, -3, -1, -1, -1 }};
        return k.trims == trims && k.velMin == 8 && k.velMax == 122;
    };
    check (hasDefaultBalance (p.kit()), "A new processor starts with balanced drums and velocity limits");
    p.setRateAndBufferSizeDetails (48000, 256);
    p.prepareToPlay (48000, 256);
    juce::AudioBuffer<float> audio (2, 256);
    juce::MidiBuffer midi;
    for (int cc : { 120, 123 })
    {
        p.player.preview = true;
        midi.clear();
        midi.addEvent (juce::MidiMessage::noteOn (1, 48, 0.8f), 0);
        midi.addEvent (juce::MidiMessage::noteOn (1, 30, 0.8f), 12);
        midi.addEvent (juce::MidiMessage::controllerEvent (1, cc, 0), 128);
        p.processBlock (audio, midi);
        check (released (midi, 30, 128) && p.player.playingSlot == -1, "CC releases at sample 128 and cancels earlier trigger");
        midi.clear();
        midi.addEvent (juce::MidiMessage::controllerEvent (1, cc, 0), 32);
        midi.addEvent (juce::MidiMessage::noteOn (1, 49, 0.8f), 64);
        p.processBlock (audio, midi);
        check (p.player.playingSlot == 1, "Slot key after controller resumes");
    }
    p.player.preview = false;
    p.setPower (false);
    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOn (1, 31, 0.8f), 0);
    for (int i = 0; i < 5000; ++i)
        midi.addEvent (juce::MidiMessage::noteOn (2, 23, 0.7f), 1 + i / 32);
    midi.addEvent (juce::MidiMessage::noteOff (1, 31), 240);
    p.processBlock (audio, midi);
    check (released (midi, 31, 240), "Bypass keeps a release after 5000 events");

    int preserved = 0;
    for (const auto m : midi)
        if (m.getMessage().isNoteOn() && m.getMessage().getNoteNumber() == 23) ++preserved;
    check (preserved == 5000, "Batch split preserves all same-sample events");
    p.select (1, true);
    auto* slot = p.getParameters()[1];
    slot->setValueNotifyingHost (4.0f / (drm::kNumSlots - 1));
    slot->setValueNotifyingHost (1.0f / (drm::kNumSlots - 1));
    check (p.getParameters().size() == 3 && p.getParameters()[0]->getName (32) == "Drummer On"
        && slot->getName (32) == "Slot" && p.getParameters()[2]->getName (32) == "Fill Now",
        "Host automation retains power, slot and fill in their original order");
    check (p.player.requestSlot == 1 && (int) p.snapshot().getProperty ("selected") == 1, "Rapid A-B-A automation survives before timer");

    p.setPower (true);
    p.edit ([] (drm::Slot& s) { s.evolve = s.character = true; s.pocket = 0.75f; });
    p.player.songOn = true;
    p.editSong ([] (drm::Song& s) { s.sections = { { 3, 4 } }; });
    juce::MemoryBlock saved;
    p.getStateInformation (saved);
    p.edit ([] (drm::Slot& s) { s = {}; });
    p.editSong ([] (drm::Song& s) { s.sections = { { 8, 4 } }; });
    p.prepareSongPreview();
    p.setStateInformation (saved.getData(), (int) saved.getSize());
    check (p.current().evolve && p.current().character && p.current().pocket == 0.75f, "Touch settings survive restore");
    p.player.previewSong = p.player.preview = true;
    midi.clear();
    p.processBlock (audio, midi);
    check (p.player.playingSlot == 3, "Restored song is ready in the first callback");

    std::thread ([&]
    {
        p.setStateInformation (saved.getData(), (int) saved.getSize());
        slot->setValueNotifyingHost (5.0f / (drm::kNumSlots - 1));
        p.getParameters()[0]->setValueNotifyingHost (0.0f);
    }).join();
    DrmrPump::pump (p);
    DrmrPump::deliver (p);
    check (! p.power() && p.selectedSlot() == 5 && p.player.restoredSlot == 5 && ! p.player.restoring,
           "Host automation after queued recall takes precedence over saved parameters");
    p.setStateInformation (saved.getData(), (int) saved.getSize());
    check (p.power() && p.selectedSlot() == 1 && p.player.restoredSlot == 1,
           "A subsequent recall resets stale host automation");

    // ---------------------------------------------------------------- percussion layer: persistence
    p.editSlot (11, [] (drm::Slot& s)
    {
        s.genre = 3;
        s.layer = {};
        s.layer.enabled = true; s.layer.player = 2; s.layer.pattern = 1; s.layer.mode = 2;
        s.layer.take = 12345; s.layer.density = 0.25f; s.layer.intensity = 0.9f; s.layer.solo = true;
    });
    p.editSlot (12, [] (drm::Slot& s) { s.genre = 9; s.layer.enabled = true; s.layer.player = 1; s.layer.take = 7; s.layer.muted = true; });
    juce::MemoryBlock layerBlob;
    p.getStateInformation (layerBlob);
    const auto layerTree = juce::ValueTree::readFromData (layerBlob.getData(), layerBlob.getSize());
    check ((int) layerTree.getProperty ("version") == 7, "Projects save as version 7");
    check ((bool) nthSlot (layerTree, 11).getChildWithName ("PERC").getProperty ("on")
        && (int) nthSlot (layerTree, 11).getChildWithName ("PERC").getProperty ("take") == 12345,
        "The layer persists as an optional child of its slot");
    p.editSlot (11, [] (drm::Slot& s) { s.layer = {}; s.genre = 0; });
    p.editSlot (12, [] (drm::Slot& s) { s.layer = {}; s.genre = 0; });
    p.setStateInformation (layerBlob.getData(), (int) layerBlob.getSize());
    check (p.slot (11).genre == 3 && p.slot (11).layer.enabled && p.slot (11).layer.player == 2 && p.slot (11).layer.pattern == 1
        && p.slot (11).layer.mode == 2 && p.slot (11).layer.take == 12345 && p.slot (11).layer.density == 0.25f
        && p.slot (11).layer.intensity == 0.9f && p.slot (11).layer.solo && ! p.slot (11).layer.muted,
        "Percussion layer round-trips with slot 11's genre");
    check (p.slot (12).genre == 9 && p.slot (12).layer.enabled && p.slot (12).layer.player == 1 && p.slot (12).layer.take == 7
        && p.slot (12).layer.muted && ! p.slot (12).layer.solo,
        "Percussion layer round-trips independently with slot 12's genre");

    // out-of-range layer values are clamped, never trusted
    auto wild = layerTree.createCopy();
    {
        auto perc = nthSlot (wild, 11).getChildWithName ("PERC");
        perc.setProperty ("player", 9, nullptr); perc.setProperty ("pattern", -3, nullptr); perc.setProperty ("mode", 77, nullptr);
        perc.setProperty ("take", 200000, nullptr); perc.setProperty ("density", 4.0f, nullptr); perc.setProperty ("intensity", -2.0f, nullptr);
    }
    juce::MemoryOutputStream wildStream;
    wild.writeToStream (wildStream);
    p.setStateInformation (wildStream.getData(), (int) wildStream.getDataSize());
    check (p.slot (11).layer.player == 2 && p.slot (11).layer.pattern == 0 && p.slot (11).layer.mode == 2
        && p.slot (11).layer.take == 99999 && p.slot (11).layer.density == 1.0f && p.slot (11).layer.intensity == 0.0f,
        "Layer indices and amounts are clamped on load");

    // every layer setting feeds the render hash: changing one gives the groove a new identity
    p.select (11, false);                       // starring works on the selected slot
    const auto baseLayer = [] (drm::Slot& s) { s.layer = {}; s.layer.enabled = true; s.layer.density = 0.3f; };
    p.editSlot (11, baseLayer);
    const bool hadStar = p.isStarred();
    if (! hadStar) p.toggleStar();
    check (p.isStarred(), "A groove with a percussion layer can be starred");
    struct Tweak { const char* name; std::function<void (drm::Slot&)> apply; };
    const Tweak tweaks[] =
    {
        { "Layer density changes the groove key",       [] (drm::Slot& s) { s.layer.density = 0.4f; } },
        { "Layer intensity changes the groove key",     [] (drm::Slot& s) { s.layer.intensity = 0.7f; } },
        { "Layer player changes the groove key",        [] (drm::Slot& s) { s.layer.player = 1; } },
        { "Layer pattern changes the groove key",       [] (drm::Slot& s) { s.layer.pattern = 2; } },
        { "Layer mode changes the groove key",          [] (drm::Slot& s) { s.layer.mode = 1; } },
        { "Layer take changes the groove key",          [] (drm::Slot& s) { s.layer.take = 999; } },
        { "Layer mute changes the groove key",          [] (drm::Slot& s) { s.layer.muted = true; } },
        { "Layer solo changes the groove key",          [] (drm::Slot& s) { s.layer.solo = true; } },
        { "Switching the layer off changes the key",    [] (drm::Slot& s) { s.layer.enabled = false; } },
    };
    for (const auto& t : tweaks)
    {
        p.editSlot (11, t.apply);
        check (! p.isStarred(), t.name);
        p.editSlot (11, baseLayer);
        check (p.isStarred(), "Back on the starred groove");
    }
    if (hadStar)
        check (p.isStarred(), "A pre-existing favorite is untouched by the test");
    else
    {
        p.toggleStar();     // leave no favorite behind
        check (! p.isStarred(), "Test favorite cleaned up");
    }

    // ---------------------------------------------------------------- split exports
    p.editSlot (0, [] (drm::Slot& s) { s.layer = {}; });
    const auto combined = bytesOf (p.writeMidi (0, 4));
    const auto defaulted = bytesOf (p.writeMidi (0, 4, DrmrProcessor::PartExport::Combined));
    const auto drums = bytesOf (p.writeMidi (0, 4, DrmrProcessor::PartExport::Drums));
    const auto perc = bytesOf (p.writeMidi (0, 4, DrmrProcessor::PartExport::Percussion));
    check (combined == defaulted, "writeMidi without a part is the combined export");
    check (drums == combined, "The drums export is byte-identical while the layer is off");
    const auto ic = inspect (combined);
    check (ic.valid && ic.tracks == 1 && ic.channels.size() == 1 && *ic.channels.begin() == p.kit().channel - 1,
        "Slot export stays one track on the shared channel");
    const auto ip = inspect (perc);
    check (ip.valid && ip.tracks == 1 && ip.noteOns == 0 && ip.endTick == ic.endTick,
        "The percussion export is one empty track of identical clip length");
    const auto songCombined = bytesOf (p.writeSong());
    const auto songDefault = bytesOf (p.writeSong (DrmrProcessor::PartExport::Combined));
    const auto songDrums = bytesOf (p.writeSong (DrmrProcessor::PartExport::Drums));
    const auto songPerc = bytesOf (p.writeSong (DrmrProcessor::PartExport::Percussion));
    check (songCombined == songDefault && songDrums == songCombined, "writeSong defaults to combined; drums identical while the layer is off");
    const auto isp = inspect (songPerc);
    check (isp.valid && isp.tracks == 1 && isp.noteOns == 0 && isp.endTick == inspect (songCombined).endTick,
        "The song's percussion export keeps the clip length on one track");

    const auto previousProject = p.snapshot();
    p.editSong ([] (drm::Song& song)
    {
        song.ending = drm::Ending::None;
        song.sections = { { 1, 1 }, { 1, 0 } };
        auto& gap = song.sections.back();
        gap.region = drm::Region::FillOnly;
        gap.setUnits (11);
        gap.fillUnits = 3;
        gap.fillStyle = 13;
        gap.fillIntensity = 88;
        gap.fillComplexity = 21;
        gap.fillSeed = 92341;
        gap.fillLocked = true;
        gap.landingCrash = false;
    });
    const auto partial = p.snapshot();
    const auto partialFile = p.writeSong();
    const auto partialMidi = bytesOf (partialFile);
    check (inspect (partialMidi).endTick == 35 * 160 && ! partialFile.getFileName().contains ("2 bars"),
        "A fractional song ends on the exact tick and its name reflects the partial bar");
    const auto emptyPart = inspect (bytesOf (p.writeSong (DrmrProcessor::PartExport::Percussion)));
    check (emptyPart.endTick == 35 * 160, "Part exports keep fractional song length");
    p.editSong ([] (drm::Song& song) { song.sections.back().region = drm::Region::Silence; });
    DrmrPump::pump (p);
    const auto silent = bytesOf (p.writeSong());
    check (silent != partialMidi && inspect (silent).endTick == 35 * 160,
        "A region edit invalidates the song render even with identical duration");
    p.undoSong();
    check (bytesOf (p.writeSong()) == partialMidi, "Undo restores the fill during a background render");
    p.bringBack (partial);
    const auto restoredGap = p.song().sections.back();
    check (restoredGap.region == drm::Region::FillOnly && restoredGap.bars == 0 && restoredGap.tailUnits == 11
        && restoredGap.fillUnits == 3 && restoredGap.fillStyle == 13 && restoredGap.fillIntensity == 88
        && restoredGap.fillComplexity == 21 && restoredGap.fillSeed == 92341 && restoredGap.fillLocked
        && ! restoredGap.landingCrash && bytesOf (p.writeSong()) == partialMidi, "Exact transition settings and performance survive recall");
    auto malformed = partial.createCopy();
    auto badPart = malformed.getChildWithName ("SONG").getChild (1);
    badPart.setProperty ("region", 82, nullptr);
    badPart.setProperty ("tailUnits", -23, nullptr);
    badPart.setProperty ("fillUnits", 999, nullptr);
    badPart.setProperty ("fillStyle", 200, nullptr);
    badPart.setProperty ("fillIntensity", -3, nullptr);
    badPart.setProperty ("fillComplexity", 120, nullptr);
    badPart.setProperty ("fillSeed", -1, nullptr);
    p.bringBack (malformed);
    const auto repaired = p.song().sections.back();
    check (repaired.region == drm::Region::Groove && repaired.units() == 1 && repaired.fillUnits == 24
        && repaired.fillStyle == 18 && repaired.fillIntensity == 0 && repaired.fillComplexity == 100
        && repaired.fillSeed == 0, "Malformed transition settings stay within their ranges");
    p.bringBack (previousProject);

    // One block spans two exact boundaries. A held manual fill must yield to
    // the gap, and a fill requested during silence must leave the landing alone.
    for (int blockSize : { 256, 8192 })
    {
        drm::Player player;
        auto groove = std::make_unique<drm::SlotAudio>();
        groove->fill.lengthBeats = 4;
        groove->fill.notes = { { 0, 0, drm::Snare, 110 }, { 0.25, 0, drm::Snare, 110 } };
        player.setSlot (0, std::move (groove));
        auto song = std::make_unique<drm::SlotAudio>();
        song->main.lengthBeats = 0.5;
        song->marks = { { 0, 0 }, { 1.0 / 6, 0, true }, { 2.0 / 6, 0 } };
        song->main.notes = { { 2.0 / 6, 0, drm::Kick, 105 }, { 0.5, 0, drm::Snare, 100 } };
        player.setSong (std::move (song));
        player.songOn = true;
        player.requestFill = true;
        drm::Host transport { true, 0, 120, 48000 };
        std::vector<drm::MidiOut> events;
        std::vector<int> attacks;
        for (int offset = 0; offset < 16384; offset += blockSize)
        {
            transport.ppq = offset / 24000.0;
            if (offset >= 4000 && offset < 8000) player.requestFill = true;
            player.process (transport, blockSize, {}, events);
            for (auto e : events) if (e.velocity > 0) attacks.push_back (offset + e.sample);
        }
        check (attacks.size() == 2 && attacks[0] == 0 && std::abs (attacks[1] - 8000) <= 1,
            "Manual fills stop before fractional silence and the song ends without a retrigger");
    }

    // the splitter itself: tagged notes go where they belong
    drm::Performance source;
    source.lengthBeats = 16.0;
    source.notes = { { 0.0, 0.0f, 0, 100, drm::kSilent, false }, { 0.5, 0.0f, 18, 90, drm::kSilent, true },
                     { 1.0, 0.0f, 1, 80, drm::kSilent, false }, { 2.0, 0.0f, 21, 70, drm::kSilent, true } };
    const auto all = DrmrProcessor::partOf (source, DrmrProcessor::PartExport::Combined);
    const auto drumPart = DrmrProcessor::partOf (source, DrmrProcessor::PartExport::Drums);
    const auto percPart = DrmrProcessor::partOf (source, DrmrProcessor::PartExport::Percussion);
    check (all.notes.size() == 4, "Combined keeps every note");
    check (drumPart.notes.size() == 2 && ! drumPart.notes[0].percussionLayer && drumPart.notes[1].beat == 1.0,
        "Drums keeps only the untagged notes, in order");
    check (percPart.notes.size() == 2 && percPart.notes[0].percussionLayer && percPart.notes[1].voice == 21,
        "Percussion keeps only the tagged notes, in order");
    check (drumPart.lengthBeats == 16.0 && percPart.lengthBeats == 16.0, "Split clips keep the full length");

    p.select (0, false);
    p.editSlot (0, [] (drm::Slot& s)
    {
        s.ownKick = s.ownSnare = true;
        s.seqBars = 2;
        s.kickSteps[0] = 3;
        s.snareSteps[28] = 2;
        s.mutes = 4;
        s.locks = 9;
    });
    p.editSong ([] (drm::Song& song) { song.sections = { { 1, 4, drm::Lead::Straight, 25, -40, 2, 4, 2 } }; });
    juce::MemoryBlock stepBlob;
    p.getStateInformation (stepBlob);
    p.editSlot (0, [] (drm::Slot& s) { s = {}; });
    p.editSong ([] (drm::Song& song) { song.sections.clear(); });
    p.setStateInformation (stepBlob.getData(), (int) stepBlob.getSize());
    const auto& back = p.slot (0);
    check (back.ownKick && back.ownSnare && back.seqBars == 2 && back.kickSteps[0] == 3
        && back.snareSteps[28] == 2 && back.mutes == 4 && back.locks == 9,
        "Independent kick and snare steps, mutes and locks survive recall");
    const auto& section = p.song().sections[(size_t) 0];
    check (section.slot == 1 && section.bars == 4 && section.energy == 25 && section.density == -40
        && section.entry == 2 && section.ramp == 4 && section.transition == 2,
        "Section shaping round-trips");
    const auto stepFile = bytesOf (p.writeMidi (0, 4));
    const auto stepInfo = inspect (stepFile);
    check (stepInfo.valid && stepInfo.tracks == 1 && stepInfo.channels.size() == 1 && stepInfo.noteOns > 0,
        "A programmed groove exports as one track on the kit channel");

    // ---------------------------------------------------------------- native grid meter
    midi.clear();
    p.hostTimeNum = 3; p.hostTimeDen = 4;
    p.processBlock (audio, midi);
    DrmrPump::pump (p);
    check (p.gridMeter() == 3, "The grid follows the host meter");
    p.hostTimeNum = 4; p.hostTimeDen = 4;
    p.processBlock (audio, midi);
    DrmrPump::pump (p);
    check (p.gridMeter() == 4, "The grid follows the host meter back to 4/4");
    p.hostTimeNum = 6; p.hostTimeDen = 8;
    p.processBlock (audio, midi);
    DrmrPump::pump (p);
    check (p.gridMeter() == 6, "The grid follows the host meter into 6/8");
    p.hostTimeNum = 12; p.hostTimeDen = 8;
    p.processBlock (audio, midi);
    DrmrPump::pump (p);
    check (p.gridMeter() == 12, "The grid follows the host meter into 12/8");
    p.hostTimeNum = 4; p.hostTimeDen = 4;
    p.processBlock (audio, midi);
    DrmrPump::pump (p);
    // ---------------------------------------------------------------- kit balance and project recall
    p.editKit ([] (drm::Kit& k)
    {
        k.notes[0] = 35;
        k.channel = 3;
        k.extras[0] = { "Clap", true, 39, drm::guessRole ("Clap"), -7 };
        k.trims = {{ -10, 0, 10, 2, -1, 4, 0, -3, 1 }};
        k.velMin = 17;
        k.velMax = 103;
    });
    const auto manual = p.kit();
    juce::MemoryBlock kitState;
    p.getStateInformation (kitState);
    p.editKit ([] (drm::Kit& k) { k = drm::Kit(); });
    p.setStateInformation (kitState.getData(), (int) kitState.getSize());
    check (p.kit().trims == manual.trims && p.kit().extras[0].trim == -7
        && p.kit().velMin == 17 && p.kit().velMax == 103,
        "Project recall preserves exact manual trims and velocity limits");
    p.resetKitBalance();
    check (hasDefaultBalance (p.kit()), "Reset restores every basic trim and both velocity limits");
    check (p.kit().notes == manual.notes && p.kit().channel == manual.channel,
        "Reset preserves the custom note map and channel");
    const auto& clap = p.kit().extras[0];
    check (clap.name == "Clap" && clap.on && clap.note == 39 && clap.role == manual.extras[0].role && clap.trim == -7,
        "Reset preserves extra drum routing, role and trim");
    p.editKit ([&] (drm::Kit& k) { k = manual; });
    p.startFresh();
    check (p.kit().trims == manual.trims && p.kit().extras[0].trim == manual.extras[0].trim
        && p.kit().velMin == manual.velMin && p.kit().velMax == manual.velMax,
        "Starting fresh preserves manual trims and velocity limits");
    for (bool pads : { false, true })
    {
        p.editKit ([&] (drm::Kit& k) { k = manual; });
        p.loadBuiltInKit (pads);
        auto expected = drm::Kit().notes;
        if (pads) expected = {{ 36, 37, 38, 39, 40, 41, 42, 43, 44 }};
        check (p.kit().notes == expected && hasDefaultBalance (p.kit()),
            pads ? "Pads from C1 loads consecutive notes and factory balance"
                 : "General MIDI loads standard notes and factory balance");
        check (p.kit().channel == manual.channel && p.kit().extras[0].on && p.kit().extras[0].trim == -7,
            "Built-in maps preserve channel and extra drum settings");
    }
    // The legacy catalogue reused Studio indices. Reject even a mixed project as one unit.
    auto legacy = p.snapshot();
    legacy.setProperty ("version", 6, nullptr);
    legacy.setProperty ("bars", 32, nullptr);
    nthSlot (legacy, 0).setProperty ("fillEvery", 16, nullptr);
    nthSlot (legacy, 1).setProperty ("session", false, nullptr);
    nthSlot (legacy, 1).setProperty ("pattern", 24, nullptr);
    nthSlot (legacy, 1).appendChild (juce::ValueTree ("LANES"), nullptr);
    p.bringBack (legacy);
    check (p.dragBars == 8 && p.slot (0).fillEvery == 8 && p.slot (1).pattern == 24,
        "Older Studio projects keep their grooves and use supported lengths");
    const auto studio = p.snapshot();
    const auto clean = nthSlot (studio, 1);
    check (! clean.hasProperty ("session") && ! clean.hasProperty ("phase") && ! clean.hasProperty ("fillStyle")
        && ! clean.getChildWithName ("LANES").isValid(), "Studio saves omit obsolete slot settings");
    nthSlot (legacy, 0).setProperty ("pattern", 8, nullptr);
    nthSlot (legacy, 1).setProperty ("session", true, nullptr);
    juce::MemoryOutputStream unsupported;
    legacy.writeToStream (unsupported);
    p.setStateInformation (unsupported.getData(), (int) unsupported.getDataSize());
    check (p.incompatibleState.load() && p.snapshot().isEquivalentTo (studio), "A mixed catalogue cannot replace any part of the current project");

    // XML preset flags arrive as text, including a former default of zero.
    const auto testName = "Studio recall " + juce::Uuid().toString();
    auto oldSlot = nthSlot (legacy, 1);
    oldSlot.setProperty ("session", "0", nullptr);
    check (p.setups.save (testName, legacy) && p.loadSetup (testName, true) && p.slot (0).pattern == 8,
           "A Studio preset from the previous format loads from XML");
    oldSlot.setProperty ("session", "1", nullptr);
    nthSlot (legacy, 0).setProperty ("pattern", 0, nullptr);
    check (p.setups.save (testName, legacy) && ! p.loadSetup (testName, true) && p.loadError.isNotEmpty()
        && p.slot (0).pattern == 8, "A mixed preset explains why it cannot load");
    check (p.setups.remove (testName), "Temporary compatibility preset cleaned up");
    oldSlot.setProperty ("pattern", 1, nullptr);
    check (p.favorites.save (testName, oldSlot) && ! p.loadFavorite (testName) && p.current().pattern == 24,
        "A favorite from another catalogue cannot select a Studio groove");
    check (p.favorites.remove (testName), "Temporary compatibility favorite cleaned up");

    p.editAllSlots ([] (auto& slots)
    {
        for (auto& s : slots) s.drummer = 2;
    });
    check (p.slot (0).drummer == 2 && p.slot (drm::kNumSlots - 1).drummer == 2, "Batch assignment reaches the last slot");
    for (const int interval : { 0, 1, 2, 4, 8 })
    {
        auto intervalState = p.snapshot();
        nthSlot (intervalState, p.selectedSlot()).setProperty ("fillEvery", interval, nullptr);
        p.bringBack (intervalState);
        check (p.current().fillEvery == interval, "Supported fill intervals survive recall");
    }
    for (const int bars : { 1, 2, 4, 8, 16, 32 })
    {
        const auto file = p.writeMidi (1, bars);
        const auto clip = inspect (bytesOf (file));
        const int expected = std::min (bars, 8);
        check (clip.valid && clip.tracks == 1 && clip.noteOns > 0 && clip.endTick == expected * 4 * 960
            && file.getFileName().contains (juce::String (expected) + " bar"), "Studio clip lengths and labels agree through eight bars");
    }
    p.hostTimeNum = 3;
    check (inspect (bytesOf (p.writeMidi (1, 2))).endTick == 6 * 960, "Immediate export uses the latest host meter");
    p.hostTimeNum = 4;
    p.editSong ([] (drm::Song& song)
    {
        song.ending = drm::Ending::None;
        song.sections = { { 1, 32 }, { 3, 16 } };
    });
    const auto longSong = inspect (bytesOf (p.writeSong()));
    check (longSong.valid && longSong.noteOns > 0 && longSong.endTick == 48 * 4 * 960,
           "Song export keeps all 48 bars");
    return failures;
}
