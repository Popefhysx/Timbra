// Rebindable single-key transport and editing shortcuts (`Shortcuts.swift` on the Mac): the same
// 13 actions and defaults. Keys are matched by key code + modifiers and kept in the settings file.
// Ctrl combinations are reserved for the fixed menu shortcuts.
#pragma once
#include <JuceHeader.h>
#include <array>
#include <optional>

namespace timbra
{
enum class ShortcutAction
{
    playPause, record, returnToStart, goToEnd, back, forward, loop, metronome, snap, split, deleteClip, listen, inputOnOff
};

struct KeyCombo
{
    enum Modifier { shift = 1, ctrl = 2, alt = 4 };
    int code = 0, mods = 0;

    static KeyCombo from (const juce::KeyPress&);      // letters upper-cased, Backspace counts as Delete
    juce::String display() const;                      // e.g. "Shift+Return"
    bool operator== (const KeyCombo& o) const { return code == o.code && mods == o.mods; }
};

class Shortcuts
{
public:
    static constexpr int count = 13;
    explicit Shortcuts (juce::PropertiesFile& settings);

    static const std::array<ShortcutAction, count>& all();
    static juce::String title (ShortcutAction);
    static juce::String detail (ShortcutAction);       // empty when there is nothing to add
    static KeyCombo defaultKey (ShortcutAction);
    /// Holding these keeps repeating; every other action fires once per press.
    static bool repeats (ShortcutAction a) { return a == ShortcutAction::back || a == ShortcutAction::forward; }

    std::optional<KeyCombo> key (ShortcutAction) const;
    std::optional<ShortcutAction> actionFor (const juce::KeyPress&) const;
    /// Help text with the current key, e.g. "Play / Pause (Space)".
    juce::String hint (const juce::String& text, ShortcutAction) const;

    /// Assigns `key` (nullopt removes it). An action that already had the key loses it and is returned.
    std::optional<ShortcutAction> set (std::optional<KeyCombo> key, ShortcutAction);
    void resetAll();
    std::function<void()> onChange;

private:
    juce::PropertiesFile& settings;
    std::array<std::optional<KeyCombo>, count> bindings;
    void save();
};
} // namespace timbra
