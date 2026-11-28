// Where the mix export goes: a 48 kHz stereo WAV, or an AAC .m4a (Windows Media Foundation) when the
// file name ends in .m4a.
#pragma once
#include "MediaFoundation.h"

namespace timbra
{
/// A stereo writer for `file`, chosen by its extension; null if it can't be created.
std::unique_ptr<juce::AudioFormatWriter> makeExportWriter (const juce::File& file);
} // namespace timbra
