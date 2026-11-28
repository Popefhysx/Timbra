// `Timbra --selftest <log>`: the acceptance checks from docs/WINDOWS-PORTING.md §8 that don't need
// audio hardware (offline render levels, effects, edits, files, Mac project compatibility).
// Writes "ok"/"FAIL" lines and ends with "RESULT: PASS" or the failure count.
#include "Session.h"
#include "Cleanup.h"
#include <tuple>

namespace timbra
{
namespace
{
std::shared_ptr<AudioData> tone (double seconds, double freq, float amp, int channels = 1)
{
    auto d = std::make_shared<AudioData>();
    d->rate = kRate;
    d->buffer.setSize (channels, (int) (seconds * kRate));
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < d->buffer.getNumSamples(); ++i)
            d->buffer.setSample (c, i, amp * (float) std::sin (2 * juce::MathConstants<double>::pi * freq * i / kRate));
    d->computePeaks();
    return d;
}

struct Level { float peakL = 0, peakR = 0; double rmsL = 0, rmsR = 0; };

/// Renders from the start (so effects hear what came before) and measures between a and b.
Level measure (const Project& p, const AudioMap& audio, double a, double b)
{
    Level l; double sl = 0, sr = 0; juce::int64 n = 0, done = 0;
    auto first = (juce::int64) std::round (a * kRate);
    Engine::render (p, audio, 0, b, [&] (const juce::AudioBuffer<float>& buf, int count)
    {
        for (int i = 0; i < count; ++i, ++done)
        {
            if (done < first) continue;
            auto x = buf.getSample (0, i), y = buf.getSample (1, i);
            l.peakL = juce::jmax (l.peakL, std::abs (x)); l.peakR = juce::jmax (l.peakR, std::abs (y));
            sl += x * x; sr += y * y; ++n;
        }
    });
    l.rmsL = std::sqrt (sl / juce::jmax ((juce::int64) 1, n)); l.rmsR = std::sqrt (sr / juce::jmax ((juce::int64) 1, n));
    return l;
}

double db (double ratio) { return 20 * std::log10 (juce::jmax (1e-9, ratio)); }

/// A stand-in master plugin: delays by its latency, then gain and offset, and reports a tail.
class TestPlugin : public juce::AudioProcessor
{
public:
    TestPlugin (float gainIn, float offsetIn, int latency, double tail)
        : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo())),
          gain (gainIn), offset (offsetIn), tailSeconds (tail)
    {
        setLatencySamples (latency);
    }
    void prepareToPlay (double, int) override { for (auto& l : line) l.assign ((size_t) getLatencySamples(), 0.0f); pos = 0; }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        for (int i = 0; i < b.getNumSamples(); ++i, ++pos)
            for (int c = 0; c < b.getNumChannels(); ++c)
            {
                auto& x = b.getWritePointer (c)[i];
                if (! line[(size_t) c].empty()) std::swap (x, line[(size_t) c][pos % line[(size_t) c].size()]);
                x = x * gain + offset;
            }
    }
    const juce::String getName() const override { return "Test"; }
    double getTailLengthSeconds() const override { return tailSeconds; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

private:
    float gain, offset;
    double tailSeconds;
    std::array<std::vector<float>, 2> line;
    size_t pos = 0;
};

PluginChain::Item plugin (float gain, float offset = 0, int latency = 0, double tail = 0, bool bypass = false)
{
    return { "p", std::make_shared<TestPlugin> (gain, offset, latency, tail), bypass };
}

/// Feeds 1.0 through the chain and returns what comes out.
float throughChain (std::vector<PluginChain::Item> items)
{
    PluginChain chain (std::move (items));
    chain.prepare (kRate, 64);
    juce::AudioBuffer<float> b (2, 8);
    for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (b.getWritePointer (c), 1.0f, 8);
    chain.process (b, 8);
    return b.getSample (0, 7);
}

/// The left channel of an offline render up to `end`, through `chain`.
std::vector<float> renderLeft (const Project& p, const AudioMap& audio, double end, const PluginChain* chain)
{
    std::vector<float> out;
    Engine::render (p, audio, 0, end, [&] (const juce::AudioBuffer<float>& b, int n) { out.insert (out.end(), b.getReadPointer (0), b.getReadPointer (0) + n); }, chain);
    return out;
}

/// Plays a 440 Hz sine through the send ring, written on one clock and read on another. Returns the
/// ring's dropouts, the steady-state RMS and the largest jump between neighbouring output samples.
struct RingRun { int dropouts; double rms, maxStep; };
RingRun runRing (double sourceRate, double outRate, int writeBlock, int readBlock)
{
    SendRing ring;
    ring.sourceRate = sourceRate;
    ring.active = true;
    constexpr double seconds = 8, settle = 1;
    juce::AudioBuffer<float> in (2, writeBlock), out (2, readBlock);
    float* outs[2] { out.getWritePointer (0), out.getWritePointer (1) };
    double tw = 0, tr = 0, sum = 0, maxStep = 0;
    long long written = 0, counted = 0;
    float last = 0;
    while (tr < seconds)
    {
        if (tw <= tr)
        {
            for (int i = 0; i < writeBlock; ++i)
                for (int c = 0; c < 2; ++c)
                    in.setSample (c, i, 0.5f * (float) std::sin (2 * juce::MathConstants<double>::pi * 440 * (double) (written + i) / sourceRate));
            ring.write (in, writeBlock);
            written += writeBlock;
            tw += writeBlock / sourceRate;
            continue;
        }
        ring.read (outs, 2, readBlock, outRate);
        if (tr >= settle)
            for (int i = 0; i < readBlock; ++i)
            {
                auto v = outs[0][i];
                sum += v * v; ++counted;
                maxStep = juce::jmax (maxStep, (double) std::abs (v - last));
                last = v;
            }
        else last = outs[0][readBlock - 1];
        tr += readBlock / outRate;
    }
    return { ring.underruns(), std::sqrt (sum / (double) counted), maxStep };
}
} // namespace

