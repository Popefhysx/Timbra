#include "Engine.h"
#include "Cleanup.h"
#include "MediaFoundation.h"

namespace timbra
{
// MARK: audio files

std::shared_ptr<AudioData> AudioData::load (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    auto data = std::make_shared<AudioData>();
    if (reader == nullptr)
    {
       #if JUCE_WINDOWS
        if (! decodeWithMediaFoundation (file, data->buffer, data->rate)) return nullptr;
        data->computePeaks();
        return data;
       #else
        return nullptr;
       #endif
    }
    auto channels = (int) juce::jmin (2u, reader->numChannels);
    data->rate = reader->sampleRate;
    data->buffer.setSize (channels, (int) reader->lengthInSamples);
    reader->read (&data->buffer, 0, (int) reader->lengthInSamples, 0, true, channels > 1);
    data->computePeaks();
    return data;
}

void AudioData::computePeaks()
{
    peaks.clear();
    auto n = buffer.getNumSamples();
    // Peaks are per 256 frames at 48 kHz, like the Mac; other rates scale the block.
    auto block = juce::jmax (1, (int) std::round (peakBlock * rate / kRate));
    peaks.reserve ((size_t) (n / block + 1));
    for (int i = 0; i < n; i += block)
    {
        float p = 0;
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            p = juce::jmax (p, buffer.getMagnitude (c, i, juce::jmin (block, n - i)));
        peaks.push_back (p);
    }
}

// MARK: engine

Engine::Engine()
{
    snapshot = std::make_shared<Snapshot>();
    diskThread.startThread (juce::Thread::Priority::high);
    sendOutput.onError = [this] (const juce::String& message)
    {
        sendOutput.stop();
        if (onSendError) onSendError (message);
    };
}

Engine::~Engine()
{
    devices.removeAudioCallback (this);
    devices.closeAudioDevice();
    takes.clear();
    diskThread.stopThread (2000);
}

juce::String Engine::openDevices (const juce::XmlElement* saved)
{
    juce::AudioDeviceManager::AudioDeviceSetup setup;
    setup.sampleRate = kRate;
    setup.bufferSize = 256;
    auto error = devices.initialise (8, 2, saved, true, {}, saved == nullptr ? &setup : nullptr);
    if (error.isEmpty() && saved == nullptr)
    {
        auto current = devices.getAudioDeviceSetup();
        current.sampleRate = kRate;
        current.bufferSize = 256;
        current.useDefaultInputChannels = true;
        current.useDefaultOutputChannels = true;
        devices.setAudioDeviceSetup (current, true);
    }
    devices.addAudioCallback (this);
    return error;
}

int Engine::inputChannels() const
{
    if (auto* d = devices.getCurrentAudioDevice()) return d->getActiveInputChannels().countNumberOfSetBits();
    return 0;
}

juce::String Engine::deviceName() const
{
    if (auto* d = devices.getCurrentAudioDevice()) return d->getName();
    return "No audio device";
}

double Engine::deviceRate() const
{
    if (auto* d = devices.getCurrentAudioDevice()) return d->getCurrentSampleRate();
    return 0;
}

double Engine::latencySeconds() const
{
    if (auto* d = devices.getCurrentAudioDevice())
        return (d->getInputLatencyInSamples() + d->getOutputLatencyInSamples()) / juce::jmax (1.0, d->getCurrentSampleRate());
    return 0;
}

juce::StringArray Engine::outputDeviceNames() const
{
    juce::StringArray names;
    if (auto* type = devices.getCurrentDeviceTypeObject()) names = type->getDeviceNames (false);
    names.removeString (devices.getAudioDeviceSetup().outputDeviceName);
    return names;
}

juce::String Engine::openSend (const juce::String& name)
{
    sendOutput.stop();
    if (name.isEmpty()) return {};
    auto* type = devices.getCurrentDeviceTypeObject();
    if (type == nullptr || ! outputDeviceNames().contains (name)) return name + " isn't available. Pick another device to send to.";
    return sendOutput.start (*type, name);
}

void Engine::publish (const Project& project, const AudioMap& audio, std::shared_ptr<const PluginChain> master)
{
    auto s = std::make_shared<Snapshot>();
    s->project = project;
    s->audio = audio;
    s->master = std::move (master);
    std::map<juce::String, std::shared_ptr<Strip>> keep;
    for (auto& t : project.tracks)
    {
        auto it = strips.find (t.id);
        std::shared_ptr<Strip> strip;
        if (it != strips.end()) strip = it->second;
        else { strip = std::make_shared<Strip>(); strip->prepare (rate, juce::jmax (blockSize, 4096)); }
        strip->apply (t, project.isAudible (t), project.tempo);
        keep[t.id] = strip;
        s->strips.push_back (strip);
    }
    strips = std::move (keep);
    retired = std::atomic_exchange (&snapshot, std::shared_ptr<const Snapshot> (s));
}

void Engine::play (double from)
{
    pos.store (juce::jmax (0.0, from));
    playing.store (true);
}

void Engine::stop()
{
    playing.store (false);
}

float Engine::trackLevel (const juce::String& id)
{
    auto it = strips.find (id);
    return it == strips.end() ? 0.0f : it->second->takePeak();
}

void Engine::decayMeters()
{
    for (auto& l : inLevel) l.store (l.load() * 0.7f);
    masterL.store (masterL.load() * 0.7f);
    masterR.store (masterR.load() * 0.7f);
}

void Engine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    rate = device->getCurrentSampleRate();
    blockSize = device->getCurrentBufferSizeSamples();
    scratch.setSize (2, juce::jmax (blockSize, 4096));
    mix.setSize (2, juce::jmax (blockSize, 4096));
    for (auto& entry : strips) entry.second->prepare (rate, juce::jmax (blockSize, 4096));
    sendRing.sourceRate = rate;
    auto s = std::atomic_load (&snapshot);
    if (s->master != nullptr) s->master->prepare (rate, scratch.getNumSamples());
    // Re-apply settings (prepare resets the coefficients).
    for (size_t i = 0; i < s->project.tracks.size() && i < s->strips.size(); ++i)
        s->strips[i]->apply (s->project.tracks[i], s->project.isAudible (s->project.tracks[i]), s->project.tempo);
}

