// A tiny synthesised kit, used only by the standalone app so grooves can be heard
// without a sampler. Inside a DAW, DRMR is MIDI only.
#pragma once
#include "../engine/Types.h"
#include <atomic>
#include <juce_audio_basics/juce_audio_basics.h>

class PreviewKit
{
public:
    void prepare (double sampleRate);
    void hit (int voice, int velocity, int sample);
    void allNotesOff();   // panic: silence every ringing sound (consumed by render(), audio thread)
    void beginSegment (bool controllerStop);
    void render (juce::AudioBuffer<float>&, int start, int count);
private:
    struct Ring { int voice = -1, pos = 0, delay = 0; float gain = 0, fade = 1; int chokeAt = -1; };
    std::array<std::vector<float>, drm::NumVoices> sounds;
    std::array<Ring, 40> rings;
    int nextRing = 0;
    float chokeGain = 1;
    std::atomic<bool> choke { false };
};
