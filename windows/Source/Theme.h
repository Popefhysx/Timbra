// Colours from the designer's handoff (docs/design/Recorder-Developer-Handoff.md §6), light and dark.
#pragma once
#include <JuceHeader.h>

namespace timbra
{
struct Palette
{
    juce::Colour accent, accentHover, accentSoft, background, surface, muted, border, text, secondary,
                 record, mute, solo, meterGreen, meterYellow, meterRed, mixGreen;
    std::array<juce::Colour, 4> waves;
    juce::Colour wave (int i) const { return waves[(size_t) (((i % 4) + 4) % 4)]; }
};

inline const Palette& palette (bool dark)
{
    static const Palette light {
        juce::Colour (0xff5e45f5), juce::Colour (0xff4e37e6), juce::Colour (0xfff0edff), juce::Colour (0xfff9f9fb),
        juce::Colour (0xffffffff), juce::Colour (0xfff3f3f7), juce::Colour (0xffe5e5eb), juce::Colour (0xff1c1c29),
        juce::Colour (0xff737385), juce::Colour (0xfff2292e), juce::Colour (0xffff9500), juce::Colour (0xfff2b31a),
        juce::Colour (0xff33cc59), juce::Colour (0xfffad91a), juce::Colour (0xfff2292e), juce::Colour (0xff35a879),
        { juce::Colour (0xff7358f6), juce::Colour (0xff5488e8), juce::Colour (0xff35a879), juce::Colour (0xffd58b43) } };
    static const Palette darkP {
        juce::Colour (0xff9a87ff), juce::Colour (0xffb0a2ff), juce::Colour (0xff302a4d), juce::Colour (0xff17181d),
        juce::Colour (0xff22242b), juce::Colour (0xff30333d), juce::Colour (0xff3a3d48), juce::Colour (0xfff3f3f7),
        juce::Colour (0xffa5a8b6), juce::Colour (0xffff4650), juce::Colour (0xfff2a83b), juce::Colour (0xffe9bd43),
        juce::Colour (0xff38c981), juce::Colour (0xfff2d34d), juce::Colour (0xffff5962), juce::Colour (0xff4cc38f),
        { juce::Colour (0xff8f79ff), juce::Colour (0xff6fa0f2), juce::Colour (0xff4cc38f), juce::Colour (0xffe6a25e) } };
    return dark ? darkP : light;
}

inline juce::Font font (float size, bool bold = false)
{
    juce::Font f { juce::FontOptions (size) };
    return bold ? f.boldened() : f;
}

namespace Layout
{
    constexpr int topBar = 60, ribbon = 64, transport = 76, status = 26;
    constexpr int trackColumn = 270, inspector = 300, ruler = 56, row = 112;
}
} // namespace timbra
