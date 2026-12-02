#pragma once
#include <JuceHeader.h>
#include <cmath>
#include <vector>

// Desplazador de tono de doble cabezal (sin dependencias externas)
class PitchShifter
{
public:
    void prepare()
    {
        buffer.assign ((size_t) bufSize, 0.f);
        writeIdx = 0;
        d1 = minDelay;
        d2 = minDelay + grain * 0.5f;
    }

    float process (float in, float ratio)
    {
        buffer[(size_t) writeIdx] = in;
        const float out = readTap (d1) * windowGain (d1) + readTap (d2) * windowGain (d2);
        const float step = 1.f - ratio;   // ratio > 1 acorta el retardo => sube el tono
        d1 = wrap (d1 + step);
        d2 = wrap (d2 + step);
        writeIdx = (writeIdx + 1) & mask;
        return out;
    }

private:
    static constexpr int bufSize = 4096;
    static constexpr int mask = bufSize - 1;
    static constexpr float minDelay = 256.f;
    static constexpr float grain = 1024.f;

    std::vector<float> buffer;
    int writeIdx = 0;
    float d1 = 0.f, d2 = 0.f;

    float readTap (float d) const
    {
        float rp = (float) writeIdx - d;
        if (rp < 0.f) rp += (float) bufSize;
        const int i0 = (int) rp;
        const float f = rp - (float) i0;
        return buffer[(size_t) i0] * (1.f - f) + buffer[(size_t) ((i0 + 1) & mask)] * f;
    }

    float windowGain (float d) const
    {
        const float u = (d - minDelay) / grain;
        const float s = std::sin (juce::MathConstants<float>::pi * u);
        return s * s;
    }

    float wrap (float d) const
    {
        if (d < minDelay) d += grain;
        else if (d >= minDelay + grain) d -= grain;
        return d;
    }
};

// Detecta el tono (estilo YIN) y calcula la corrección hacia la nota de la escala
class PitchCorrector
{
public:
    struct Settings
    {
        float referenceHz = 440.f;
        int key = 0;        // 0 = C ... 11 = B
        int scale = 0;      // 0 = cromática, 1 = mayor, 2 = menor
        float speed = 0.2f; // 0 = instantáneo (efecto robot), 1 = natural
        float amount = 1.f; // 0 = sin corrección, 1 = corrección total
    };

    void prepare (double sr)
    {
        sampleRate = sr;
        history.assign ((size_t) analysisSize, 0.f);
        writePos = 0;
        hopCounter = 0;
        correctionSemitones = 0.f;
        detectedMidi = -1.f;
    }

    void setSettings (const Settings& s) { settings = s; }

    void pushSample (float x)
    {
        history[(size_t) writePos] = x;
        writePos = (writePos + 1) % analysisSize;
        if (++hopCounter >= hopSize)
        {
            hopCounter = 0;
            analyse();
        }
    }

    float getRatio() const { return std::pow (2.f, correctionSemitones / 12.f); }
    float getDetectedMidi() const { return detectedMidi; }

private:
    static constexpr int analysisSize = 4096;
    static constexpr int hopSize = 512;
    static constexpr int window = 1024;

    double sampleRate = 44100.0;
    std::vector<float> history;
    int writePos = 0, hopCounter = 0;
    Settings settings;
    float correctionSemitones = 0.f;
    float detectedMidi = -1.f;

    float sample (int i) const { return history[(size_t) ((writePos + i) % analysisSize)]; }

    bool isAllowed (int pc) const
    {
        switch (settings.scale)
        {
            case 1:  return pc == 0 || pc == 2 || pc == 4 || pc == 5 || pc == 7 || pc == 9 || pc == 11;
            case 2:  return pc == 0 || pc == 2 || pc == 3 || pc == 5 || pc == 7 || pc == 8 || pc == 10;
            default: return true;
        }
    }

    int nearestAllowed (float midi) const
    {
        const int base = (int) std::round (midi);
        int best = base;
        float bestDist = 1e9f;
        for (int n = base - 6; n <= base + 6; ++n)
        {
            const int pc = ((n - settings.key) % 12 + 12) % 12;
            if (! isAllowed (pc)) continue;
            const float dist = std::abs ((float) n - midi);
            if (dist < bestDist) { bestDist = dist; best = n; }
        }
        return best;
    }

    void setCorrection (float targetSemitones)
    {
        const double hopSec = hopSize / sampleRate;
        const double tau = 0.002 + settings.speed * 0.25;
        const float alpha = (float) (1.0 - std::exp (-hopSec / tau));
        correctionSemitones += alpha * (targetSemitones - correctionSemitones);
    }

    void analyse()
    {
        const int minTau = (int) (sampleRate / 1000.0);
        const int maxTau = (int) (sampleRate / 80.0);
        const int start = analysisSize - window - maxTau - 2;

        double energy = 0.0;
        for (int i = 0; i < window; ++i) { const float v = sample (start + i); energy += v * v; }
        if (energy / window < 1e-6)
        {
            detectedMidi = -1.f;
            setCorrection (0.f);
            return;
        }

        std::vector<float> nd ((size_t) maxTau + 2, 1.f);
        for (int tau = minTau; tau <= maxTau + 1; ++tau)
        {
            double d = 0.0, e2 = 0.0;
            for (int i = 0; i < window; ++i)
            {
                const float a = sample (start + i);
                const float b = sample (start + i + tau);
                d += (a - b) * (a - b);
                e2 += b * b;
            }
            nd[(size_t) tau] = (float) (d / (energy + e2 + 1e-9));
        }

        int tau = minTau;
        while (tau <= maxTau && nd[(size_t) tau] >= 0.12f) ++tau;
        if (tau > maxTau)
        {
            detectedMidi = -1.f;
            setCorrection (0.f);
            return;
        }
        while (tau < maxTau && nd[(size_t) tau + 1] < nd[(size_t) tau]) ++tau;

        const float s0 = nd[(size_t) tau - 1], s1 = nd[(size_t) tau], s2 = nd[(size_t) tau + 1];
        const float denom = s0 - 2.f * s1 + s2;
        const float refined = (float) tau + (std::abs (denom) > 1e-9f ? 0.5f * (s0 - s2) / denom : 0.f);

        const float freq = (float) sampleRate / refined;
        const float midi = 69.f + 12.f * std::log2 (freq / settings.referenceHz);
        detectedMidi = midi;

        const int target = nearestAllowed (midi);
        setCorrection ((float) (target - midi) * settings.amount);
    }
};
