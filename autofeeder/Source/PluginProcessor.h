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
//   * Детектор RMS (окно ~1.75 с) слушает выход ПОСЛЕ автофейдера
//     и ДО Output Gain — поэтому ручка Output Gain не входит в петлю.
//   * Интегратор: при разомкнутом гейте на паузе (hold), затем
//     плавный спад гейна к 0 дБ. Буст в тишине невозможен.
//   * Движение фейдера пропорционально ошибке с потолком скорости
//     (Attack/Release в секундах на 10 дБ).
//   * Диапазон: +24 дБ вверх / -40 дБ вниз (зашито).
//   * LINK: один гейт/интегратор/гейн на стереопару. Гейт видит
//     максимум входов, детектор — максимум выходов.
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
        double rmsSq   = 0.0;   // медленный RMS (~1.75 с) — ухо петли, выход
        double gainDb  = 0.0;   // текущее положение "фейдера"
        bool   gateOpen = true;
        double holdSec = 0.0;
    };

    void moveGain (ChannelState& cs, double levelDb, double dt,
                   double attackSec, double releaseSec, double holdSec);

    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    std::atomic<float>* attackParam  = nullptr;
    std::atomic<float>* releaseParam = nullptr;
    std::atomic<float>* gateThrParam = nullptr;
    std::atomic<float>* gateHoldParam = nullptr;
    std::atomic<float>* outGainParam = nullptr;
    std::atomic<float>* gateOnParam  = nullptr;   // булевы параметры в APVTS хранятся как float
    std::atomic<float>* linkParam    = nullptr;

    ChannelState st[2];
    double sampleRate = 48000.0;
    double aGate = 0.0;   // коэффициент быстрого конверта
    double aRms  = 0.0;   // коэффициент RMS

    // зашитые константы архитектуры
    static constexpr double targetDb     = -6.0;   // внутренняя цель
    static constexpr double maxUpDb      = 24.0;   // потолок усиления
    static constexpr double maxDownDb    = -40.0;  // потолок ослабления
    static constexpr double gateHystDb   = 6.0;    // гистерезис гейта
    static constexpr double gateDecayDbPerSec = 1.5; // спад гейна в тишине
    static constexpr double propFactor   = 0.3;   // доля от Attack/Release для пропорц. скорости

    static inline double dbToGain (double db) noexcept { return std::pow (10.0, db / 20.0); }
    static inline double gainToDb (double sq) noexcept { return 10.0 * std::log10 (sq + 1.0e-15); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoRiderAudioProcessor)
};
