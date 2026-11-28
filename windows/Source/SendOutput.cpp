#include "SendOutput.h"

namespace timbra
{
void SendRing::write (const juce::AudioBuffer<float>& block, int n)
{
    if (! active.load() || n > fifo.getFreeSpace()) return;
    writeBlock.store (n);
    auto scope = fifo.write (n);
    for (int c = 0; c < 2; ++c)
    {
        auto* from = block.getReadPointer (c);
        if (scope.blockSize1 > 0) juce::FloatVectorOperations::copy (ring.getWritePointer (c, scope.startIndex1), from, scope.blockSize1);
        if (scope.blockSize2 > 0) juce::FloatVectorOperations::copy (ring.getWritePointer (c, scope.startIndex2), from + scope.blockSize1, scope.blockSize2);
    }
}

bool SendRing::read (float* const* out, int numChannels, int n, double outRate)
{
    auto silence = [&]
    {
        for (int c = 0; c < numChannels; ++c) juce::FloatVectorOperations::clear (out[c], n);
        return false;
    };
    // The fill swings by a writer block (half of it above the average), and a read needs a whole block.
    auto target = margin + n + writeBlock.load() / 2;
    auto ready = fifo.getNumReady();
    if (ready > 4 * target) { fifo.finishedRead (ready - target); ready = target; }   // a long stall: skip ahead
    if (! primed)
    {
        if (ready < target + writeBlock.load() / 2) return silence();   // start at the top of the swing
        primed = true;
        fill = ready;
    }
    fill += juce::jmin (1.0, 10.0 * n / outRate) * (ready - fill);
    auto ratio = sourceRate.load() / outRate * (1.0 + juce::jlimit (-0.005, 0.005, 0.02 * (fill - target) / target));
    auto needed = (int) std::ceil (n * ratio) + 2;
    if (ready < needed)
    {
        ++dropouts;
        primed = false;
        return silence();
    }

    int start1, size1, start2, size2;
    fifo.prepareToRead (needed, start1, size1, start2, size2);
    int used = 0;
    for (int c = 0; c < juce::jmin (2, numChannels); ++c)
    {
        linear.copyFrom (c, 0, ring, c, start1, size1);
        if (size2 > 0) linear.copyFrom (c, size1, ring, c, start2, size2);
        used = resampler[(size_t) c].process (ratio, linear.getReadPointer (c), out[c], n);
    }
    for (int c = 2; c < numChannels; ++c) juce::FloatVectorOperations::clear (out[c], n);
    fifo.finishedRead (used);
    return true;
}

juce::String SendOutput::start (juce::AudioIODeviceType& type, const juce::String& deviceName)
{
    stop();
    std::unique_ptr<juce::AudioIODevice> d (type.createDevice (deviceName, {}));
    if (d == nullptr) return "Couldn't open " + deviceName + ".";
    juce::BigInteger outputs;
    outputs.setRange (0, juce::jmin (2, d->getOutputChannelNames().size()), true);
    auto rates = d->getAvailableSampleRates();
    auto error = d->open ({}, outputs, rates.contains (kRate) ? kRate : rates[0], d->getDefaultBufferSize());
    if (error.isNotEmpty()) return "Couldn't open " + deviceName + " (" + error + ").";
    device = std::move (d);
    name = deviceName;
    ring.restart();
    ring.active = true;
    device->start (this);
    return {};
}

void SendOutput::stop()
{
    ring.active = false;
    if (device != nullptr) { device->stop(); device->close(); }
    device.reset();
    name = {};
}

void SendOutput::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n,
                                                   const juce::AudioIODeviceCallbackContext&)
{
    ring.read (out, numOut, n, rate);
}

void SendOutput::audioDeviceError (const juce::String& message)
{
    juce::MessageManager::callAsync ([weak = juce::WeakReference<SendOutput> (this), message]
    {
        if (weak != nullptr && weak->onError) weak->onError (message);
    });
}
} // namespace timbra
