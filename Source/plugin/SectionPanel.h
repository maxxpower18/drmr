// Section shape: how a part leans against its slot. Energy and density shift the slot's own
// feel by up to 50 percentage points, the percussion layer can wait for a bar of its own, the
// handover can ramp over several bars, and the transition fill can claim the last beats.
// A compact sub-panel shown over the song's parts; SongPage (Editor.cpp) wires it to the song
// through the normal edit path, so Undo keeps working and the transition preview stays live.
#pragma once
#include "Processor.h"
#include "Widgets.h"

using namespace ui;

class SectionPanel : public juce::Component
{
public:
    explicit SectionPanel (DrmrProcessor& proc) : p (proc)
    {
        setTitle ("Section shape");
        for (auto* c : std::initializer_list<juce::Component*> { &energy, &density, &entry, &ramp, &transition, &done })
            addAndMakeVisible (c);
        done.onTap = [this] { if (onClose) onClose(); };

        auto shift = [] (float v)
        {
            const int d = juce::roundToInt ((v - 0.5f) * 100.0f);
            return std::abs (d) < 3 ? String ("as written") : (d > 0 ? String ("+ ") : String ("- ")) + String (std::abs (d));
        };
        energy.show = shift; density.show = shift;
        energy.onChange = [this] (float v) { apply ([v] (drm::Section& s) { s.energy = juce::jlimit (-50, 50, juce::roundToInt ((v - 0.5f) * 100.0f)); }); };
        density.onChange = [this] (float v) { apply ([v] (drm::Section& s) { s.density = juce::jlimit (-50, 50, juce::roundToInt ((v - 0.5f) * 100.0f)); }); };
        entry.onPick = [this] (int i) { apply ([i] (drm::Section& s) { s.entry = entryVals[(size_t) juce::jlimit (0, 8, i)]; }); };
        ramp.onPick = [this] (int i) { apply ([i] (drm::Section& s) { s.ramp = rampVals[(size_t) juce::jlimit (0, 4, i)]; }); };
        transition.onPick = [this] (int i) { apply ([i] (drm::Section& s) { s.transition = i; }); };
    }

    std::function<void()> onClose;
    std::function<const drm::Section* ()> section;                            // the part being shaped, or nullptr
    std::function<juce::String()> partName;                                   // shown next to the heading
    std::function<void (const std::function<void (drm::Section&)>&)> edit;    // SongPage's undo-safe edit

    void open() { setVisible (true); toFront (false); refresh(); }
    void refresh()
    {
        part = partName ? partName() : String();
        const auto* s = section ? section() : nullptr;
        const bool on = s != nullptr;
        for (auto* c : std::initializer_list<juce::Component*> { &energy, &density, &entry, &ramp, &transition })
            { c->setEnabled (on); c->setAlpha (on ? 1.0f : 0.4f); }
        if (s != nullptr)
        {
            energy.set (0.5f + (float) s->energy / 100.0f);
            density.set (0.5f + (float) s->density / 100.0f);
            entry.set (pickOf (entryVals, s->entry));
            ramp.set (pickOf (rampVals, s->ramp));
            transition.set (s->transition >= 0 && s->transition <= 4 ? s->transition : 0);
        }
        repaint();
    }

private:
    static constexpr int entryVals[9] = { -1, 0, 1, 2, 4, 8, 16, 32, 64 };     // inherit, off, then the bar it joins on
    static constexpr int rampVals[5] = { 0, 1, 2, 4, 8 };                     // bars from source to target
    template <size_t N> static int pickOf (const int (&vals)[N], int v)
    {
        for (size_t i = 0; i < N; ++i) if (vals[i] == v) return (int) i;
        return -1;    // a hand-set value outside the offered steps: nothing highlighted, taps still write
    }
    template <typename F> void apply (F&& f) { if (edit) edit (std::forward<F> (f)); }

    DrmrProcessor& p;
    Knob energy { "Energy", 0.5f, true }, density { "Density", 0.5f, true };
    Choice entry { "Percussion enters", { "Slot", "Off", "1", "2", "4", "8", "16", "32", "64" } };
    Choice ramp { "Ramp", { "Immediate", "1 bar", "2 bars", "4 bars", "8 bars" } };
    Choice transition { "Fill in last", { "Auto", "1 beat", "2 beats", "3 beats", "4 beats" } };
    Button done { "Done" };
    String part;

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (panel); g.fillRoundedRectangle (r, 10);
        g.setColour (purple); g.drawRoundedRectangle (r.reduced (0.5f), 10, 1.2f);
        auto head = r.reduced (14, 8).removeFromTop (22);
        heading (g, "SHAPE", head.removeFromLeft (64));
        if (part.isNotEmpty()) write (g, part, head.withTrimmedLeft (10).withTrimmedRight (210), bold (15.0f), text);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 8);
        done.setBounds (r.removeFromTop (30).removeFromRight (78));
        r.removeFromTop (24);                       // the heading band lives in paint()
        if (r.getWidth() >= 470)                    // knobs left, the three choices stacked right
        {
            auto knobs = r.removeFromLeft (juce::jmin (260, r.getWidth() * 45 / 100));
            r.removeFromLeft (12);
            const int h = juce::jlimit (28, 44, (r.getHeight() - 12) / 3 - 17);   // the height left after the two 6 px gaps, split three ways
            entry.setBounds (r.removeFromTop (h + 17)); r.removeFromTop (6);
            ramp.setBounds (r.removeFromTop (h + 17)); r.removeFromTop (6);
            transition.setBounds (r.removeFromTop (h + 17));                     // title band included, so all three rows match
            const int kh = juce::jmin (knobs.getHeight(), 128);
            auto k = knobs.withSizeKeepingCentre (knobs.getWidth(), kh);
            energy.setBounds (k.removeFromLeft (k.getWidth() / 2 - 5)); k.removeFromLeft (10); density.setBounds (k);
        }
        else                                        // narrow fallback: both knobs side by side, then the three choices
        {
            const int h = juce::jlimit (20, 44, (r.getHeight() - 6) / 4 - 17);   // choices get a fair share; the knobs take what is left
            const int kh = juce::jmin (110, juce::jmax (0, r.getHeight() - 6 - 3 * (h + 17) - 12));
            auto k = r.removeFromTop (kh);
            energy.setBounds (k.removeFromLeft (k.getWidth() / 2 - 5)); k.removeFromLeft (10); density.setBounds (k);
            r.removeFromTop (6);
            entry.setBounds (r.removeFromTop (h + 17)); r.removeFromTop (6);
            ramp.setBounds (r.removeFromTop (h + 17)); r.removeFromTop (6);
            transition.setBounds (r.removeFromTop (h + 17));
        }
    }
};
