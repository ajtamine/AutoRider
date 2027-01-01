#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

// Диагностика: 1 = плагин просто копирует вход в выход (с ручкой Output),
// контур выключен, метры живут. 0 = обычная работа.
#define AUTORIDER_PASSTHROUGH 0

AutoRiderAudioProcessor::AutoRiderAudioProcessor()
    : AudioProcessor (BusesProperties()
          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    speedParam         = apvts.getRawParameterValue ("speed");
    targetParam        = apvts.getRawParameterValue ("target");
    rmsWindowParam     = apvts.getRawParameterValue ("rmsWindow");
    gateThresholdParam = apvts.getRawParameterValue ("gateThreshold");
    gateHoldParam      = apvts.getRawParameterValue ("gateHold");
    outputParam        = apvts.getRawParameterValue ("output");
    gateEnabledParam   = apvts.getRawParameterValue ("gateEnabled");
    linkEnabledParam   = apvts.getRawParameterValue ("linkEnabled");
}

juce::AudioProcessorValueTreeState::ParameterLayout AutoRiderAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "speed", 1 }, "Speed (ms)",
        juce::NormalisableRange<float> (1.0f, 1000.0f, 0.1f, 0.35f), 300.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "target", 1 }, "Target (dB)",
        juce::NormalisableRange<float> (-40.0f, 0.0f, 0.1f), -6.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "rmsWindow", 1 }, "RMS Window (ms)",
        juce::NormalisableRange<float> (50.0f, 2000.0f, 1.0f, 0.35f), 300.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "gateThreshold", 1 }, "Gate Thr (dB)",
        juce::NormalisableRange<float> (-80.0f, -20.0f, 0.1f), -60.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "gateHold", 1 }, "Gate Hold (ms)",
        juce::NormalisableRange<float> (0.0f, 2000.0f, 1.0f, 0.35f), 300.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "output", 1 }, "Output (dB)",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "gateEnabled", 1 }, "Gate", true));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "linkEnabled", 1 }, "Link", true));

    return layout;
}

bool AutoRiderAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void AutoRiderAudioProcessor::prepareToPlay (double newSampleRate, int)
{
    sampleRate = newSampleRate;
    for (int ch = 0; ch < 2; ++ch)
    {
        inRmsSq[ch] = 0.0;
        gainDb[ch]  = 0.0;
        gateHoldLeft[ch] = 0;
        inMeterDb[ch].store (-100.0f);
        outMeterDb[ch].store (-100.0f);
    }
}

void AutoRiderAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::MemoryOutputStream stream (destData, false);
    apvts.state.writeToStream (stream);
}

void AutoRiderAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto tree = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (tree.isValid())
        apvts.replaceState (juce::ValueTree (tree));
}

void AutoRiderAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int totalNumInputChannels  = getTotalNumInputChannels();
    const int totalNumOutputChannels = getTotalNumOutputChannels();

    for (int ch = totalNumInputChannels; ch < totalNumOutputChannels; ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    const int numChannels = juce::jlimit (1, 2, totalNumInputChannels);
    const int numSamples  = buffer.getNumSamples();
    if (numSamples <= 0) return;

    float* ptrs[2] = { buffer.getWritePointer (0),
                       numChannels > 1 ? buffer.getWritePointer (1) : buffer.getWritePointer (0) };

    // === Метры входа: RMS по блоку до обработки ===
    const double meterAlpha = 0.7;
    for (int ch = 0; ch < numChannels; ++ch)
    {
        double sum = 0.0;
        for (int i = 0; i < numSamples; ++i) { const double x = ptrs[ch][i]; sum += x * x; }
        const double blockDb  = 10.0 * std::log10 (sum / numSamples + 1.0e-12);
        const double smoothed = inMeterDb[ch].load() * meterAlpha + blockDb * (1.0 - meterAlpha);
        inMeterDb[ch].store ((float) juce::jlimit (-100.0, 6.0, smoothed));
    }

#if AUTORIDER_PASSTHROUGH
    // Проходняк: только ручка Output
    const double outLinPt = juce::Decibels::decibelsToGain ((double) outputParam->load());
    for (int ch = 0; ch < numChannels; ++ch)
        for (int i = 0; i < numSamples; ++i)
            ptrs[ch][i] = (float) ((double) ptrs[ch][i] * outLinPt);
#else
    const double rmsAlpha    = 1.0 - std::exp (-1.0 / juce::jmax (1.0, (double) rmsWindowParam->load() * 0.001 * sampleRate));
    const double gainAlpha   = 1.0 - std::exp (-1.0 / juce::jmax (1.0, (double) speedParam->load() * 0.001 * sampleRate));
    const double targetDb    = (double) targetParam->load();
    const double gateThrDb   = (double) gateThresholdParam->load();
    const int    gateHoldSmp = (int) ((double) gateHoldParam->load() * 0.001 * sampleRate);
    const double outGainLin  = juce::Decibels::decibelsToGain ((double) outputParam->load());
    const bool   gateEnabled = gateEnabledParam->load() > 0.5f;
    const bool   linked      = linkEnabledParam->load() > 0.5f;

    double rmsSq[2]    = { inRmsSq[0], inRmsSq[1] };
    double gDb[2]      = { gainDb[0], gainDb[1] };
    int    holdLeft[2] = { gateHoldLeft[0], gateHoldLeft[1] };

    for (int i = 0; i < numSamples; ++i)
    {
        // сглаженное RMS по каждому каналу
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const double x = (double) ptrs[ch][i];
            rmsSq[ch] += rmsAlpha * (x * x - rmsSq[ch]);
        }

        // гейн по каждому каналу: feed-forward — цель минус измеренный вход
        for (int ch = 0; ch < numChannels; ++ch)
        {
            double levelDb;
            if (linked && numChannels > 1)
                levelDb = 10.0 * std::log10 (0.5 * (rmsSq[0] + rmsSq[1]) + 1.0e-12);
            else
                levelDb = 10.0 * std::log10 (rmsSq[ch] + 1.0e-12);

            double desiredDb;
            if (! gateEnabled || levelDb >= gateThrDb)
            {
                holdLeft[ch] = gateHoldSmp;
                desiredDb = juce::jlimit (-50.0, 50.0, targetDb - levelDb);
            }
            else if (holdLeft[ch] > 0)
            {
                --holdLeft[ch];
                desiredDb = gDb[ch]; // гейт: держим гейн в течение hold
            }
            else
            {
                desiredDb = 0.0;     // после hold плавно возвращаемся к нейтрали
            }

            gDb[ch] += gainAlpha * (desiredDb - gDb[ch]);
            const double g = juce::Decibels::decibelsToGain (gDb[ch]) * outGainLin;
            ptrs[ch][i] = (float) ((double) ptrs[ch][i] * g);
        }
    }

    for (int ch = 0; ch < numChannels; ++ch)
    {
        inRmsSq[ch]      = rmsSq[ch];
        gainDb[ch]       = gDb[ch];
        gateHoldLeft[ch] = holdLeft[ch];
    }
#endif

    // === Метры выхода: RMS по блоку после обработки ===
    for (int ch = 0; ch < numChannels; ++ch)
    {
        double sum = 0.0;
        for (int i = 0; i < numSamples; ++i) { const double y = ptrs[ch][i]; sum += y * y; }
        const double blockDb  = 10.0 * std::log10 (sum / numSamples + 1.0e-12);
        const double smoothed = outMeterDb[ch].load() * meterAlpha + blockDb * (1.0 - meterAlpha);
        outMeterDb[ch].store ((float) juce::jlimit (-100.0, 6.0, smoothed));
    }
}

juce::AudioProcessorEditor* AutoRiderAudioProcessor::createEditor()
{
    return new AutoRiderAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AutoRiderAudioProcessor();
}
