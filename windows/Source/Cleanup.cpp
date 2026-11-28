#include "Cleanup.h"
#include "Engine.h"

namespace timbra
{
std::unique_ptr<juce::AudioFormatWriter> makeWavWriter (const juce::File& file, double rate, int channels, int bits)
{
    file.deleteFile();
    file.getParentDirectory().createDirectory();
    auto stream = file.createOutputStream();
    if (stream == nullptr) return nullptr;
    std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (stream.get(), rate, (unsigned) channels, bits, {}, 0));
    if (w != nullptr) stream.release();          // the writer owns the stream now
    return w;
}

bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double rate, int bits)
{
    auto w = makeWavWriter (file, rate, audio.getNumChannels(), bits);
    return w != nullptr && w->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
}

juce::File bundledTool (const juce::String& baseName)
{
   #if JUCE_WINDOWS
    auto name = baseName + ".exe";
   #else
    auto name = baseName;
   #endif
    auto f = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (name);
    return f.existsAsFile() ? f : juce::File();
}

juce::AudioBuffer<float> exactLength (const juce::AudioBuffer<float>& in, int channels, int frames)
{
    juce::AudioBuffer<float> out (channels, frames);
    out.clear();
    for (int c = 0; c < channels; ++c)
        out.copyFrom (c, 0, in, c, 0, juce::jmin (frames, in.getNumSamples()));
    return out;
}

// MARK: Denoise