void Engine::audioDeviceStopped() {}

// MARK: rendering helpers (shared by live and offline)

void Engine::renderTrack (const Snapshot& s, size_t ti, double t0, double step, int n, bool isPlaying,
                          const double* loop, juce::AudioBuffer<float>& out)
{
    auto& track = s.project.tracks[ti];
    if (! isPlaying) return;
    auto* L = out.getWritePointer (0);
    auto* R = out.getWritePointer (1);
    for (auto& clip : track.clips)
    {
        auto found = s.audio.find (clip.file);
        if (found == s.audio.end() || found->second == nullptr) continue;
        auto& data = *found->second;
        auto len = data.buffer.getNumSamples();
        auto stereo = data.buffer.getNumChannels() > 1;
        auto [pl, pr] = Strip::panGains (track.pan);
        auto balL = juce::jmin (1.0f, 1.0f - track.pan), balR = juce::jmin (1.0f, 1.0f + track.pan);
        for (int i = 0; i < n; ++i)
        {
            auto t = t0 + i * step;
            if (loop != nullptr && t >= loop[1]) t = loop[0] + std::fmod (t - loop[0], loop[1] - loop[0]);
            auto local = t - clip.start;
            if (local < 0 || local >= clip.duration) continue;
            auto fpos = (local + clip.offset) * data.rate;
            auto i0 = (int) fpos;
            if (i0 < 0 || i0 + 1 >= len) continue;
            auto frac = (float) (fpos - i0);
            float g = 1;
            if (clip.fadeIn > 0 && local < clip.fadeIn) g *= (float) (local / clip.fadeIn);
            if (clip.fadeOut > 0 && local > clip.duration - clip.fadeOut) g *= (float) ((clip.duration - local) / clip.fadeOut);
            auto* a = data.buffer.getReadPointer (0);
            auto vl = (a[i0] + (a[i0 + 1] - a[i0]) * frac) * g;
            if (stereo)
            {
                auto* b = data.buffer.getReadPointer (1);
                auto vr = (b[i0] + (b[i0 + 1] - b[i0]) * frac) * g;
                L[i] += vl * balL; R[i] += vr * balR;
            }
            else { L[i] += vl * pl; R[i] += vl * pr; }
        }
    }
}

void Engine::addClick (const Project& p, double t0, double step, int n, double clicksBefore, juce::AudioBuffer<float>& out)
{
    auto beat = p.beatLength();
    for (int i = 0; i < n; ++i)
    {
        auto t = t0 + i * step;
        if (! p.metronome && t >= clicksBefore) continue;
        auto index = std::floor (t / beat);
        auto phase = t - index * beat;
        if (phase >= 0.035) continue;
        auto accent = ((long long) index % p.beatsPerBar + p.beatsPerBar) % p.beatsPerBar == 0;
        auto f = accent ? 1760.0 : 1175.0;
        auto g = accent ? 0.55 : 0.40;
        auto v = (float) (g * std::sin (2 * juce::MathConstants<double>::pi * f * phase) * std::exp (-90 * phase));
        out.addSample (0, i, v);
        out.addSample (1, i, v);
    }
}

