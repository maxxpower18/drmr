// LanePanel.h - the lane editor: one overlay that opens on a single lane of the current
// slot. You can shape the lane (density, accent, swing, humanize, timing, pattern, bars),
// pin it to a snapshot of what the drummer actually played, or override individual steps
// (rest / hit, velocity, chance, microtiming, repeats, flam, voice). Everything writes
// through DrmrProcessor::edit, so the audio, the drag-out MIDI and this screen stay one
// and the same. Integrated by the editor as an opaque overlay; ~1100x680 landscape,
// ~800x1000 portrait, ~1500x315 strip all work.
#pragma once
#include "Processor.h"
#include "Widgets.h"
#include <cmath>
#include <vector>

class LanePanel : public juce::Component, private juce::Timer
{
public:
    explicit LanePanel (DrmrProcessor& p) : proc (p), grid (this)
    {
        setOpaque (true);

        for (int i = 0; i < drm::kLaneCount; ++i)
        {
            addAndMakeVisible (laneBtn[(size_t) i]);
            laneBtn[(size_t) i].style = ui::Button::Quiet;
            laneBtn[(size_t) i].size = 14.0f;
            const int l = i;
            laneBtn[(size_t) i].onTap = [this, l] { setLane (l); };
        }
        addAndMakeVisible (grid);
        addAndMakeVisible (doneBtn);
        addAndMakeVisible (tabChoice);
        addAndMakeVisible (patternChoice);
        addAndMakeVisible (barsChoice);
        for (auto* k : { &densityKnob, &accentKnob, &swingKnob, &humanKnob, &timeKnob })
            addAndMakeVisible (*k);
        for (auto* b : { &muteBtn, &pinBtn, &layerBtn, &clearBtn, &aBtn, &bBtn, &swapBtn, &undoBtn, &flamBtn })
            addAndMakeVisible (*b);
        addAndMakeVisible (kindChoice);
        for (auto* s : { &velStep, &probStep, &offStep, &repStep })
            addAndMakeVisible (*s);
        addAndMakeVisible (voiceChoice);

        doneBtn.onTap = [this] { if (onClose) onClose(); };

        tabChoice.titleHeight = 0.0f;
        tabChoice.onPick = [this] (int i) { page = (Page) i; resized(); };

        patternChoice.onPick = [this] (int i)
        {
            mutate ([i] (drm::LaneEdit& le) { le.pattern = i; });
        };

        barsChoice.onPick = [this] (int i)
        {
            mutate ([i] (drm::LaneEdit& le) { le.bars = i + 1; });
        };

        densityKnob.show = [] (float v) { return signedTrim (v); };
        accentKnob.show  = [] (float v) { return signedTrim (v); };
        humanKnob.show   = [] (float v) { return signedTrim (v); };
        swingKnob.show   = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; };
        timeKnob.show    = [] (float v) { return juce::String (juce::roundToInt ((v - 0.5f) * 60.0f)) + " ms"; };
        densityKnob.onChange = [this] (float v) { knobChange (0, [v] (drm::LaneEdit& le) { le.density = v; }); };
        accentKnob.onChange  = [this] (float v) { knobChange (1, [v] (drm::LaneEdit& le) { le.accent = v; }); };
        swingKnob.onChange   = [this] (float v) { knobChange (2, [v] (drm::LaneEdit& le) { le.swing = v; }); };
        humanKnob.onChange   = [this] (float v) { knobChange (3, [v] (drm::LaneEdit& le) { le.humanize = v; }); };
        timeKnob.onChange    = [this] (float v) { knobChange (4, [v] (drm::LaneEdit& le) { le.offsetMs = juce::roundToInt ((v - 0.5f) * 60.0f); }); };

        muteBtn.onTap  = [this] { toggleMute(); };      // allowed while pinned
        pinBtn.onTap   = [this] { togglePin(); };
        layerBtn.onTap = [this] { proc.edit ([] (drm::Slot& s) { s.layer.enabled = ! s.layer.enabled; }); refresh(); };
        clearBtn.onTap = [this] { mutate ([] (drm::LaneEdit& le) { le = {}; }); };
        aBtn.onTap     = [this] { storeAB (0); };
        bBtn.onTap     = [this] { storeAB (1); };
        swapBtn.onTap  = [this] { swapAB(); };
        undoBtn.onTap  = [this] { undo(); };

        kindChoice.titleHeight = 0.0f;
        kindChoice.onPick = [this] (int i) { setKind (i); };

