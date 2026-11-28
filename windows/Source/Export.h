// Where the mix export goes: a 48 kHz stereo WAV, or an AAC .m4a (Windows Media Foundation) when the
// file name ends in .m4a.
#pragma once
#include "Model.h"

namespace timbra
{
/// A stereo writer for `file`, chosen by its extension; null if it can't be created.
std::unique_ptr<juce::AudioFormatWriter> makeExportWriter (const juce::File& file);

#if JUCE_WINDOWS
constexpr bool m4aSupported = true;
std::unique_ptr<juce::AudioFormatWriter> makeM4aWriter (const juce::File& file);
#else
constexpr bool m4aSupported = false;
#endif
} // namespace timbra