namespace Denoise
{
namespace
{
std::vector<float> sqrtHann()
{
    std::vector<float> w ((size_t) size);
    for (int i = 0; i < size; ++i) w[(size_t) i] = std::sqrt (0.5f - 0.5f * std::cos (2 * juce::MathConstants<float>::pi * i / size));
    return w;
}

/// Power per bin (0…size/2) of one windowed frame, using JUCE's full-spectrum real FFT.
void spectrum (juce::dsp::FFT& fft, const float* x, const std::vector<float>& window, std::vector<float>& work)
{
    for (int i = 0; i < size; ++i) work[(size_t) i] = x[i] * window[(size_t) i];
    std::fill (work.begin() + size, work.end(), 0.0f);
    fft.performRealOnlyForwardTransform (work.data());
}
} // namespace

juce::String process (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, double rate, float reduction,
                      std::optional<juce::Range<double>> profile, const std::function<void (double)>& progress)
{
    const int channels = in.getNumChannels(), total = in.getNumSamples();
    if (channels < 1 || total < 1) return "The recording couldn't be read.";
    constexpr int bins = size / 2 + 1;
    juce::dsp::FFT fft (11);
    auto window = sqrtHann();
    std::vector<float> work ((size_t) size * 2);

    // 1. Learn the noise: from the profile range, or the quietest 8% of non-silent frames.
    std::vector<int> starts;
    if (profile)
    {
        auto a = juce::jmax (0, (int) (profile->getStart() * rate)), b = juce::jmin (total, (int) (profile->getEnd() * rate));
        for (int s = a; s < juce::jmax (a + 1, b - size); s += hop) starts.push_back (s);
    }
    else
    {
        std::vector<std::pair<int, float>> levels;
        for (int f = 0; f + size <= total; f += size)
        {
            float e = 0;
            for (int c = 0; c < channels; ++c)
            {
                auto* d = in.getReadPointer (c, f);
                for (int i = 0; i < size; ++i) e += d[i] * d[i];
            }
            e /= (float) (size * channels);
            if (e > 1e-12f) levels.push_back ({ f, e });
        }
        std::sort (levels.begin(), levels.end(), [] (auto& x, auto& y) { return x.second < y.second; });
        auto keep = (size_t) juce::jmax (8, (int) levels.size() * 8 / 100);
        for (size_t i = 0; i < juce::jmin (keep, levels.size()); ++i) starts.push_back (levels[i].first);
    }
    std::vector<float> noise ((size_t) bins, 0.0f);
    int count = 0;
    for (auto s : starts)
    {
        if (s + size > total) continue;
        for (int c = 0; c < channels; ++c)
        {
            spectrum (fft, in.getReadPointer (c, s), window, work);
            for (int k = 0; k < bins; ++k) noise[(size_t) k] += work[(size_t) (2 * k)] * work[(size_t) (2 * k)] + work[(size_t) (2 * k + 1)] * work[(size_t) (2 * k + 1)];
        }
        count += channels;
    }
    if (count == 0) return "There was no noise to learn from (the chosen part is silent).";
    bool any = false;
    for (auto& n : noise) { n /= (float) count; any = any || n > 0; }
    if (! any) return "There was no noise to learn from (the chosen part is silent).";

    // Round-trip scale of forward + inverse (JUCE's inverse may or may not divide by N).
    float roundTrip = 1;
    {
        std::vector<float> probe ((size_t) size * 2, 0.0f);
        probe[3] = 1;
        fft.performRealOnlyForwardTransform (probe.data());
        fft.performRealOnlyInverseTransform (probe.data());
        roundTrip = probe[3];
    }
    const float floorGain = std::pow (10.0f, -juce::jmax (0.0f, reduction) / 20.0f);
    const float oversubtract = 2;
    const float olaScale = 1.0f / (2.0f * roundTrip);       // Hann² overlap at 75% sums to 2

    // 2. Remove: spectral subtraction with frequency and time smoothing (same constants as the Mac).
    out.setSize (channels, total);
    std::vector<std::vector<float>> inBuf ((size_t) channels, std::vector<float> ((size_t) size, 0.0f));
    std::vector<std::vector<float>> outBuf ((size_t) channels, std::vector<float> ((size_t) size, 0.0f));
    std::vector<std::vector<float>> spec ((size_t) channels, std::vector<float> ((size_t) size * 2, 0.0f));
    std::vector<float> gains ((size_t) bins, 1.0f), smoothed ((size_t) bins, 1.0f), spread ((size_t) bins), power ((size_t) bins);
    const int latency = size - hop;
    int toSkip = latency, written = 0, fed = 0, lastReport = 0;
    while (written < total)
    {
        auto got = juce::jmin (hop, total - fed);
        if (got < 0) got = 0;
        for (int c = 0; c < channels; ++c)
        {
            auto& b = inBuf[(size_t) c];
            std::move (b.begin() + hop, b.end(), b.begin());
            for (int i = 0; i < hop; ++i) b[(size_t) (size - hop + i)] = i < got ? in.getSample (c, fed + i) : 0.0f;
        }
        fed += got;

        std::fill (power.begin(), power.end(), 0.0f);
        for (int c = 0; c < channels; ++c)
        {
            auto& w = spec[(size_t) c];
            spectrum (fft, inBuf[(size_t) c].data(), window, w);
            for (int k = 0; k < bins; ++k) power[(size_t) k] += w[(size_t) (2 * k)] * w[(size_t) (2 * k)] + w[(size_t) (2 * k + 1)] * w[(size_t) (2 * k + 1)];
        }
        for (int k = 0; k < bins; ++k)
        {
            auto p = power[(size_t) k] / (float) channels;
            gains[(size_t) k] = p > 0 ? juce::jmax (floorGain, std::sqrt (juce::jmax (0.0f, 1.0f - oversubtract * noise[(size_t) k] / p))) : floorGain;
        }
        for (int k = 0; k < bins; ++k)
        {
            auto a = juce::jmax (0, k - 2), b = juce::jmin (bins - 1, k + 2);
            float s = 0;
            for (int j = a; j <= b; ++j) s += gains[(size_t) j];
            spread[(size_t) k] = s / (float) (b - a + 1);
        }
        for (int k = 0; k < bins; ++k)
        {
            auto g = spread[(size_t) k];
            smoothed[(size_t) k] = g > smoothed[(size_t) k] ? 0.3f * smoothed[(size_t) k] + 0.7f * g : 0.75f * smoothed[(size_t) k] + 0.25f * g;
        }
        for (int c = 0; c < channels; ++c)
        {
            auto& w = spec[(size_t) c];
            for (int k = 0; k < bins; ++k) { w[(size_t) (2 * k)] *= smoothed[(size_t) k]; w[(size_t) (2 * k + 1)] *= smoothed[(size_t) k]; }
            for (int k = 1; k < size / 2; ++k)       // mirror for the full-spectrum inverse
            {
                w[(size_t) (2 * (size - k))] *= smoothed[(size_t) k];
                w[(size_t) (2 * (size - k) + 1)] *= smoothed[(size_t) k];
            }
            fft.performRealOnlyInverseTransform (w.data());
            auto& o = outBuf[(size_t) c];
            for (int i = 0; i < size; ++i) o[(size_t) i] += w[(size_t) i] * window[(size_t) i] * olaScale;
        }
        auto start = 0;
        if (toSkip > 0) { start = juce::jmin (hop, toSkip); toSkip -= start; }
        auto n = juce::jmin (hop - start, total - written);
        if (n > 0)
        {
            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < n; ++i)
                    out.setSample (c, written + i, juce::jlimit (-1.0f, 1.0f, outBuf[(size_t) c][(size_t) (start + i)]));
            written += n;
        }
        for (int c = 0; c < channels; ++c)
        {
            auto& o = outBuf[(size_t) c];
            std::move (o.begin() + hop, o.end(), o.begin());
            std::fill (o.end() - hop, o.end(), 0.0f);
        }
        if (written - lastReport > 96000) { lastReport = written; progress ((double) written / total); }
    }
    progress (1);
    return {};
}
} // namespace Denoise