// MARK: live callback

void Engine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n,
                                               const juce::AudioIODeviceCallbackContext&)
{
    for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], n);
    if (n > scratch.getNumSamples()) return;
    auto s = std::atomic_load (&snapshot);
    auto& p = s->project;

    // Input meters
    for (int c = 0; c < numIn && c < 8; ++c)
        if (in[c] != nullptr)
        {
            auto m = juce::FloatVectorOperations::findMaximum (in[c], n);
            auto mn = juce::FloatVectorOperations::findMinimum (in[c], n);
            auto peak = juce::jmax (m, -mn);
            if (peak > inLevel[(size_t) c].load()) inLevel[(size_t) c].store (peak);
        }

    auto step = 1.0 / rate;
    auto t0 = pos.load();
    auto isPlaying = playing.load();
    double loopRange[2] { p.loopStart, p.loopEnd };
    auto useLoop = isPlaying && ! recording.load() && p.loopEnabled && p.loopEnd - p.loopStart > 0.05 && t0 < p.loopEnd;

    // Recording: write the armed inputs once the take has started (after the count-in).
    if (recording.load())
    {
        auto startIndex = juce::jlimit (0, n, (int) std::ceil ((recStart - t0) * rate));
        for (auto& take : takes)
        {
            auto count = n - startIndex;
            if (count <= 0) continue;
            const float* chans[2] { nullptr, nullptr };
            int k = 0;
            for (auto ch : take->request.channels)
                chans[k++] = ch < numIn && in[ch] != nullptr ? in[ch] + startIndex : nullptr;
            if (chans[0] == nullptr) continue;
            if (k == 2 && chans[1] == nullptr) chans[1] = chans[0];
            take->writer->write (chans, count);
            take->frames += count;
            for (int i = 0; i < count; ++i)
            {
                float v = std::abs (chans[0][i]);
                if (k == 2) v = juce::jmax (v, std::abs (chans[1][i]));
                take->accum = juce::jmax (take->accum, v);
                if (++take->accumN == AudioData::peakBlock)
                {
                    auto idx = take->peakCount.load();
                    if (idx < take->peaks.size()) { take->peaks[idx] = take->accum; take->peakCount.store (idx + 1); }
                    take->accum = 0; take->accumN = 0;
                }
            }
        }
    }

    mix.clear (0, n);
    for (size_t ti = 0; ti < p.tracks.size() && ti < s->strips.size(); ++ti)
    {
        auto& track = p.tracks[ti];
        scratch.clear (0, n);
        renderTrack (*s, ti, t0, step, n, isPlaying, useLoop ? loopRange : nullptr, scratch);
        // Live monitoring: the input goes through the track's own chain.
        if (track.monitor)
        {
            if (track.stereo && numIn >= 2 && in[0] != nullptr && in[1] != nullptr)
            {
                scratch.addFrom (0, 0, in[0], n);
                scratch.addFrom (1, 0, in[1], n);
            }
            else if (track.inputChannel < numIn && in[track.inputChannel] != nullptr)
            {
                auto [pl, pr] = Strip::panGains (track.pan);
                scratch.addFrom (0, 0, in[track.inputChannel], n, pl);
                scratch.addFrom (1, 0, in[track.inputChannel], n, pr);
            }
        }
        s->strips[ti]->process (scratch, n);
        mix.addFrom (0, 0, scratch, 0, 0, n);
        mix.addFrom (1, 0, scratch, 1, 0, n);
    }

    mix.applyGain (0, n, p.masterVolume);
    if (s->master != nullptr) s->master->process (mix, n);
    sendRing.write (mix, n);
    if (isPlaying && (p.metronome || recording.load()))
        addClick (p, t0, step, n, recording.load() ? recStart : -1.0, mix);

    masterL.store (juce::jmax (masterL.load(), mix.getMagnitude (0, 0, n)));
    masterR.store (juce::jmax (masterR.load(), mix.getMagnitude (1, 0, n)));
    if (numOut > 0 && out[0] != nullptr) juce::FloatVectorOperations::copy (out[0], mix.getReadPointer (0), n);
    if (numOut > 1 && out[1] != nullptr) juce::FloatVectorOperations::copy (out[1], mix.getReadPointer (1), n);

    if (isPlaying)
    {
        auto next = t0 + n * step;
        if (useLoop && next >= p.loopEnd) next = p.loopStart + std::fmod (next - p.loopStart, p.loopEnd - p.loopStart);
        pos.store (next);
    }
}

