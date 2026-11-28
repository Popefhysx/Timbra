// "Also Send To": a copy of the master output (after the plugins) goes to a second output device,
// such as a virtual cable that vMix or OBS takes as its input. The main callback writes into a
// lock-free ring; the second device reads it, resampling to its own clock and absorbing drift.
#pragma once
#include "Model.h"

namespace timbra
{
class SendRing
{
public:
    std::atomic<double> sourceRate { kRate };   // the writer's device rate
    std::atomic<bool> active { false };

    /// Audio thread of the main device: a stereo block, dropped whole when the ring is full.
    void write (const juce::AudioBuffer<float>& block, int n);
    /// Audio thread of the second device: fills `n` frames at `outRate`. Silence (and false) while
    /// the ring primes or after it ran dry.
    bool read (float* const* out, int numChannels, int n, double outRate);
    /// Reader side, while the second device is stopped: wait for the ring to fill again.
    void restart() { primed = false; }
    int underruns() const { return dropouts.load(); }

    static constexpr int margin = 256;          // frames of headroom above what a callback needs, as on the Mac

private:
    static constexpr int capacity = 16384;
    juce::AbstractFifo fifo { capacity };
    juce::AudioBuffer<float> ring { 2, capacity }, linear { 2, capacity };
    std::array<juce::LagrangeInterpolator, 2> resampler;
    std::atomic<int> writeBlock { 256 }, dropouts { 0 };
    bool primed = false;
    double fill = 0;                            // smoothed number of frames waiting
};

/// The second device, opened straight from a device type of the main audio device manager.
class SendOutput : private juce::AudioIODeviceCallback
{
public:
    explicit SendOutput (SendRing& r) : ring (r) {}
    ~SendOutput() override { stop(); }

    /// Opens `deviceName`; returns an error message, or empty when it's playing.
    juce::String start (juce::AudioIODeviceType& type, const juce::String& deviceName);
    void stop();
    const juce::String& deviceName() const { return name; }
    std::function<void (const juce::String&)> onError;   // message thread: the device failed or went away

private:
    SendRing& ring;
    std::unique_ptr<juce::AudioIODevice> device;
    juce::String name;
    double rate = kRate;

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* d) override { rate = d->getCurrentSampleRate(); }
    void audioDeviceStopped() override {}
    void audioDeviceError (const juce::String& message) override;

    JUCE_DECLARE_WEAK_REFERENCEABLE (SendOutput)
};
} // namespace timbra
