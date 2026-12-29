#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

class AutoRiderAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      private juce::Timer
{
public:
    explicit AutoRiderAudioProcessorEditor (AutoRiderAudioProcessor&);
    ~AutoRiderAudioProcessorEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    AutoRiderAudioProcessor& procRef;

    juce::Slider attackSlider, releaseSlider, thrSlider, holdSlider, outGainSlider;
    juce::Label  attackLabel, releaseLabel, thrLabel, holdLabel, outGainLabel;

    juce::ToggleButton gateButton, linkButton;
    juce::Label        loopLabel, gainReadout;

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAtt> attackAtt, releaseAtt, thrAtt, holdAtt, outGainAtt;
    std::unique_ptr<ButtonAtt> gateAtt, linkAtt;

    // сглаженные для отрисовки значения телеметрии
    float gainDisp = 0.0f, inDisp = -90.0f, outDispL = -90.0f, outDispR = -90.0f;
    bool  gateDisp = true;

    static constexpr float minGainDb = -24.0f;
    static constexpr float maxGainDb = 24.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoRiderAudioProcessorEditor)
};
