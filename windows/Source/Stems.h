// Split Stems (docs/WINDOWS-PORTING.md "Split Stems"): Meta's Demucs model through the bundled
// recorder-stems tool (demucs.cpp, built from Tools/stems/recorder_stems.cpp). The model works at
// 44.1 kHz stereo; stems come back as 48 kHz 24-bit stereo WAVs the exact length of the clip.
#pragma once
#include "Model.h"

namespace timbra::Stems
{
enum class Mode { vocalsAndMusic, four };
juce::String title (Mode);
juce::File tool();
juce::File model();
inline bool available() { return tool() != juce::File() && model() != juce::File(); }

struct Output { juce::String name; juce::File file; };
/// Separates `seconds` of `source` from `offset`. `dest(name)` names each output file.
/// Returns an error message (empty on success); `results` gets one entry per stem.
juce::String split (const juce::File& source, double offset, double seconds, Mode mode,
                    const std::function<juce::File (const juce::String&)>& dest,
                    const std::function<void (double)>& progress, std::vector<Output>& results);
} // namespace timbra::Stems
