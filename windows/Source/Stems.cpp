#include "Stems.h"
#include "Cleanup.h"
#include "Engine.h"

namespace timbra::Stems
{
namespace
{
constexpr double modelRate = 44100;
const char* sources[] = { "drums", "bass", "other", "vocals" };

juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in, double from, double to)
{
    if (from == to) return in;
    auto ratio = from / to;
    auto n = (int) std::floor (in.getNumSamples() / ratio);
    juce::AudioBuffer<float> out (in.getNumChannels(), n);
    for (int c = 0; c < in.getNumChannels(); ++c)
    {
        juce::LagrangeInterpolator interp;
        interp.process (ratio, in.getReadPointer (c), out.getWritePointer (c), n);
    }
    return out;
}

int workers()
{
    // Measured on the Mac: about half the cores as workers beats using them all (they fight over
    // memory bandwidth). Same rule here.
    return juce::jmax (1, juce::SystemStats::getNumPhysicalCpus() / 2);
}
} // namespace

juce::String title (Mode m)
{
    return m == Mode::vocalsAndMusic ? "Split Stems: Vocals + Music" : "Split Stems: Vocals, Drums, Bass, Other";
}

juce::File tool()
{
    auto dir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
   #if JUCE_WINDOWS
    auto f = dir.getChildFile ("recorder-stems.exe");
   #else
    auto f = dir.getChildFile ("recorder-stems");
   #endif
    return f.existsAsFile() ? f : juce::File();
}

juce::File model()
{
    auto dir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    for (auto f : { dir.getChildFile ("htdemucs-4s.bin"), dir.getSiblingFile ("Resources").getChildFile ("htdemucs-4s.bin") })
        if (f.existsAsFile()) return f;
    return {};
}

juce::String split (const juce::File& source, double offset, double seconds, Mode mode,
                    const std::function<juce::File (const juce::String&)>& dest,
                    const std::function<void (double)>& progress, std::vector<Output>& results)
{
    if (! available()) return "Split Stems isn't installed in this copy of Timbra.";
    auto data = AudioData::load (source);
    if (data == nullptr) return "The clip's recording couldn't be read.";
    auto start = (int) std::round (offset * data->rate);
    auto frames = juce::jmin (data->buffer.getNumSamples() - start, (int) std::round (seconds * data->rate));
    if (start < 0 || frames <= 0) return "The clip is empty.";

    // 1. The clip as 44.1 kHz stereo float, interleaved.
    juce::AudioBuffer<float> stereo (2, frames);
    for (int c = 0; c < 2; ++c) stereo.copyFrom (c, 0, data->buffer, juce::jmin (c, data->buffer.getNumChannels() - 1), start, frames);
    auto input = resample (stereo, data->rate, modelRate);
    auto work = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("timbra-stems-" + juce::Uuid().toString());
    work.createDirectory();
    auto inFile = work.getChildFile ("in.f32");
    {
        juce::FileOutputStream o (inFile);
        for (int i = 0; i < input.getNumSamples(); ++i) { o.writeFloat (input.getSample (0, i)); o.writeFloat (input.getSample (1, i)); }
    }
    progress (0.03);

    // 2. Demucs, reading each worker's progress lines: "[THREAD 3] ( 42.000%) ...".
    juce::ChildProcess p;
    if (! p.start (juce::StringArray { tool().getFullPathName(), model().getFullPathName(), inFile.getFullPathName(),
                                       work.getChildFile ("out").getFullPathName(), juce::String (workers()) }, juce::ChildProcess::wantStdOut))
    {
        work.deleteRecursively();
        return "Couldn't start the stem separator.";
    }
    std::map<int, double> threadProgress;
    int threads = 1;
    juce::String pending, last;
    char buf[4096];
    while (p.isRunning() || true)
    {
        auto n = p.readProcessOutput (buf, sizeof (buf));
        if (n <= 0) { if (! p.isRunning()) break; juce::Thread::sleep (50); continue; }
        pending += juce::String::fromUTF8 (buf, n);
        auto lines = juce::StringArray::fromLines (pending);
        pending = lines[lines.size() - 1];
        lines.remove (lines.size() - 1);
        for (auto& line : lines)
        {
            last = line;
            if (line.startsWith ("STARTING")) threads = juce::jmax (1, line.fromFirstOccurrenceOf (", ", false, false).getIntValue());
            if (line.startsWith ("[THREAD ") && line.contains ("%"))
            {
                auto id = line.fromFirstOccurrenceOf ("[THREAD ", false, false).getIntValue();
                auto value = line.fromFirstOccurrenceOf ("(", false, false).upToFirstOccurrenceOf ("%", false, false).trim().getDoubleValue();
                threadProgress[id] = juce::jmax (threadProgress[id], value / 100);
                double sum = 0;
                for (auto& [k, v] : threadProgress) { juce::ignoreUnused (k); sum += v; }
                progress (0.03 + 0.87 * juce::jmin (1.0, sum / threads));
            }
        }
    }
    if (p.getExitCode() != 0) { work.deleteRecursively(); return "The stem separator stopped. " + last; }

    // 3. Sum each output's sources, back to 48 kHz, exact length, 24-bit stereo WAV.
    std::map<juce::String, juce::AudioBuffer<float>> stems;
    for (auto* s : sources)
    {
        juce::MemoryBlock block;
        if (! work.getChildFile (juce::String ("out.") + s + ".f32").loadFileAsData (block)) { work.deleteRecursively(); return "The separator didn't write its output."; }
        auto count = (int) (block.getSize() / 8);
        juce::AudioBuffer<float> b (2, count);
        auto* f = static_cast<const float*> (block.getData());
        for (int i = 0; i < count; ++i) { b.setSample (0, i, f[2 * i]); b.setSample (1, i, f[2 * i + 1]); }
        stems[s] = std::move (b);
    }
    struct Def { const char* name; std::vector<const char*> parts; };
    std::vector<Def> defs = mode == Mode::vocalsAndMusic
        ? std::vector<Def> { { "Vocals", { "vocals" } }, { "Music", { "drums", "bass", "other" } } }
        : std::vector<Def> { { "Vocals", { "vocals" } }, { "Drums", { "drums" } }, { "Bass", { "bass" } }, { "Other", { "other" } } };
    auto target = (int) std::round (frames * kRate / data->rate);
    for (size_t i = 0; i < defs.size(); ++i)
    {
        auto& first = stems[defs[i].parts[0]];
        juce::AudioBuffer<float> sum (2, first.getNumSamples());
        sum.clear();
        for (auto* part : defs[i].parts) for (int c = 0; c < 2; ++c) sum.addFrom (c, 0, stems[part], c, 0, sum.getNumSamples());
        auto back = resample (sum, modelRate, kRate);
        juce::AudioBuffer<float> exact (2, target);
        exact.clear();
        for (int c = 0; c < 2; ++c) exact.copyFrom (c, 0, back, c, 0, juce::jmin (target, back.getNumSamples()));
        auto file = dest (defs[i].name);
        if (! writeWav (file, exact, kRate, 24)) { work.deleteRecursively(); return "Couldn't write " + file.getFileName(); }
        results.push_back ({ defs[i].name, file });
        progress (0.9 + 0.1 * (double) (i + 1) / (double) defs.size());
    }
    work.deleteRecursively();
    return {};
}
} // namespace timbra::Stems
