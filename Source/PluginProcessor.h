#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <cmath>
#include <atomic>

// ============================================================
//  AutoRider — автофейдер с обратной связью (не компрессор!)
//
//  Архитектура:
//   * Гейт — контрольный, слушает ВХОД, разрывает цепь управления.
//     Аудио через плагин идёт всегда.
//   * Детектор RMS слушает выход ПОСЛЕ автофейдера и ДО Output Gain
//     — поэтому ручка Output Gain не входит в петлю.
//   * Окно RMS — ручка RMS Window (50–2000 мс, по умолчанию 300).
//   * Целевой уровень — ручка Target (dB), по умолчанию −6 дБ RMS.
//   * Единая ручка Speed (ms) задаёт и подъём, и спад фейдера
//     (150–2000 мс, по умолчанию 300).
//   * Интегратор: при разомкнутом гейте сначала hold, затем
//     плавный спад гейна к 0 дБ. Буст в тишине невозможен.
//   * Движение фейдера пропорционально ошибке с потолком скорости.
//   * Диапазон: +50 дБ вверх / −50 дБ вниз.
//   * LINK: один гейт/интегратор/гейн на стереопару.
// ============================================================

class AutoRiderAudioProcessor : public juce::AudioProcessor
{
public:
    AutoRiderAudioProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                        { return true; }
    const juce::String getName() const override            { return "AutoRider"; }
    bool acceptsMidi() const override                      { return false; }
    bool producesMidi() const override                     { return false; }
    bool isMidiEffect() const override                     { return false; }
    double getTailLengthSeconds() const override           { return 0.0; }
    int getNumPrograms() override                          { return 1; }
    int getCurrentProgram() override                       { return 0; }
    void setCurrentProgram (int) override                  {}
    const juce::String getProgramName (int) override       { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // Телеметрия для интерфейса (запись из аудиопотока — только атомики)
    std::atomic<float> gainDbNow[2]     { { 0.0f }, { 0.0f } };
    std::atomic<float> inLevelDbNow[2]  { { -90.0f }, { -90.0f } };
    std::atomic<float> outLevelDbNow[2] { { -90.0f }, { -90.0f } };
    std::atomic<bool>  gateOpenNow      { true };

private:
    struct ChannelState
    {
        double envSq   = 0.0;   // быстрый конверт (~50 мс) — ухо гейта, вход
        double inRmsSq = 0.0;   // RMS входа — для метра IN
        double rmsSq   = 0.0;   // RMS выхода — ухо петли
        double gainDb  = 0.0;   // текущее положение "фейдера"
        bool   gateOpen = true;
        double holdSec = 0.0;
    };

    void moveGain (ChannelState& cs, double levelDb, double dt,
                   double speedSec, double holdSec, double targetDb);

    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    std::atomic<float>* speedParam     = nullptr;  // ID "attack" — сохранённые проекты переедут
    std::atomic<float>* targetParam    = nullptr;
    std::atomic<float>* rmsWindowParam = nullptr;
    std::atomic<float>* gateThrParam   = nullptr;
    std::atomic<float>* gateHoldParam  = nullptr;
    std::atomic<float>* outGainParam   = nullptr;
    std::atomic<float>* gateOnParam    = nullptr;  // булевы параметры в APVTS хранятся как float
    std::atomic<float>* linkParam      = nullptr;

    ChannelState st[2];
    double sampleRate = 48000.0;
    double aGate = 0.0;   // коэффициент быстрого конверта (ухо гейта)
    double aRms  = 0.0;   // коэффициент RMS петли (пересчитывается по ручке окна)

    // зашитые константы архитектуры
    static constexpr double maxUpDb      = 50.0;   // потолок усиления
    static constexpr double maxDownDb    = -50.0;  // потолок ослабления
    static constexpr double gateHystDb   = 6.0;    // гистерезис гейта
    static constexpr double gateDecayDbPerSec = 1.5; // спад гейна в тишине
    static constexpr double propFactor   = 0.3;   // доля от Speed для пропорц. скорости

    static inline double dbToGain (double db) noexcept { return std::pow (10.0, db / 20.0); }
    static inline double gainToDb (double sq) noexcept { return 10.0 * std::log10 (sq + 1.0e-15); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoRiderAudioProcessor)
};
