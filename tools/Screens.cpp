// Developer tool: renders the plugin screen to PNG files at several iPad window sizes.
// Safe by design: it never saves, renames or deletes a kit map, preset or favorite —
// everything it sets up lives in memory only, so the machine running it (your Mac or a CI
// runner) keeps its own DRMR folders exactly as they were. Command line: Screens [folder].
#include <cstdio>
#include "../Source/plugin/Processor.h"
#include "../Source/plugin/Editor.h"
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

struct FakeHost : juce::AudioPlayHead
{
    double ppq = 0; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setBpm (124.0); i.setPpqPosition (ppq); i.setIsPlaying (playing); i.setPpqPositionOfLastBarStart (std::floor (ppq / 4) * 4); return i; }
};

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    // Relative command line paths resolve against the current working directory, so
    // "Screens shots" and "Screens /tmp/shots" both land where the caller expects.
    const juce::File out (argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[1]))
                                   : juce::File ("/tmp/shots"));
    out.createDirectory();
    std::unique_ptr<juce::AudioProcessor> base (createPluginFilter());
    auto& p = static_cast<DrmrProcessor&> (*base);
    FakeHost host; p.setPlayHead (&host); p.setRateAndBufferSizeDetails (48000, 512); p.prepareToPlay (48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());

    auto run = [&] (double beats) { juce::AudioBuffer<float> b (2, 512); for (double e = host.ppq + beats; host.ppq < e; host.ppq += 512.0 / 48000 * 124 / 60) { juce::MidiBuffer m; p.processBlock (b, m); } juce::MessageManager::getInstance()->runDispatchLoopUntil (120); };
    auto shot = [&] (const char* name, int w, int h, float scale = 1.5f)
    {
        ed->setSize (w, h); juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, scale);
        auto f = out.getChildFile (juce::String (name) + ".png"); f.deleteFile(); juce::FileOutputStream s (f); juce::PNGImageFormat().writeImageToStream (img, s);
    };
    auto& page = *ed->getChildComponent (0);
    auto tap = [&] (const juce::String& title) { std::function<bool (juce::Component&)> go = [&] (juce::Component& c) { if (auto* b = dynamic_cast<ui::Button*> (&c); b && b->label.startsWith (title) && b->onTap) { b->onTap(); return true; } for (auto* k : c.getChildren()) if (k->isVisible() && go (*k)) return true; return false; }; go (page); };

    run (18.6); shot ("landscape", 1194, 834);
    const float originalComplexity = p.current().complexity, originalIntensity = p.current().intensity;
    p.edit ([] (drm::Slot& s) { s.complexity = .86f; s.intensity = .23f; });
    ++p.stateVersion; run (0.1);
    shot ("xyMoved", 1194, 834);
    p.edit ([&] (drm::Slot& s) { s.complexity = originalComplexity; s.intensity = originalIntensity; });
    ++p.stateVersion;

    const auto studioSlot = p.current();
    p.edit ([] (drm::Slot& s)
    {
        s.session = true; s.genre = 0; s.drummer = 0; s.pattern = 1;
        s.evolve = true; s.phase = -1;
    });
    ++p.stateVersion; run (0.5);
    shot ("sessionsRock", 1194, 834);
    p.edit ([] (drm::Slot& s)
    {
        s.genre = 12; s.drummer = 2; s.pattern = 29; s.phase = 3; s.fillStyle = 18;
    });
    ++p.stateVersion; run (0.5);
    shot ("sessions", 1194, 834); shot ("sessionsPortrait", 834, 1194); shot ("sessionsStrip", 1194, 420);
    p.edit ([&] (drm::Slot& s) { s = studioSlot; });
    ++p.stateVersion; run (0.1);

    // ---- the duo, first of all: Relay's house groove (genre 10, pattern 1) with Layla layered
    // underneath in "leave space" mode. The head-band control reads "Perc on" while the layer is
    // enabled (Editor.cpp), and p.select (…, true) cues the edited slot via requestSlot so it is
    // actually running in the shots; ++stateVersion makes the editor timer repaint the layer.
    p.setPower (true);
    p.edit ([] (drm::Slot& s)
    {
        s.genre = 10; s.drummer = 0; s.pattern = 0;
        s.layer.enabled = true; s.layer.player = 0; s.layer.pattern = 0; s.layer.mode = 1;
    });
    ++p.stateVersion;
    p.select (p.selectedSlot(), true);
    run (0.5);
    shot ("duo", 1194, 834); shot ("duoPortrait", 834, 1194); shot ("duoStrip", 1194, 420);
    tap ("Perc on");                       // opens the percussion editor; the button reads "Close" while open
    run (0.1);
    shot ("layer", 1194, 834); shot ("layerPortrait", 834, 1194); shot ("layerStrip", 1194, 420);
    tap ("Close");
    run (0.1);
    p.edit ([] (drm::Slot& s) { s.layer.enabled = false; });
    ++p.stateVersion; run (0.1);

    // ---- the lanes: per-lane shaping in the default view
    tap ("Lanes"); run (0.1);
    shot ("lanes", 1194, 834);
    // pin the first lane while the lanes view is open, verify the flag, then unpin again
    tap ("Pin"); run (0.1);
    if (! p.current().lanes[0].pinned) { std::fprintf (stderr, "lane 0 should be pinned\n"); return 1; }
    tap ("Pinned"); run (0.1);
    if (p.current().lanes[0].pinned) { std::fprintf (stderr, "lane 0 should not be pinned\n"); return 1; }
    shot ("lanesPortrait", 834, 1194);
    // portrait lane steps: the Choice with Shape/Steps opens the per-lane step editor
    if (auto* choice = [&] () -> ui::Choice*
        {
            std::function<ui::Choice* (juce::Component&)> go = [&] (juce::Component& c) -> ui::Choice*
            {
                if (auto* k = dynamic_cast<ui::Choice*> (&c); k && k->isVisible() && k->items.indexOf ("Shape") >= 0 && k->items.indexOf ("Steps") >= 0)
                    return k;
                for (auto* k : c.getChildren())
                    if (auto* r = go (*k))
                        return r;
                return nullptr;
            };
            return go (page);
        }())
        { choice->onPick (1); run (0.1); shot ("laneStepsPortrait", 834, 1194); choice->onPick (0); run (0.1); }
    shot ("lanesStrip", 1194, 420);
    tap ("Done"); run (0.1);

    p.edit ([] (drm::Slot& s) { s.genre = 7; s.drummer = 1; s.pattern = 15; s.ownKick = true; s.kickSteps = { 3,0,0,1,0,0,3,0,2,0,0,0,0,0,2,0 }; s.take.fill (0); s.locks = 1; s.complexity = .7f; });
    p.player.requestSlot = 6; p.setPower (true); tap ("Shuffle"); run (1.0);
    shot ("portrait", 834, 1194); shot ("strip", 1194, 420); shot ("small", 900, 600);
    // One-shot kit built in memory only: no kit maps or presets are written to disk.
    p.editKit ([] (drm::Kit& k) { k.extras[0] = { "Clap", true, 39, drm::guessRole ("Clap") }; k.extras[1] = { "Trash Can", true, 60, 0 }; k.extras[2] = { "Shaker", false, 70, drm::guessRole ("Shaker") }; });
    tap ("Kit map"); run (0.1); shot ("map", 1194, 834); shot ("map_strip", 1194, 420); shot ("map_portrait", 834, 1194);
    if (auto* km = [&] () -> juce::Component* { for (auto* c : page.getChildren()) if (c->getTitle() == "Kit map" && c->getNumChildComponents() > 5) return c; return nullptr; }())
        { auto src = juce::Desktop::getInstance().getMainMouseSource(); juce::ignoreUnused (src, km); }
    p.editKit ([] (drm::Kit& k) { k.trims[1] = 4; k.trims[2] = -3; k.extras[0].trim = -2; }); shot ("map", 1194, 834);
    const auto mappedKit = p.kit();
    p.editKit ([] (drm::Kit& k) { k.velMin = 19; k.velMax = 101; k.trims[0] = 5; });
    tap ("Reset balance");
    if (p.kit().velMin != 8 || p.kit().velMax != 122 || p.kit().trims[0] != 0
        || p.kit().extras[0].note != mappedKit.extras[0].note)
    {
        std::fprintf (stderr, "Kit map Reset balance failed\n");
        return 1;
    }
    p.editKit ([&] (drm::Kit& k) { k = mappedKit; });
    // Reset balance posts a notification for 75 editor ticks at 30 Hz.
    // Pump real UI time here, independently of the simulated host transport.
    juce::MessageManager::getInstance()->runDispatchLoopUntil (3200);
    tap ("Song");
    p.player.songOn = true;
    host.ppq = 4 * 25;
    ed->setSize (1194, 834);
    run (1.0);
    tap ("Fit");
    shot ("song", 1194, 834); shot ("song_strip", 1194, 420); shot ("song_portrait", 834, 1194);
    // section shaping overlay, opened with the Shape button
    auto visible = [&] (auto&& self, juce::Component& root, const juce::String& title) -> juce::Component*
    {
        if (root.getTitle() == title) return &root;
        for (auto* child : root.getChildren())
            if (child->isVisible())
                if (auto* found = self (self, *child, title)) return found;
        return nullptr;
    };
    tap ("Shape"); run (0.1);
    auto* shape = visible (visible, page, "Section shape");
    if (! shape) { std::fprintf (stderr, "Shape did not open\n"); return 1; }
    shot ("shape", 1194, 834); shot ("shape_strip", 1194, 420); shot ("shape_portrait", 834, 1194);
    // Both the page and the overlay have a Done button.
    auto* closeShape = dynamic_cast<ui::Button*> (visible (visible, *shape, "Done"));
    if (! closeShape) { std::fprintf (stderr, "Section shape has no Done button\n"); return 1; }
    closeShape->onTap();
    run (0.1);
    if (shape->isVisible()) { std::fprintf (stderr, "Shape did not close\n"); return 1; }

    const auto originalSong = p.song();
    p.player.songOn = false;
    p.editSong ([] (drm::Song& s)
    {
        s = {};
        s.sections = { { 3, 4 }, { 4, 4 } };    // Pre-Chorus, Chorus 1
        s.ending = drm::Ending::None;
    });
    ed->setSize (1194, 834);
    run (0.1);
    auto* timeline = visible (visible, page, "Song timeline");
    if (! timeline) { std::fprintf (stderr, "Missing song timeline\n"); return 1; }
    tap ("Fit");
    // The boundary is at the midpoint of two equally sized sections. Drag
    // one bar to select the first part, verify the edit, then put it back.
    auto drag = [&] (float fromX, float toX)
    {
        auto& c = *timeline;
        const auto src = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const juce::Point<float> from { fromX, c.getHeight() * 0.5f - 5 };
        const juce::Point<float> to { toX, from.y };
        juce::MouseEvent down (src, from, juce::ModifierKeys::leftButtonModifier, 1, 0, 0, 0, 0, &c, &c, now, from, now, 1, false);
        juce::MouseEvent move (src, to, juce::ModifierKeys::leftButtonModifier, 1, 0, 0, 0, 0, &c, &c, now, from, now, 1, true);
        c.mouseDown (down);
        c.mouseDrag (move);
        c.mouseUp (move);
    };
    const float midpoint = timeline->getWidth() * 0.5f;
    const float oneBar = (timeline->getWidth() - 34) / 8.0f;
    drag (midpoint, midpoint - oneBar);
    if (p.song().sections[0].units() != 72) { std::fprintf (stderr, "Timeline boundary did not move\n"); return 1; }
    drag (midpoint - oneBar, midpoint);
    auto* beats = visible (visible, page, "Beats");
    if (! beats) { std::fprintf (stderr, "Missing Beats control\n"); return 1; }
    auto tapBeat = [&] (bool increase)
    {
        const auto src = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const juce::Point<float> at { increase ? beats->getWidth() - 20.0f : 20.0f, beats->getHeight() - 15.0f };
        juce::MouseEvent e (src, at, juce::ModifierKeys::leftButtonModifier, 1, 0, 0, 0, 0, beats, beats, now, at, now, 1, false);
        beats->mouseDown (e);
        beats->mouseUp (e);
    };
    tapBeat (true);
    if (p.song().startBeat (1) != 16.5) { std::fprintf (stderr, "Beats + did not add an eighth note\n"); return 1; }
    tapBeat (false);
    if (p.song().startBeat (1) != 16.0) { std::fprintf (stderr, "Beats - did not restore the chorus\n"); return 1; }
    tap ("+ Fill only");
    run (0.1);
    const auto& parts = p.song().sections;
    if (parts.size() != 3 || parts[0].units() != 96 || parts[1].region != drm::Region::FillOnly
        || parts[1].units() != 24 || parts[1].fillUnits != 6 || parts[2].slot != 4 || p.song().startBeat (2) != 20)
    {
        std::fprintf (stderr, "Fill insertion failed\n");
        return 1;
    }
    const int seed = parts[1].fillSeed;
    tap ("Regenerate");
    run (0.1);
    if (parts[1].fillSeed == seed) { std::fprintf (stderr, "Fill did not regenerate\n"); return 1; }
    const int take = parts[1].fillSeed;
    tap ("Lock");
    run (0.1);
    auto* regenerate = visible (visible, page, "Regenerate");
    if (! parts[1].fillLocked || ! regenerate || regenerate->isEnabled() || parts[1].fillSeed != take)
    {
        std::fprintf (stderr, "Fill lock failed\n");
        return 1;
    }
    tap ("Fit");
    shot ("transition", 1194, 834);
    shot ("transitionPortrait", 834, 1194);
    shot ("transitionStrip", 1194, 420);
    tap ("Song");
    p.editSong ([&] (drm::Song& s) { s = originalSong; });
    // The favorites view shows whatever this machine already has: nothing is starred here,
    // so no user favorite is ever created, updated or removed.
    p.select (4, false); ++p.stateVersion; run (0.1); tap ("Favorites"); shot ("favorites", 1194, 834); tap ("Back to");
    tap ("Presets"); tap ("Black"); run (0.1); shot ("presets", 1194, 834); shot ("presets_strip", 1194, 420); tap ("Done");
    tap ("C#2"); shot ("dialog", 1194, 834);
    for (auto* c : page.getChildren()) if (c->getBounds() == page.getLocalBounds()) c->setVisible (false);
    p.setPower (false); run (0.1); shot ("off", 1194, 834);
    ed.reset(); p.setPlayHead (nullptr);
    return 0;
}
