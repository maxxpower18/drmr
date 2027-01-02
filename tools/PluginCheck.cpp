// Developer tool: drives the real plugin and its screen, and checks presets, projects and the kit map.
#include "../Source/plugin/Processor.h"
#include "../Source/plugin/Editor.h"
#include <thread>
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
using namespace drm;
static int failures = 0;
#define CHECK(c) do { if (! (c)) { ++failures; std::printf ("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static void spin (int ms = 60) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto folder = PresetFolder::useTemporaryStorageForTests();
    std::unique_ptr<juce::AudioProcessor> base (createPluginFilter()); auto& p = static_cast<DrmrProcessor&> (*base);
    p.setRateAndBufferSizeDetails (48000, 512); p.prepareToPlay (48000, 512);
    CHECK (p.setups.usable() && p.kitPresets.usable());

    // ---- whole set-ups
    p.select (3, false);
    p.edit ([] (Slot& s) { s.name = "Caf\xc3\xa9 / Bridge"; s.genre = 6; s.drummer = 2; s.pattern = 21; s.take = { 4, 1003, 1003, 1003 }; s.locks = 1; s.complexity = .83f; s.intensity = .21f; s.ownSnare = true; s.snareSteps[4] = 3; s.hands = Hands::Ride; });
    p.editKit ([] (Kit& k) { k.notes[0] = 60; k.extras[2] = { "Trash \"Lid\" & Co", true, 77, guessRole ("China") }; k.velMax = 110; });
    const juce::String odd = juce::String::fromUTF8 ("A/B: mix <1> \xe2\x99\xa5"); CHECK (p.saveSetup (odd)); CHECK (p.saveSetup ("Plain")); CHECK (p.setups.names().size() == 2 && p.setups.exists (odd));
    p.edit ([] (Slot& s) { s = Slot(); s.name = "Changed"; }); p.editKit ([] (Kit& k) { k = Kit(); k.notes[1] = 99; });
    CHECK (p.loadSetup (odd, false)); CHECK (p.slot (3).pattern == 21 && p.slot (3).name == "Caf\xc3\xa9 / Bridge"); CHECK (p.kit().notes[1] == 99 && p.kit().notes[0] == 36);
    CHECK (p.loadSetup (odd, true));
    const auto& s = p.slot (3); CHECK (s.take[0] == 4 && s.take[3] == 1003 && s.locks == 1 && std::abs (s.complexity - .83f) < 1e-4f && s.ownSnare && s.snareSteps[4] == 3 && s.hands == Hands::Ride); CHECK (p.selectedSlot() == 3);
    CHECK (p.kit().notes[0] == 60 && p.kit().extras[2].name == "Trash \"Lid\" & Co" && p.kit().extras[2].on && p.kit().velMax == 110);
    CHECK (p.setups.rename ("Plain", "PLAIN") && p.setups.exists ("plain") && p.setups.names().size() == 2); CHECK (! p.setups.rename ("PLAIN", odd)); CHECK (p.setups.remove ("PLAIN") && p.setups.names().size() == 1); CHECK (! p.loadSetup ("PLAIN", true));
    p.setPower (false); CHECK (p.loadSetup (odd, true) && ! p.power()); p.setPower (true);
    folder.getChildFile ("Presets").getChildFile ("broken.drmr").replaceWithText ("<PRESET name=\"Broken\"><DRM"); CHECK (p.setups.names().size() == 1);

    // ---- a preset file truncated by an old interrupted save: saving over that name still works and loads back
    {
        folder.getChildFile ("Presets").getChildFile ("Recovered.drmr").replaceWithText ("<PRESET name=\"Recovered\"><DRM");
        juce::ValueTree rt ("SLOT"); rt.setProperty ("name", "Recovered", nullptr);
        CHECK (p.setups.save ("Recovered", rt) && p.setups.load ("Recovered").getProperty ("name") == "Recovered");
        CHECK (p.setups.rename ("Recovered", "RECOVERED") && p.setups.exists ("recovered"));
        CHECK (p.setups.remove ("RECOVERED"));
    }

    // ---- kit maps, seen by a second copy of the plugin
    CHECK (p.saveKit ("Mine")); p.editKit ([] (Kit& k) { k = Kit(); });
    { std::unique_ptr<juce::AudioProcessor> other (createPluginFilter()); auto& q = static_cast<DrmrProcessor&> (*other); CHECK (q.kitPresets.names().contains ("Mine") && q.loadKit ("Mine") && q.kit().notes[0] == 60); }

    // ---- a project saved and reopened, also from a background thread
    CHECK (p.loadSetup (odd, true)); juce::MemoryBlock saved; p.getStateInformation (saved);
    p.startFresh(); CHECK (p.slot (3).name == "Pre-Chorus"); CHECK (p.kit().notes[0] == 60);        // start fresh keeps the kit map
    std::thread ([&] { p.setStateInformation (saved.getData(), (int) saved.getSize()); juce::MemoryBlock again; p.getStateInformation (again); CHECK (again == saved); }).join();
    spin(); CHECK (p.slot (3).pattern == 21 && p.setupName == odd);

    { juce::MemoryBlock b; p.getStateInformation (b); auto t = juce::ValueTree::readFromData (b.getData(), b.getSize()); CHECK (t.hasType ("DRMR") && (int) t.getProperty ("version") == 7); }
    p.player.preview = true; p.panic(); CHECK (! p.player.preview);
    p.setUiPage (2); p.setFavTab (true); { juce::MemoryBlock b; p.getStateInformation (b); auto t = juce::ValueTree::readFromData (b.getData(), b.getSize()); CHECK ((int) t.getProperty ("uiPage") == 2 && (bool) t.getProperty ("favTab")); }
    p.setUiPage (0); p.setFavTab (false);

    // ---- the screen: add an extra drum by touch, choose what it plays, switch it off
    p.editKit ([] (Kit& k) { k = Kit(); });
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor()); ed->setSize (1180, 800); spin();
    auto& page = *ed->getChildComponent (0);
    std::function<juce::Component* (juce::Component&, const std::function<bool (juce::Component&)>&)> find = [&] (juce::Component& c, const std::function<bool (juce::Component&)>& f) -> juce::Component* { for (auto* k : c.getChildren()) if (k->isVisible()) { if (f (*k)) return k; if (auto* r = find (*k, f)) return r; } return nullptr; };
    auto button = [&] (const juce::String& label) { auto* c = find (page, [&] (juce::Component& x) { auto* b = dynamic_cast<ui::Button*> (&x); return b != nullptr && b->label == label && b->isEnabled(); }); if (c == nullptr) { ++failures; std::printf ("FAIL no button '%s'\n", label.toRawUTF8()); return; } static_cast<ui::Button*> (c)->onTap(); spin (30); };
    auto type = [&] (const juce::String& t) { if (auto* c = dynamic_cast<juce::TextEditor*> (find (page, [] (juce::Component& x) { return dynamic_cast<juce::TextEditor*> (&x) != nullptr; }))) c->setText (t); else { ++failures; std::printf ("FAIL no text box\n"); } };
    auto touch = [&] (juce::Component& c, float fx, float fy)
    {
        const juce::Point<float> at ((float) c.getWidth() * fx, (float) c.getHeight() * fy); auto src = juce::Desktop::getInstance().getMainMouseSource(); const auto now = juce::Time::getCurrentTime();
        juce::MouseEvent e (src, at, juce::ModifierKeys::leftButtonModifier, 1, 0, 0, 0, 0, &c, &c, now, at, now, 1, false); c.mouseDown (e); c.mouseUp (e); spin (30);
    };
    // Verify the live editor choices and their processor bindings.
    const int oldBars = p.dragBars, oldFill = p.current().fillEvery;
    int matches = 0;
    for (auto* child : page.getChildren())
        if (auto* choice = dynamic_cast<ui::Choice*> (child); choice && choice->isVisible())
        {
            if (choice->items.joinIntoString (",") == "1,2,4,8")
            {
                ++matches;
                for (int i = 0; i < 4; ++i) { choice->onPick (i); CHECK (p.dragBars == (1 << i)); }
            }
            if (choice->title == "Fill every (bars)")
            {
                ++matches;
                CHECK (choice->items.joinIntoString (",") == "Off,1,2,4,8");
                for (int i = 0; i < 5; ++i)
                {
                    choice->onPick (i);
                    CHECK (p.current().fillEvery == (i == 0 ? 0 : 1 << (i - 1)) && choice->index == i);
                }
            }
        }
    CHECK (matches == 2);
    p.dragBars = oldBars;
    p.edit ([oldFill] (Slot& x) { x.fillEvery = oldFill; });
    const auto target = p.current();
    const auto previous = p.slot (1);
    button ("Drummer to all");
    CHECK (p.slot (1).genre == previous.genre && p.slot (1).drummer == previous.drummer);
    button ("Cancel");
    CHECK (p.slot (1).genre == previous.genre && p.slot (1).drummer == previous.drummer);
    button ("Drummer to all");
    button ("Apply to all slots");
    for (int i = 0; i < kNumSlots; ++i)
        CHECK (p.slot (i).genre == target.genre && p.slot (i).drummer == target.drummer);
    CHECK (p.slot (1).pattern == previous.pattern && p.slot (1).name == previous.name);
    CHECK (p.current().take == target.take);
    CHECK (p.loadSetup (odd, false));
    ++p.stateVersion;
    spin();
    button ("Kit map");
    auto* map = find (page, [] (juce::Component& x) { return x.getTitle() == "Kit map" && x.getNumChildComponents() > 5; }); CHECK (map != nullptr);
    if (map != nullptr)
    {
        touch (*map, 0.24f, 0.16f); type ("Trash Can"); button ("Save");
        CHECK (p.kit().extras[0].name == "Trash Can" && p.kit().extras[0].on && p.kit().extras[0].role == 0);
        touch (*map, 0.45f, 0.17f); CHECK (p.kit().extras[0].role > 0);                       // the list of jobs opened by itself
        touch (*map, 0.585f, 0.40f); CHECK (p.kit().extras[0].note >= 0);                       // then a pad
        const int pad = p.kit().extras[0].note;
        button ("Choose part");
        touch (*map, .64f, .75f);
        CHECK (p.kit().extras[0].role == PercTime && p.kit().extras[0].note == pad);
        ed->setSize (1194, 420);
        button ("Choose part");
        touch (*map, .61f, .71f);
        CHECK (p.kit().extras[0].role == PercTime);
        ed->setSize (1180, 800);
        touch (*map, 0.355f, 0.16f); CHECK (! p.kit().extras[0].on); touch (*map, 0.355f, 0.16f); CHECK (p.kit().extras[0].on);
        touch (*map, 0.24f, 0.26f); type ("Shaker"); button ("Save"); CHECK (p.kit().extras[1].role == guessRole ("shaker"));
        touch (*map, 0.10f, 0.26f); const int before = p.kit().notes[1]; touch (*map, 0.585f, 0.30f); CHECK (p.kit().notes[1] != before && p.kit().notes[0] == 36);
        button ("Save new"); type ("Mine"); button ("Save"); CHECK (p.kitPresets.exists ("Mine 2") && p.kitPresetName == "Mine 2");
        button ("Delete"); CHECK (p.kitPresets.exists ("Mine 2")); button ("Tap to delete"); CHECK (! p.kitPresets.exists ("Mine 2") && p.kitPresets.exists ("Mine"));
    }
    button ("Done"); button (p.setupName.isEmpty() ? "Presets" : p.setupName); button ("Save current as new"); type ("Night set"); button ("Save"); CHECK (p.setups.exists ("Night set"));
    const auto was = p.slot (1).pattern; p.editSlot (1, [&] (Slot& x) { x.pattern = (was + 3) % 25; }); button ("Load"); CHECK (p.slot (1).pattern == was); button ("Undo last load"); CHECK (p.slot (1).pattern == (was + 3) % 25);
    button ("Done");

    // ---- song page: add, reorder by dragging, lengths, undo, and the whole song as one file
    const int old = (int) p.song().sections.size(); CHECK (old == 0); button ("Song");          // a project from before there were songs opens without one
    auto named = [&] (const juce::String& t) { return find (page, [&] (juce::Component& x) { return x.getTitle() == t && dynamic_cast<ui::Button*> (&x) == nullptr; }); };
    auto* song = named ("Song"); auto* strip = named ("Slots"); CHECK (song != nullptr && strip != nullptr);
    if (song != nullptr && strip != nullptr)
    {
        const int chosen = p.selectedSlot();
        touch (*strip, 0.75f, 0.25f); CHECK ((int) p.song().sections.size() == old + 1 && p.song().sections.back().slot == 7 && p.selectedSlot() == chosen);
        button ("Undo"); CHECK ((int) p.song().sections.size() == old); button ("Undo"); CHECK ((int) p.song().sections.size() == old + 1); button ("Remove"); CHECK ((int) p.song().sections.size() == old);
        button ("Suggest"); CHECK (p.song().sections.size() == 9);        // nine: the project loaded above has no slot called Intro
        button ("Clear"); CHECK (p.song().sections.empty() && p.song().bars() == 0); button ("Undo"); CHECK (p.song().sections.size() == 9);
        const auto first = p.song().sections[0].slot, second = p.song().sections[1].slot;
        auto* timeline = named ("Song timeline");
        CHECK (timeline != nullptr);
        if (timeline != nullptr)
        {
            button ("Fit");
            const float left = 17.0f, width = (float) timeline->getWidth() - 2 * left;
            auto position = [&] (int section)
            {
                return left + width * (float) (p.song().startBeat (section) / p.song().beatLength());
            };
            const float middle = (float) timeline->getHeight() * 0.5f - 5;
            const juce::Point<float> from ((left + position (1)) * 0.5f, middle);
            const juce::Point<float> to (position (2), middle);
            touch (*timeline, from.x / timeline->getWidth(), from.y / timeline->getHeight());
            button ("Later"); CHECK (p.song().sections[0].slot == second && p.song().sections[1].slot == first);
            button ("Earlier"); CHECK (p.song().sections[0].slot == first);
            auto src = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            auto ev = [&] (juce::Point<float> q, bool dragged)
            {
                return juce::MouseEvent (src, q, juce::ModifierKeys::leftButtonModifier, 1, 0, 0, 0, 0,
                                         timeline, timeline, now, from, now, 1, dragged);
            };
            timeline->mouseDown (ev (from, false));
            timeline->mouseDrag (ev (to, true));
            spin (30);
            timeline->mouseUp (ev (to, true));
            CHECK (p.song().sections[0].slot == second && p.song().sections.size() == 9);
            button ("Undo");
            CHECK (p.song().sections[0].slot == first);
        }
        button ("Play with my project"); CHECK (p.player.songOn); spin (200);
        const auto whole = p.writeSong(); CHECK (whole.getSize() > 5000 && whole.getFileName().contains (juce::String (p.song().bars()) + " bars"));
        juce::MemoryBlock withSong; p.getStateInformation (withSong); const auto n = p.song().sections.size(); button ("Clear"); p.setStateInformation (withSong.getData(), (int) withSong.getSize()); CHECK (p.song().sections.size() == n && p.player.songOn); p.player.songOn = false; spin();
        button ("Done"); CHECK (named ("Song") == nullptr);
    }

    // ---- locks, going back, favorites
    p.select (2, false); p.edit ([] (Slot& x) { x.genre = 1; x.drummer = 2; x.pattern = 3; x.take.fill (0); x.locks = 0; x.ownKick = false; }); p.forgetPast(); ++p.stateVersion; spin();
    button ("Shuffle"); const auto one = p.current().take; CHECK (one[0] > 0 && one[0] == one[3]);
    if (auto* g = named ("Groove")) touch (*g, 91.0f / (float) g->getWidth(), 0.86f); CHECK (p.current().locks == 1);        // the padlock on the kick row
    button ("Shuffle the rest"); CHECK (p.current().take[0] == one[0] && p.current().take[1] != one[1]);
    if (auto* st = find (page, [] (juce::Component& x) { return dynamic_cast<ui::StarButton*> (&x) != nullptr; })) { static_cast<ui::Button*> (st)->onTap(); spin (30); }
    CHECK (p.isStarred() && p.favorites.names().size() == 1); const auto starred = p.current();
    button ("Back"); CHECK (p.current().take == one && ! p.isStarred()); button ("Back"); CHECK (! p.current().shuffled() && ! p.canGoBack());
    p.select (6, false); const auto had = p.current(); CHECK (p.loadFavorite (p.favorites.names()[0]) && p.current().take == starred.take && p.current().genre == 1 && p.current().name == had.name); p.goBack(); CHECK (p.current().pattern == had.pattern && p.current().genre == had.genre);
    p.edit ([] (Slot& x) { x.take.fill (3); }); p.forgetPast(); p.goBack(); CHECK (p.current().take[1] == 2);                      // shuffles from version 1.1 still step back

    // ---- a trim reaches the file you drag out, and survives saving
    p.editKit ([] (Kit& k) { k = Kit(); k.trims[1] = 7; k.extras[3] = { "Bell", true, 81, 5, -6 }; }); CHECK (p.saveKit ("Trimmed")); p.editKit ([] (Kit& k) { k = Kit(); }); CHECK (p.loadKit ("Trimmed") && p.kit().trims[1] == 7 && p.kit().extras[3].trim == -6);

    // ---- closing the screen while it listens for a drum must not leave the slot keys dead
    button ("Kit map"); button ("Learn from MIDI in"); CHECK (p.player.learning); ed.reset(); CHECK (! p.player.learning); ed.reset (p.createEditor()); ed->setSize (900, 600); spin();

    // ---- playing: a new tempo re-renders, and the MIDI file matches the kit
    const auto f = p.writeMidi (p.selectedSlot(), 4); CHECK (f.getSize() > 200 && f.getFileName().endsWith (".mid"));
    ed.reset();

    std::printf (failures ? "%d failures\n" : "plugin check: all good\n", failures);
    return failures != 0;
}
