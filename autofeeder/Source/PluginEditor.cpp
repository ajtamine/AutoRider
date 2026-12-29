#include "PluginEditor.h"
#include "PluginProcessor.h"

namespace
{
    const juce::Colour bgCol      { 0xff1c1f26 };
    const juce::Colour panelCol   { 0xff23262e };
    const juce::Colour lineCol    { 0xff3a3f4b };
    const juce::Colour textCol    { 0xffe8e9ec };
    const juce::Colour dimCol     { 0xff8b93a3 };
    const juce::Colour accentCol  { 0xfff2913d };  // оранжевый — движение вверх
    const juce::Colour accentDown { 0xff37b3a9 };  // бирюзовый — спад
}

AutoRiderAudioProcessorEditor::AutoRiderAudioProcessorEditor (AutoRiderAudioProcessor& p)
    : juce::AudioProcessorEditor (p), procRef (p)
{
    setSize (560, 380);

    auto setupKnob = [this] (juce::Slider& s, const juce::String& suffix)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 92, 18);
        s.setColour (juce::Slider::rotarySliderFillColourId, accentCol);
        s.setColour (juce::Slider::thumbColourId, accentCol);
        s.setColour (juce::Slider::trackColourId, lineCol);
        s.setColour (juce::Slider::textBoxTextColourId, textCol);
        s.setColour (juce::Slider::textBoxOutlineColourId, lineCol);
        s.setTextValueSuffix (suffix);
        addAndMakeVisible (s);
    };

    setupKnob (attackSlider,  " s");
    setupKnob (releaseSlider, " s");
    setupKnob (thrSlider,     " dB");
    setupKnob (holdSlider,    " s");
    setupKnob (outGainSlider, " dB");

    auto setupLabel = [this] (juce::Label& l, const juce::String& txt)
    {
        l.setText (txt, juce::dontSendNotification);
        l.setJustificationType (juce::Justification::centred);
        l.setColour (juce::Label::textColourId, dimCol);
        l.setFont (juce::Font (12.0f, juce::Font::bold));
        addAndMakeVisible (l);
    };

    setupLabel (attackLabel,  "ATTACK");
    setupLabel (releaseLabel, "RELEASE");
    setupLabel (thrLabel,     "GATE THR");
    setupLabel (holdLabel,    "GATE HOLD");
    setupLabel (outGainLabel, "OUTPUT");

    gateButton.setButtonText ("GATE");
    linkButton.setButtonText ("LINK");
    gateButton.setColour (juce::ToggleButton::textColourId, textCol);
    linkButton.setColour (juce::ToggleButton::textColourId, textCol);
    gateButton.setColour (juce::ToggleButton::tickColourId, accentCol);
    linkButton.setColour (juce::ToggleButton::tickColourId, accentCol);
    addAndMakeVisible (gateButton);
    addAndMakeVisible (linkButton);

    gainReadout.setText ("FEEDER  +0.0 dB", juce::dontSendNotification);
    gainReadout.setJustificationType (juce::Justification::centredLeft);
    gainReadout.setColour (juce::Label::textColourId, textCol);
    gainReadout.setFont (juce::Font (16.0f, juce::Font::bold));
    addAndMakeVisible (gainReadout);

    loopLabel.setText ("LOOP  CLOSED", juce::dontSendNotification);
    loopLabel.setJustificationType (juce::Justification::centredLeft);
    loopLabel.setColour (juce::Label::textColourId, dimCol);
    loopLabel.setFont (juce::Font (12.0f, juce::Font::bold));
    addAndMakeVisible (loopLabel);

    attackAtt  = std::make_unique<SliderAtt> (procRef.apvts, "attack",  attackSlider);
    releaseAtt = std::make_unique<SliderAtt> (procRef.apvts, "release", releaseSlider);
    thrAtt     = std::make_unique<SliderAtt> (procRef.apvts, "gateThr", thrSlider);
    holdAtt    = std::make_unique<SliderAtt> (procRef.apvts, "gateHold", holdSlider);
    outGainAtt = std::make_unique<SliderAtt> (procRef.apvts, "outGain", outGainSlider);
    gateAtt    = std::make_unique<ButtonAtt> (procRef.apvts, "gateOn",  gateButton);
    linkAtt    = std::make_unique<ButtonAtt> (procRef.apvts, "link",    linkButton);

    startTimerHz (30);
}

void AutoRiderAudioProcessorEditor::timerCallback()
{
    gainDisp  = procRef.gainDbNow[0].load();
    inDisp    = procRef.inLevelDbNow[0].load();
    outDispL  = procRef.outLevelDbNow[0].load();
    outDispR  = procRef.outLevelDbNow[1].load();
    gateDisp  = procRef.gateOpenNow.load();

    gainReadout.setText (juce::String::formatted ("FEEDER  %+.1f dB", gainDisp),
                         juce::dontSendNotification);

    if (gateDisp)
        loopLabel.setText ("LOOP  OPEN", juce::dontSendNotification);
    else
        loopLabel.setText ("LOOP  CLOSED", juce::dontSendNotification);

    repaint();
}

void AutoRiderAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (bgCol);

    g.setColour (textCol);
    g.setFont (juce::Font (20.0f, juce::Font::bold));
    g.drawText ("AUTO RIDER", 24, 12, 200, 26, juce::Justification::centredLeft);

    g.setFont (juce::Font (11.0f));
    g.setColour (dimCol);
    g.drawText ("feedback auto-fader", 24, 34, 200, 16, juce::Justification::centredLeft);

    // ---------- Панель показаний ----------
    auto panel = juce::Rectangle<float> (24.0f, 158.0f, 512.0f, 128.0f);
    g.setColour (panelCol);
    g.fillRoundedRectangle (panel, 8.0f);
    g.setColour (lineCol);
    g.drawRoundedRectangle (panel, 8.0f, 1.0f);

    g.setColour (dimCol);
    g.setFont (juce::Font (10.0f));
    g.drawText ("GAIN PATH", panel.getX() + 10, panel.getY() + 6, 120, 14, juce::Justification::centredLeft);

    // --- Шкала фейдера: -24 .. +24, ноль по центру ---
    auto bar = juce::Rectangle<float> (panel.getX() + 10, panel.getY() + 26, 300, 22);
    g.setColour (lineCol);
    g.fillRoundedRectangle (bar, 4.0f);

    const float zeroX = bar.getX() + bar.getWidth() * 0.5f;
    const float pxPerDb = bar.getWidth() / (maxGainDb - minGainDb);
    float needleX = zeroX + gainDisp * pxPerDb;
    needleX = juce::jlimit (bar.getX(), bar.getRight(), needleX);

    g.setColour (gainDisp >= 0.0f ? accentCol : accentDown);
    if (gainDisp >= 0.0f)
        g.fillRoundedRectangle (zeroX, bar.getY(), needleX - zeroX, bar.getHeight(), 4.0f);
    else
        g.fillRoundedRectangle (needleX, bar.getY(), zeroX - needleX, bar.getHeight(), 4.0f);

    g.setColour (bgCol);
    g.drawVerticalLine ((int) zeroX, bar.getY(), bar.getBottom());
    g.setColour (textCol);
    g.drawVerticalLine ((int) needleX, bar.getY(), bar.getBottom());

    g.setColour (dimCol);
    g.setFont (juce::Font (9.0f));
    g.drawText ("-24", bar.getX(), bar.getBottom() + 2, 30, 12, juce::Justification::centredLeft);
    g.drawText ("0",   zeroX - 8, bar.getBottom() + 2, 16, 12, juce::Justification::centred);
    g.drawText ("+24", bar.getRight() - 30, bar.getBottom() + 2, 30, 12, juce::Justification::centredRight);

    // --- Столбики OUT с линией цели -6 дБ ---
    const float meterH = 64.0f;
    const float meterW = 10.0f;
    const float baseY  = panel.getY() + 26 + meterH;
    const float dbRange = 48.0f; // от -36 до +12 дБ

    for (int k = 0; k < 2; ++k)
    {
        const float lvl = (k == 0 ? outDispL : outDispR);
        const float frac = juce::jlimit (0.0f, 1.0f, (lvl + 36.0f) / dbRange);
        auto m = juce::Rectangle<float> (panel.getRight() - 148.0f + k * 22.0f, baseY - meterH, meterW, meterH);

        g.setColour (lineCol);
        g.fillRoundedRectangle (m, 2.0f);
        g.setColour (lvl > -6.5f ? accentCol : accentDown);
        g.fillRoundedRectangle (m.getX(), m.getY() + meterH * (1.0f - frac), meterW, meterH * frac, 2.0f);
    }

    // линия цели: -6 дБ (уровень внутренней петли)
    const float targetFrac = (-6.0f + 36.0f) / dbRange;
    const float targetY = baseY - meterH * targetFrac;
    g.setColour (dimCol);
    const juce::Line<float> tgtLine ((float) panel.getRight() - 150.0f, targetY,
                                     (float) panel.getRight() - 10.0f, targetY);
    const float dashLengths[2] = { 4.0f, 3.0f };
    g.drawDashedLine (tgtLine, dashLengths, 2, 1.0f);

    g.setColour (dimCol);
    g.setFont (juce::Font (9.0f));
    g.drawText ("target -6 dB", panel.getRight() - 150, targetY - 13, 80, 12, juce::Justification::centredLeft);

    // индикатор входа для гейта
    const float inFrac = juce::jlimit (0.0f, 1.0f, (inDisp + 80.0f) / 60.0f);
    auto inBar = juce::Rectangle<float> (panel.getX() + 10, panel.getBottom() - 14, 300, 6);
    g.setColour (lineCol);
    g.fillRoundedRectangle (inBar, 2.0f);
    g.setColour (inDisp > -50.0f ? accentCol : dimCol);
    g.fillRoundedRectangle (inBar.getX(), inBar.getY(), inBar.getWidth() * inFrac, 6.0f, 2.0f);

    g.setColour (dimCol);
    g.drawText ("input (gate ear)", panel.getX() + 10, panel.getBottom() - 12, 120, 12, juce::Justification::centredLeft);
}

void AutoRiderAudioProcessorEditor::resized()
{
    const int kw = 96;
    const int gap = 8;

    attackLabel .setBounds (24 + 0 * (kw + gap), 56, kw, 16);
    attackSlider.setBounds (24 + 0 * (kw + gap), 72, kw, 76);

    releaseLabel .setBounds (24 + 1 * (kw + gap), 56, kw, 16);
    releaseSlider.setBounds (24 + 1 * (kw + gap), 72, kw, 76);

    thrLabel  .setBounds (24 + 2 * (kw + gap), 56, kw, 16);
    thrSlider .setBounds (24 + 2 * (kw + gap), 72, kw, 76);

    holdLabel .setBounds (24 + 3 * (kw + gap), 56, kw, 16);
    holdSlider.setBounds (24 + 3 * (kw + gap), 72, kw, 76);

    outGainLabel .setBounds (24 + 4 * (kw + gap), 56, kw, 16);
    outGainSlider.setBounds (24 + 4 * (kw + gap), 72, kw, 76);

    gateButton.setBounds (24, 300, 110, 26);
    linkButton.setBounds (140, 300, 110, 26);
    loopLabel.setBounds (330, 300, 206, 20);
    gainReadout.setBounds (336, 160, 190, 22);
}
