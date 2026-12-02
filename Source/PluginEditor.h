#pragma once
#include "PluginProcessor.h"

// Estilo oscuro con brillo cian, inspirado en la imagen de referencia
class CristianLookAndFeel : public juce::LookAndFeel_V4
{
public:
    static inline const juce::Colour cyan { 0xff1ad7ff };

    CristianLookAndFeel()
    {
        setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff0d1a24));
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff1b2a36));
        setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0d1a24));
        setColour (juce::ComboBox::textColourId, cyan);
        setColour (juce::ComboBox::outlineColourId, cyan.withAlpha (0.5f));
        setColour (juce::ComboBox::arrowColourId, cyan);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff0d1a24));
        setColour (juce::PopupMenu::textColourId, juce::Colours::white);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, cyan.withAlpha (0.3f));
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startA, float endA, juce::Slider&) override
    {
        auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (6.f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto c = bounds.getCentre();
        const float ang = startA + pos * (endA - startA);

        juce::Path track;
        track.addCentredArc (c.x, c.y, radius, radius, 0.f, startA, endA, true);
        g.setColour (juce::Colour (0xff1b2a36));
        g.strokePath (track, juce::PathStrokeType (4.f));

        juce::Path value;
        value.addCentredArc (c.x, c.y, radius, radius, 0.f, startA, ang, true);
        g.setColour (cyan.withAlpha (0.35f));
        g.strokePath (value, juce::PathStrokeType (9.f));
        g.setColour (cyan);
        g.strokePath (value, juce::PathStrokeType (3.f));

        auto body = juce::Rectangle<float> (radius * 1.5f, radius * 1.5f).withCentre (c);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a3a48), c.x, c.y - radius,
                                                 juce::Colour (0xff0b1218), c.x, c.y + radius, false));
        g.fillEllipse (body);

        juce::Path pointer;
        pointer.addRectangle (-1.5f, -radius * 0.9f, 3.f, radius * 0.5f);
        g.setColour (juce::Colours::white);
        g.fillPath (pointer, juce::AffineTransform::rotation (ang).translated (c.x, c.y));
    }
};

class CristianOfficialEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CristianOfficialEditor (CristianOfficialProcessor& p)
        : AudioProcessorEditor (&p), proc (p)
    {
        setLookAndFeel (&laf);
        setSize (920, 560);

        title.setText ("CristianOfficial", juce::dontSendNotification);
        title.setFont (juce::Font (28.0f, juce::Font::bold));
        title.setColour (juce::Label::textColourId, CristianLookAndFeel::cyan);
        addAndMakeVisible (title);

        noteLabel.setFont (juce::Font (22.0f, juce::Font::bold));
        noteLabel.setJustificationType (juce::Justification::centredRight);
        noteLabel.setColour (juce::Label::textColourId, juce::Colours::white);
        addAndMakeVisible (noteLabel);

        keyBox.addItemList (juce::StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 1);
        scaleBox.addItemList (juce::StringArray { "Cromatica", "Mayor", "Menor" }, 1);
        addAndMakeVisible (keyBox);
        addAndMakeVisible (scaleBox);
        keyAtt   = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "key", keyBox);
        scaleAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "scale", scaleBox);

        addKnob ("amount",     "Cantidad");
        addKnob ("speed",      "Velocidad");
        addKnob ("vibrato",    "Vibrato");
        addKnob ("gate",       "Ruido");
        addKnob ("referenceHz","Referencia");
        addKnob ("eqLow",      "Graves");
        addKnob ("eqMid",      "Medios");
        addKnob ("eqHigh",     "Agudos");
        addKnob ("compThresh", "Comp umbral");
        addKnob ("compRatio",  "Comp ratio");
        addKnob ("limCeiling", "Limitador");
        addKnob ("outGain",    "Salida");
        addKnob ("delayMs",    "Delay ms");
        addKnob ("delayFb",    "Delay fb");
        addKnob ("delayMix",   "Delay mix");
        addKnob ("reverbMix",  "Reverb");

        startTimerHz (30);
    }

    ~CristianOfficialEditor() override
    {
        stopTimer();
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0a1118), 0.f, 0.f,
                                                 juce::Colour (0xff1b2a36), 0.f, b.getBottom(), false));
        g.fillAll();
        g.setColour (CristianLookAndFeel::cyan.withAlpha (0.6f));
        g.drawLine (20.f, 78.f, b.getRight() - 20.f, 78.f, 1.5f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (20);

        auto top = area.removeFromTop (60);
        title.setBounds (top.removeFromLeft (400));
        noteLabel.setBounds (top.removeFromRight (260));
        area.removeFromTop (10);

        auto comboRow = area.removeFromTop (30);
        keyBox.setBounds (comboRow.removeFromLeft (140).reduced (0, 2));
        comboRow.removeFromLeft (10);
        scaleBox.setBounds (comboRow.removeFromLeft (140).reduced (0, 2));
        area.removeFromTop (10);

        const int cols = 6, rows = 3;
        const int cw = area.getWidth() / cols;
        const int ch = area.getHeight() / rows;

        for (int i = 0; i < knobs.size(); ++i)
        {
            juce::Rectangle<int> cell (area.getX() + (i % cols) * cw, area.getY() + (i / cols) * ch, cw, ch);
            cell = cell.reduced (6);
            knobs[i]->label.setBounds (cell.removeFromBottom (20));
            knobs[i]->slider.setBounds (cell);
        }
    }

private:
    void timerCallback() override
    {
        const float m = proc.detectedMidi.load();
        if (m < 0.f)
        {
            noteLabel.setText ("--", juce::dontSendNotification);
            return;
        }
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int n = (int) std::round (m);
        const int cents = (int) std::round ((m - (float) n) * 100.f);
        noteLabel.setText (juce::String (names[((n % 12) + 12) % 12]) + juce::String (n / 12 - 1)
                           + "   " + juce::String (cents) + " ct", juce::dontSendNotification);
    }

    void addKnob (const char* paramId, const juce::String& text)
    {
        auto* k = knobs.add (new Knob());
        k->slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 16);
        k->label.setText (text, juce::dontSendNotification);
        k->label.setJustificationType (juce::Justification::centred);
        k->label.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
        k->att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, paramId, k->slider);
        addAndMakeVisible (k->slider);
        addAndMakeVisible (k->label);
    }

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };

    CristianOfficialProcessor& proc;
    CristianLookAndFeel laf;
    juce::Label title, noteLabel;
    juce::ComboBox keyBox, scaleBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> keyAtt, scaleAtt;
    juce::OwnedArray<Knob> knobs;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CristianOfficialEditor)
};
