// Disk limits and crash recovery for takes (`Recovery.swift` on the Mac, docs/WINDOWS-PORTING.md §6).
#pragma once
#include "Model.h"

namespace timbra
{
/// 24-bit takes at 48 kHz: how much disk a recording needs, and when to warn or stop.
namespace DiskLimits
{
    constexpr juce::int64 reserve = 300'000'000;        // never fill the disk past this
    constexpr juce::int64 stopBelow = 150'000'000;      // stop a take below this
    constexpr int minSeconds = 120, warnMinutes = 30;

    constexpr juce::int64 bytesPerSecond (int channels) { return (juce::int64) kRate * 3 * channels; }
    constexpr bool canStart (juce::int64 freeBytes, int channels) { return freeBytes >= minSeconds * bytesPerSecond (channels) + reserve; }
    constexpr bool mustStop (juce::int64 freeBytes) { return freeBytes < stopBelow; }
    constexpr double minutesLeft (juce::int64 freeBytes, int channels)
    {
        return freeBytes <= reserve ? 0.0 : (double) (freeBytes - reserve) / (double) bytesPerSecond (channels) / 60.0;
    }
    constexpr bool shouldWarn (juce::int64 freeBytes, int channels) { return minutesLeft (freeBytes, channels) < warnMinutes; }
}

/// What is being recorded, written next to project.json while a take runs so a crash can be undone.
/// Same file and fields as the Mac app, so either one can recover the other's take.
namespace Recovery
{
    struct Take { juce::String trackId, file; double start = 0; };

    /// Writes the marker and remembers the project folder in `settings` (if given).
    void begin (const juce::File& projectFolder, const std::vector<Take>& takes, juce::PropertiesFile* settings);
    /// The take ended normally: removes both.
    void end (const juce::File& projectFolder, juce::PropertiesFile* settings);
    /// The project folder of a take that never ended, or none.
    juce::File pendingFolder (const juce::PropertiesFile& settings);
    /// The takes in the folder's marker (empty if there is none).
    std::vector<Take> read (const juce::File& projectFolder);

    /// A WAV whose writer died never got its sizes filled in. Sets the RIFF and data chunk sizes from
    /// the file's real length. False if it isn't a WAV this understands.
    bool repairWav (const juce::File& file);
}
} // namespace timbra
