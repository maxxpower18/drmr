#pragma once
#include "Widgets.h"
#include "../engine/Types.h"

class TransitionPanel : public juce::Component
{
public:
    using Change = std::function<void (drm::Section&)>;
    std::function<void (const Change&)> edit;
    std::function<void()> onPreview;

    TransitionPanel()
    {
        for (auto* control : { &silence, &fill, &intensity, &complexity }) addAndMakeVisible (*control);
        for (auto* action : { &style, &regenerate, &lock, &crash, &preview }) addAndMakeVisible (*action);

        silence.adjust = [this] (int direction)
        {
            const int delta = direction * step;
            apply ([delta] (drm::Section& s)
            {
                s.setUnits (std::max (s.fillUnits, s.units() + delta));
            });
        };
        fill.adjust = [this] (int direction)
        {
            const int delta = direction * step;
            apply ([delta] (drm::Section& s)
            {
                s.fillUnits = std::clamp (s.fillUnits + delta, std::abs (delta), 24);
                if (s.units() < s.fillUnits) s.setUnits (s.fillUnits);
            });
        };
        intensity.adjust = [this] (int direction)
        {
            apply ([direction] (drm::Section& s) { s.fillIntensity = std::clamp (s.fillIntensity + direction * 5, 0, 100); });
        };
        complexity.adjust = [this] (int direction)
        {
            apply ([direction] (drm::Section& s) { s.fillComplexity = std::clamp (s.fillComplexity + direction * 5, 0, 100); });
        };
        style.onTap = [this] { chooseStyle(); };
        regenerate.onTap = [this]
        {
            apply ([] (drm::Section& s)
            {
                if (! s.fillLocked) s.fillSeed = (s.fillSeed + 1) % 100000;
            });
        };
        lock.onTap = [this] { apply ([] (drm::Section& s) { s.fillLocked = ! s.fillLocked; }); };
        crash.onTap = [this] { apply ([] (drm::Section& s) { s.landingCrash = ! s.landingCrash; }); };
        preview.onTap = [this] { if (onPreview) onPreview(); };
    }

