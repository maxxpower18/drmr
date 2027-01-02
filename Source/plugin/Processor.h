#pragma once
#include "../engine/Performer.h"
#include "../engine/Player.h"
#include "Presets.h"
#include "PreviewKit.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>
#include <future>

class DrmrProcessor : public juce::AudioProcessor, private juce::AudioProcessorParameter::Listener, private juce::AsyncUpdater, private juce::Timer
{
public:
    DrmrProcessor();
    ~DrmrProcessor() override;

    // ---- slots (message thread)
    const drm::Slot& slot (int i) const { return slots[(size_t) i]; }
    const drm::Slot& current() const { return slots[(size_t) selected]; }
    int selectedSlot() const { return selected; }
    void select (int i, bool cue);
    template <typename F> void edit (F&& change) { editSlot (selected, std::forward<F> (change)); }
    template <typename F> void editSlot (int i, F&& change)
    {
        { const juce::ScopedLock l (stateLock); change (slots[(size_t) i]); }
        renderSlot (i);
        songStale = true;
        changed();
    }
    template <typename F> void editAllSlots (F&& change)
    {
        { const juce::ScopedLock l (stateLock); change (slots); }
        for (auto& history : past) history.clear();
        for (int i = 0; i < drm::kNumSlots; ++i) renderSlot (i);
        songStale = true;
        changed();
    }
    const drm::Performance& performance (int i) { if (stale[(size_t) i]) renderSlot (i); return shown[(size_t) i]; }

    // ---- shuffling: Back undoes shuffles, and loading a favorite
    bool shuffle();
    bool canGoBack() const { return ! past[(size_t) selected].empty() || current().shuffled(); }
    void goBack();
    void forgetPast() { past[(size_t) selected].clear(); }      // a different pattern is a new start

    // ---- starred grooves, shared by every project
    PresetFolder favorites { "Favorites", ".drmrgroove" };
    bool isStarred() const;
    juce::StringArray relatedFavorites() const;
    juce::String updateFavorite (const juce::String& name);
    void prepareSongPreview() { renderSong(); }
    juce::String toggleStar();                                  // returns what happened, for the screen
    juce::String loadError;
    bool loadFavorite (const juce::String& name);
    void readFavorites();

    // ---- the song
    const drm::Song& song() const { return arrangement; }
    template <typename F> void editSong (F&& change)
    {
        songBefore = arrangement;
        { const juce::ScopedLock l (stateLock); change (arrangement); }
        songChanged();
    }
    bool canUndoSong() const { return songBefore.has_value(); }
    void undoSong() { if (songBefore) { { const juce::ScopedLock l (stateLock); std::swap (*songBefore, arrangement); } songChanged(); } }
    const std::array<drm::Slot, drm::kNumSlots>& allSlots() const { return slots; }

    // Split exports: the same single-track clip as ever, but holding only the drums
    // or only the percussion-layer notes. Same length, same channel, one track.
    enum class PartExport { Combined, Drums, Percussion };
    static drm::Performance partOf (const drm::Performance&, PartExport);
    juce::File writeSong (PartExport part = PartExport::Combined);

    // ---- global
    drm::Player player;
    std::atomic<bool> noteNamesC3 { true };            // middle C = C3 (Logic, REM.DAW, Ableton) or C4
    void setPower (bool);
    void panic();                                     // Stop: silence everything now (all notes off + preview halt)
    int uiPage() const { return uiPageState.load(); }
    void setUiPage (int i) { const int v = juce::jlimit (0, 3, i); if (uiPageState.exchange (v) != v) changed(); }
    bool favTab() const { return favTabState.load(); }
    void setFavTab (bool b) { if (favTabState.exchange (b) != b) changed(); }
    bool power() const { return player.enabled.load(); }
    const drm::Kit& kit() const { return drums; }
    template <typename F> void editKit (F&& change)
    {
        { const juce::ScopedLock l (stateLock); change (drums); }
        player.setKit (drm::viewOf (drums));
        ++kitVersion;
        changed();
    }
    int kitVersion = 0;
    void loadBuiltInKit (bool pads);
    void resetKitBalance();                     // factory loudness balance: basic trims + velMin/velMax, nothing else
    void globalsChanged() { changed(); }

