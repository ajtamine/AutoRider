#include "PluginProcessor.h"
#include "PluginEditor.h"

AutoRiderAudioProcessor::AutoRiderAudioProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    attackParam   = apvts.getRawParameterValue ("attack");
    releaseParam  = apvts.getRawParameterValue ("release");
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
        "attack", "Attack (s/10 dB)",
        juce::NormalisableRange<float> (2.0f, 30.0f, 0.1f, 0.5f), 12.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "release", "Release (s/10 dB)",
        juce::NormalisableRange<float> (2.0f, 30.0f, 0.1f, 0.5f), 6.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "gateThr", "Gate Threshold (dB)",
        juce::NormalisableRange<float> (-80.0f, -20.0f, 0.1f), -50.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "gateHold", "Gate Hold (s)",
        juce::NormalisableRange<float> (0.5f, 10.0f, 0.1f), 2.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        "gateOn", "Gate", true));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        "link", "Link Channels", true));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "outGain", "Output Gain (dB)",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f));

    return layout;
}

void AutoRiderAudioProcessor::prepareToPlay (double sr, int /*samplesPerBlock*/)
{
    sampleRate = juce::jmax (8000.0, sr);
    // быстрая огибающая гейта ~50 мс, медленный RMS ~1.75 с
    aGate = 1.0 - std::exp (-1.0 / (0.05 * sampleRate));
    aRms  = 1.0 - std::exp (-1.0 / (1.75 * sampleRate));

    for (auto& s : st)
        s = ChannelState();

    // Измеритель работает всегда — при обходе bypass гейн не прыгнет.
}

bool AutoRiderAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::mono()
                      || in == juce::AudioChannelSet::stereo());
}

void AutoRiderAudioProcessor::moveGain (ChannelState& cs, double levelDb, double dt,
                                        double attackSec, double releaseSec, double holdSec)
{
    if (cs.gateOpen)
    {
        // 1) желаемый сдвиг громкости с зашитым диапазоном
        const double desired = juce::jlimit (maxDownDb, maxUpDb, targetDb - levelDb);
        const double err = desired - cs.gainDb;

        // 2) движение пропорционально ошибке, но не быстрее потолка
        //    (потолок задаёт ручка Attack/Release: дБ/с = 10 / сек)
        const double timeSec  = (err > 0.0) ? attackSec : releaseSec;
        const double maxRate  = 10.0 / timeSec;                 // дБ/с
        const double propRate = std::abs (err) / (propFactor * timeSec);
        const double rate     = juce::jmin (maxRate, propRate);

        cs.gainDb += juce::jlimit (-rate * dt, rate * dt, err);
        cs.holdSec = 0.0;
    }
    else
    {
        // Гейт закрыт: интегратор на паузе (hold), затем плавный спад к 0 дБ и не ниже
        if (cs.holdSec < holdSec)
            cs.holdSec += dt;
        else
            cs.gainDb = juce::jmax (0.0, cs.gainDb - gateDecayDbPerSec * dt);
    }
}

void AutoRiderAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int n = buffer.getNumSamples();
    const int numCh = juce::jmin (2, buffer.getNumChannels());
    if (n <= 0 || numCh == 0)
        return;

    const bool   linked     = linkParam->load() > 0.5f;
    const bool   gateOn     = gateOnParam->load() > 0.5f;
    const double thrClose   = (double) gateThrParam->load();     // закрытие
    const double thrOpen    = thrClose + gateHystDb;              // открытие
    const double holdSec    = (double) gateHoldParam->load();
    const double attackSec  = (double) attackParam->load();
    const double releaseSec = (double) releaseParam->load();
    const double outGainDb  = (double) outGainParam->load();
    const double dt = 1.0 / sampleRate;

    float* ptr[2] = { buffer.getWritePointer (0),
                      numCh > 1 ? buffer.getWritePointer (1) : nullptr };

    for (int i = 0; i < n; ++i)
    {
        const float x[2] = { ptr[0][i], numCh > 1 ? ptr[1][i] : ptr[0][i] };

        // --- 1. Гейт: быстрый конверт по СЫРОМУ ВХОДУ (независим от петли) ---
        for (int ch = 0; ch < 2; ++ch)
            st[ch].envSq += (1.0 - aGate) * ((double) x[ch] * x[ch] - st[ch].envSq);

        auto gateStep = [&] (ChannelState& cs, double inDb)
        {
            if (! gateOn) { cs.gateOpen = true; return; }
            if (inDb >= thrOpen)       cs.gateOpen = true;
            else if (inDb < thrClose)  cs.gateOpen = false;
            // между порогами — гистерезис, состояние не меняется
        };

        if (linked)
        {
            // Гейт видит максимум двух входов: молчат оба — тишина настоящая
            const double inMax = juce::jmax (gainToDb (st[0].envSq), gainToDb (st[1].envSq));
            gateStep (st[0], inMax);

            // --- 2. Детектор RMS слушает выход ПОСЛЕ автофейдера, ДО Output Gain ---
            const double g = dbToGain (st[0].gainDb);
            for (int ch = 0; ch < 2; ++ch)
            {
                const double y2 = (double) x[ch] * x[ch] * g * g;
                st[ch].rmsSq += (1.0 - aRms) * (y2 - st[ch].rmsSq);
            }
            const double outDb = juce::jmax (gainToDb (st[0].rmsSq), gainToDb (st[1].rmsSq));

            // --- 3. Движение общего фейдера ---
            moveGain (st[0], outDb, dt, attackSec, releaseSec, holdSec);

            // --- 4. Один и тот же гейн на оба канала (панорама не плывёт) ---
            const double gTot = dbToGain (st[0].gainDb + outGainDb);
            ptr[0][i] = (float) ((double) x[0] * gTot);
            if (numCh > 1) ptr[1][i] = (float) ((double) x[1] * gTot);

            st[1].gainDb   = st[0].gainDb;
            st[1].gateOpen = st[0].gateOpen;
            st[1].holdSec  = st[0].holdSec;
        }
        else
        {
            // Независимые контуры: у каждого канала свой гейт, интегратор и гейн
            for (int ch = 0; ch < numCh; ++ch)
            {
                gateStep (st[ch], gainToDb (st[ch].envSq));

                const double g  = dbToGain (st[ch].gainDb);
                const double y  = (double) x[ch] * g;
                st[ch].rmsSq += (1.0 - aRms) * (y * y - st[ch].rmsSq);

                moveGain (st[ch], gainToDb (st[ch].rmsSq), dt, attackSec, releaseSec, holdSec);

                ptr[ch][i] = (float) ((double) x[ch] * dbToGain (st[ch].gainDb + outGainDb));
            }
        }
    }

    // --- Телеметрия для интерфейса ---
    for (int ch = 0; ch < 2; ++ch)
    {
        gainDbNow[ch].store     ((float) st[ch].gainDb);
        inLevelDbNow[ch].store  ((float) gainToDb (st[ch].envSq));
        outLevelDbNow[ch].store ((float) (gainToDb (st[ch].rmsSq) + outGainDb));
    }
    gateOpenNow.store (linked ? st[0].gateOpen : st[numCh - 1].gateOpen);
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
