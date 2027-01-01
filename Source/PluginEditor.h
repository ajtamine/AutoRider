#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

class AutoRiderAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      private juce::Timer
{
public:
    explicit AutoRiderAudioProcessorEditor (AutoRiderAudioProcessor&);
    ~AutoRiderAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    AutoRiderAudioProcessor& processorRef;

    juce::Slider speedSlider, targetSlider, rmsWindowSlider;
    juce::Slider gateThresholdSlider, gateHoldSlider, outputSlider;
    juce::Label  speedLabel, targetLabel, rmsWindowLabel;
    juce::Label  gateThresholdLabel, gateHoldLabel, outputLabel;
    juce::ToggleButton gateButton, linkButton;

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAtt> speedAtt, targetAtt, rmsWindowAtt;
    std::unique_ptr<SliderAtt> gateThresholdAtt, gateHoldAtt, outputAtt;
    std::unique_ptr<ButtonAtt> gateAtt, linkAtt;

    juce::Rectangle<float> inMeterBounds, outMeterBounds;

    void drawMeter (juce::Graphics& g, juce::Rectangle<float> area,
                    const juce::String& caption, float db);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoRiderAudioProcessorEditor)
};
