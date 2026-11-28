// Timbra for Windows: the project model. Field names and defaults match the macOS app's
// project.json exactly (docs/WINDOWS-PORTING.md §7), so projects open on either platform.
// Unknown fields are kept and written back, so nothing the other version saved is lost.
#pragma once
#include <JuceHeader.h>
#include <optional>

namespace timbra
{
constexpr double kRate = 48000.0;

inline juce::String newId() { return juce::Uuid().toDashedString().toUpperCase(); }

struct GateSettings { bool enabled = false; float threshold = -45; int humHz = 0; bool lowCut = false;
    bool active() const { return enabled || humHz != 0 || lowCut; } };

struct EQSettings
{
    bool enabled = false;
    float low = 0, mid = 0, high = 0;              // legacy 3-band values
    std::array<float, 9> bands { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    struct Band { const char* name; const char* shortName; double low, high; const char* sound; };
    static const std::array<Band, 9>& bandInfo();
};

struct CompSettings { bool enabled = false; float threshold = -20, headroom = 5, makeup = 0; };
struct DelaySettings { bool enabled = false; int note = 2; float feedback = 30, mix = 20, tone = 6000;
    static const std::array<juce::String, 5>& noteNames();
    static double beats(int note); };
struct ReverbSettings { bool enabled = false; int preset = 1; float mix = 25;
    static const std::array<juce::String, 7>& presetNames(); };

struct ClipProcessing
{
    juce::String noise;                            // "", "denoise", "voiceClean"
    float denoiseReduction = 15, voiceStrength = 30;
    bool enhance = false;
    juce::String volume = "unchanged";             // unchanged | normalize | gain
    float gain = 6;
    bool isEmpty() const { return noise.isEmpty() && !enhance && (volume == "unchanged" || (volume == "gain" && gain == 0)); }
    juce::String summary() const;
};

struct Clip
{
    juce::String id = newId();
    juce::String file;
    double fileLength = 0, start = 0, offset = 0, duration = 0, fadeIn = 0, fadeOut = 0;
    juce::String originalFile, cleanup;
    std::optional<ClipProcessing> processing;
    juce::var extra;                                // fields this version doesn't know
    double end() const { return start + duration; }
    void normalise();
    /// The parts before and after a timeline time inside the clip (the right one gets a new id).
    std::pair<Clip, Clip> split (double time) const;
    bool operator==(const Clip&) const;
};

struct Track
{
    juce::String id = newId();
    juce::String name = "Track 1";
    int inputChannel = 0;
    bool stereo = false, armed = false, monitor = false;
    float volume = 1, pan = 0;
    bool mute = false, solo = false;
    float boost = 0;                                 // dB 0…24
    GateSettings gate;
    EQSettings eq;
    CompSettings comp;
    DelaySettings delay;
    ReverbSettings reverb;
    std::vector<Clip> clips;
    juce::var extra;
    float boostGain() const { return juce::Decibels::decibelsToGain(boost); }
    bool anyFX() const { return eq.enabled || comp.enabled || reverb.enabled || delay.enabled || gate.active(); }
    juce::String inputLabel() const { return stereo ? "Stereo" : "In " + juce::String(inputChannel + 1); }
};

struct Project
{
    int version = 1;
    double sampleRate = kRate;
    std::vector<Track> tracks;
    float masterVolume = 1;
    bool loopEnabled = false;
    double loopStart = 0, loopEnd = 8;
    double tempo = 120;
    int beatsPerBar = 4;
    bool metronome = false, countIn = false, snap = false;
    juce::var masterPlugins;                         // kept as-is (Audio Unit entries from the Mac)
    juce::var extra;

    double duration() const;
    bool anySolo() const;
    bool isAudible(const Track& t) const { return !t.mute && (!anySolo() || t.solo); }
    double beatLength() const { return 60.0 / tempo; }
    double barLength() const { return beatLength() * beatsPerBar; }
    double snapped(double t) const { return snap ? std::round(t / beatLength()) * beatLength() : t; }
    int indexOf(const juce::String& trackId) const;

    juce::String toJSON() const;
    static Project fromJSON(const juce::String& text, juce::String& error);
};

/// Linear gain ↔ fader position (squared, +6 dB at the top), as on the Mac.
namespace Gain
{
    constexpr float maxGain = 2.0f;
    inline double position(float g) { return std::sqrt(juce::jmax(0.0f, g) / maxGain); }
    inline float gain(double pos) { return (float) (pos * pos) * maxGain; }
    inline juce::String dbText(float g) { return g < 0.0001f ? "-inf dB" : juce::String(juce::Decibels::gainToDecibels(g), 1) + " dB"; }
}
} // namespace timbra
