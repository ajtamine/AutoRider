#include "PluginProcessor.h"
#include "PluginEditor.h"

AutoRiderAudioProcessor::AutoRiderAudioProcessor()
    : apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    attackParam   = apvts.getRawParameterValue ("attack");
    releaseParam  = attackParam;                    // единая ручка Speed
    targetParam   = apvts.getRawParameterValue ("target");
    rmsWinParam   = apvts.getRawParameterValue ("rmsWindow");
    gateThrParam  = apvts.getRawParameterValue ("gateThr");
    gateHoldParam = apvts.getRawParameterValue ("gateHold");
    outGainParam  = apvts.getRawParameterValue ("outGain");
    gateOnParam   = apvts.getRawParameterValue ("gateOn");
    linkParam     = apvts.getRawParameterValue ("link");
}

juce::AudioProcessorValueTreeState::ParameterLayout
AutoRiderAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "attack", "Speed (ms)",
        juce::NormalisableRange<float> (150.0f, 2000.0f, 1.0f, 0.3f), 300.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "target", "Target (dB)",
        juce::NormalisableRange<float> (-40.0f, 0.0f, 0.1f), -6.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "rmsWindow", "RMS Window (ms)",
        juce::NormalisableRange<float> (50.0f, 2000.0f, 1.0f, 0.3f), 300.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "gateThr", "Gate Threshold (dB)",
        juce::NormalisableRange<float> (-80.0f, 0.0f, 0.1f), -40.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "gateHold", "Gate Hold (s)",
        juce::NormalisableRange<float> (0.0f, 10.0f, 0.05f), 2.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "outGain", "Output Gain (dB)",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> ("gateOn", "Gate", true));
    layout.add (std::make_unique<juce::AudioParameterBool> ("link",  "Link", true));

    return layout;
}

void AutoRiderAudioProcessor::prepareToPlay (double newRate, int)
{
    sampleRate = newRate;
    // ухо гейта ~50 мс — быстрое, чтобы ловить атаки
    aGate = 1.0 - std::exp (-1.0 / (0.05 * sampleRate));

    for (auto& cs : st)
    {
        cs.envSq = 0.0;
        cs.rmsSq = 0.0;
        cs.gainDb = 0.0;
        cs.gateOpen = true;
        cs.holdSec = 0.0;
    }
}

bool AutoRiderAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    return in == juce::AudioChannelSet::mono()
        || in == juce::AudioChannelSet::stereo();
}

void AutoRiderAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                            juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numCh = juce::jmin (2, buffer.getNumChannels());
    if (numCh == 0 || buffer.getNumSamples() == 0) return;

    const int    n         = buffer.getNumSamples();
    const double dt        = (double) n / sampleRate;
    const float  speedMs   = attackParam->load();
    const float  targetF   = targetParam->load();
    const float  winMs     = rmsWinParam->load();
    const float  gateThr   = gateThrParam->load();
    const float  gateHold  = gateHoldParam->load();
    const float  outGainDb = outGainParam->load();
    const bool   gateOn    = gateOnParam->load()  > 0.5f;
    const bool   link      = linkParam->load()    > 0.5f;

    // коэффициент RMS-окна пересчитываем каждый блок — окно крутится на лету
    const double aRms = 1.0 - std::exp (-1.0 / (0.001 * (double) winMs * sampleRate));
    const double speedSec  = 0.001 * (double) speedMs;
    const double outGainLin = dbToGain ((double) outGainDb);
    const double targetDbLive = (double) targetF;

    // --- детекция на ВХОДЕ (feed-forward) ---
    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* x = buffer.getReadPointer (ch);
        ChannelState& cs = st[ch];

        double sumSq = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double s = (double) x[i];
            sumSq += s * s;
        }
        const double meanSq = sumSq / (double) n;
        cs.rmsSq += aRms  * (meanSq - cs.rmsSq);
        cs.envSq += aGate * (meanSq - cs.envSq);
    }

    // --- гейт (ухо — быстрый конверт входа, с LINK берём максимум) ---
    double gateEarDb = gainToDb (st[0].envSq);
    if (link && numCh > 1)
        gateEarDb = juce::jmax (gateEarDb, gainToDb (st[1].envSq));

    for (int ch = 0; ch < numCh; ++ch)
    {
        ChannelState& cs = st[ch];

        if (! gateOn)
        {
            cs.gateOpen = true;
        }
        else if (gateEarDb >= (double) gateThr)
        {
            cs.gateOpen = true;
            cs.holdSec  = (double) gateHold;
        }
        else if (cs.gateOpen && gateEarDb < (double) gateThr - gateHystDb)
        {
            cs.gateOpen = false;
            cs.holdSec  = (double) gateHold;
        }
    }

    // --- гейн: feed-forward, вычисляется из входа и применяется сразу ---
    for (int ch = 0; ch < numCh; ++ch)
    {
        ChannelState& cs = st[ch];
        const double levelDb = gainToDb (cs.rmsSq);   // RMS входа
        const double desired = juce::jlimit (maxDownDb, maxUpDb, targetDbLive - levelDb);

        if (cs.gateOpen)
        {
            const double alpha = 1.0 - std::exp (-dt / juce::jmax (1.0e-4, speedSec));
            cs.gainDb += alpha * (desired - cs.gainDb);
        }
        else
        {
            if (cs.holdSec > 0.0)
            {
                cs.holdSec -= dt;                     // держим гейн в паузе
            }
            else if (cs.gainDb > 0.0)
            {
                cs.gainDb = juce::jmax (0.0, cs.gainDb - gateDecayDbPerSec * dt);
            }
        }
    }

    // --- применяем гейн + Output Gain ---
    for (int ch = 0; ch < numCh; ++ch)
    {
        float* y = buffer.getWritePointer (ch);
        const float g = (float) dbToGain (st[ch].gainDb) * (float) outGainLin;
        for (int i = 0; i < n; ++i)
            y[i] *= g;
    }

    // --- метры: OUT = RMS после фейдера, до Output Gain (та же величина, что в контуре) ---
    for (int ch = 0; ch < numCh; ++ch)
    {
        const double outDb = gainToDb (st[ch].rmsSq) + st[ch].gainDb;

        inLevelDbNow[ch].store  ((float) gainToDb (st[ch].rmsSq));
        outLevelDbNow[ch].store ((float) outDb);
        gainDbNow[ch].store     ((float) st[ch].gainDb);
    }
    gateOpenNow.store (st[0].gateOpen);
}

juce::AudioProcessorEditor* AutoRiderAudioProcessor::createEditor()
{
    return new AutoRiderAudioProcessorEditor (*this);
}

void AutoRiderAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void AutoRiderAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AutoRiderAudioProcessor();
}
