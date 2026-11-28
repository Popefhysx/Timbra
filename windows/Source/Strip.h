// One track's processing chain, the same order and numbers as the macOS Strip
// (docs/WINDOWS-PORTING.md §4): pan → Boost → Gate → hum notches / low cut / 9-band EQ →
// Compressor → Delay → Reverb → Fader. Used live and for offline export.
#pragma once
#include "Model.h"

namespace timbra
{
class Strip
{
public:
    void prepare (double sampleRate, int maxBlock);
    /// Message thread: new settings for the next block. Never blocks the audio thread.
    void apply (const Track& track, bool audible, double tempo);
    /// Audio thread: processes the track's stereo source in place.
    void process (juce::AudioBuffer<float>& buffer, int numSamples);

    /// Peak of the last processed blocks (for the track meter); reading clears it.
    float takePeak() { return peak.exchange (0.0f); }

    /// Equal-power pan gains for a mono source.
    static std::pair<float, float> panGains (float pan)
    {
        auto a = (juce::jlimit (-1.0f, 1.0f, pan) + 1.0f) * juce::MathConstants<float>::pi / 4.0f;
        return { std::cos (a), std::sin (a) };
    }

private:
    using Coefficients = juce::dsp::IIR::Coefficients<float>;
    struct CoefficientPair { Coefficients::Ptr l, r; };

    struct Params
    {
        float boostGain = 1, fader = 1;
        GateSettings gate;
        EQSettings eq;
        CompSettings comp;
        DelaySettings delay;
        ReverbSettings reverb;
        double tempo = 120;
        int version = 0;
        // Built on the message thread; the audio thread only swaps them into the filters.
        std::array<CoefficientPair, 9> eqCoefficients;
        std::array<CoefficientPair, 3> humCoefficients;
        CoefficientPair lowCutCoefficients;
    };

    static CoefficientPair pairOf (Coefficients::Ptr c);
    void update (Params& incoming);

    juce::SpinLock lock;
    Params pending, current;
    std::atomic<int> pendingVersion { 0 };
    int appliedVersion = -1;

    double rate = kRate;
    using Filter = juce::dsp::IIR::Filter<float>;
    struct Band { Filter l, r; bool on = false; };
    static void install (Band& band, CoefficientPair& coefficients);
    std::array<Band, 9> eqBands;
    std::array<Band, 3> hum;
    Band lowCut;
    juce::dsp::Compressor<float> compressor;
    float makeup = 1;
    // gate
    float gateEnv = 0, gateGain = 1, gateAtt = 0, gateRel = 0;
    // delay
    juce::AudioBuffer<float> delayLine;
    int delayWrite = 0, delaySamples = 1;
    float delayLP[2] { 0, 0 }, delayLPCoef = 0;
    // reverb
    juce::Reverb reverb;
    juce::SmoothedValue<float> boostSmooth, faderSmooth;
    std::atomic<float> peak { 0.0f };
};
} // namespace timbra
