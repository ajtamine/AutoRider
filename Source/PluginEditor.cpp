#include "PluginEditor.h"

AutoRiderAudioProcessorEditor::AutoRiderAudioProcessorEditor (AutoRiderAudioProcessor& p)
    : AudioProcessorEditor (p), processorRef (p)
{
    setSize (460, 280);
    startTimerHz (30);

    struct Knob { juce::Slider& s; juce::Label& l; const char* text; const char* id; };
    Knob knobs[] =
    {
        { speedSlider,         speedLabel,         "SPEED",     "speed" },
        { targetSlider,        targetLabel,        "TARGET",    "target" },
        { rmsWindowSlider,     rmsWindowLabel,     "RMS WIN",   "rmsWindow" },
        { gateThresholdSlider, gateThresholdLabel, "GATE THR",  "gateThreshold" },
        { gateHoldSlider,      gateHoldLabel,      "GATE HOLD", "gateHold" },
        { outputSlider,        outputLabel,        "OUTPUT",    "output" }
    };

    for (auto& k : knobs)
    {
        k.s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
        k.s.setColour (juce::Slider::textBoxTextColourId,      juce::Colours::white);
        k.s.setColour (juce::Slider::backgroundColourId,       juce::Colour (0xff2b2b31));
        k.s.setColour (juce::Slider::rotarySliderFillColourId, juce::Colours::limegreen);
        k.s.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff55555e));
        addAndMakeVisible (k.s);

        k.l.setText (k.text, juce::dontSendNotification);
        k.l.setJustificationType (juce::Justification::centred);
        k.l.setFont (juce::FontOptions (12.0f));
        k.l.setColour (juce::Label::textColourId, juce::Colours::grey);
        addAndMakeVisible (k.l);
    }

    speedAtt         = std::make_unique<SliderAtt> (processorRef.apvts, "speed",         speedSlider);
    targetAtt        = std::make_unique<SliderAtt> (processorRef.apvts, "target",        targetSlider);
    rmsWindowAtt     = std::make_unique<SliderAtt> (processorRef.apvts, "rmsWindow",     rmsWindowSlider);
    gateThresholdAtt = std::make_unique<SliderAtt> (processorRef.apvts, "gateThreshold", gateThresholdSlider);
    gateHoldAtt      = std::make_unique<SliderAtt> (processorRef.apvts, "gateHold",      gateHoldSlider);
    outputAtt        = std::make_unique<SliderAtt> (processorRef.apvts, "output",        outputSlider);

    gateButton.setButtonText ("GATE");
    linkButton.setButtonText ("LINK");
    addAndMakeVisible (gateButton);
    addAndMakeVisible (linkButton);
    gateAtt = std::make_unique<ButtonAtt> (processorRef.apvts, "gateEnabled", gateButton);
    linkAtt = std::make_unique<ButtonAtt> (processorRef.apvts, "linkEnabled", linkButton);
}

AutoRiderAudioProcessorEditor::~AutoRiderAudioProcessorEditor()
{
    // сбрасываем аттачменты до остановки таймера
    gateAtt.reset(); linkAtt.reset();
    speedAtt.reset(); targetAtt.reset(); rmsWindowAtt.reset();
    gateThresholdAtt.reset(); gateHoldAtt.reset(); outputAtt.reset();
    stopTimer();
}

void AutoRiderAudioProcessorEditor::timerCallback()
{
    repaint();
}

void AutoRiderAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1d1d22));

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (16.0f));
    g.drawText ("AutoRider", getLocalBounds().removeFromTop (24), juce::Justification::centred);

    const float inDb  = juce::jmax (processorRef.inMeterDb[0].load(),  processorRef.inMeterDb[1].load());
    const float outDb = juce::jmax (processorRef.outMeterDb[0].load(), processorRef.outMeterDb[1].load());
    drawMeter (g, inMeterBounds,  "IN",  inDb);
    drawMeter (g, outMeterBounds, "OUT", outDb);
}

void AutoRiderAudioProcessorEditor::drawMeter (juce::Graphics& g, juce::Rectangle<float> area,
                                               const juce::String& caption, float db)
{
    g.setColour (juce::Colour (0xff2b2b31));
    g.fillRect (area);

    const float norm = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 63.0f);
    auto fillArea = area;
    g.setColour (norm > 0.97f ? juce::Colours::red : juce::Colours::limegreen);
    g.fillRect (fillArea.removeFromBottom (fillArea.getHeight() * norm));

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (caption, area.removeFromTop (14.0f), juce::Justification::centred);

    const juce::String dbText = (db <= -100.0f) ? "-100" : juce::String (db, 1);
    g.drawText (dbText, area.removeFromBottom (14.0f), juce::Justification::centred);
}

void AutoRiderAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (8);
    area.removeFromTop (22); // место под заголовок

    auto metersCol = area.removeFromRight (58);
    inMeterBounds  = metersCol.removeFromTop (metersCol.getHeight() / 2 - 3).toFloat();
    outMeterBounds = metersCol.removeFromTop (metersCol.getHeight()).toFloat();

    struct KnobRef { juce::Slider& s; juce::Label& l; };
    KnobRef topRow[] =
    {
        { speedSlider,     speedLabel },
        { targetSlider,    targetLabel },
        { rmsWindowSlider, rmsWindowLabel }
    };
    KnobRef botRow[] =
    {
        { gateThresholdSlider, gateThresholdLabel },
        { gateHoldSlider,      gateHoldLabel },
        { outputSlider,        outputLabel }
    };

    auto layRow = [&] (KnobRef* row, juce::Rectangle<int> r)
    {
        const int cell = r.getWidth() / 3;
        for (int i = 0; i < 3; ++i)
        {
            auto c = r.removeFromLeft (cell);
            row[i].l.setBounds (c.removeFromTop (16));
            row[i].s.setBounds (c);
        }
    };

    layRow (topRow, area.removeFromTop (area.getHeight() / 2));

    auto botRowArea = area;
    auto btnCol = botRowArea.removeFromRight (botRowArea.getWidth() / 4);
    layRow (botRow, botRowArea);

    gateButton.setBounds (btnCol.removeFromTop (btnCol.getHeight() / 2 - 4).reduced (6));
    linkButton.setBounds (btnCol.reduced (6));
}
