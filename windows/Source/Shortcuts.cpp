#include "Shortcuts.h"
#include "Session.h"

namespace timbra
{
namespace
{
using juce::KeyPress;
constexpr auto shiftKey = KeyCombo::shift;

struct Info { const char* id; const char* title; const char* detail; KeyCombo defaultKey; };

const std::array<Info, Shortcuts::count>& info()
{
    static const std::array<Info, Shortcuts::count> table {{
        { "playPause", "Play / Pause", "While recording, this stops the take.", { KeyPress::spaceKey, 0 } },
        { "record", "Record / Stop recording", "", { 'R', 0 } },
        { "returnToStart", "Back to the start",
          "While recording, this stops the take (keeping it) and goes back. With loop on, it goes to the loop start.", { KeyPress::returnKey, 0 } },
        { "goToEnd", "Go to the end", "", { KeyPress::returnKey, shiftKey } },
        { "back", "Back 5 seconds", "", { KeyPress::leftKey, 0 } },
        { "forward", "Forward 5 seconds", "", { KeyPress::rightKey, 0 } },
        { "loop", "Loop on / off", "", { 'L', 0 } },
        { "metronome", "Metronome on / off", "", { 'K', 0 } },
        { "snap", "Snap to beats on / off", "", { 'G', 0 } },
        { "split", "Split at playhead", "", { 'S', 0 } },
        { "deleteClip", "Delete selected clip", "", { KeyPress::deleteKey, 0 } },
        { "listen", "Listen (Mon button) on / off",
          "Turns on the Mon button of the selected track (or the first track).", { 'I', 0 } },
        { "inputOnOff", "Input on / off",
          "Off closes the mic so the interface stays quiet. Arming a track or recording turns it back on.", { 'I', shiftKey } },
    }};
    return table;
}

const Info& infoFor (ShortcutAction a) { return info()[(size_t) a]; }

juce::String keyName (int code)
{
    // KeyPress's key codes aren't compile-time constants, so this is a lookup rather than a switch.
    static const std::pair<int, const char*> names[] = {
        { KeyPress::spaceKey, "Space" }, { KeyPress::returnKey, "Return" }, { KeyPress::deleteKey, "Delete" },
        { KeyPress::leftKey, "\xe2\x86\x90" }, { KeyPress::rightKey, "\xe2\x86\x92" },
        { KeyPress::upKey, "\xe2\x86\x91" }, { KeyPress::downKey, "\xe2\x86\x93" } };
    for (auto& [c, name] : names)
        if (c == code) return juce::String::fromUTF8 (name);
    auto name = KeyPress (code).getTextDescription();
    return name.substring (0, 1).toUpperCase() + name.substring (1);
}
} // namespace

// MARK: KeyCombo

KeyCombo KeyCombo::from (const KeyPress& k)
{
    auto m = k.getModifiers();
    auto code = k.getKeyCode();
    if (code == KeyPress::backspaceKey) code = KeyPress::deleteKey;
    if (code >= 'a' && code <= 'z') code -= 'a' - 'A';
    return { code, (m.isShiftDown() ? shift : 0) | (m.isCommandDown() || m.isCtrlDown() ? ctrl : 0) | (m.isAltDown() ? alt : 0) };
}

juce::String KeyCombo::display() const
{
    return juce::String (mods & ctrl ? "Ctrl+" : "") + (mods & alt ? "Alt+" : "") + (mods & shift ? "Shift+" : "") + keyName (code);
}

// MARK: Shortcuts

Shortcuts::Shortcuts (juce::PropertiesFile& file) : settings (file)
{
    for (auto a : all()) bindings[(size_t) a] = defaultKey (a);
    auto saved = juce::JSON::parse (settings.getValue ("shortcuts"));
    auto* object = saved.getDynamicObject();
    if (object == nullptr) return;
    for (auto a : all())
    {
        juce::Identifier id (infoFor (a).id);
        if (! object->hasProperty (id)) continue;
        auto v = object->getProperty (id);
        if (v.isObject()) bindings[(size_t) a] = KeyCombo { (int) v["key"], (int) v["mods"] };
        else bindings[(size_t) a] = std::nullopt;      // removed by the user
    }
}

const std::array<ShortcutAction, Shortcuts::count>& Shortcuts::all()
{
    static const auto list = [] { std::array<ShortcutAction, count> a; for (int i = 0; i < count; ++i) a[(size_t) i] = (ShortcutAction) i; return a; }();
    return list;
}

juce::String Shortcuts::title (ShortcutAction a) { return infoFor (a).title; }
juce::String Shortcuts::detail (ShortcutAction a) { return infoFor (a).detail; }
KeyCombo Shortcuts::defaultKey (ShortcutAction a) { return infoFor (a).defaultKey; }

std::optional<KeyCombo> Shortcuts::key (ShortcutAction a) const { return bindings[(size_t) a]; }

std::optional<ShortcutAction> Shortcuts::actionFor (const KeyPress& k) const
{
    auto combo = KeyCombo::from (k);
    for (auto a : all()) if (bindings[(size_t) a] == combo) return a;
    return std::nullopt;
}

juce::String Shortcuts::hint (const juce::String& text, ShortcutAction a) const
{
    auto k = key (a);
    return k ? text + " (" + k->display() + ")" : text;
}

std::optional<ShortcutAction> Shortcuts::set (std::optional<KeyCombo> newKey, ShortcutAction a)
{
    std::optional<ShortcutAction> displaced;
    if (newKey)
        for (auto other : all())
            if (other != a && bindings[(size_t) other] == newKey) { bindings[(size_t) other] = std::nullopt; displaced = other; }
    bindings[(size_t) a] = newKey;
    save();
    return displaced;
}

void Shortcuts::resetAll()
{
    for (auto a : all()) bindings[(size_t) a] = defaultKey (a);
    save();
}

void Shortcuts::save()
{
    auto* object = new juce::DynamicObject();
    for (auto a : all())
    {
        auto k = bindings[(size_t) a];
        if (! k) { object->setProperty (infoFor (a).id, juce::var()); continue; }
        auto* entry = new juce::DynamicObject();
        entry->setProperty ("key", k->code);
        entry->setProperty ("mods", k->mods);
        object->setProperty (infoFor (a).id, juce::var (entry));
    }
    settings.setValue ("shortcuts", juce::JSON::toString (juce::var (object), true));
    settings.saveIfNeeded();
    if (onChange) onChange();
}

// MARK: Session

void Session::perform (ShortcutAction a)
{
    switch (a)
    {
        case ShortcutAction::playPause: togglePlay(); break;
        case ShortcutAction::record: toggleRecord(); break;
        case ShortcutAction::returnToStart: returnToStart(); break;
        case ShortcutAction::goToEnd: goToEnd(); break;
        case ShortcutAction::back: setPosition (position() - 5); break;
        case ShortcutAction::forward: setPosition (position() + 5); break;
        case ShortcutAction::loop: toggleLoop(); break;
        case ShortcutAction::metronome: toggle (&Project::metronome); break;
        case ShortcutAction::snap: toggle (&Project::snap); break;
        case ShortcutAction::split: splitAtPlayhead(); break;
        case ShortcutAction::deleteClip: deleteSelectedClip(); break;
        case ShortcutAction::listen: toggleListen(); break;
        case ShortcutAction::inputOnOff: toggleInput(); break;
    }
}
} // namespace timbra