        velStep.onStep  = [this] (int d)
        {
            const int gen = selected >= 0 && selected < visibleSteps && cells[(size_t) selected].hit
                          ? cells[(size_t) selected].vel : 96;      // inherit the generated touch
            editStep ([d, gen] (drm::StepEdit& st) { st.velocity = juce::jlimit (1, 127, (st.velocity > 0 ? st.velocity : gen) + d * 4); });
        };
        probStep.onStep = [this] (int d) { editStep ([d] (drm::StepEdit& st) { st.probability = juce::jlimit (0, 100, st.probability + d * 5); }); };
        offStep.onStep  = [this] (int d) { editStep ([d] (drm::StepEdit& st) { st.offsetMs = juce::jlimit (-40, 40, st.offsetMs + d * 5); }); };
        repStep.onStep  = [this] (int d) { editStep ([d] (drm::StepEdit& st) { st.repeats = juce::jlimit (1, 4, st.repeats + d); }); };
        flamBtn.onTap   = [this] { editStep ([] (drm::StepEdit& st) { st.flam = ! st.flam; }); };
        voiceChoice.onPick = [this] (int i)
        {
            editStep ([this, i] (drm::StepEdit& st) { st.voice = i == 0 ? -1 : voices[(size_t) (i - 1)]; });
        };
    }

    std::function<void()> onClose;      // wired by the editor: hide the overlay

    void open (int l)
    {
        lane = juce::jlimit (0, drm::kLaneCount - 1, l);
        selected = -1;
        resetForSlot (proc.selectedSlot());     // close/reopen starts clean: no undo, A/B or burst state from before
        setVisible (true);
        refresh();
    }

    void refresh()
    {
        lane = juce::jlimit (0, drm::kLaneCount - 1, lane);
        if (slotId != proc.selectedSlot()) resetForSlot (proc.selectedSlot());
        snap = proc.current();
        meter = proc.gridMeter();
        perBar = meter == 4 ? 16 : 12;
        bars = juce::jlimit (1, 2, snap.lanes[(size_t) lane].bars);
        visibleSteps = juce::jmin ((int) drm::kSeqSteps, perBar * bars);
        collisions = proc.hasCollisions();

        // what the drummer actually plays on this lane, condensed to the visible steps
        cells.assign ((size_t) visibleSteps, {});
        const auto& perf = proc.performance (proc.selectedSlot());
        const double stepBeats = 4.0 / (double) perBar;      // normalized beats: four per bar
        for (const auto& n : perf.notes)
        {
            if (drm::laneOf (n) != lane) continue;
            const int i = (int) std::floor (n.beat / stepBeats + 1.0e-4);
            if (i < 0 || i >= visibleSteps) continue;
            auto& c = cells[(size_t) i];
            c.hit = true;
            if (n.vel > c.vel) { c.vel = n.vel; c.voice = n.voice; }
        }
        const auto& le = snap.lanes[(size_t) lane];
        for (int i = 0; i < visibleSteps; ++i)
        {
            const auto& st = le.steps[(size_t) i];
            cells[(size_t) i].over = st.velocity != -1 || st.probability != 100 || st.offsetMs != 0
                                  || st.repeats != 1 || st.flam || st.voice != -1;
        }

        if (selected >= visibleSteps) selected = -1;
        syncWidgets();
        grid.repaint();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (ui::ink);
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (ui::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);

        const auto& le = snap.lanes[(size_t) lane];
        auto head = r.reduced (14, 6).removeFromTop (34.0f);
        juce::String note = drm::pieceName (lane < 6 ? lane : drm::PiecePerc) + juce::String (lane == 6 ? " layer" : "")
                          + "     " + meterLabel (meter) + "     " + (bars == 2 ? "2 bars" : "1 bar");
        if (le.pinned) note += "     pinned";
        ui::write (g, note, head.removeFromBottom (20.0f), ui::body (13.5f), ui::muted);
        ui::write (g, "LANE EDITOR", head.removeFromLeft (150.0f), ui::poster (22.0f), ui::lilac);

        if (collisions)     // the lane shares notes with another: say so, in the accent colour
        {
            auto warn = head.removeFromRight (head.getWidth() > 320.0f ? 190.0f : head.getWidth());
            g.setColour (ui::amber);
            g.fillRoundedRectangle (warn.reduced (0, 2), 4.0f);
            ui::write (g, "Shared-note conflicts", warn.reduced (8, 0), ui::bold (13.0f), ui::ink, juce::Justification::centred);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12).withTrimmedTop (44);
        const bool strip = area.getHeight() < 420;
        const bool wide = ! strip && area.getWidth() > area.getHeight();
        tabChoice.setVisible (! wide);

        // every control states which page it owns: after a resize the inactive page's
        // children can never linger on top of the active one (portrait overlap bug)
        showShape = wide || page == Page::shape;
        showSteps = wide || page == Page::steps;
        for (auto* c : std::initializer_list<juce::Component*> { &densityKnob, &accentKnob, &swingKnob, &humanKnob, &timeKnob,
                    &patternChoice, &barsChoice, &muteBtn, &pinBtn, &clearBtn, &layerBtn, &aBtn, &bBtn, &swapBtn, &undoBtn })
            c->setVisible (showShape);
        for (auto* c : std::initializer_list<juce::Component*> { &kindChoice, &velStep, &probStep, &offStep, &repStep, &flamBtn, &voiceChoice })
            c->setVisible (showSteps);
        layerBtn.setVisible (lane == 6 && showShape);

        auto head = area.removeFromTop (40);
        doneBtn.setBounds (head.removeFromRight (84).reduced (0, 3));
        // widths computed once, outside the loop: every button is equal and the row evenly fills the head
        const int laneGap = 4;
        const int laneW = juce::jlimit (48, 140, (head.getWidth() - laneGap * (drm::kLaneCount - 1)) / drm::kLaneCount);
        auto lanes = head;
        for (int i = 0; i < drm::kLaneCount; ++i)
        {
            laneBtn[(size_t) i].setBounds (lanes.removeFromLeft (laneW).reduced (2, 3));
            if (i < drm::kLaneCount - 1) lanes.removeFromLeft (laneGap);
        }

        if (strip)
        {
            auto bottom = area.removeFromBottom (96);
            grid.setBounds (area.reduced (0, 2));
            tabChoice.setBounds (bottom.removeFromLeft (108).reduced (0, 12));
            if (page == Page::shape) shapeRow (bottom); else stepsRow (bottom);
        }
        else if (wide)
        {
            auto left = area.removeFromLeft (juce::jmin (380, juce::jmax (300, area.getWidth() * 2 / 5)));
            grid.setBounds (area.removeFromTop (juce::jlimit (150, 320, area.getHeight() * 2 / 5)).reduced (0, 2));
            area.removeFromTop (8);
            stepsColumn (area);
            shapeColumn (left);
        }
        else
        {
            grid.setBounds (area.removeFromTop (juce::jlimit (110, 240, area.getHeight() / 3)).reduced (0, 2));
            tabChoice.setBounds (area.removeFromTop (40).removeFromLeft (220).reduced (0, 4));
            area.removeFromTop (6);
            if (page == Page::shape) shapeColumn (area); else stepsColumn (area);
        }
    }