int runSelfTest (const juce::File& logFile)
{
    juce::String log;
    int failures = 0;
    auto check = [&] (bool ok, const juce::String& what) { log << (ok ? "ok   " : "FAIL ") << what << "\n"; if (! ok) ++failures; };

    AudioMap audio;
    audio["tone.wav"] = tone (2, 440, 0.5f);
    audio["low.wav"] = tone (2, 100, 0.5f);
    audio["hum.wav"] = tone (2, 50, 0.5f);
    audio["mid.wav"] = tone (2, 130, 0.5f);
    audio["stereo.wav"] = tone (2, 440, 0.5f, 2);
    audio["quiet.wav"] = tone (2, 440, 0.003f);

    auto base = [] (const juce::String& file)
    {
        Project p;
        Track t; t.name = "T";
        Clip c; c.file = file; c.fileLength = 2; c.start = 0; c.duration = 2;
        t.clips.push_back (c);
        p.tracks.push_back (t);
        return p;
    };

    // Levels and the mixer
    auto ref = measure (base ("tone.wav"), audio, 0.2, 1.8);
    auto [pl, pr] = Strip::panGains (0);
    check (std::abs (ref.peakL - 0.5f * pl) < 0.01f, "a centred mono clip plays at equal-power level (" + juce::String (ref.peakL, 3) + ")");
    { auto p = base ("tone.wav"); p.tracks[0].volume = 0.5f;
      auto l = measure (p, audio, 0.2, 1.8); check (std::abs (db (l.rmsL / ref.rmsL) + 6.02) < 0.3, "track volume 0.5 is -6 dB"); }
    { auto p = base ("tone.wav"); p.masterVolume = 0.5f;
      auto l = measure (p, audio, 0.2, 1.8); check (std::abs (db (l.rmsL / ref.rmsL) + 6.02) < 0.3, "master 0.5 is -6 dB"); }
    { auto p = base ("tone.wav"); p.tracks[0].pan = -1;
      auto l = measure (p, audio, 0.2, 1.8); check (l.peakR < 0.001f && l.peakL > 0.45f, "hard-left pan silences the right side"); }
    { auto p = base ("tone.wav"); p.tracks[0].mute = true;
      auto l = measure (p, audio, 0.2, 1.8); check (l.peakL < 1e-5f, "mute silences the track"); }
    { auto p = base ("tone.wav"); auto t2 = p.tracks[0]; t2.id = juce::Uuid().toDashedString(); t2.clips[0].file = "low.wav"; t2.solo = true; p.tracks.push_back (t2);
      auto l = measure (p, audio, 0.2, 1.8); check (std::abs (l.rmsL - ref.rmsL) < ref.rmsL * 0.05, "solo plays only the soloed track"); }
    { auto p = base ("tone.wav"); p.tracks[0].boost = 12; p.tracks[0].volume = juce::Decibels::decibelsToGain (-12.0f);
      auto l = measure (p, audio, 0.2, 1.8); check (std::abs (db (l.rmsL / ref.rmsL)) < 0.3, "Boost +12 dB makes up a -12 dB fader"); }
    { auto p = base ("stereo.wav");
      auto l = measure (p, audio, 0.2, 1.8); check (std::abs (l.peakL - 0.5f) < 0.01f && std::abs (l.peakR - 0.5f) < 0.01f, "a stereo clip plays both sides at full level"); }

    // Effects
    { auto p = base ("tone.wav"); p.tracks[0].eq.enabled = true; p.tracks[0].eq.bands[3] = -12;   // Midrange 500-1k around 440
      auto l = measure (p, audio, 0.5, 1.8); check (db (l.rmsL / ref.rmsL) < -4, "an EQ cut lowers its band (" + juce::String (db (l.rmsL / ref.rmsL), 1) + " dB)"); }
    { auto p = base ("tone.wav"); p.tracks[0].comp.enabled = true; p.tracks[0].comp.threshold = -30; p.tracks[0].comp.headroom = 1;
      auto l = measure (p, audio, 0.5, 1.8); check (db (l.rmsL / ref.rmsL) < -6, "the compressor turns a loud signal down (" + juce::String (db (l.rmsL / ref.rmsL), 1) + " dB)"); }
    { auto p = base ("tone.wav"); p.tracks[0].reverb.enabled = true; p.tracks[0].reverb.mix = 50;
      auto l = measure (p, audio, 2.1, 2.8); check (l.peakL > 0.001f, "the reverb rings on after the clip ends"); }
    { auto p = base ("tone.wav"); p.tracks[0].delay.enabled = true; p.tracks[0].delay.mix = 50; p.tracks[0].delay.feedback = 0; p.tracks[0].delay.note = 3;
      auto l = measure (p, audio, 2.05, 2.2); check (l.peakL > 0.05f, "the delay repeats after the clip ends"); }
    { auto p = base ("quiet.wav"); p.tracks[0].gate.enabled = true; p.tracks[0].gate.threshold = -30;
      auto q = measure (base ("quiet.wav"), audio, 0.5, 1.8);
      auto l = measure (p, audio, 0.5, 1.8); check (db (l.rmsL / q.rmsL) < -20, "the gate turns a quiet signal well down"); }
    { auto h = base ("hum.wav"); h.tracks[0].gate.humHz = 50;
      auto removed = measure (h, audio, 0.5, 1.8), raw = measure (base ("hum.wav"), audio, 0.5, 1.8);
      check (db (removed.rmsL / raw.rmsL) < -20, "the 50 Hz hum filter removes 50 Hz (" + juce::String (db (removed.rmsL / raw.rmsL), 1) + " dB)");
      auto m = base ("mid.wav"); m.tracks[0].gate.humHz = 50;
      auto kept = measure (m, audio, 0.5, 1.8), plainMid = measure (base ("mid.wav"), audio, 0.5, 1.8);
      check (std::abs (db (kept.rmsL / plainMid.rmsL)) < 1.5, "the hum filter leaves 130 Hz alone");
      auto p = base ("low.wav");
      auto plain = measure (p, audio, 0.5, 1.8);
      p.tracks[0].gate.lowCut = true;
      auto cut = measure (p, audio, 0.5, 1.8); check (db (cut.rmsL / plain.rmsL) < -1, "low cut turns 100 Hz down a little"); }

    // Clips: fades, moves, trims
    { auto p = base ("tone.wav"); p.tracks[0].clips[0].fadeIn = 1;
      auto start = measure (p, audio, 0.0, 0.1); auto mid = measure (p, audio, 0.9, 1.0);
      check (start.peakL < mid.peakL * 0.2f, "a fade-in starts quiet"); }
    { auto p = base ("tone.wav"); p.tracks[0].clips[0].start = 1;
      auto before = measure (p, audio, 0.2, 0.9); auto after = measure (p, audio, 1.2, 2.5);
      check (before.peakL < 1e-5f && after.peakL > 0.3f, "a moved clip plays from its new place"); }
    { auto p = base ("tone.wav"); p.tracks[0].clips[0].duration = 1;
      auto l = measure (p, audio, 1.1, 1.8); check (l.peakL < 1e-5f, "a trimmed clip stops at its end"); }

    // Master plugins: the chain, export and project.json
    check (std::abs (throughChain ({ plugin (0.5f), plugin (1, 0.1f) }) - 0.6f) < 1e-6f
           && std::abs (throughChain ({ plugin (1, 0.1f), plugin (0.5f) }) - 0.55f) < 1e-6f, "master plugins run in chain order");
    check (throughChain ({ plugin (0.5f, 0, 0, 0, true), plugin (1, 0.1f) }) == 1.1f, "a bypassed plugin is skipped");
    {
        auto p = base ("tone.wav");
        auto plain = renderLeft (p, audio, 1.0, nullptr);
        PluginChain latent ({ plugin (1, 0, 5000, 0) });
        latent.prepare (kRate, 4096);
        auto aligned = renderLeft (p, audio, 1.0, &latent);
        PluginChain skipped ({ plugin (1, 0, 5000, 0, true) });
        skipped.prepare (kRate, 4096);
        check (latent.latencySamples() == 5000 && skipped.latencySamples() == 0 && aligned == plain && renderLeft (p, audio, 1.0, &skipped) == plain,
               "a plugin's latency is compensated: the export lines up with the input sample for sample");
        PluginChain echo ({ plugin (1, 0, 0, 2.0), plugin (1, 0, 0, 60.0) });
        auto reverbProject = p; reverbProject.tracks[0].reverb.enabled = true;
        check (std::abs (Engine::exportLength (p, &echo) - (p.duration() + PluginChain::maxTail)) < 1e-9
               && std::abs (Engine::exportLength (p, nullptr) - (p.duration() + 0.05)) < 1e-9
               && std::abs (Engine::exportLength (reverbProject, nullptr) - (p.duration() + 3.0)) < 1e-9,
               "the export adds the plugins' tail (up to " + juce::String (PluginChain::maxTail, 0) + " s) or the reverb tail, whichever is longer");
    }
    {
        std::vector<PluginEntry> list (4);
        list[0].name = "Compressor"; list[1].name = "Off"; list[1].bypass = true;
        list[2].name = "SonoBus"; list[3].name = "Link"; list[3].maker = "Sonosaurus";
        auto kept = PluginEntry::exportable (list);
        check (kept.size() == 1 && kept[0].name == "Compressor", "exports skip bypassed and live-only plugins (SonoBus)");
    }
    {
        juce::String parseError;
        auto macEntry = juce::String (R"({"id":"A","name":"SonoBus","maker":"Sonosaurus","type":1635083896,"subtype":0,"manufacturer":0,"bypass":false,"state":"AAEC","extraMac":7})");
        auto vstEntry = juce::String (R"({"id":"B","name":"Comp","maker":"Acme","type":0,"subtype":0,"manufacturer":0,"bypass":true,"format":"VST3","identifier":"VST3-Comp-1-2","state":"AAEC","note":"kept"})");
        auto project = Project::fromJSON ("{\"version\":1,\"masterPluginsValue\":[" + macEntry + "," + vstEntry + "],\"tracks\":[]}", parseError);
        auto hosted = PluginEntry::hosted (project.masterPlugins);
        check (hosted.size() == 1 && hosted[0].name == "Comp" && hosted[0].bypass && hosted[0].identifier == "VST3-Comp-1-2", "a VST3 entry is read from project.json and Mac entries are left out");
        hosted[0].bypass = false;
        hosted.push_back (PluginEntry::make ({}));
        hosted.back().format = "VST3";
        project.masterPlugins = PluginEntry::replaceHosted (project.masterPlugins, hosted);
        auto saved = Project::fromJSON (project.toJSON(), parseError).masterPlugins;
        auto macKept = juce::JSON::toString (saved[0]) == juce::JSON::toString (juce::JSON::parse (macEntry));
        auto vst = saved[1];
        check (saved.size() == 3 && macKept && vst.getProperty ("note", {}) == "kept" && (int) vst.getProperty ("type", 1) == 0 && ! (bool) vst.getProperty ("bypass", true)
               && vst.getProperty ("format", {}) == "VST3" && vst.getProperty ("state", {}) == "AAEC" && saved[2].getProperty ("id", {}).toString().isNotEmpty(),
               "plugin edits keep the Mac's Audio Unit entries unchanged and every VST3 field, with zero FourCCs the Mac decodes");
        const juce::uint8 bytes[] { 0, 1, 2, 0xfb, 0xff };
        juce::MemoryBlock block (bytes, sizeof (bytes));
        check (PluginEntry::encodeState (block) == "AAEC+/8=" && PluginEntry::decodeState ("AAEC+/8=") == block,
               "plugin settings are saved as standard base64, which the Mac reads");
    }

    // Also Send To: the ring across clocks (drift, 44.1 kHz and 48 kHz) and block sizes
    for (auto [src, dst, wb, rb] : { std::tuple<double, double, int, int> { 48000, 48010, 256, 480 }, { 48000, 47990, 1024, 256 },
                                     { 48000, 44100, 512, 441 }, { 44100, 48000, 256, 128 } })
    {
        auto r = runRing (src, dst, wb, rb);
        auto step = 0.5 * 2 * juce::MathConstants<double>::pi * 440 / juce::jmin (src, dst);
        check (r.dropouts == 0 && std::abs (r.rms - 0.5 / std::sqrt (2.0)) < 0.005 && r.maxStep < step * 1.2,
               "the send ring plays a continuous signal at the same level, " + juce::String (src, 0) + " to " + juce::String (dst, 0) + " Hz (rms "
               + juce::String (r.rms, 4) + ", " + juce::String (r.dropouts) + " dropouts)");
    }

    // Edits, undo, files
    Session s (false);
    auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("timbra-selftest-" + juce::String (juce::Random::getSystemRandom().nextInt()));
    root.createDirectory();
    auto folder = root.getChildFile ("Test Project");
    s.saveAs (folder);
    check (writeWav (s.audioFolder().getChildFile ("tone.wav"), audio["tone.wav"]->buffer, kRate), "write the test recording");
    s.edit ([] (Project& p) { Clip c; c.file = "tone.wav"; c.fileLength = 2; c.duration = 2; p.tracks[0].clips.push_back (c); }, true);
    auto id = s.project().tracks[0].id;
    s.selection = { id, s.project().tracks[0].clips[0].id };
    s.setPosition (0.5);
    s.splitAtPlayhead();
    auto& split = s.project().tracks[0].clips;
    check (split.size() == 2 && std::abs (split[0].duration - 0.5) < 1e-9 && std::abs (split[1].offset - 0.5) < 1e-9, "split at the playhead makes two clips");
    { auto whole = measure (base ("tone.wav"), audio, 0.3, 0.7);
      auto cut = measure (s.project(), audio, 0.3, 0.7);
      check (std::abs (cut.rmsL - whole.rmsL) < whole.rmsL * 0.01, "a split is seamless"); }
    s.undo();
    check (s.project().tracks[0].clips.size() == 1, "undo joins the split again");
    s.redo();
    check (s.project().tracks[0].clips.size() == 2, "redo splits it again");
    s.addTrack();
    s.moveTrack (s.project().tracks[1].id, s.project().tracks[0].id);
    check (s.project().tracks[1].id == id, "moving a track reorders the tracks");
    s.edit ([] (Project& p) { p.snap = true; p.tempo = 120; }, true);
    check (std::abs (s.project().snapped (0.6) - 0.5) < 1e-9, "snap rounds to beats");
    s.setPosition (0);
    check (s.save(), "save");
    auto json = folder.getChildFile ("project.json").loadFileAsString();
    juce::String error;
    auto reopened = Project::fromJSON (json, error);
    check (error.isEmpty() && reopened.toJSON() == s.project().toJSON(), "save and reopen gives the same project");

    auto exportFile = root.getChildFile ("Mix.wav");
    check (s.exportMix (exportFile), "export WAV");
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (exportFile));
        check (r != nullptr && r->numChannels == 2 && r->sampleRate == kRate && r->bitsPerSample == 24 && r->lengthInSamples > kRate,
               "the export is a 48 kHz 24-bit stereo WAV of the right length");
    }

    // A project saved by the Mac app opens, and unknown fields survive a round trip.
    auto mac = juce::String (R"({"version":1,"sampleRate":48000,"masterVolume":0.8,"loopEnabled":false,"loopStart":0,"loopEnd":8,
        "tempoValue":96,"snapValue":true,"masterPluginsValue":[{"id":"A","name":"SonoBus","maker":"Sonosaurus","type":1635083896,"subtype":0,"manufacturer":0,"bypass":false}],
        "futureField":{"x":1},
        "tracks":[{"id":"6F1A0E7C-8B7E-4C0B-9D0C-6F7E8D9A0B1C","name":"Vocal","inputChannel":0,"armed":true,"volume":0.9,"pan":0,"mute":false,"solo":false,
        "boostValue":12,"eq":{"enabled":true,"low":3,"mid":0,"high":-2},"comp":{"enabled":false,"threshold":-20,"headroom":5,"makeup":0},
        "reverb":{"enabled":true,"preset":2,"mix":30},
        "clips":[{"id":"C1","file":"a.wav","fileLength":3,"start":1,"offset":0.5,"duration":2,"fadeIn":0.1,"fadeOut":0,"originalFile":"o.wav",
        "processingValue":{"noise":"voiceClean","denoiseReduction":15,"voiceStrength":30,"enhance":true,"volume":"normalize","gain":6}}]}]})");
    auto m = Project::fromJSON (mac, error);
    check (error.isEmpty() && m.tempo == 96 && m.snap && m.tracks.size() == 1 && m.tracks[0].boost == 12
           && m.tracks[0].eq.bands[1] == 3 && m.tracks[0].eq.bands[7] == -2 && m.tracks[0].reverb.preset == 2
           && m.tracks[0].clips[0].processing && m.tracks[0].clips[0].processing->noise == "voiceClean",
           "a project saved by the Mac app opens with its settings");
    auto again = Project::fromJSON (m.toJSON(), error);
    check (again.extra.getProperty ("futureField", {}).isObject() && again.masterPlugins.size() == 1,
           "fields this version doesn't use (Mac plugins, newer settings) are kept when saving");

    // Clean-up (§5): Denoise, Enhance + volume, Remove Silence, one-click fixes, Undo All.
    {
        juce::Random rng (7);
        juce::AudioBuffer<float> noisy (2, (int) (4 * kRate)), toneOnly (1, (int) (4 * kRate));
        for (int i = 0; i < noisy.getNumSamples(); ++i)
        {
            auto t = i / kRate;
            auto tone = t > 1.5 && t < 3.0 ? 0.3f * (float) std::sin (2 * juce::MathConstants<double>::pi * 440 * t) : 0.0f;
            toneOnly.setSample (0, i, tone);
            auto hum = 0.01f * (float) std::sin (2 * juce::MathConstants<double>::pi * 50 * t) + 0.005f * (float) std::sin (2 * juce::MathConstants<double>::pi * 100 * t);
            // Independent hiss on each side, as in the Mac's test.
            noisy.setSample (0, i, tone + hum + 0.02f * (rng.nextFloat() * 2 - 1));
            noisy.setSample (1, i, tone + hum + 0.02f * (rng.nextFloat() * 2 - 1));
        }
        juce::AudioBuffer<float> cleaned;
        auto error = Denoise::process (noisy, cleaned, kRate, 24, std::nullopt, [] (double) {});   // the Mac's target: 24 dB
        auto rmsOf = [] (const juce::AudioBuffer<float>& b, double a, double e) { return (double) b.getRMSLevel (0, (int) (a * kRate), (int) ((e - a) * kRate)); };
        auto before = rmsOf (noisy, 0.3, 1.2), after = rmsOf (cleaned, 0.3, 1.2);
        auto toneBefore = rmsOf (toneOnly, 1.7, 2.8), toneAfter = rmsOf (cleaned, 1.7, 2.8);
        check (error.isEmpty() && cleaned.getNumSamples() == noisy.getNumSamples() && db (after / before) < -15 && std::abs (db (toneAfter / toneBefore)) < 1,
               "Denoise removes hiss and hum (" + juce::String (db (after / before), 1) + " dB) and keeps the tone ("
               + juce::String (db (toneAfter / toneBefore), 1) + " dB), same length");

        juce::AudioBuffer<float> quiet (1, (int) kRate);
        for (int i = 0; i < quiet.getNumSamples(); ++i) quiet.setSample (0, i, 0.1f * (float) std::sin (2 * juce::MathConstants<double>::pi * 220 * i / kRate));
        auto normal = quiet;
        Enhance::process (normal, kRate, false, Enhance::Volume::normalize, 0, [] (double) {});
        check (std::abs (normal.getMagnitude (0, 0, normal.getNumSamples()) - Enhance::ceiling) < 0.01f && normal.getNumSamples() == quiet.getNumSamples(),
               "Normalize brings the peak to -1 dBFS");
        auto boosted = quiet;
        Enhance::process (boosted, kRate, false, Enhance::Volume::gain, 24, [] (double) {});
        check (boosted.getMagnitude (0, 0, boosted.getNumSamples()) <= Enhance::ceiling + 1e-4f, "+24 dB gain goes through the limiter without clipping");
        auto enhanced = quiet;
        Enhance::process (enhanced, kRate, true, Enhance::Volume::unchanged, 0, [] (double) {});
        check (std::abs (enhanced.getMagnitude (0, 0, enhanced.getNumSamples()) - Enhance::ceiling) < 0.02f, "Enhance voice ends at a strong, safe level");

        // Remove Silence on peaks: sound 0.7-2.1 s, a 0.3 s pause, sound 2.4-3.4, silence to 6 s.
        Clip phr; phr.file = "p.wav"; phr.fileLength = 6; phr.duration = 6;
        std::vector<float> peaks ((size_t) (6 * kRate / AudioData::peakBlock), 0.0001f);
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            auto t = (double) i * AudioData::peakBlock / kRate;
            if ((t >= 0.7 && t < 2.1) || (t >= 2.4 && t < 3.4)) peaks[i] = 0.3f;
        }
        SilenceSettings ss; ss.threshold = -40; ss.minSilence = 0.5; ss.keep = 0.1;
        auto kept = SilenceRemoval::keptRanges (phr, peaks, ss);
        check (kept.size() == 1 && std::abs (kept[0].getStart() - 0.6) < 0.02 && std::abs (kept[0].getEnd() - 3.5) < 0.02,
               "Remove Silence keeps the sound plus 0.1 s, and the short pause");
        auto threshold = SilenceRemoval::autoThreshold (phr, peaks);
        check (threshold <= -25 && threshold >= -70, "the automatic silence threshold sits above the noise floor (" + juce::String (threshold, 0) + " dB)");

        // One-click fixes on a real file, then Undo All Clean-Up.
        Session cs (false);
        auto croot = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("timbra-cleanup-" + juce::String (juce::Random::getSystemRandom().nextInt()));
        cs.saveAs (croot.getChildFile ("P"));
        check (writeWav (cs.audioFolder().getChildFile ("noisy.wav"), noisy, kRate), "write the noisy recording");
        cs.edit ([] (Project& p) { Clip c; c.file = "noisy.wav"; c.fileLength = 4; c.duration = 4; p.tracks[0].clips.push_back (c); }, true);
        ClipRef ref { cs.project().tracks[0].id, cs.project().tracks[0].clips[0].id };
        auto wait = [&cs]
        {
            for (int i = 0; i < 600 && cs.busy(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        };
        cs.quickFix (ref, Session::QuickFix::removeHiss); wait();
        cs.quickFix (ref, Session::QuickFix::louder); wait();
        auto* c = cs.clip (ref);
        check (c != nullptr && c->processing && c->processing->noise == "denoise" && c->processing->volume == "normalize"
               && c->originalFile == "noisy.wav" && cs.audioFolder().getChildFile (c->file).existsAsFile(),
               "one-click Remove Hiss & Hum then Make Louder stack on the clip, keeping the original");
        cs.removeProcessing (ref);
        c = cs.clip (ref);
        check (c != nullptr && c->file == "noisy.wav" && ! c->processing, "Undo All Clean-Up puts the original recording back");

        // Remove Silence through the session, and undo.
        cs.edit ([] (Project& p) { p.tracks[0].clips.clear(); }, true);
        cs.edit ([&] (Project& p) { p.tracks[0].clips.push_back (phr); }, true);
        // The session reads peaks from a written file.
        juce::AudioBuffer<float> phrases (1, (int) (6 * kRate));
        for (int i = 0; i < phrases.getNumSamples(); ++i)
        {
            auto t = i / kRate;
            phrases.setSample (0, i, (t >= 0.7 && t < 2.1) || (t >= 2.4 && t < 3.4) ? 0.3f * (float) std::sin (2 * juce::MathConstants<double>::pi * 300 * t) : 0.00005f);
        }
        check (writeWav (cs.audioFolder().getChildFile ("p.wav"), phrases, kRate), "write the phrases recording");
        cs.loadAudio ("p.wav");
        for (int i = 0; i < 100 && cs.audio().count ("p.wav") == 0; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        ClipRef pref { cs.project().tracks[0].id, cs.project().tracks[0].clips[0].id };
        cs.removeSilence (pref, ss);
        auto pieces = cs.project().tracks[0].clips;
        check (pieces.size() == 1 && std::abs (pieces[0].start - 0.6) < 0.02 && std::abs (pieces[0].end() - 3.5) < 0.02,
               "Remove Silence trims the clip to its sound");
        cs.undo();
        check (cs.project().tracks[0].clips.size() == 1 && cs.project().tracks[0].clips[0].duration == 6, "undo brings the silence back");

        auto requireTools = juce::SystemStats::getEnvironmentVariable ("TIMBRA_REQUIRE_AI_TOOLS", {}) == "1";
        auto missing = [&] (const juce::String& what)
        {
            if (requireTools) check (false, what);
            else log << "skip " << what << "\n";
        };

        if (VoiceClean::tool() != juce::File())
        {
            cs.edit ([] (Project& p) { p.tracks[0].clips.clear(); Clip c; c.file = "noisy.wav"; c.fileLength = 4; c.duration = 4; p.tracks[0].clips.push_back (c); }, true);
            ClipRef vref { cs.project().tracks[0].id, cs.project().tracks[0].clips[0].id };
            cs.quickFix (vref, Session::QuickFix::cleanVoice); wait();
            auto* v = cs.clip (vref);
            auto vd = v != nullptr ? AudioData::load (cs.audioFolder().getChildFile (v->file)) : nullptr;
            check (vd != nullptr && v->processing && v->processing->noise == "voiceClean" && vd->buffer.getNumSamples() == noisy.getNumSamples(),
                   "Clean Up Voice runs Voice Clean + Enhance and keeps the exact length");
        }
        else missing ("Voice Clean: deep-filter isn't next to Timbra");

        if (Stems::available())
        {
            cs.edit ([] (Project& p) { p.tracks[0].clips.clear(); Clip c; c.file = "noisy.wav"; c.fileLength = 4; c.duration = 4; c.start = 1; p.tracks[0].clips.push_back (c); }, true);
            auto trackCount = cs.project().tracks.size();
            ClipRef sref { cs.project().tracks[0].id, cs.project().tracks[0].clips[0].id };
            cs.splitStems (sref, Stems::Mode::vocalsAndMusic);
            for (int i = 0; i < 3000 && cs.busy(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
            auto& ts = cs.project().tracks;
            bool ok = ts.size() == trackCount + 2 && ts[0].mute && ts[1].name.endsWith ("Vocals") && ts[2].name.endsWith ("Music");
            for (size_t i = 1; ok && i < 3; ++i)
            {
                auto d = AudioData::load (cs.audioFolder().getChildFile (ts[i].clips[0].file));
                ok = d != nullptr && d->buffer.getNumChannels() == 2 && std::abs (d->buffer.getNumSamples() - 4 * kRate) < 2 && ts[i].clips[0].start == 1;
            }
            check (ok, "Split Stems makes Vocals + Music tracks lined up with the clip, and mutes the original");
        }
        else missing ("Split Stems: the separator isn't next to Timbra");
        croot.deleteRecursively();
    }

    // Keyboard shortcuts: defaults, conflicts and persistence (§ Shortcuts.swift).
    {
        auto settingsFile = root.getChildFile ("shortcuts.settings");
        auto openSettings = [&] { return std::make_unique<juce::PropertiesFile> (settingsFile, juce::PropertiesFile::Options()); };
        auto props = openSettings();
        Shortcuts keys (*props);
        using A = ShortcutAction;
        auto press = [] (int code, bool shift = false) { return juce::KeyPress (code, shift ? juce::ModifierKeys (juce::ModifierKeys::shiftModifier) : juce::ModifierKeys(), 0); };
        check (keys.actionFor (press (juce::KeyPress::spaceKey)) == A::playPause && keys.actionFor (press ('r')) == A::record
               && keys.actionFor (press (juce::KeyPress::returnKey)) == A::returnToStart && keys.actionFor (press (juce::KeyPress::returnKey, true)) == A::goToEnd
               && keys.actionFor (press (juce::KeyPress::leftKey)) == A::back && keys.actionFor (press (juce::KeyPress::rightKey)) == A::forward
               && keys.actionFor (press ('L')) == A::loop && keys.actionFor (press ('K')) == A::metronome && keys.actionFor (press ('G')) == A::snap
               && keys.actionFor (press ('S')) == A::split && keys.actionFor (press (juce::KeyPress::backspaceKey)) == A::deleteClip
               && keys.actionFor (press ('I')) == A::listen && keys.actionFor (press ('I', true)) == A::inputOnOff
               && ! keys.actionFor (press ('Q')) && Shortcuts::all().size() == 13,
               "the 13 shortcuts start on the Mac's keys");
        check (Shortcuts::repeats (A::back) && Shortcuts::repeats (A::forward) && ! Shortcuts::repeats (A::record), "only the arrows repeat while held");
        auto displaced = keys.set (KeyCombo::from (press ('R')), A::loop);
        check (displaced == A::record && ! keys.key (A::record) && keys.actionFor (press ('R')) == A::loop && ! keys.actionFor (press ('L')),
               "a key taken from another action leaves that action unbound");
        keys.set (std::nullopt, A::snap);
        keys.set (KeyCombo { 'Z', KeyCombo::alt }, A::split);
        props = nullptr;
        auto reloadedProps = openSettings();
        Shortcuts reloaded (*reloadedProps);
        check (reloaded.key (A::loop) == KeyCombo::from (press ('R')) && ! reloaded.key (A::record) && ! reloaded.key (A::snap)
               && reloaded.key (A::split) == KeyCombo { 'Z', KeyCombo::alt } && reloaded.key (A::playPause) == Shortcuts::defaultKey (A::playPause),
               "shortcut changes survive a restart");
        reloaded.resetAll();
        check (reloaded.key (A::record) == Shortcuts::defaultKey (A::record) && reloaded.key (A::snap) == Shortcuts::defaultKey (A::snap),
               "Restore Defaults brings every key back");
    }

    // Disk limits (§6)
    {
        using namespace DiskLimits;
        auto room = [] (double minutes, int channels) { return reserve + (juce::int64) (minutes * 60 * bytesPerSecond (channels)); };
        check (! canStart (room (1.9, 2), 2) && canStart (room (2.0, 2), 2) && ! canStart (reserve, 1), "recording needs 2 minutes + 300 MB free");
        check (shouldWarn (room (29, 1), 1) && ! shouldWarn (room (31, 1), 1), "a warning shows under 30 minutes");
        check (mustStop (stopBelow - 1) && ! mustStop (stopBelow), "a take stops cleanly below 150 MB");
    }

    // Crash recovery (§6): WAV header repair, and putting an interrupted take back.
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        auto framesOf = [&] (const juce::File& f)
        {
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
            return r != nullptr ? (juce::int64) r->lengthInSamples : (juce::int64) 0;
        };
        /// What a writer that died leaves: sizes never filled in, and the last frame cut short.
        auto crash = [] (const juce::File& f, juce::int64 keepFrames)
        {
            juce::MemoryBlock bytes;
            f.loadFileAsData (bytes);
            auto* p = static_cast<juce::uint8*> (bytes.getData());
            size_t data = 0;
            while (std::memcmp (p + data, "data", 4) != 0) ++data;
            std::memset (p + 4, 0, 4);
            std::memset (p + data + 4, 0, 4);
            bytes.setSize (data + 8 + (size_t) keepFrames * 3 + 2);
            f.replaceWithData (bytes.getData(), bytes.getSize());
        };
        auto folderOfCrash = root.getChildFile ("Crashed");
        folderOfCrash.getChildFile ("Audio").createDirectory();
        auto lost = folderOfCrash.getChildFile ("Audio").getChildFile ("lost take.wav");
        auto frames = (juce::int64) kRate;
        check (writeWav (lost, audio["tone.wav"]->buffer, kRate), "write a take to break");
        crash (lost, frames);
        check (framesOf (lost) == 0, "a take whose writer died is unreadable");
        check (Recovery::repairWav (lost) && framesOf (lost) == frames, "repairing the header makes it readable at the right length");

        auto zeroed = root.getChildFile ("zeroed.wav");
        writeWav (zeroed, audio["tone.wav"]->buffer, kRate);
        auto whole = framesOf (zeroed);
        crash (zeroed, whole);
        check (Recovery::repairWav (zeroed) && framesOf (zeroed) == whole, "a WAV with zeroed sizes is repaired to its full length");
        check (! Recovery::repairWav (root.getChildFile ("project-nothing.wav")), "a missing file isn't repaired");

        // A marker as the Mac app writes it.
        Session recovered (false);
        recovered.saveAs (folderOfCrash);
        auto trackId = recovered.project().tracks[0].id;
        folderOfCrash.getChildFile ("recording-in-progress.json")
            .replaceWithText ("{\"takes\":[{\"trackID\":\"" + trackId + "\",\"file\":\"lost take.wav\",\"start\":5}]}");
        check (recovered.recoverTakes (folderOfCrash) == 1, "recovery finds the interrupted take");
        auto& clips = recovered.project().tracks[0].clips;
        check (clips.size() == 1 && clips[0].file == "lost take.wav" && std::abs (clips[0].start - 5) < 1e-6 && std::abs (clips[0].duration - 1) < 0.001,
               "the recovered take is on its track at its start time");
        check (! folderOfCrash.getChildFile ("recording-in-progress.json").exists(), "the recovery marker is removed");
        check (Project::fromJSON (folderOfCrash.getChildFile ("project.json").loadFileAsString(), error).tracks[0].clips.size() == 1 && error.isEmpty(),
               "the recovered project is saved");
        check (recovered.recoverTakes (folderOfCrash) == 0, "recovery doesn't repeat");
    }

   #if JUCE_WINDOWS
    // M4A export through Media Foundation: stereo, same length and level as the WAV.
    {
        auto m4a = root.getChildFile ("Mix.m4a");
        check (s.exportMix (m4a) && m4a.getSize() > 1000, "export M4A");
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> a (fm.createReaderFor (m4a)), w (fm.createReaderFor (exportFile));
        check (a != nullptr && w != nullptr && a->numChannels == 2, "the M4A decodes as stereo (" + juce::String (a != nullptr ? (int) a->numChannels : 0) + " channels)");
        if (a != nullptr && w != nullptr)
        {
            auto lengthDiff = (double) a->lengthInSamples / a->sampleRate - (double) w->lengthInSamples / w->sampleRate;
            auto rmsOf = [] (juce::AudioFormatReader& r)
            {
                juce::AudioBuffer<float> b ((int) r.numChannels, (int) r.lengthInSamples);
                r.read (&b, 0, b.getNumSamples(), 0, true, true);
                return b.getRMSLevel (0, 0, b.getNumSamples());
            };
            auto levelDb = db (rmsOf (*a) / rmsOf (*w));
            check (std::abs (lengthDiff) < 0.05, "the M4A is as long as the WAV (" + juce::String (lengthDiff * 1000, 1) + " ms difference)");
            check (std::abs (levelDb) < 1.0, "the M4A is as loud as the WAV (" + juce::String (levelDb, 2) + " dB)");
        }
    }
   #endif

    root.deleteRecursively();
    log << (failures == 0 ? juce::String ("RESULT: PASS") : "RESULT: " + juce::String (failures) + " check(s) failed") << "\n";
    logFile.replaceWithText (log);
    std::cout << log;
    return failures == 0 ? 0 : 1;
}
} // namespace timbra