    // ---- presets (message thread)
    PresetFolder kitPresets { "Kit Maps", ".drmrkit" }, setups { "Presets", ".drmr" };
    juce::String kitPresetName, setupName;      // what was last loaded or saved
    void setKitPresetName (const juce::String& name) { const juce::ScopedLock l (stateLock); kitPresetName = name; changed(); }
    void setSetupName (const juce::String& name) { const juce::ScopedLock l (stateLock); setupName = name; changed(); }
    bool saveKit (const juce::String& name);
    bool loadKit (const juce::String& name);
    bool saveSetup (const juce::String& name);
    bool loadSetup (const juce::String& name, bool withKit);
    void startFresh();
    juce::ValueTree snapshot() { return everything(); }
    void bringBack (const juce::ValueTree&);

    juce::File writeMidi (int slotIndex, int bars, PartExport part = PartExport::Combined);
    std::atomic<double> hostBpm { 120.0 };
    std::atomic<bool> hostPlaying { false };
    std::atomic<int> hostTimeNum { 4 }, hostTimeDen { 4 };   // last meter the host reported (4/4 until it says otherwise)
    drm::Meter meter() const { return drm::Meter::supported (hostTimeNum.load(), hostTimeDen.load()); }
    bool supportedMeter() const { const auto m = meter(); return m.numerator == hostTimeNum && m.denominator == hostTimeDen; }
    int gridMeter() const { return renderedMeter.numerator; }    // the meter the visible grid is drawn in
    std::atomic<int> dragBars { 8 };
    std::atomic<bool> incompatibleState { false };
    std::atomic<int> stateVersion { 0 };        // bumps when the host restores a session

    // ---- AudioProcessor
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override { return true; }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "DRMR"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return true; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    friend struct DrmrPump;    // regression tool: pumps timerCallback() directly so tests don't sleep or use public API
    void renderSlot (int);
    void renderSong (bool background = false);
    std::future<std::unique_ptr<drm::SlotAudio>> songJob;
    uint64_t jobHash = 0;
    drm::Meter renderedMeter;
    void songChanged() { player.songStart = (arrangement.startBar - 1) * 4.0; songStale = true; ++stateVersion; changed(); }
    struct Past { bool whole; drm::Slot slot; };
    std::array<std::vector<Past>, drm::kNumSlots> past;
    juce::StringArray starredKeys, starredNames, starredBases;
    drm::Song arrangement;
    std::optional<drm::Song> songBefore;
    drm::Performance songNotes;
    std::array<bool, drm::kNumSlots> stale {};
    std::array<uint64_t, drm::kNumSlots> slotHash {};
    std::array<bool, drm::kNumSlots> slotRendered {};
    uint64_t songHash = 0; bool songRendered = false;
    std::atomic<int> uiPageState { 0 };            // which page (main/kit/presets/song) was open: restored on reopen
    std::atomic<bool> favTabState { false };       // Grooves/Favorites flip in the patterns area, likewise
    bool songStale = true;
    juce::MidiBuffer others;
    void changed() { dirty = true; }
    juce::ValueTree everything();
    void syncTempo();
    void syncSlotParameter();
    void beginRestore (const juce::ValueTree&);
    void applyState (const juce::ValueTree&, bool queued = false);
    void restore (const juce::ValueTree&, bool withKit, bool queued = false);
    void timerCallback() override;
    void defaults();
    void parameterValueChanged (int, float) override;
    void parameterGestureChanged (int, bool) override {}
    void handleAsyncUpdate() override;
    juce::ValueTree incoming;       // a session restored from another thread, waiting for the message thread

    std::array<drm::Slot, drm::kNumSlots> slots;
    std::array<drm::Performance, drm::kNumSlots> shown;
    drm::Kit drums;
    bool dirty = false;
    double renderedBpm = 120.0;
    std::atomic<int> selected { 0 };
    juce::CriticalSection stateLock;
    juce::AudioParameterBool* onParam = nullptr;
    juce::AudioParameterInt* slotParam = nullptr;
    juce::AudioParameterBool* fillParam = nullptr;
    std::atomic<int> slotFromHost { -1 };

    double lastPpq = -1.0e9;
    const bool standalone;
    PreviewKit sounds;
    std::array<std::atomic<int>, 128> soundFor;     // standalone app: which built-in sound a note makes
    std::vector<drm::MidiIn> in, carry;
    std::vector<drm::MidiOut> out;
};