private:
    enum class Page { shape, steps };
    struct Cell { bool hit = false, over = false; int vel = 0; int voice = 0; };

    // ------------------------------------------------------------- helpers
    static juce::String signedTrim (float v)
    {
        const int d = juce::roundToInt ((v - 0.5f) * 100.0f);
        return d == 0 ? juce::String ("as written") : (d > 0 ? "+" : "") + juce::String (d);
    }

    static juce::String meterLabel (int m)
    {
        switch (m)
        {
            case 3:  return "3/4";
            case 6:  return "6/8";          // the meters render as four normalized beats per bar,
            case 12: return "12/8";         // so 6 and 12 are eighth-note based, not x/4
            default: return "4/4";
        }
    }

    static std::vector<int> voicesFor (int l)
    {
        std::vector<int> v;
        if (l == 6)
        {
            for (const int voice : { (int) drm::Tamb, (int) drm::Cowbell, (int) drm::Shaker, (int) drm::Clap })
                v.push_back (voice);
            return v;
        }
        for (int voice = 0; voice < drm::NumVoices; ++voice)
            if (drm::pieceOf (voice) == l && voice < drm::PulseBeat)
                v.push_back (voice);
        return v;
    }

    static juce::String shortCode (int voice)
    {
        const juce::String name = drm::voiceName (voice);
        juce::String code;
        int words = 0;
        for (const auto& w : juce::StringArray::fromTokens (name, " ", {}))
        {
            if (words == 2) break;
            code += w.substring (0, 1).toUpperCase();
            ++words;
        }
        return code.isEmpty() ? juce::String ("?") : code;
    }

    bool pinned() const { return lane < drm::kLaneCount && snap.lanes[(size_t) lane].pinned; }
    bool muted() const
    {
        if (lane == 6) return snap.layer.muted;
        return (snap.mutes & (uint8_t) (1 << lane)) != 0;
    }
    bool stepReady() const { return ! pinned() && selected >= 0 && selected < visibleSteps; }

    drm::LaneEdit laneState() const { return snap.lanes[(size_t) lane]; }

    // undo history and A/B are per lane and per slot: only entries for the lane you are
    // looking at, in the slot that is selected right now, ever come back
    bool canUndo() const
    {
        for (const auto& e : undoStack)
            if (e.lane == lane && e.slot == slotId) return true;
        return false;
    }

    bool abValid (int side) const
    {
        const auto& s = ab[(size_t) lane][(size_t) side];
        return s.has && s.slot == slotId;
    }

    void resetForSlot (int s)           // another slot (or a fresh open): nothing carries over
    {
        slotId = s;
        undoStack.clear();
        for (auto& pair : ab)
            for (auto& side : pair)
                side = {};
        for (auto& l : abLive) l = -1;
        undoKey = -1;
    }

    void pushUndo()
    {
        undoStack.push_back ({ lane, slotId, laneState() });
        if (undoStack.size() > 40) undoStack.erase (undoStack.begin());
        undoKey = -1;                       // a discrete edit breaks any knob coalescing burst
    }

    // Knob drags coalesce into one undo entry per gesture: the same knob within a short
    // window keeps its single entry, anything else (another control, an idle gap) starts
    // a fresh one. The entry captured first holds the pre-gesture value.
    void knobChange (int key, const std::function<void (drm::LaneEdit&)>& f)
    {
        if (pinned()) return;
        const auto now = juce::Time::getCurrentTime();
        if (undoKey != key || (now - undoKeyTime).inMilliseconds() > 500)
        {
            pushUndo();
            undoKey = key;
        }
        undoKeyTime = now;
        proc.edit ([this, &f] (drm::Slot& s) { f (s.lanes[(size_t) lane]); });
        refresh();
    }

    void mutate (const std::function<void (drm::LaneEdit&)>& f)
    {
        if (pinned()) return;
        pushUndo();
        proc.edit ([this, &f] (drm::Slot& s) { f (s.lanes[(size_t) lane]); });
        refresh();
    }

    void editStep (const std::function<void (drm::StepEdit&)>& f)
    {
        if (! stepReady()) return;
        const int i = selected;
        mutate ([i, &f] (drm::LaneEdit& le) { f (le.steps[(size_t) i]); });
    }

    void setLane (int l)
    {
        if (l == lane) return;
        lane = juce::jlimit (0, drm::kLaneCount - 1, l);
        selected = -1;
        undoKey = -1;                       // the new lane starts its own undo burst
        refresh();
    }

    void pickStep (int i)
    {
        const bool again = i == selected && (juce::Time::getCurrentTime() - lastTap).inMilliseconds() < 350;
        lastTap = juce::Time::getCurrentTime();
        selected = juce::jlimit (0, juce::jmax (0, visibleSteps - 1), i);
        if (again && stepReady())   // second tap flips between sounding and rest: the common move
            setKind (cells[(size_t) selected].hit ? 1 : 2);
        else
            refresh();
    }

    void setKind (int k)
    {
        if (! stepReady()) return;
        const int gen = cells[(size_t) selected].hit ? cells[(size_t) selected].vel : 96;
        const int i = selected;
        mutate ([k, gen, i] (drm::LaneEdit& le)
        {
            auto& st = le.steps[(size_t) i];
            if (k == 0) st.velocity = -1;                       // as generated
            else if (k == 1) st.velocity = 0;                   // rest
            else st.velocity = juce::jlimit (1, 127, st.velocity > 0 ? st.velocity : gen);
        });
    }

    void toggleMute()
    {
        const int l = lane;
        proc.edit ([l] (drm::Slot& s)
        {
            if (l == 6) s.layer.muted = ! s.layer.muted;
            else s.mutes ^= (uint8_t) (1 << l);
        });
        refresh();
    }

    void togglePin()
    {
        if (pinned())
        {
            proc.edit ([l = lane] (drm::Slot& s)
            {
                auto& le = s.lanes[(size_t) l];
                le.pinned = false;
                le.frozen.clear();
                le.pinLength = 0;
            });
        }
        else
        {
            drm::Performance perf = proc.performance (proc.selectedSlot());   // what is sounding right now
            proc.edit ([l = lane, take = std::move (perf)] (drm::Slot& s) { drm::pinLane (s, l, take); });
        }
        undoKey = -1;                       // pin/unpin is its own gesture, not part of a knob burst
        refresh();
    }

    void storeAB (int which)
    {
        if (pinned()) return;
        auto& side = ab[(size_t) lane][(size_t) which];
        side.edit = laneState();
        side.slot = slotId;
        side.has = true;
        abLive[(size_t) lane] = which;
        refresh();
    }

    void swapAB()
    {
        if (pinned() || ! (abValid (0) && abValid (1))) return;
        const int from = abLive[(size_t) lane] == 1 ? 1 : 0;
        const int target = 1 - from;
        pushUndo();                         // a swap is one lane write: fully undoable
        ab[(size_t) lane][(size_t) from].edit = laneState();   // the live take rides along to the other side
        ab[(size_t) lane][(size_t) from].slot = slotId;
        proc.edit ([this, target] (drm::Slot& s) { s.lanes[(size_t) lane] = ab[(size_t) lane][(size_t) target].edit; });
        abLive[(size_t) lane] = target;
        refresh();
    }

    void undo()
    {
        if (pinned() || undoStack.empty()) return;
        size_t found = undoStack.size();    // only this lane's own history, in this slot
        for (size_t i = undoStack.size(); i > 0; --i)
            if (undoStack[i - 1].lane == lane && undoStack[i - 1].slot == slotId) { found = i - 1; break; }
        if (found == undoStack.size()) { syncWidgets(); return; }
        UndoEntry entry = std::move (undoStack[found]);
        undoStack.erase (undoStack.begin() + (long) found);
        // entries only ever hold a captured state of their own lane (capturing is blocked
        // while pinned), so this can never unpin or rewrite a different lane
        proc.edit ([&entry] (drm::Slot& s) { s.lanes[(size_t) entry.lane] = std::move (entry.edit); });
        undoKey = -1;
        refresh();
    }

    void syncWidgets()
    {
        for (int i = 0; i < drm::kLaneCount; ++i)
            laneBtn[(size_t) i].set (i == lane, i == 6 ? "Layer" : drm::pieceName (i));

        const auto& le = snap.lanes[(size_t) lane];
        const bool ed = ! pinned();
        muteBtn.set (muted(), muted() ? "Muted" : "Mute");
        pinBtn.set (le.pinned, le.pinned ? "Pinned" : "Pin");
        layerBtn.setVisible (lane == 6 && showShape);   // also respects the active page
        layerBtn.set (snap.layer.enabled, snap.layer.enabled ? "Layer On" : "Layer Off");
        clearBtn.setEnabled (ed);
        undoBtn.setEnabled (ed && canUndo());
        const bool aOn = abValid (0), bOn = abValid (1);
        const int live = abLive[(size_t) lane];
        aBtn.setEnabled (ed); bBtn.setEnabled (ed);
        aBtn.set (aOn, aOn && live == 0 ? "A -" : "A");
        bBtn.set (bOn, bOn && live == 1 ? "B -" : "B");
        swapBtn.setEnabled (ed && aOn && bOn);

        densityKnob.set (le.density);
        accentKnob.set (le.accent);
        swingKnob.set (le.swing);
        humanKnob.set (le.humanize);
        timeKnob.set ((float) (le.offsetMs + 30) / 60.0f);
        for (auto* k : std::initializer_list<juce::Component*> { &densityKnob, &accentKnob, &swingKnob, &humanKnob, &timeKnob })
            k->setEnabled (ed);
        patternChoice.setEnabled (ed);
        barsChoice.setEnabled (ed);
        patternChoice.set (juce::jlimit (0, 3, le.pattern));
        barsChoice.set (bars - 1);

        // step editor
        voices = voicesFor (lane);
        juce::StringArray names { "Auto" };
        for (int v : voices) names.add (drm::voiceName (v));
        voiceChoice.items = names;

        const bool sr = stepReady();
        const auto& st = sr ? le.steps[(size_t) selected] : drm::StepEdit{};
        kindChoice.setEnabled (sr);
        kindChoice.set (st.velocity < 0 ? 0 : (st.velocity == 0 ? 1 : 2));
        velStep.setEnabled (sr);  velStep.set  (st.velocity > 0 ? juce::String (st.velocity) : (st.velocity == 0 ? "rest" : "inherit"));
        probStep.setEnabled (sr); probStep.set (juce::String (st.probability) + "%");
        offStep.setEnabled (sr);  offStep.set  ((st.offsetMs > 0 ? "+" : "") + juce::String (st.offsetMs) + " ms");
        repStep.setEnabled (sr);  repStep.set  ("x" + juce::String (st.repeats));
        flamBtn.setEnabled (sr);  flamBtn.set (st.flam, "Flam");
        int vi = 0;
        for (size_t i = 0; i < voices.size(); ++i)
            if (voices[i] == st.voice && st.voice >= 0) { vi = (int) i + 1; break; }
        voiceChoice.setEnabled (sr);
        voiceChoice.set (vi);
        voiceChoice.repaint();

        tabChoice.set ((int) page);
    }

    void timerCallback() override { refresh(); }
    void visibilityChanged() override
    {
        if (isVisible()) startTimer (250);      // stays current when slots change elsewhere
        else stopTimer();
    }

    // ------------------------------------------------------------- step grid
    struct LaneGrid : juce::Component
    {
        LanePanel* owner;
        explicit LaneGrid (LanePanel* o) : owner (o) { setTitle ("Lane steps"); }

        struct Geo { juce::Rectangle<float> area; int steps = 0, perBar = 16, rows = 1; float cw = 0, ch = 0; };
        Geo geo() const
        {
            Geo g;
            g.steps = owner->visibleSteps;
            g.perBar = juce::jmax (1, owner->perBar);
            g.rows = g.steps > g.perBar ? 2 : 1;
            g.area = getLocalBounds().toFloat().reduced (3);
            g.ch = g.area.getHeight() / (float) g.rows;
            g.cw = g.area.getWidth() / (float) g.perBar;
            return g;
        }

        void paint (juce::Graphics& g) override
        {
            const Geo G = geo();
            g.setColour (ui::panel);
            g.fillRoundedRectangle (G.area.expanded (3), 8.0f);
            if (G.steps <= 0) return;

            const auto& le = owner->snap.lanes[(size_t) owner->lane];
            const float alpha = owner->muted() ? 0.32f : 1.0f;
            const int beat = juce::jmax (1, G.perBar / 4);

            for (int i = 0; i < G.steps; ++i)
            {
                const int row = i / G.perBar, col = i % G.perBar;
                auto c = juce::Rectangle<float> (G.cw, G.ch).withPosition ({ G.area.getX() + G.cw * (float) col, G.area.getY() + G.ch * (float) row }).reduced (2.5f);
                const bool down = col % beat == 0;
                g.setColour ((down ? ui::raised : ui::panel).withMultipliedAlpha (alpha));
                g.fillRoundedRectangle (c, 4.0f);
                g.setColour (ui::line.withMultipliedAlpha (alpha * (down ? 0.9f : 0.45f)));   // every cell gets a readable edge
                g.drawRoundedRectangle (c.reduced (0.5f), 4.0f, 1.0f);

                const auto& st = le.steps[(size_t) i];
                const auto& info = owner->cells[(size_t) i];
                const bool sounding = st.velocity != 0 && (st.velocity > 0 || info.hit);
                if (st.velocity == 0)               // explicit rest
                {
                    g.setColour (ui::dim.withMultipliedAlpha (alpha));
                    g.drawLine ({ c.getCentre() - juce::Point<float> (5, 5), c.getCentre() + juce::Point<float> (5, 5) }, 2.0f);
                    g.drawLine ({ c.getCentre() - juce::Point<float> (-5, 5), c.getCentre() + juce::Point<float> (-5, 5) }, 2.0f);
                }
                else if (sounding)
                {
                    const float vel = st.velocity > 0 ? (float) st.velocity : (float) info.vel;
                    const float d = 6.0f + 12.0f * (vel / 127.0f);
                    g.setColour ((info.over ? ui::amber : ui::purple).withMultipliedAlpha (alpha));
                    g.fillEllipse (juce::Rectangle<float> (d, d).withCentre (c.getCentre()));
                    if (st.flam)
                    {
                        g.setColour ((info.over ? ui::amber : ui::lilac).withMultipliedAlpha (alpha));
                        g.fillEllipse (juce::Rectangle<float> (5, 5).withCentre (c.getCentre().translated (-d * 0.5f - 3, -2)));
                    }
                    for (int r = 1; r < juce::jlimit (1, 4, st.repeats); ++r)
                    {
                        g.setColour (ui::lilac.withMultipliedAlpha (alpha));
                        g.fillEllipse (juce::Rectangle<float> (4, 4).withCentre (c.getCentre().translated (-6.0f * (float) r, c.getHeight() * 0.5f - 5)));
                    }
                    if (st.voice >= 0)
                        ui::write (g, shortCode (st.voice), c.removeFromTop (12.0f), ui::bold (10.0f), ui::ink.withMultipliedAlpha (alpha), juce::Justification::centredTop);
                }
                else if (down && c.getWidth() > 16.0f)      // beat numbers where the pulse sits
                {
                    ui::write (g, juce::String (col / beat + 1), c, ui::bold (11.0f), ui::dim.withMultipliedAlpha (alpha * 0.8f), juce::Justification::centred);
                }

                if (owner->selected == i)
                {
                    g.setColour (ui::amber);
                    g.drawRoundedRectangle (c.expanded (1.5f), 4.0f, 2.0f);
                }
            }

            // bar seams between the two rows
            if (G.rows == 2)
            {
                g.setColour (ui::line);
                g.drawHorizontalLine ((int) (G.area.getY() + G.ch), G.area.getX(), G.area.getRight());
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            const Geo G = geo();
            if (G.steps <= 0 || ! G.area.contains (e.position)) return;
            const int col = juce::jlimit (0, G.perBar - 1, (int) ((e.position.x - G.area.getX()) / G.cw));
            const int row = juce::jlimit (0, G.rows - 1, (int) ((e.position.y - G.area.getY()) / G.ch));
            owner->pickStep (juce::jlimit (0, G.steps - 1, row * G.perBar + col));
        }
    };

    // ------------------------------------------------------------- layout helpers
    void shapeColumn (juce::Rectangle<int> r)
    {
        ui::Knob* knobs[] = { &densityKnob, &accentKnob, &swingKnob, &humanKnob, &timeKnob };
        // tall columns (wide left rail, portrait) grow the sections and spacing instead of
        // leaving a pile of dead space at the bottom
        const int kh = juce::jlimit (86, 200, (r.getHeight() - 130) * 2 / 5);
        const int ch = juce::jlimit (44, 60, (r.getHeight() - kh) / 6);
        const int bh = juce::jlimit (30, 54, (r.getHeight() - kh - ch - 14) / 2);
        const int gap = juce::jlimit (10, 40, (r.getHeight() - kh - ch - bh * 2 - 6) / 3);

        auto row = r.removeFromTop (kh);
        const int kw = juce::jlimit (54, 76, row.getWidth() / 5);
        const int kg = juce::jmax (0, (row.getWidth() - kw * 5) / 4);
        for (auto* k : knobs) { k->setBounds (row.removeFromLeft (kw)); if (! row.isEmpty()) row.removeFromLeft (kg); }

        r.removeFromTop (gap);
        auto choices = r.removeFromTop (ch);
        barsChoice.setBounds (choices.removeFromRight (110).reduced (0, 2));
        patternChoice.setBounds (choices.reduced (0, 2));   // fills the rest of the row: the labels never truncate

        r.removeFromTop (gap);
        auto btns = r.removeFromTop (bh * 2 + 6);   // two rows of four: Mute Pin Clear Layer / A B Swap Undo
        const int bw = juce::jmin (150, (btns.getWidth() - 3 * 6) / 4);
        const int bg = juce::jmax (6, (btns.getWidth() - 4 * bw) / 3);
        auto rowA = btns.removeFromTop (bh);
        btns.removeFromTop (6);
        for (auto* b : { &muteBtn, &pinBtn, &clearBtn, &layerBtn })
        {
            b->setBounds (rowA.removeFromLeft (bw));
            if (! rowA.isEmpty()) rowA.removeFromLeft (bg);
        }
        for (auto* b : { &aBtn, &bBtn, &swapBtn, &undoBtn })
        {
            b->setBounds (btns.removeFromLeft (bw));
            if (! btns.isEmpty()) btns.removeFromLeft (bg);
        }
    }

    void shapeRow (juce::Rectangle<int> r)
    {
        ui::Knob* knobs[] = { &densityKnob, &accentKnob, &swingKnob, &humanKnob, &timeKnob };
        const int gap = 3;
        const int bw = juce::jlimit (44, 62, (r.getWidth() - 300 - 110) / 8);    // the eight buttons share one width
        const int btnw = 8 * bw + 7 * gap;
        if (r.getWidth() - 300 - 110 - btnw < 130)      // short strip: stack, so pattern/bars never run under the buttons
        {
            auto top = r.removeFromTop (r.getHeight() / 2);
            const int kw = juce::jlimit (44, 58, (top.getWidth() - 216) / 5);
            for (auto* k : knobs) { k->setBounds (top.removeFromLeft (kw).reduced (1)); if (! top.isEmpty()) top.removeFromLeft (2); }
            barsChoice.setBounds (top.removeFromRight (104).reduced (0, 8));
            patternChoice.setBounds (top.reduced (0, 8));
            const int bw2 = juce::jlimit (36, 78, (r.getWidth() - 7 * gap) / 8);
            for (auto* b : { &undoBtn, &swapBtn, &bBtn, &aBtn, &layerBtn, &clearBtn, &pinBtn, &muteBtn })
            {
                b->setBounds (r.removeFromLeft (bw2).reduced (0, 5));
                if (! r.isEmpty()) r.removeFromLeft (gap);
            }
            return;
        }
        for (auto* k : knobs) { k->setBounds (r.removeFromLeft (58).reduced (1)); if (! r.isEmpty()) r.removeFromLeft (2); }
        auto buttons = r.removeFromRight (btnw);
        barsChoice.setBounds (r.removeFromRight (110).reduced (2, 12));
        patternChoice.setBounds (r.reduced (2, 12));    // whatever is left between the knobs and bars
        for (auto* b : { &undoBtn, &swapBtn, &bBtn, &aBtn, &layerBtn, &clearBtn, &pinBtn, &muteBtn })
        {
            b->setBounds (buttons.removeFromRight (bw));
            if (! buttons.isEmpty()) buttons.removeFromRight (gap);
        }
    }

    void stepsColumn (juce::Rectangle<int> r)
    {
        const int kh = juce::jlimit (40, 60, r.getHeight() / 8);
        kindChoice.setBounds (r.removeFromTop (kh).reduced (0, 2));
        const int gap = juce::jlimit (6, 24, r.getHeight() / 14);
        r.removeFromTop (gap);
        const int rh = juce::jlimit (52, 92, (r.getHeight() - gap) / 2);
        auto row1 = r.removeFromTop (rh);
        const int w1 = juce::jlimit (90, 170, row1.getWidth() / 3 - 10);
        velStep.setBounds (row1.removeFromLeft (w1));  row1.removeFromLeft (10);
        probStep.setBounds (row1.removeFromLeft (w1)); row1.removeFromLeft (10);
        offStep.setBounds (row1.removeFromLeft (w1));

        r.removeFromTop (gap);
        auto row2 = r.removeFromTop (rh);
        repStep.setBounds (row2.removeFromLeft (w1)); row2.removeFromLeft (10);
        flamBtn.setBounds (row2.removeFromLeft (w1).reduced (0, 8));
        voiceChoice.setBounds (row2.removeFromRight (row2.getWidth()));
    }

    void stepsRow (juce::Rectangle<int> r)
    {
        if (r.getWidth() < 720)     // short strip: two rows, kind/flam/voice above, the four steppers below
        {
            auto top = r.removeFromTop (r.getHeight() / 2);
            kindChoice.setBounds (top.removeFromLeft (140).reduced (0, 6));
            flamBtn.setBounds (top.removeFromLeft (juce::jmin (70, top.getWidth())).reduced (0, 10));
            voiceChoice.setBounds (top.reduced (0, 6));
            const int w = juce::jlimit (60, 120, (r.getWidth() - 3 * 4) / 4);
            for (auto* s : { &velStep, &probStep, &offStep, &repStep })
            {
                s->setBounds (r.removeFromLeft (w));
                if (! r.isEmpty()) r.removeFromLeft (4);
            }
            return;
        }
        kindChoice.setBounds (r.removeFromLeft (140).reduced (2, 14));
        voiceChoice.setBounds (r.removeFromRight (juce::jmin (190, r.getWidth() / 3)).reduced (2, 14));
        flamBtn.setBounds (r.removeFromRight (juce::jmin (66, r.getWidth() / 3)).reduced (0, 14));
        if (! r.isEmpty()) r.removeFromRight (4);
        const int w = juce::jlimit (60, 120, r.getWidth() / 4);
        for (auto* s : { &velStep, &probStep, &offStep, &repStep })
        {
            s->setBounds (r.removeFromLeft (w));
            if (! r.isEmpty()) r.removeFromLeft (4);
        }
    }

    // ------------------------------------------------------------- state
    DrmrProcessor& proc;
    drm::Slot snap;                                 // cached copy: paint never touches the processor
    std::vector<Cell> cells;
    std::vector<int> voices;
    struct UndoEntry { int lane = 0, slot = -1; drm::LaneEdit edit; };   // tagged: only this lane, this slot
    std::vector<UndoEntry> undoStack;
    struct ABSide { drm::LaneEdit edit; int slot = -1; bool has = false; };
    ABSide ab[drm::kLaneCount][2];                  // A/B snapshots per lane, tagged with the slot
    int abLive[drm::kLaneCount] { -1, -1, -1, -1, -1, -1, -1 };   // which side currently mirrors the live lane
    int slotId = -1;                                // the slot these snapshots belong to
    int undoKey = -1;                               // knob undo coalescing (see knobChange)
    juce::Time undoKeyTime;

    int lane = 0, selected = -1, meter = 4, perBar = 16, bars = 1, visibleSteps = 16;
    Page page = Page::shape;
    bool showShape = true, showSteps = true;        // which pages resized() made visible
    bool collisions = false;
    juce::Time lastTap;

    LaneGrid grid;
    ui::Button laneBtn[drm::kLaneCount];
    ui::Button doneBtn { "Done", ui::Button::Solid },
               muteBtn { "Mute" }, pinBtn { "Pin" }, layerBtn { "Layer" },
               clearBtn { "Clear" }, aBtn { "A" }, bBtn { "B" }, swapBtn { "Swap" }, undoBtn { "Undo" },
               flamBtn { "Flam" };
    ui::Choice tabChoice { {}, { "Shape", "Steps" } },
               patternChoice { "Pattern", { "Generated", "Sparse", "Driving", "Sync" } },
               barsChoice { "Bars", { "1 Bar", "2 Bars" } },
               kindChoice { {}, { "Inherit", "Rest", "Hit" } },
               voiceChoice { "Voice", { "Auto" } };
    ui::Knob densityKnob { "Density", 0.5f }, accentKnob { "Accent", 0.5f }, swingKnob { "Swing", 0.0f },
             humanKnob { "Human", 0.5f }, timeKnob { "Time", 0.5f, true };
    ui::Stepper velStep { "Velocity" }, probStep { "Chance" }, offStep { "Timing" }, repStep { "Repeats" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LanePanel)
};
