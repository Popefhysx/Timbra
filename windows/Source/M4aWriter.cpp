// AAC-in-MPEG-4 (.m4a) export through Windows Media Foundation's sink writer. JUCE has no AAC
// writer on Windows. Windows only; the other platforms build the WAV export alone.
#include "Export.h"

#if JUCE_WINDOWS
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

namespace timbra
{
namespace
{
// 192 kbit/s: the highest rate the Windows AAC encoder offers for stereo (the Mac app uses 256).
constexpr UINT32 aacBytesPerSecond = 24000;
constexpr LONGLONG hundredNanosecondsPerSecond = 10'000'000;

/// Takes the mix as 16-bit PCM (what the Windows AAC encoder accepts) and encodes it as it goes.
class M4aWriter : public juce::AudioFormatWriter
{
public:
    M4aWriter (double rate, unsigned channels) : AudioFormatWriter (nullptr, "M4A file", rate, channels, 16)
    {
        comStarted = SUCCEEDED (CoInitializeEx (nullptr, COINIT_MULTITHREADED));    // fails harmlessly if the thread already has COM
        mfStarted = SUCCEEDED (MFStartup (MF_VERSION));
    }

    ~M4aWriter() override
    {
        if (sink != nullptr) sink->Finalize();     // writes the MP4 index; the file isn't playable without it
        sink = nullptr;
        if (mfStarted) MFShutdown();
        if (comStarted) CoUninitialize();
    }

    bool open (const juce::File& file)
    {
        if (! mfStarted) return false;
        file.deleteFile();
        file.getParentDirectory().createDirectory();
        Microsoft::WRL::ComPtr<IMFAttributes> attributes;
        if (FAILED (MFCreateAttributes (attributes.ReleaseAndGetAddressOf(), 1))
            || FAILED (attributes->SetGUID (MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4))
            || FAILED (MFCreateSinkWriterFromURL (file.getFullPathName().toWideCharPointer(), nullptr, attributes.Get(), sink.ReleaseAndGetAddressOf())))
            return false;
        auto encoded = mediaType (true), raw = mediaType (false);
        DWORD stream = 0;
        return encoded != nullptr && raw != nullptr
            && SUCCEEDED (sink->AddStream (encoded.Get(), &stream))
            && SUCCEEDED (sink->SetInputMediaType (stream, raw.Get(), nullptr))
            && SUCCEEDED (sink->BeginWriting());
    }

    bool write (const int** samples, int numSamples) override
    {
        if (sink == nullptr) return false;
        if (numSamples <= 0) return true;
        auto bytes = (DWORD) numSamples * numChannels * sizeof (juce::int16);
        Microsoft::WRL::ComPtr<IMFMediaBuffer> buffer;
        BYTE* data = nullptr;
        if (FAILED (MFCreateMemoryBuffer (bytes, buffer.ReleaseAndGetAddressOf())) || FAILED (buffer->Lock (&data, nullptr, nullptr)))
            return false;
        auto* out = reinterpret_cast<juce::int16*> (data);
        for (int i = 0; i < numSamples; ++i)
            for (unsigned c = 0; c < numChannels; ++c)
                *out++ = (juce::int16) juce::jlimit (-32768, 32767, (int) (((juce::int64) samples[c][i] + 0x8000) >> 16));
        buffer->Unlock();
        buffer->SetCurrentLength (bytes);

        Microsoft::WRL::ComPtr<IMFSample> sample;
        if (FAILED (MFCreateSample (sample.ReleaseAndGetAddressOf())) || FAILED (sample->AddBuffer (buffer.Get()))) return false;
        sample->SetSampleTime ((LONGLONG) (written * hundredNanosecondsPerSecond / (juce::int64) sampleRate));
        sample->SetSampleDuration ((LONGLONG) (numSamples * hundredNanosecondsPerSecond / (juce::int64) sampleRate));
        if (FAILED (sink->WriteSample (0, sample.Get()))) return false;
        written += numSamples;
        return true;
    }

private:
    Microsoft::WRL::ComPtr<IMFSinkWriter> sink;
    juce::int64 written = 0;
    bool comStarted = false, mfStarted = false;

    Microsoft::WRL::ComPtr<IMFMediaType> mediaType (bool aac) const
    {
        Microsoft::WRL::ComPtr<IMFMediaType> t;
        if (FAILED (MFCreateMediaType (t.ReleaseAndGetAddressOf()))) return {};
        const auto frameBytes = (UINT32) (numChannels * sizeof (juce::int16));
        t->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        t->SetGUID (MF_MT_SUBTYPE, aac ? MFAudioFormat_AAC : MFAudioFormat_PCM);
        t->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, numChannels);
        t->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) sampleRate);
        t->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        if (aac)
        {
            t->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, aacBytesPerSecond);
            t->SetUINT32 (MF_MT_AAC_PAYLOAD_TYPE, 0);                        // raw AAC, as MP4 wants
            t->SetUINT32 (MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29);   // AAC-LC
        }
        else
        {
            t->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, (UINT32) sampleRate * frameBytes);
            t->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, frameBytes);
            t->SetUINT32 (MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
        }
        return t;
    }
};
} // namespace

std::unique_ptr<juce::AudioFormatWriter> makeM4aWriter (const juce::File& file)
{
    auto writer = std::make_unique<M4aWriter> (kRate, 2);
    if (! writer->open (file)) return nullptr;
    return writer;
}
} // namespace timbra
#endif
