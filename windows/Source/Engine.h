// The audio engine: one device callback that plays every track through its Strip, adds live
// monitoring, the metronome and the master, and writes takes while recording. The project the
// callback plays is an immutable snapshot swapped in from the message thread, so the audio thread
// never sees a half-edited project (docs/WINDOWS-PORTING.md §9: never re-route while audio runs).
#pragma once
#include "Strip.h"
#include "Plugins.h"
#include "SendOutput.h"
#include <map>

namespace timbra
{
/// A decoded audio file plus its waveform overview (max |sample| per 256 frames).
struct AudioData
{
    juce::AudioBuffer<float> buffer;
    double rate = kRate;
    std::vector<float> peaks;
    static constexpr int peakBlock = 256;
    static std::shared_ptr<AudioData> load (const juce::File& file);
    void computePeaks();
};
using AudioMap = std::map<juce::String, std::shared_ptr<const AudioData>>;

class Engine : public juce::AudioIODeviceCallback
{
public:
    Engine();
    ~Engine() override;

    juce::AudioDeviceManager devices;
    juce::String openDevices (const juce::XmlElement* saved);

    /// Message thread: the project, audio and master plugins to play from now on.
    void publish (const Project& project, const AudioMap& audio, std::shared_ptr<const PluginChain> master = {});

    // Also Send To: a second output device that gets a copy of the master output.
    SendRing sendRing;
    /// Output devices of the current device type, without the main one.
    juce::StringArray outputDeviceNames() const;
    /// Opens the send device (empty name = off); returns an error message, or empty.
    juce::String openSend (const juce::String& name);
    const juce::String& sendDeviceName() const { return sendOutput.deviceName(); }
    std::function<void (const juce::String&)> onSendError;

    // Transport
    void play (double from);
    void stop();
    bool isPlaying() const { return playing.load(); }
    double position() const { return pos.load(); }
    void setPosition (double t) { pos.store (juce::jmax (0.0, t)); }

    // Recording
    struct TakeRequest { juce::String trackId; std::vector<int> channels; juce::File file; };
    struct TakeResult { juce::String trackId; juce::File file; double start = 0; std::vector<float> peaks; };
    juce::String startRecording (const std::vector<TakeRequest>& takes, double at, bool countIn, double barLength);
    std::vector<TakeResult> stopRecording();
    bool isRecording() const { return recording.load(); }
    double recordStart() const { return recStart; }
    /// Live waveform of a take while recording (peaks per 256 input frames).
    std::vector<float> livePeaks (const juce::String& trackId) const;

    // Meters
    float inputLevel (int channel) const { return channel >= 0 && channel < 8 ? inLevel[(size_t) channel].load() : 0.0f; }
    void decayMeters();
    std::pair<float, float> masterLevel() const { return { masterL.load(), masterR.load() }; }
    float trackLevel (const juce::String& id);
    int inputChannels() const;
    juce::String deviceName() const;
    double deviceRate() const;
    double latencySeconds() const;

    /// Offline render of the mix at 48 kHz (export, tests). `sink` gets stereo blocks. With a plugin
    /// chain the render is delayed by the chain's latency and that much is dropped from the start.
    static void render (const Project& project, const AudioMap& audio, double start, double end,
                        const std::function<void (const juce::AudioBuffer<float>&, int)>& sink,
                        const PluginChain* master = nullptr);
    /// Where an export ends: the project plus the longer of the reverb tail and the plugins' tail.
    static double exportLength (const Project& project, const PluginChain* master);

    // juce::AudioIODeviceCallback
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;

private:
    struct Snapshot
    {
        Project project;
        AudioMap audio;
        std::vector<std::shared_ptr<Strip>> strips;   // same order as project.tracks
        std::shared_ptr<const PluginChain> master;
    };
    std::shared_ptr<const Snapshot> snapshot;
    std::shared_ptr<const Snapshot> retired;   // message thread: the audio thread never drops the last reference
    std::map<juce::String, std::shared_ptr<Strip>> strips;   // message thread: kept across snapshots
    double rate = kRate;
    int blockSize = 512;

    std::atomic<bool> playing { false }, recording { false };
    std::atomic<double> pos { 0 };
    double recStart = 0;

    struct Take
    {
        TakeRequest request;
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
        std::vector<float> peaks;
        std::atomic<size_t> peakCount { 0 };
        float accum = 0; int accumN = 0;
        juce::int64 frames = 0;
    };
    std::vector<std::unique_ptr<Take>> takes;
    juce::TimeSliceThread diskThread { "Timbra disk writer" };
    juce::AudioBuffer<float> scratch, mix;

    SendOutput sendOutput { sendRing };
    std::array<std::atomic<float>, 8> inLevel {};
    std::atomic<float> masterL { 0 }, masterR { 0 };

    static void renderTrack (const Snapshot& s, size_t trackIndex, double t0, double step, int n, bool playing,
                             const double* loop, juce::AudioBuffer<float>& out);
    static void addClick (const Project& p, double t0, double step, int n, double clicksBefore, juce::AudioBuffer<float>& out);
};
} // namespace timbra
