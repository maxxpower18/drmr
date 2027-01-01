#pragma once
#include "MidiDrag.h"
#include "Processor.h"
#include "Widgets.h"
#include <juce_gui_basics/juce_gui_basics.h>

class DrmrEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DrmrEditor (DrmrProcessor&);
    ~DrmrEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;   // external-keyboard shortcuts, editor-focused only

    struct Page;            // everything, laid out in design units and scaled to whatever the host gives us
private:
    void timerCallback() override;
    std::unique_ptr<Page> page;
    juce::ComponentBoundsConstrainer limits;
    int seenState = 0;
};
