#include "PluginProcessor.h"
#include "PluginEditor.h"

AutoRiderAudioProcessor::AutoRiderAudioProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    speedParam     = apvts.getRawParameterValue ("attack");     // ID оставлен для совместимости
    targetParam    = apvts.getRawParameterValue ("target");
    rmsWindowParam = apvts.getRawParameterValue ("rmsWindow");
    gateThrParam   = apvts.getRawParameterValue ("gateThr");
    gateHoldParam  = apvts.getRawParameterValue ("gateHold");
    outGainParam   = apvts.getRawParameterValue ("outGain");
    gateOnParam    = apvts.getRawParameterValue ("gateOn");
    linkParam      = apvts.getRawParameterValue ("link");
}

juce::AudioProcessorValueTreeState::ParameterLayout
AutoRiderAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    // Единая ручка скорости: и подъём, и спад фейдера
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "attack", "Speed (ms)",
        juce::NormalisableRange<float> (150.0f, 2000.0f, 1.0f, 0.3f), 300.0f));

    // Целевой уровень петли (дБ RMS)
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "target", "Target (dB)",
        juce::NormalisableRange<float> (-40.0f, 0.0f, 0.1f), -6.0f));

    // Окно RMS-детектора петли
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "rmsWindow", "RMS Window (ms)",
        juce::NormalisableRange<float> (50.0f, 2000.0f, 1.0f, 0.3f), 300.0f));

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
    // быстрое ухо гейта ~50 мс; окно RMS задаётся ручкой (пересчитывается в processBlock)
    aGate = 1.0 - std::exp (-1.0 / (0.05 * sampleRate));
    aRms  = 1.0 - std::exp (-1.0 / (0.30 * sampleRate));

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
                                        double speedSec, double holdSec, double targetDb)
{
    if (cs.gateOpen)
    {
        // 1) желаемый сдвиг громкости с ограничением диапазона.
        //    levelDb — уровень ВХОДА, поэтому desired — полный, а не половинный
        //    сдвиг: в feed-forward схеме гейн в измерение не входит дважды.
        const double desired = juce::jlimit (maxDownDb, maxUpDb, targetDb - levelDb);
        const double err = desired - cs.gainDb;

        // 2) движение пропорционально ошибке, но не быстрее потолка
        //    (потолок задаёт ручка Speed: дБ/с = 10 / сек)
        const double maxRate  = 10.0 / speedSec;                 // дБ/с
        const double propRate = std::abs (err) / (propFactor * speedSec);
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
    const double speedMs    = (double) speedParam->load();
    const double speedSec   = juce::jmax (0.02, speedMs / 1000.0);
    const double targetDb   = (double) targetParam->load();
    const double windowSec  = juce::jmax (0.01, (double) rmsWindowParam->load() / 1000.0);
    const double outGainDb  = (double) outGainParam->load();
    const double dt = 1.0 / sampleRate;

    // коэффициент RMS пересчитываем каждый блок — ручку окна можно крутить на лету
    aRms = 1.0 - std::exp (-1.0 / (windowSec * sampleRate));

    float* ptr[2] = { buffer.getWritePointer (0),
                      numCh > 1 ? buffer.getWritePointer (1) : nullptr };

    for (int i = 0; i < n; ++i)
    {
        const float x[2] = { ptr[0][i], numCh > 1 ? ptr[1][i] : ptr[0][i] };

        // --- 1. Уши на входе: быстрый конверт для гейта + RMS для петли и метра ---
        for (int ch = 0; ch < 2; ++ch)
        {
            st[ch].envSq   += (1.0 - aGate) * ((double) x[ch] * x[ch] - st[ch].envSq);
            st[ch].inRmsSq += (1.0 - aRms)  * ((double) x[ch] * x[ch] - st[ch].inRmsSq);
        }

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

            // --- 2. Детектор петли слушает ВХОД (inRmsSq, то же окно RMS) ---
            //     Feed-forward: гейн считается от входного уровня, поэтому
            //     коррекция выходит полной, а не половинной, как в петле
            //     с детектором на выходе.
            //     Выходной RMS ниже считаем только для метра OUT.
            const double inDb = juce::jmax (gainToDb (st[0].inRmsSq),
                                            gainToDb (st[1].inRmsSq));

            // --- 3. Движение общего фейдера ---
            moveGain (st[0], inDb, dt, speedSec, holdSec, targetDb);

            // --- 4. Один и тот же гейн на оба канала (панорама не плывёт) ---
            const double gTot = dbToGain (st[0].gainDb + outGainDb);
            ptr[0][i] = (float) ((double) x[0] * gTot);
            if (numCh > 1) ptr[1][i] = (float) ((double) x[1] * gTot);

            // метр OUT: честный выходной RMS (после фейдера, до Output Gain)
            const double g = dbToGain (st[0].gainDb);
            for (int ch = 0; ch < 2; ++ch)
            {
                const double y2 = (double) x[ch] * x[ch] * g * g;
                st[ch].rmsSq += (1.0 - aRms) * (y2 - st[ch].rmsSq);
            }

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

                moveGain (st[ch], gainToDb (st[ch].inRmsSq), dt, speedSec, holdSec, targetDb);

                ptr[ch][i] = (float) ((double) x[ch] * dbToGain (st[ch].gainDb + outGainDb));

                // метр OUT: честный выходной RMS (после фейдера, до Output Gain)
                const double g  = dbToGain (st[ch].gainDb);
                st[ch].rmsSq += (1.0 - aRms) * ((double) x[ch] * (double) x[ch] * g * g - st[ch].rmsSq);
            }
        }
    }

    // --- Телеметрия для интерфейса: всё в RMS ---
    for (int ch = 0; ch < 2; ++ch)
    {
        gainDbNow[ch].store     ((float) st[ch].gainDb);
        inLevelDbNow[ch].store  ((float) gainToDb (st[ch].inRmsSq));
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
    if (auto xml = getXmlFromBinary (data, int (sizeInBytes)))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AutoRiderAudioProcessor();
}
