// Windows Media Foundation: the AAC (.m4a) writer and a decoder for files JUCE can't read (M4A/AAC).
#pragma once
#include "Model.h"

namespace timbra
{
#if JUCE_WINDOWS
constexpr bool m4aSupported = true;
std::unique_ptr<juce::AudioFormatWriter> makeM4aWriter (const juce::File& file);
/// Decodes `file` to at most two channels at its own sample rate.
bool decodeWithMediaFoundation (const juce::File& file, juce::AudioBuffer<float>& out, double& rate);
#else
constexpr bool m4aSupported = false;
#endif
} // namespace timbra
