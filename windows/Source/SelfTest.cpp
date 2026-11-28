// `Timbra --selftest <log>`: the acceptance checks from docs/WINDOWS-PORTING.md §8 that don't need
// audio hardware (offline render levels, effects, edits, files, Mac project compatibility).
// Writes "ok"/"FAIL" lines and ends with "RESULT: PASS" or the failure count.
#include "Session.h"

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

    // Edits, undo, files
    Session s (false);
    auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("timbra-selftest-" + juce::String (juce::Random::getSystemRandom().nextInt()));
    root.createDirectory();
    auto folder = root.getChildFile ("Test Project");
    s.saveAs (folder);
    {
        juce::WavAudioFormat wav;
        auto f = s.audioFolder().getChildFile ("tone.wav");
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (f.createOutputStream().release(), kRate, 1, 24, {}, 0));
        w->writeFromAudioSampleBuffer (audio["tone.wav"]->buffer, 0, audio["tone.wav"]->buffer.getNumSamples());
    }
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

    root.deleteRecursively();
    log << (failures == 0 ? juce::String ("RESULT: PASS") : "RESULT: " + juce::String (failures) + " check(s) failed") << "\n";
    logFile.replaceWithText (log);
    std::cout << log;
    return failures == 0 ? 0 : 1;
}
} // namespace timbra