// MARK: recording

juce::String Engine::startRecording (const std::vector<TakeRequest>& requests, double at, bool countIn, double barLength)
{
    if (recording.load()) return "Already recording.";
    auto* device = devices.getCurrentAudioDevice();
    if (device == nullptr) return "No audio device is open.";
    auto devRate = device->getCurrentSampleRate();
    std::vector<std::unique_ptr<Take>> fresh;
    for (auto& r : requests)
    {
        auto writer = makeWavWriter (r.file, devRate, (int) r.channels.size());
        if (writer == nullptr) return "Can't write " + r.file.getFullPathName();
        auto take = std::make_unique<Take>();
        take->request = r;
        take->writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer.release(), diskThread, 1 << 16);
        take->peaks.resize ((size_t) (devRate * 3 * 3600 / AudioData::peakBlock));   // up to 3 hours
        fresh.push_back (std::move (take));
    }
    takes = std::move (fresh);
    recStart = at;
    pos.store (countIn ? at - barLength : at);
    recording.store (true);
    playing.store (true);
    return {};
}

std::vector<Engine::TakeResult> Engine::stopRecording()
{
    std::vector<TakeResult> results;
    if (! recording.load()) return results;
    recording.store (false);
    playing.store (false);
    // Let a callback that is mid-write finish before the writers go away.
    juce::Thread::sleep (30);
    for (auto& take : takes)
    {
        TakeResult r;
        r.trackId = take->request.trackId;
        r.file = take->request.file;
        r.start = recStart;
        r.peaks.assign (take->peaks.begin(), take->peaks.begin() + (long) take->peakCount.load());
        take->writer.reset();       // flushes and closes the file
        results.push_back (std::move (r));
    }
    takes.clear();
    return results;
}

std::vector<float> Engine::livePeaks (const juce::String& trackId) const
{
    for (auto& take : takes)
        if (take->request.trackId == trackId)
            return std::vector<float> (take->peaks.begin(), take->peaks.begin() + (long) take->peakCount.load());
    return {};
}

// MARK: offline

double Engine::exportLength (const Project& project, const PluginChain* master)
{
    auto reverb = std::any_of (project.tracks.begin(), project.tracks.end(), [&] (auto& t) { return t.reverb.enabled && project.isAudible (t); });
    return project.duration() + juce::jmax (reverb ? 3.0 : 0.05, master != nullptr ? master->tailSeconds() : 0.0);
}

void Engine::render (const Project& project, const AudioMap& audio, double start, double end,
                     const std::function<void (const juce::AudioBuffer<float>&, int)>& sink, const PluginChain* master)
{
    constexpr int block = 4096;
    Snapshot s;
    s.project = project;
    s.audio = audio;
    for (auto& t : project.tracks)
    {
        auto strip = std::make_shared<Strip>();
        strip->prepare (kRate, block);
        strip->apply (t, project.isAudible (t), project.tempo);
        s.strips.push_back (strip);
    }
    juce::AudioBuffer<float> scratch (2, block), mix (2, block);
    juce::int64 latency = master != nullptr ? master->latencySamples() : 0;
    auto total = (juce::int64) std::round ((end - start) * kRate) + latency;
    juce::int64 done = 0;
    while (done < total)
    {
        auto n = (int) juce::jmin ((juce::int64) block, total - done);
        auto t0 = start + done / kRate;
        mix.clear();
        for (size_t ti = 0; ti < project.tracks.size(); ++ti)
        {
            scratch.clear();
            renderTrack (s, ti, t0, 1.0 / kRate, n, true, nullptr, scratch);
            s.strips[ti]->process (scratch, n);
            mix.addFrom (0, 0, scratch, 0, 0, n);
            mix.addFrom (1, 0, scratch, 1, 0, n);
        }
        mix.applyGain (0, n, project.masterVolume);
        if (master != nullptr) master->process (mix, n);
        auto skip = (int) juce::jlimit ((juce::int64) 0, (juce::int64) n, latency - done);
        if (skip < n) sink (juce::AudioBuffer<float> (mix.getArrayOfWritePointers(), 2, skip, n - skip), n - skip);
        done += n;
    }
}
} // namespace timbra
