// Clip clean-up, ported exactly from the macOS app (docs/WINDOWS-PORTING.md §5):
// Denoise (learned noise print), Enhance voice + volume (normalize / gain through a limiter),
// Voice Clean (DeepFilterNet's command-line tool), and Remove Silence. All of it works on a copy:
// the original recording is always kept.
#pragma once
#include "Model.h"
#include <optional>

namespace timbra
{
namespace Denoise
{
    constexpr int size = 2048, hop = size / 4;
    /// `profile`: seconds in the file to learn the noise from; none = the quietest 8% of frames.
    /// Returns an error message, or empty on success. The output has exactly the input's length.
    juce::String process (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, double rate, float reduction,
                          std::optional<juce::Range<double>> profile, const std::function<void (double)>& progress);
}

namespace Enhance
{
    constexpr float ceiling = 0.891f;     // -1 dBFS
    enum class Volume { unchanged, normalize, gain };
    void process (juce::AudioBuffer<float>& audio, double rate, bool enhance, Volume volume, float gainDb,
                  const std::function<void (double)>& progress);
}

namespace VoiceClean
{
    juce::File tool();                     // deep-filter(.exe) next to Timbra, or none
    constexpr float maxStrength = 100;
    juce::String process (const juce::File& source, const juce::File& dest, float strength);
}

/// The whole clean-up chain for one clip: noise removal, then enhance, then volume. Writes `dest`.
juce::String renderProcessing (const juce::File& source, const juce::File& dest, const ClipProcessing& s,
                               std::optional<juce::Range<double>> noiseRange, const std::function<void (double)>& progress);

/// A new WAV writer for `file` (replacing it), or null if it can't be created.
std::unique_ptr<juce::AudioFormatWriter> makeWavWriter (const juce::File& file, double rate, int channels, int bits = 24);
bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double rate, int bits = 24);

/// A helper program shipped next to Timbra (".exe" added on Windows), or none if it's missing.
juce::File bundledTool (const juce::String& baseName);

/// A copy of `in` with exactly `channels` x `frames`, zero-padded or cut.
juce::AudioBuffer<float> exactLength (const juce::AudioBuffer<float>& in, int channels, int frames);

struct SilenceSettings
{
    float threshold = -50;        // dB; quieter than this counts as silence
    double minSilence = 0.5;      // seconds; shorter pauses are left alone
    double keep = 0.15;           // seconds kept either side of the sound
    bool closeGaps = false, wholeTrack = false;
};

namespace SilenceRemoval
{
    /// Parts of the clip to keep, in clip-relative seconds, from waveform peaks (one per 256 frames at 48 kHz).
    std::vector<juce::Range<double>> keptRanges (const Clip& clip, const std::vector<float>& peaks, const SilenceSettings& s);
    /// 12 dB above the take's noise floor (its quietest 10%), within -70…-25 dB.
    float autoThreshold (const Clip& clip, const std::vector<float>& peaks);
}
} // namespace timbra