    void refresh (const drm::Section& s, int meterNumerator)
    {
        step = meterNumerator == 12 ? 2 : meterNumerator == 3 || meterNumerator == 6 ? 4 : 3;
        compound = meterNumerator == 6 || meterNumerator == 12;
        const int sounding = std::min (s.units(), s.fillUnits);
        const int gap = s.units() - sounding;
        silence.update (duration (gap), gap > 0, s.units() + step <= 24 * drm::Song::kMaxBars);
        fill.update (duration (sounding), sounding > step, sounding < 24);
        intensity.update (juce::String (s.fillIntensity) + "%", s.fillIntensity > 0, s.fillIntensity < 100);
        complexity.update (juce::String (s.fillComplexity) + "%", s.fillComplexity > 0, s.fillComplexity < 100);
        styleIndex = std::clamp (s.fillStyle, 0, 18);
        style.set (false, styles[styleIndex]);
        regenerate.setEnabled (! s.fillLocked);
        lock.set (s.fillLocked, s.fillLocked ? "Locked" : "Lock");
        crash.set (s.landingCrash);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (ui::panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
        ui::write (g, "Fill style", styleCaption.toFloat(), ui::bold (14), ui::lilac, juce::Justification::centred);
    }

    void resized() override
    {
        const int gap = getWidth() < 650 ? 4 : 8;
        auto area = getLocalBounds().reduced (gap, 6);
        const int height = juce::jlimit (30, 52, (area.getHeight() - 46) / 2);
        auto bottom = area.removeFromBottom (height);
        auto top = area.removeFromTop (height + 21);
        const int cell = (top.getWidth() + gap) / 4;
        for (auto* control : { &silence, &fill, &intensity, &complexity })
        {
            control->setBounds (top.removeFromLeft (cell - gap));
            top.removeFromLeft (gap);
        }

        const int available = bottom.getWidth() - 4 * gap;
        const int styleWidth = available * 28 / 100;
        style.setBounds (bottom.removeFromLeft (styleWidth));
        styleCaption = style.getBounds().translated (0, -20).withHeight (20);
        bottom.removeFromLeft (gap);
        regenerate.setBounds (bottom.removeFromLeft (available * 20 / 100));
        bottom.removeFromLeft (gap);
        lock.setBounds (bottom.removeFromLeft (available * 13 / 100));
        bottom.removeFromLeft (gap);
        crash.setBounds (bottom.removeFromLeft (available * 22 / 100));
        crash.set (crash.on, crash.getWidth() < 220 ? "Crash" : "Crash on landing");
        crash.setTitle ("Crash on landing");
        bottom.removeFromLeft (gap);
        preview.setBounds (bottom);
        for (auto* action : { &style, &regenerate, &lock, &crash, &preview })
            action->size = getWidth() < 650 ? 13.0f : 15.0f;
    }

private:
    struct Stepper : juce::Component
    {
        explicit Stepper (juce::String title) : caption (std::move (title))
        {
            setTitle (caption);
            addAndMakeVisible (less);
            addAndMakeVisible (more);
            less.setTitle ("Decrease " + caption);
            more.setTitle ("Increase " + caption);
            less.onTap = [this] { if (adjust) adjust (-1); };
            more.onTap = [this] { if (adjust) adjust (1); };
        }

        void update (const juce::String& text, bool canDecrease, bool canIncrease)
        {
            if (value != text) { value = text; repaint(); }
            less.setEnabled (canDecrease);
            more.setEnabled (canIncrease);
        }

        void resized() override
        {
            auto row = getLocalBounds().withTrimmedTop (21);
            const int width = std::min (row.getHeight(), row.getWidth() / 4);
            less.setBounds (row.removeFromLeft (width));
            more.setBounds (row.removeFromRight (width));
            readout = row;
        }

        void paint (juce::Graphics& g) override
        {
            ui::write (g, caption, getLocalBounds().removeFromTop (21).toFloat(),
                       ui::bold (14), ui::lilac, juce::Justification::centred);
            g.setColour (ui::ink);
            g.fillRect (readout.reduced (0, 1));
            g.setColour (ui::text);
            g.setFont (ui::bold (getWidth() < 160 ? 13.0f : 16.0f));
            g.drawFittedText (value, readout.reduced (2, 0), juce::Justification::centred, 1);
        }

        std::function<void (int)> adjust;
        ui::Button less { "-" }, more { "+" };
        juce::String caption, value;
        juce::Rectangle<int> readout;
    };

    juce::String duration (int units) const
    {
        if (units == 0) return "0";
        if (units % 24 == 0) return juce::String (units / 24) + (units == 24 ? " bar" : " bars");
        if (units % step != 0) return juce::String (units) + "/24 bar";
        if (compound) return juce::String (units / step) + (units == step ? " eighth" : " eighths");
        const int beat = step * 2;
        return juce::String (units / (double) beat, units % beat == 0 ? 0 : 1) + (units == beat ? " beat" : " beats");
    }

    void apply (const Change& change)
    {
        if (edit) edit (change);
    }

    void chooseStyle()
    {
        juce::PopupMenu menu;
        for (int i = 0; i < 19; ++i)
        {
            if (i == 10) menu.addColumnBreak();
            menu.addItem (i + 1, styles[i], true, i == styleIndex);
        }
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&style).withParentComponent (getTopLevelComponent()),
            [safe = juce::Component::SafePointer<TransitionPanel> (this)] (int id)
            {
                if (safe && safe->isShowing() && id > 0)
                    safe->apply ([id] (drm::Section& s) { s.fillStyle = id - 1; });
            });
    }

    static constexpr const char* styles[] = {
        "Auto", "Single pickup", "Double pickup", "Snare to toms", "Descending", "Ascending",
        "Alternating", "Flams", "Drags", "Doubles", "Triplets", "Sextuplets", "Kick combo",
        "Snare build", "Cymbal accent", "Stop time", "Double kick", "Open hat", "Break"
    };
    int step = 3, styleIndex = 0;
    bool compound = false;
    Stepper silence { "Silence" }, fill { "Fill length" }, intensity { "Intensity" }, complexity { "Complexity" };
    ui::Button style { "Auto" }, regenerate { "Regenerate" }, lock { "Lock" }, crash { "Crash on landing" };
    ui::Button preview { "Preview", ui::Button::Solid };
    juce::Rectangle<int> styleCaption;
};
