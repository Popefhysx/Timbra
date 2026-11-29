#include "Export.h"
#include "Cleanup.h"

namespace timbra
{
std::unique_ptr<juce::AudioFormatWriter> makeExportWriter (const juce::File& file)
{
   #if JUCE_WINDOWS
    if (file.hasFileExtension ("m4a")) return makeM4aWriter (file);
   #endif
    return makeWavWriter (file, kRate, 2);
}
} // namespace timbra
