#include "Strip.h"

namespace timbra
{
namespace
{
/// Q of a bell whose bandwidth is `octaves`.
float qForOctaves (double octaves)
{
    auto p = std::pow (2.0, octaves);
    return (float) (std::sqrt (p) / (p - 1.0));
}
const float roomSizes[] = { 0.3f, 0.45f, 0.6f, 0.7f, 0.85f, 0.5f, 0.95f };
} // namespace

void Strip::prepare (double sampleRate, int maxBlock)
{
    rate = sampleRate;
    juce::dsp::ProcessSpec mono { sampleRate, (juce::uint32) maxBlock, 1 };
    for (auto* band : { &eqBands[0], &eqBands[1], &eqBands[2], &eqBands[3], &eqBands[4], &eqBands[5], &eqBands[6], &eqBands[7], &eqBands[8],
                        &hum[0], &hum[1], &hum[2], &lowCut })
    {
        // Biquad placeholders size the filter state now, so swapping real coefficients in never allocates.
        for (auto* f : { &band->l, &band->r })
        {
            f->coefficients = new Coefficients (1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
            f->prepare (mono);
        }
        band->on = false;
    }
    compressor.prepare ({ sampleRate, (juce::uint32) maxBlock, 2 });
    compressor.setAttack (3.0f);
    compressor.setRelease (150.0f);
    delayLine.setSize (2, (int) (sampleRate * 2.2) + maxBlock);
    delayLine.clear();
    reverb.setSampleRate (sampleRate);
    gateAtt = std::exp (-1.0f / (float) (0.001 * sampleRate));
    gateRel = std::exp (-1.0f / (float) (0.250 * sampleRate));
    boostSmooth.reset (sampleRate, 0.02);
    faderSmooth.reset (sampleRate, 0.02);
    appliedVersion = -1;
    current.version = 0;
}

Strip::CoefficientPair Strip::pairOf (Coefficients::Ptr c)
{
    return { c, new Coefficients (*c) };
}

void Strip::install (Band& band, CoefficientPair& coefficients)
{
    band.on = coefficients.l != nullptr;
    if (band.on)
    {
        std::swap (band.l.coefficients, coefficients.l);
        std::swap (band.r.coefficients, coefficients.r);
    }
}

void Strip::apply (const Track& t, bool audible, double tempo)
{
    Params p;
    p.boostGain = t.boostGain();
    p.fader = audible ? t.volume : 0.0f;
    p.gate = t.gate;
    p.eq = t.eq;
    p.comp = t.comp;
    p.delay = t.delay;
    p.reverb = t.reverb;
    p.tempo = tempo;

    auto& info = EQSettings::bandInfo();
    for (size_t i = 0; i < p.eqCoefficients.size(); ++i)
    {
        auto g = juce::jlimit (-12.0f, 12.0f, t.eq.bands[i]);
        if (! t.eq.enabled || std::abs (g) < 0.25f) continue;
        auto gain = juce::Decibels::decibelsToGain (g);
        auto& b = info[i];
        p.eqCoefficients[i] = pairOf (b.high >= 20000
            ? Coefficients::makeHighShelf (rate, b.low, 0.707f, gain)
            : Coefficients::makePeakFilter (rate, std::sqrt (b.low * b.high), qForOctaves (std::log2 (b.high / b.low)), gain));
    }
    if (t.gate.humHz == 50 || t.gate.humHz == 60)
        for (size_t k = 0; k < p.humCoefficients.size(); ++k)
            p.humCoefficients[k] = pairOf (Coefficients::makeNotch (rate, t.gate.humHz * (double) (k + 1), qForOctaves (0.08)));
    if (t.gate.lowCut) p.lowCutCoefficients = pairOf (Coefficients::makeHighPass (rate, 80.0));

    juce::SpinLock::ScopedLockType l (lock);
    p.version = ++pendingVersion;
    pending = std::move (p);   // the previous pending (and any coefficients swapped back into it) is freed here
}

void Strip::update (Params& incoming)
{
    const bool first = current.version == 0;
    std::swap (current, incoming);
    auto& p = current;

    for (size_t i = 0; i < eqBands.size(); ++i) install (eqBands[i], p.eqCoefficients[i]);
    for (size_t k = 0; k < hum.size(); ++k) install (hum[k], p.humCoefficients[k]);
    install (lowCut, p.lowCutCoefficients);

    compressor.setThreshold (p.comp.threshold);
    compressor.setRatio (1.0f + 20.0f / juce::jmax (0.5f, p.comp.headroom));
    makeup = juce::Decibels::decibelsToGain (p.comp.makeup);

    auto seconds = juce::jmin (2.0, DelaySettings::beats (p.delay.note) * 60.0 / p.tempo);
    delaySamples = juce::jmax (1, (int) std::round (seconds * rate));
    delayLPCoef = std::exp (-2.0f * juce::MathConstants<float>::pi * juce::jlimit (1000.0f, 16000.0f, p.delay.tone) / (float) rate);

    juce::Reverb::Parameters rp;
    rp.roomSize = roomSizes[juce::jlimit (0, 6, p.reverb.preset)];
    rp.damping = 0.5f;
    rp.wetLevel = juce::jlimit (0.0f, 1.0f, p.reverb.mix / 100.0f);
    rp.dryLevel = 1.0f - rp.wetLevel;
    rp.width = 1.0f;
    reverb.setParameters (rp);

    boostSmooth.setTargetValue (p.boostGain);
    faderSmooth.setTargetValue (p.fader);
    if (first) { boostSmooth.setCurrentAndTargetValue (p.boostGain); faderSmooth.setCurrentAndTargetValue (p.fader); }
}

void Strip::process (juce::AudioBuffer<float>& buffer, int n)
{
    if (pendingVersion.load() != appliedVersion)
    {
        juce::SpinLock::ScopedTryLockType l (lock);
        if (l.isLocked()) { appliedVersion = pending.version; update (pending); }
    }
    auto* L = buffer.getWritePointer (0);
    auto* R = buffer.getWritePointer (1);

    // Boost
    for (int i = 0; i < n; ++i) { auto g = boostSmooth.getNextValue(); L[i] *= g; R[i] *= g; }

    // Gate: downward expander, 4:1 below the threshold, 1 ms attack, 250 ms release.
    if (current.gate.enabled)
    {
        auto thr = current.gate.threshold;
        for (int i = 0; i < n; ++i)
        {
            auto x = juce::jmax (std::abs (L[i]), std::abs (R[i]));
            gateEnv = x > gateEnv ? x + gateAtt * (gateEnv - x) : x + gateRel * (gateEnv - x);
            auto db = juce::Decibels::gainToDecibels (gateEnv, -120.0f);
            auto target = db < thr ? juce::Decibels::decibelsToGain ((db - thr) * 3.0f) : 1.0f;
            gateGain = target + (target < gateGain ? gateAtt : gateRel) * (gateGain - target);
            L[i] *= gateGain; R[i] *= gateGain;
        }
    }

    // Hum notches, low cut, EQ
    auto run = [&] (Band& b) { if (b.on) for (int i = 0; i < n; ++i) { L[i] = b.l.processSample (L[i]); R[i] = b.r.processSample (R[i]); } };
    for (auto& b : hum) run (b);
    run (lowCut);
    for (auto& b : eqBands) run (b);

    // Compressor
    if (current.comp.enabled)
    {
        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 2, (size_t) n);
        compressor.process (juce::dsp::ProcessContextReplacing<float> (block));
        if (makeup != 1.0f) block.multiplyBy (makeup);
    }

    // Delay: repeats darkened by a one-pole low-pass, mixed wet/dry.
    if (current.delay.enabled)
    {
        auto size = delayLine.getNumSamples();
        auto fb = juce::jlimit (0.0f, 0.9f, current.delay.feedback / 100.0f);
        auto wet = juce::jlimit (0.0f, 1.0f, current.delay.mix / 100.0f);
        float* ch[2] = { L, R };
        for (int c = 0; c < 2; ++c)
        {
            auto* d = delayLine.getWritePointer (c);
            auto w = delayWrite;
            for (int i = 0; i < n; ++i)
            {
                auto readPos = (w - delaySamples + size) % size;
                auto echo = d[readPos];
                delayLP[c] = echo + delayLPCoef * (delayLP[c] - echo);
                auto dry = ch[c][i];
                d[w] = dry + delayLP[c] * fb;
                ch[c][i] = dry * (1.0f - wet) + delayLP[c] * wet;
                w = (w + 1) % size;
            }
        }
        delayWrite = (delayWrite + n) % size;
    }

    if (current.reverb.enabled) reverb.processStereo (L, R, n);

    // Fader (0 when muted / not soloed)
    float p = 0;
    for (int i = 0; i < n; ++i)
    {
        auto g = faderSmooth.getNextValue();
        L[i] *= g; R[i] *= g;
        p = juce::jmax (p, std::abs (L[i]), std::abs (R[i]));
    }
    if (p > peak.load()) peak.store (p);
}
} // namespace timbra
