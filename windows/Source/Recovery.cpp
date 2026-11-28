#include "Recovery.h"

namespace timbra::Recovery
{
namespace
{
const char* const markerName = "recording-in-progress.json";
const char* const settingsKey = "pendingRecordingFolder";

void putUInt32 (juce::FileOutputStream& out, juce::int64 at, juce::uint64 value)
{
    out.setPosition (at);
    out.writeInt ((int) (juce::uint32) juce::jmin (value, (juce::uint64) 0xffffffff));     // little-endian
}
} // namespace

void begin (const juce::File& projectFolder, const std::vector<Take>& takes, juce::PropertiesFile* settings)
{
    juce::Array<juce::var> list;
    for (auto& t : takes)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("trackID", t.trackId);
        o->setProperty ("file", t.file);
        o->setProperty ("start", t.start);
        list.add (juce::var (o));
    }
    auto* root = new juce::DynamicObject();
    root->setProperty ("takes", list);
    projectFolder.getChildFile (markerName).replaceWithText (juce::JSON::toString (juce::var (root), true));
    if (settings == nullptr) return;
    settings->setValue (settingsKey, projectFolder.getFullPathName());
    settings->saveIfNeeded();                    // it must reach the disk before the take can crash
}

void end (const juce::File& projectFolder, juce::PropertiesFile* settings)
{
    projectFolder.getChildFile (markerName).deleteFile();
    if (settings == nullptr) return;
    settings->removeValue (settingsKey);
    settings->saveIfNeeded();
}

juce::File pendingFolder (const juce::PropertiesFile& settings)
{
    auto path = settings.getValue (settingsKey);
    return path.isEmpty() ? juce::File() : juce::File (path);
}

std::vector<Take> read (const juce::File& projectFolder)
{
    std::vector<Take> out;
    auto list = juce::JSON::parse (projectFolder.getChildFile (markerName))["takes"];
    if (auto* array = list.getArray())
        for (auto& v : *array)
            out.push_back ({ v["trackID"].toString(), v["file"].toString(), (double) v["start"] });
    return out;
}

bool repairWav (const juce::File& file)
{
    auto size = (juce::uint64) file.getSize();
    juce::uint8 head[4096];
    auto n = (juce::int64) 0;
    if (juce::FileInputStream in (file); in.openedOk()) n = in.read (head, sizeof (head));
    if (size <= 44 || n < 12 || std::memcmp (head, "RIFF", 4) != 0 || std::memcmp (head + 8, "WAVE", 4) != 0) return false;

    juce::uint64 blockAlign = 1;
    // Walk the chunks from offset 12. JUCE's writer pads the header with a JUNK chunk, which is skipped.
    for (juce::int64 at = 12; at + 8 <= n;)
    {
        auto* chunk = head + at;
        auto length = (juce::int64) juce::ByteOrder::littleEndianInt (chunk + 4);
        if (std::memcmp (chunk, "fmt ", 4) == 0 && at + 22 <= n) blockAlign = (juce::uint64) juce::jmax (1, (int) juce::ByteOrder::littleEndianShort (chunk + 20));
        if (std::memcmp (chunk, "data", 4) == 0)
        {
            auto dataStart = (juce::uint64) at + 8;
            if (size < dataStart) return false;
            auto dataSize = size - dataStart;
            juce::FileOutputStream out (file);      // opens at the end, without truncating
            if (! out.openedOk()) return false;
            putUInt32 (out, at + 4, dataSize - dataSize % blockAlign);
            putUInt32 (out, 4, size - 8);
            return true;
        }
        at += 8 + length + (length & 1);
    }
    return false;
}
} // namespace timbra::Recovery
