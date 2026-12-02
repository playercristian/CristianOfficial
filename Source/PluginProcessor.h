#pragma once
#include <JuceHeader.h>
#include "PitchCorrector.h"
#include <array>

class CristianOfficialProcessor : public juce::AudioProcessor
{
public:
    CristianOfficialProcessor();
    ~CristianOfficialProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "CristianOfficial"; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float> detectedMidi { -1.f };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void updateEq (float lowDb, float midDb, float highDb);

    PitchCorrector pitch;
    std::array<PitchShifter, 2> shifters;
    std::array<float, 2> gateEnv { 0.f, 0.f }, gateGain { 0.f, 0.f };
    std::array<juce::dsp::IIR::Filter<float>, 2> lowShelf, peak, highShelf;
    std::array<float, 3> cachedEq { 1e9f, 1e9f, 1e9f };
    juce::dsp::Compressor<float> compressor;
    juce::dsp::Reverb reverb;
    juce::dsp::Limiter<float> limiter;
    std::array<std::vector<float>, 2> delayLine;
    int delayPos = 0;
    double sr = 44100.0;
    float vibratoPhase = 0.f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CristianOfficialProcessor)
};