// MARK: Enhance

namespace
{
/// RBJ cookbook biquad, transposed direct form II (same as the Mac's Enhance).
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    Biquad (float B0, float B1, float B2, float A0, float A1, float A2) : b0 (B0 / A0), b1 (B1 / A0), b2 (B2 / A0), a1 (A1 / A0), a2 (A2 / A0) {}
    float run (float x) { auto y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    static Biquad highPass (float f, float q, float rate)
    {
        auto w = 2 * juce::MathConstants<float>::pi * f / rate, alpha = std::sin (w) / (2 * q), c = std::cos (w);
        return { (1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + alpha, -2 * c, 1 - alpha };
    }
    static Biquad peaking (float f, float q, float db, float rate)
    {
        auto a = std::pow (10.0f, db / 40), w = 2 * juce::MathConstants<float>::pi * f / rate, alpha = std::sin (w) / (2 * q), c = std::cos (w);
        return { 1 + alpha * a, -2 * c, 1 - alpha * a, 1 + alpha / a, -2 * c, 1 - alpha / a };
    }
    static Biquad highShelf (float f, float db, float rate)
    {
        auto a = std::pow (10.0f, db / 40), w = 2 * juce::MathConstants<float>::pi * f / rate, c = std::cos (w);
        auto alpha = std::sin (w) / 2 * std::sqrt (2.0f), s = 2 * std::sqrt (a) * alpha;
        return { a * ((a + 1) + (a - 1) * c + s), -2 * a * ((a - 1) + (a + 1) * c), a * ((a + 1) + (a - 1) * c - s),
                 (a + 1) - (a - 1) * c + s, 2 * ((a - 1) - (a + 1) * c), (a + 1) - (a - 1) * c - s };
    }
};

/// Feed-forward peak compressor in dB: 3:1 above -22 dBFS, 5 ms / 120 ms.
struct Compressor
{
    float attack, release, env = -120;
    explicit Compressor (float rate) : attack (std::exp (-1 / (0.005f * rate))), release (std::exp (-1 / (0.120f * rate))) {}
    float gain (float level)
    {
        auto db = 20 * std::log10 (juce::jmax (level, 1e-6f));
        env = db > env ? attack * env + (1 - attack) * db : release * env + (1 - release) * db;
        auto over = env + 22;
        return over > 0 ? std::pow (10.0f, -over * (1 - 1.0f / 3) / 20) : 1.0f;
    }
};

/// Look-ahead peak limiter (5 ms) with a hard final clamp at the ceiling.
struct Limiter
{
    int delay;
    float ceiling, release, attack, env = 0, g = 1;
    std::vector<std::vector<float>> buffer;
    int pos = 0;
    Limiter (int channels, float rate, float c) : delay ((int) (0.005f * rate)), ceiling (c),
        release (std::exp (-1 / (0.080f * rate))), attack (std::exp (-1 / ((float) (int) (0.005f * rate) / 4))),
        buffer ((size_t) channels, std::vector<float> ((size_t) (int) (0.005f * rate), 0.0f)) {}
    void run (float* frame, int channels)
    {
        float peak = 0;
        for (int c = 0; c < channels; ++c) peak = juce::jmax (peak, std::abs (frame[c]));
        env = juce::jmax (peak, env * release);
        auto target = env > ceiling ? ceiling / env : 1.0f;
        g = target < g ? attack * g + (1 - attack) * target : target + (g - target) * release;
        g = juce::jmin (g, 1.0f);
        for (int c = 0; c < channels; ++c)
        {
            auto delayed = buffer[(size_t) c][(size_t) pos];
            buffer[(size_t) c][(size_t) pos] = frame[c];
            frame[c] = juce::jlimit (-ceiling, ceiling, delayed * g);
        }
        pos = (pos + 1) % delay;
    }
};
} // namespace

void Enhance::process (juce::AudioBuffer<float>& audio, double rateD, bool enhance, Volume volume, float gainDb,
                       const std::function<void (double)>& progress)
{
    const int channels = audio.getNumChannels(), total = audio.getNumSamples();
    const auto rate = (float) rateD;
    float pre = 1;
    if (enhance)
    {
        float peak = 0;
        for (int c = 0; c < channels; ++c) peak = juce::jmax (peak, audio.getMagnitude (c, 0, total));
        pre = peak > 1e-6f ? 0.708f / peak : 1.0f;          // -3 dBFS
    }
    std::vector<std::vector<Biquad>> filters ((size_t) channels);
    if (enhance)
        for (auto& f : filters)
            f = { Biquad::highPass (80, 0.707f, rate), Biquad::peaking (250, 1, -2.5f, rate),
                  Biquad::peaking (3200, 1, 3, rate), Biquad::highShelf (10000, 2.5f, rate) };
    Compressor comp (rate);
    float peak2 = 0;
    for (int i = 0; i < total; ++i)
    {
        float level = 0;
        for (int c = 0; c < channels; ++c)
        {
            auto x = audio.getSample (c, i) * pre;
            for (auto& f : filters[(size_t) c]) x = f.run (x);
            audio.setSample (c, i, x);
            level = juce::jmax (level, std::abs (x));
        }
        if (enhance) { auto g = comp.gain (level); for (int c = 0; c < channels; ++c) audio.setSample (c, i, audio.getSample (c, i) * g); }
        for (int c = 0; c < channels; ++c) peak2 = juce::jmax (peak2, std::abs (audio.getSample (c, i)));
        if ((i & 0xffff) == 0) progress (0.5 * i / juce::jmax (1, total));
    }
    float gain = 1;
    switch (volume)
    {
        case Volume::normalize: gain = peak2 > 1e-6f ? ceiling / peak2 : 1; break;
        case Volume::gain: gain = std::pow (10.0f, gainDb / 20) * (enhance && peak2 > 1e-6f ? ceiling / peak2 : 1); break;
        case Volume::unchanged: gain = enhance && peak2 > 1e-6f ? ceiling / peak2 : 1; break;
    }
    Limiter lim (channels, rate, ceiling);
    juce::AudioBuffer<float> result (channels, total);
    std::vector<float> frame ((size_t) channels);
    int written = 0, skip = lim.delay;
    auto emit = [&]
    {
        if (skip > 0) { --skip; return; }
        if (written >= total) return;
        for (int c = 0; c < channels; ++c) result.setSample (c, written, frame[(size_t) c]);
        ++written;
    };
    for (int i = 0; i < total; ++i)
    {
        for (int c = 0; c < channels; ++c) frame[(size_t) c] = audio.getSample (c, i) * gain;
        lim.run (frame.data(), channels);
        emit();
        if ((i & 0xffff) == 0) progress (0.5 + 0.5 * i / juce::jmax (1, total));
    }
    while (written < total) { std::fill (frame.begin(), frame.end(), 0.0f); lim.run (frame.data(), channels); emit(); }
    audio = std::move (result);
    progress (1);
}

// MARK: Voice Clean

juce::File VoiceClean::tool()
{
    return bundledTool ("deep-filter");
}

juce::String VoiceClean::process (const juce::File& source, const juce::File& dest, float strength)
{
    auto exe = tool();
    if (exe == juce::File()) return "Voice Clean isn't installed in this copy of Timbra.";
    auto data = AudioData::load (source);
    if (data == nullptr) return "The recording couldn't be read.";
    auto work = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("timbra-voiceclean-" + juce::Uuid().toString());
    work.createDirectory();
    // The tool reads float or 16-bit WAVs (not 24-bit) and returns 30 ms less than it's given:
    // feed a float copy with 0.1 s of extra silence, then cut the result to the exact length.
    auto total = data->buffer.getNumSamples();
    auto padded = exactLength (data->buffer, data->buffer.getNumChannels(), total + 4800);
    auto in = work.getChildFile ("in.wav");
    if (! writeWav (in, padded, data->rate, 32)) { work.deleteRecursively(); return "Couldn't write a temporary file."; }
    juce::ChildProcess p;
    juce::StringArray args { exe.getFullPathName(), "-D", "-a", juce::String ((int) juce::jlimit (1.0f, maxStrength, strength)),
                             "-o", work.getChildFile ("out").getFullPathName(), in.getFullPathName() };
    if (! p.start (args, juce::ChildProcess::wantStdErr)) { work.deleteRecursively(); return "Voice Clean couldn't start."; }
    auto log = p.readAllProcessOutput();
    p.waitForProcessToFinish (-1);
    auto cleaned = AudioData::load (work.getChildFile ("out").getChildFile ("in.wav"));
    if (p.getExitCode() != 0 || cleaned == nullptr)
    {
        work.deleteRecursively();
        return "Voice Clean couldn't process this recording. " + juce::StringArray::fromLines (log.trim()).joinIntoString (" ").getLastCharacters (200);
    }
    auto ok = writeWav (dest, exactLength (cleaned->buffer, cleaned->buffer.getNumChannels(), total), data->rate, 24);
    work.deleteRecursively();
    return ok ? juce::String() : "Couldn't write the cleaned recording.";
}

// MARK: chain

juce::String renderProcessing (const juce::File& source, const juce::File& dest, const ClipProcessing& s,
                               std::optional<juce::Range<double>> noiseRange, const std::function<void (double)>& progress)
{
    auto finishing = s.enhance || s.volume != "unchanged";
    auto current = source;
    juce::TemporaryFile temp (".wav");      // removed on every return path
    if (s.noise == "voiceClean")
    {
        auto step = finishing ? temp.getFile() : dest;
        auto error = VoiceClean::process (source, step, s.voiceStrength);
        if (error.isNotEmpty()) return error;
        current = step;
        progress (finishing ? 0.5 : 1.0);
    }
    std::shared_ptr<AudioData> data;
    if (s.noise == "denoise" || finishing)
    {
        data = AudioData::load (current);
        if (data == nullptr) return "The recording couldn't be read.";
    }
    if (s.noise == "denoise")
    {
        juce::AudioBuffer<float> out;
        auto error = Denoise::process (data->buffer, out, data->rate, s.denoiseReduction, noiseRange,
                                       [&] (double p) { progress (p * (finishing ? 0.5 : 1.0)); });
        if (error.isNotEmpty()) return error;
        data->buffer = std::move (out);
    }
    if (finishing)
    {
        auto volume = s.volume == "normalize" ? Enhance::Volume::normalize : s.volume == "gain" ? Enhance::Volume::gain : Enhance::Volume::unchanged;
        auto start = s.noise.isEmpty() ? 0.0 : 0.5;
        Enhance::process (data->buffer, data->rate, s.enhance, volume, s.gain, [&] (double p) { progress (start + p * (1 - start)); });
    }
    if (data != nullptr && ! writeWav (dest, data->buffer, data->rate, 24)) return "Couldn't write the cleaned recording.";
    return {};
}

// MARK: Remove Silence

std::vector<juce::Range<double>> SilenceRemoval::keptRanges (const Clip& clip, const std::vector<float>& peaks, const SilenceSettings& s)
{
    const double block = AudioData::peakBlock / kRate;
    auto first = (int) (clip.offset / block), count = (int) std::ceil (clip.duration / block);
    if (count <= 0 || first >= (int) peaks.size()) return { { 0.0, clip.duration } };
    auto limit = std::pow (10.0f, s.threshold / 20);
    std::vector<bool> loud ((size_t) count);
    for (int i = 0; i < count; ++i) loud[(size_t) i] = first + i < (int) peaks.size() && peaks[(size_t) (first + i)] > limit;
    std::vector<juce::Range<double>> silences;
    for (int i = 0; i < count;)
    {
        if (loud[(size_t) i]) { ++i; continue; }
        auto j = i;
        while (j < count && ! loud[(size_t) j]) ++j;
        auto a = i * block, b = juce::jmin (clip.duration, j * block);
        if (b - a >= s.minSilence)
        {
            // Keep a margin of the silence next to sound; at the very start or end only on the sound side.
            auto start = i == 0 ? 0.0 : a + s.keep, end = j >= count ? clip.duration : b - s.keep;
            if (end > start) silences.push_back ({ start, end });
        }
        i = j;
    }
    std::vector<juce::Range<double>> kept;
    double cursor = 0;
    for (auto& cut : silences)
    {
        if (cut.getStart() > cursor) kept.push_back ({ cursor, cut.getStart() });
        cursor = cut.getEnd();
    }
    if (cursor < clip.duration) kept.push_back ({ cursor, clip.duration });
    kept.erase (std::remove_if (kept.begin(), kept.end(), [] (auto& r) { return r.getLength() < 0.05; }), kept.end());   // stray clicks
    return kept;
}

float SilenceRemoval::autoThreshold (const Clip& clip, const std::vector<float>& peaks)
{
    const double block = AudioData::peakBlock / kRate;
    auto first = juce::jmax (0, (int) (clip.offset / block)), last = juce::jmin ((int) peaks.size(), first + (int) (clip.duration / block));
    if (last <= first) return -50;
    std::vector<float> sorted;
    for (int i = first; i < last; ++i) if (peaks[(size_t) i] > 1e-7f) sorted.push_back (peaks[(size_t) i]);
    if (sorted.empty()) return -50;
    std::sort (sorted.begin(), sorted.end());
    auto floorDb = 20 * std::log10 (sorted[sorted.size() / 10]);
    return juce::jlimit (-70.0f, -25.0f, std::round (floorDb + 12));
}
} // namespace timbra
