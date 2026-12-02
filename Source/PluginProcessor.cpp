#include "PluginProcessor.h"
#include "PluginEditor.h"

CristianOfficialProcessor::CristianOfficialProcessor()
    : AudioProcessor (BusesProperties()
          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout CristianOfficialProcessor::createLayout()
{
    using NR = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;

    auto pf = [] (const char* id, const char* name, NR range, float def)
    {
        return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, def);
    };

    // Afinación
    l.add (pf ("referenceHz", "Referencia Hz", NR (415.f, 466.f, 0.1f), 440.f));
    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "key", 1 }, "Tonalidad",
           juce::StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0));
    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "scale", 1 }, "Escala",
           juce::StringArray { "Cromatica", "Mayor", "Menor" }, 0));
    l.add (pf ("amount",  "Cantidad",   NR (0.f, 1.f, 0.001f), 1.f));
    l.add (pf ("speed",   "Velocidad",  NR (0.f, 1.f, 0.001f), 0.2f));
    l.add (pf ("vibrato", "Vibrato",    NR (0.f, 0.5f, 0.001f), 0.f));
    l.add (pf ("gate",    "Ruido dB",   NR (-80.f, -30.f, 0.1f), -55.f));

    // EQ de voz
    l.add (pf ("eqLow",  "EQ Graves",  NR (-12.f, 12.f, 0.1f), 0.f));
    l.add (pf ("eqMid",  "EQ Medios",  NR (-12.f, 12.f, 0.1f), 0.f));
    l.add (pf ("eqHigh", "EQ Agudos",  NR (-12.f, 12.f, 0.1f), 2.f));

    // Dinámica
    l.add (pf ("compThresh", "Comp umbral dB", NR (-40.f, 0.f, 0.1f), -18.f));
    l.add (pf ("compRatio",  "Comp ratio",     NR (1.f, 20.f, 0.01f), 3.f));
    l.add (pf ("limCeiling", "Limitador dB",   NR (-12.f, 0.f, 0.1f), -0.3f));
    l.add (pf ("outGain",    "Salida dB",      NR (-12.f, 12.f, 0.1f), 0.f));

    // Efectos
    l.add (pf ("delayMs",  "Delay ms",       NR (1.f, 1000.f, 1.f), 250.f));
    l.add (pf ("delayFb",  "Delay feedback", NR (0.f, 0.9f, 0.001f), 0.3f));
    l.add (pf ("delayMix", "Delay mix",      NR (0.f, 1.f, 0.001f), 0.f));
    l.add (pf ("reverbMix","Reverb mix",     NR (0.f, 1.f, 0.001f), 0.15f));

    return l;
}

void CristianOfficialProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    pitch.prepare (sampleRate);
    for (auto& s : shifters) s.prepare();

    gateEnv = { 0.f, 0.f };
    gateGain = { 0.f, 0.f };
    cachedEq = { 1e9f, 1e9f, 1e9f };

    for (int ch = 0; ch < 2; ++ch)
    {
        lowShelf[ch].reset();
        peak[ch].reset();
        highShelf[ch].reset();
        delayLine[ch].assign ((size_t) (2.0 * sampleRate) + 1, 0.f);
    }
    delayPos = 0;

    juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) samplesPerBlock, 2 };
    compressor.prepare (spec);
    compressor.setAttack (10.f);
    compressor.setRelease (120.f);
    compressor.reset();

    limiter.prepare (spec);
    limiter.setRelease (80.f);
    limiter.reset();

    reverb.setSampleRate ((float) sampleRate);
    reverb.reset();

    setLatencySamples (768);  // latencia del desplazador de tono
}

bool CristianOfficialProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet()  == juce::AudioChannelSet::stereo();
}

void CristianOfficialProcessor::updateEq (float lowDb, float midDb, float highDb)
{
    if (lowDb == cachedEq[0] && midDb == cachedEq[1] && highDb == cachedEq[2]) return;
    cachedEq = { lowDb, midDb, highDb };

    using C = juce::dsp::IIR::Coefficients<float>;
    auto lo = C::makeLowShelf  (sr, 120.0,  0.7, juce::Decibels::decibelsToGain (lowDb));
    auto mi = C::makePeakFilter (sr, 2500.0, 0.8, juce::Decibels::decibelsToGain (midDb));
    auto hi = C::makeHighShelf (sr, 9000.0, 0.7, juce::Decibels::decibelsToGain (highDb));

    for (int ch = 0; ch < 2; ++ch)
    {
        lowShelf[ch].coefficients   = lo;
        peak[ch].coefficients       = mi;
        highShelf[ch].coefficients  = hi;
    }
}

void CristianOfficialProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numCh == 0 || numSamples == 0) return;

    auto p = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };

    // 1) Parámetros de afinación y detección de tono (sobre la suma mono)
    PitchCorrector::Settings s;
    s.referenceHz = p ("referenceHz");
    s.key   = (int) p ("key");
    s.scale = (int) p ("scale");
    s.speed = p ("speed");
    s.amount = p ("amount");
    pitch.setSettings (s);

    for (int i = 0; i < numSamples; ++i)
    {
        float m = 0.f;
        for (int ch = 0; ch < numCh; ++ch) m += buffer.getSample (ch, i);
        pitch.pushSample (m / (float) numCh);
    }
    detectedMidi.store (pitch.getDetectedMidi());

    // 2) Ratio de corrección y vibrato (5.5 Hz)
    vibratoPhase = std::fmod (vibratoPhase + juce::MathConstants<float>::twoPi * 5.5f
                              * (float) numSamples / (float) sr, juce::MathConstants<float>::twoPi);
    const bool voiced = pitch.getDetectedMidi() >= 0.f;
    const float vibSemi = voiced ? p ("vibrato") * std::sin (vibratoPhase) : 0.f;
    const float ratio = pitch.getRatio() * std::pow (2.f, vibSemi / 12.f);

    // 3) Gate de ruido + desplazador de tono por canal
    const float gateThr = juce::Decibels::decibelsToGain (p ("gate"));
    const float envRelease = std::exp (-1.f / (0.1f * (float) sr));
    const float gateSmooth = 1.f - std::exp (-1.f / (0.003f * (float) sr));

    for (int ch = 0; ch < numCh; ++ch)
    {
        auto* d = buffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
        {
            const float x = d[i];
            const float a = std::abs (x);
            gateEnv[ch] = a > gateEnv[ch] ? a : gateEnv[ch] * envRelease;
            gateGain[ch] += ((gateEnv[ch] > gateThr ? 1.f : 0.f) - gateGain[ch]) * gateSmooth;
            d[i] = shifters[ch].process (x * gateGain[ch], ratio);
        }
    }

    // 4) EQ de voz
    updateEq (p ("eqLow"), p ("eqMid"), p ("eqHigh"));
    for (int ch = 0; ch < numCh; ++ch)
    {
        auto* d = buffer.getWritePointer (ch);
        lowShelf[ch].processSamples (d, numSamples);
        peak[ch].processSamples (d, numSamples);
        highShelf[ch].processSamples (d, numSamples);
    }

    juce::dsp::AudioBlock<float> block (buffer);
    juce::dsp::ProcessContextReplacing<float> ctx (block);

    // 5) Compresor
    compressor.setThreshold (p ("compThresh"));
    compressor.setRatio (p ("compRatio"));
    compressor.process (ctx);

    // 6) Delay
    {
        const int dlSize = (int) delayLine[0].size();
        const int delaySamples = juce::jlimit (1, dlSize - 1, (int) (p ("delayMs") * 0.001 * sr));
        const float fb = p ("delayFb");
        const float dMix = p ("delayMix");

        for (int i = 0; i < numSamples; ++i)
        {
            const int readPos = (delayPos - delaySamples + dlSize) % dlSize;
            for (int ch = 0; ch < numCh; ++ch)
            {
                const float x = buffer.getSample (ch, i);
                const float delayed = delayLine[ch][(size_t) readPos];
                delayLine[ch][(size_t) delayPos] = x + delayed * fb;
                buffer.setSample (ch, i, x + delayed * dMix);
            }
            delayPos = (delayPos + 1) % dlSize;
        }
    }

    // 7) Reverb
    {
        juce::dsp::Reverb::Parameters rp;
        rp.roomSize = 0.5f;
        rp.damping  = 0.5f;
        rp.wetLevel = p ("reverbMix");
        rp.dryLevel = 1.f - 0.5f * rp.wetLevel;
        rp.width    = 1.f;
        reverb.setParameters (rp);
        reverb.process (ctx);
    }

    // 8) Limitador master y salida
    limiter.setThreshold (p ("limCeiling"));
    limiter.process (ctx);
    buffer.applyGain (juce::Decibels::decibelsToGain (p ("outGain")));
}

void CristianOfficialProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void CristianOfficialProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml != nullptr && xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* CristianOfficialProcessor::createEditor()
{
    return new CristianOfficialEditor (*this);
}

juce::AudioProcessor* JUCE_CALL createPluginFilter()
{
    return new CristianOfficialProcessor();
}
