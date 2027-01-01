#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>

// AutoRider — автомат выравнивания громкости.
// Архитектура: feed-forward. Детектор меряет ВХОД, гейн вычисляется
// как (Target - вход) и применяется сразу. Выход в измерении не участвует.
class AutoRiderAudioProcessor : public juce::AudioProcessor
{
public:
    AutoRiderAudioProcessor();
    ~AutoRiderAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "AutoRider"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Доступ редактора: параметры и метры (дБ RMS)
    juce::AudioProcessorValueTreeState apvts;
    std::array<std::atomic<float>, 2> inMeterDb  { { -100.0f, -100.0f } };
    std::array<std::atomic<float>, 2> outMeterDb { { -100.0f, -100.0f } };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // указатели на параметры
    std::atomic<float>* speedParam         = nullptr;
    std::atomic<float>* targetParam        = nullptr;
    std::atomic<float>* rmsWindowParam     = nullptr;
    std::atomic<float>* gateThresholdParam = nullptr;
    std::atomic<float>* gateHoldParam      = nullptr;
    std::atomic<float>* outputParam        = nullptr;
    std::atomic<float>* gateEnabledParam   = nullptr;
    std::atomic<float>* linkEnabledParam   = nullptr;

    // состояние DSP
    double sampleRate = 44100.0;
    std::array<double, 2> inRmsSq    { { 0.0, 0.0 } };
    std::array<double, 2> gainDb     { { 0.0, 0.0 } };
    std::array<int, 2>    gateHoldLeft { { 0, 0 } };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoRiderAudioProcessor)
};
