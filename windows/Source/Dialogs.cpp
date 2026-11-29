#include "Dialogs.h"
#include "MainComponent.h"

namespace timbra
{
namespace
{
/// A simple vertical form: headings, notes, choice rows, sliders and buttons.
class Form : public juce::Component
{
public:
    explicit Form (MainComponent& m) : main (m) {}

    int y = 16;
    MainComponent& main;
    juce::OwnedArray<juce::Component> parts;

    juce::Label* label (const juce::String& text, float size = 12, bool bold = false, int height = 20)
    {
        auto* l = new juce::Label ({}, text);
        l->setFont (font (size, bold));
        l->setColour (juce::Label::textColourId, bold ? main.pal().text : main.pal().secondary);
        l->setJustificationType (juce::Justification::topLeft);
        l->setMinimumHorizontalScale (1.0f);
        l->setBounds (18, y, getWidth() - 36, height);
        addAndMakeVisible (l);
        parts.add (l);
        y += height + 4;
        return l;
    }

    std::vector<Pill*> choice (const juce::StringArray& options, std::function<int()> get, std::function<void (int)> set)
    {
        std::vector<Pill*> out;
        auto w = (getWidth() - 36) / options.size();
        for (int i = 0; i < options.size(); ++i)
        {
            auto* b = addPill (new Pill (options[i], [this, set, i] { set (i); refresh(); }, [get, i] { return get() == i; }),
                               { 18 + i * w, y, w - 4, 30 });
            b->filledWhenOn = true;
            out.push_back (b);
        }
        y += 38;
        return out;
    }

    juce::Slider* slider (const juce::String& name, double lo, double hi, double step, double value,
                          std::function<void (double)> set, std::function<juce::String (double)> show)
    {
        auto* l = label (name, 12, false, 18);
        auto* v = new juce::Label ({}, show (value));
        v->setJustificationType (juce::Justification::centredRight);
        v->setColour (juce::Label::textColourId, main.pal().text);
        v->setBounds (getWidth() - 110, l->getY(), 92, 18);
        addAndMakeVisible (v);
        parts.add (v);
        auto* s = new juce::Slider();
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s->setRange (lo, hi, step);
        s->setValue (value, juce::dontSendNotification);
        s->onValueChange = [s, v, set, show, this] { v->setText (show (s->getValue()), juce::dontSendNotification); set (s->getValue()); changed(); };
        s->setBounds (14, y, getWidth() - 28, 24);
        addAndMakeVisible (s);
        parts.add (s);
        y += 30;
        return s;
    }

    Pill* toggle (const juce::String& text, std::function<bool()> get, std::function<void()> flip)
    {
        auto* b = addPill (new Pill (text, [this, flip] { flip(); refresh(); }, get), { 18, y, getWidth() - 36, 30 });
        b->filledWhenOn = true;
        y += 36;
        return b;
    }

    Pill* addPill (Pill* b, juce::Rectangle<int> bounds)
    {
        b->dark = &main.session.dark;
        b->setBounds (bounds);
        addAndMakeVisible (b);
        parts.add (b);
        return b;
    }

    virtual void changed() {}
    void refresh() { for (auto* p : parts) p->repaint(); changed(); }
    void paint (juce::Graphics& g) override { g.fillAll (main.pal().surface); }

    void close()
    {
        if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState (0);
    }
};

class CustomCleanUp : public Form, private juce::Timer
{
public:
    CustomCleanUp (MainComponent& m, const ClipRef& r) : Form (m), ref (r)
    {
        setSize (440, 10);
        if (auto* c = m.session.clip (ref); c != nullptr && c->processing) s = *c->processing;
        fromLoop = m.session.loopNoiseRange (ref).has_value() && m.session.project().loopEnabled;
        build();
        startTimerHz (10);
    }

    /// Rebuilding deletes the button that was clicked, so wait until its click has finished.
    void rebuildLater()
    {
        juce::Component::SafePointer<CustomCleanUp> self (this);
        juce::MessageManager::callAsync ([self] { if (self != nullptr) self->build(); });
    }

    void build()
    {
        status = nullptr; apply = nullptr;
        parts.clear();
        y = 16;
        label ("Custom Clean Up", 16, true, 24);
        label ("Noise", 12, true);
        choice ({ "None", "Denoise", "Voice Clean" },
                [this] { return s.noise == "denoise" ? 1 : s.noise == "voiceClean" ? 2 : 0; },
                [this] (int i) { s.noise = i == 1 ? "denoise" : i == 2 ? "voiceClean" : ""; rebuildLater(); });
        if (s.noise == "denoise")
        {
            label ("Learns the noise and removes it everywhere. Best for steady hiss, hum and fans.", 11, false, 30);
            toggle (fromLoop ? "Learn the noise from the loop region" : "Learn the noise from the quiet parts (automatic)",
                    [this] { return fromLoop; }, [this] { fromLoop = ! fromLoop; rebuildLater(); });
            slider ("Reduction", 6, 30, 1, s.denoiseReduction, [this] (double v) { s.denoiseReduction = (float) v; },
                    [] (double v) { return juce::String ((int) v) + " dB"; });
        }
        else if (s.noise == "voiceClean")
        {
            label ("AI that keeps the voice and turns everything else down: noise, room, claps and instruments.", 11, false, 30);
            if (VoiceClean::tool() == juce::File())
                label ("Voice Clean isn't installed in this copy of Timbra.", 11, false, 18)->setColour (juce::Label::textColourId, main.pal().record);
            slider ("Strength", 10, VoiceClean::maxStrength, 1, s.voiceStrength, [this] (double v) { s.voiceStrength = (float) v; },
                    [] (double v) { return v >= VoiceClean::maxStrength ? juce::String ("Max") : juce::String ((int) v) + " dB"; });
        }
        label ("Voice", 12, true);
        toggle ("Enhance voice", [this] { return s.enhance; }, [this] { s.enhance = ! s.enhance; });
        label ("Volume", 12, true);
        choice ({ "Unchanged", "Normalize", "Gain" },
                [this] { return s.volume == "normalize" ? 1 : s.volume == "gain" ? 2 : 0; },
                [this] (int i) { s.volume = i == 1 ? "normalize" : i == 2 ? "gain" : "unchanged"; rebuildLater(); });
        if (s.volume == "gain")
            slider ("Gain", -12, 24, 1, s.gain, [this] (double v) { s.gain = (float) v; },
                    [] (double v) { return (v >= 0 ? "+" : "") + juce::String ((int) v) + " dB"; });
        status = label ("Works from your original recording, which is always kept.", 11, false, 30);
        y += 6;
        auto w = (getWidth() - 36) / 3;
        auto* remove = addPill (new Pill ("Remove All", [this] { main.session.removeProcessing (ref); close(); }), { 18, y, w - 4, 32 });
        remove->setEnabled (main.session.clip (ref) != nullptr && main.session.clip (ref)->originalFile.isNotEmpty());
        addPill (new Pill ("Cancel", [this] { close(); }), { 18 + w, y, w - 4, 32 });
        apply = addPill (new Pill ("Apply", [this]
        {
            juce::Component::SafePointer<CustomCleanUp> self (this);
            main.session.progressLabel = "Cleaning up";
            main.session.process (ref, s, fromLoop, [self] (bool ok) { if (ok && self != nullptr) self->close(); });
        }), { 18 + 2 * w, y, w - 4, 32 });
        apply->fill = main.pal().accent;
        y += 48;
        setSize (getWidth(), y);
        if (auto* w2 = findParentComponentOfClass<juce::DialogWindow>()) w2->setContentComponentSize (getWidth(), y);
    }

    void timerCallback() override
    {
        auto p = main.session.progress.load();
        if (status != nullptr)
            status->setText (p >= 0 ? "Processing... " + juce::String ((int) (p * 100)) + "%" : "Works from your original recording, which is always kept.",
                             juce::dontSendNotification);
        if (apply != nullptr) apply->setEnabled (p < 0);
    }

private:
    ClipRef ref;
    ClipProcessing s;
    bool fromLoop = false;
    juce::Label* status = nullptr;
    Pill* apply = nullptr;
};

class SilenceOptions : public Form
{
public:
    SilenceOptions (MainComponent& m, const ClipRef& r) : Form (m), ref (r)
    {
        setSize (420, 10);
        s.threshold = m.session.autoSilenceThreshold (ref);
        label ("Remove Silence", 16, true, 24);
        label ("Cuts out the quiet parts. Nothing is deleted from your recording: Ctrl+Z, or drag a clip's edge, brings any of it back.", 11, false, 44);
        slider ("Silence is quieter than", -70, -20, 1, s.threshold, [this] (double v) { s.threshold = (float) v; },
                [] (double v) { return juce::String ((int) v) + " dB"; });
        slider ("Shortest pause to cut", 0.2, 3, 0.1, s.minSilence, [this] (double v) { s.minSilence = v; },
                [] (double v) { return juce::String (v, 1) + " s"; });
        slider ("Keep around the sound", 0.02, 0.5, 0.01, s.keep, [this] (double v) { s.keep = v; },
                [] (double v) { return juce::String (v, 2) + " s"; });
        toggle ("Close the gaps (move later clips earlier)", [this] { return s.closeGaps; }, [this] { s.closeGaps = ! s.closeGaps; });
        toggle ("All clips on this track", [this] { return s.wholeTrack; }, [this] { s.wholeTrack = ! s.wholeTrack; });
        summary = label ({}, 12, true, 20);
        summary->setColour (juce::Label::textColourId, main.pal().accent);
        y += 6;
        auto w = (getWidth() - 36) / 2;
        addPill (new Pill ("Cancel", [this] { close(); }), { 18, y, w - 4, 32 });
        go = addPill (new Pill ("Remove Silence", [this] { main.session.removeSilence (ref, s); close(); }), { 18 + w, y, w - 4, 32 });
        go->fill = main.pal().accent;
        y += 48;
        setSize (getWidth(), y);
        changed();
    }

    void changed() override
    {
        if (summary == nullptr) return;
        auto p = main.session.silencePreview (ref, s);
        summary->setText (! p ? juce::String ("Reading the waveform...")
                              : p->first == 0 ? juce::String ("No silence found with these settings.")
                              : "Cuts " + juce::String (p->first) + " silent part" + (p->first == 1 ? "" : "s") + ", "
                                + juce::String (p->second, 1) + " s in total.", juce::dontSendNotification);
        if (go != nullptr) go->setEnabled (p && p->first > 0);
    }

private:
    ClipRef ref;
    SilenceSettings s;
    juce::Label* summary = nullptr;
    Pill* go = nullptr;
};

/// Every shortcut with its key, and buttons to change, clear or reset it (as on the Mac).
class ShortcutsEditor : public Form
{
public:
    explicit ShortcutsEditor (MainComponent& m) : Form (m)
    {
        setSize (580, 10);
        setWantsKeyboardFocus (true);
        label ("Keyboard Shortcuts", 16, true, 24);
        label ("Click a key to change it, then press the new key (with Shift or Alt if you like). Esc cancels. "
               "They work anywhere in the main window except while you're typing a name.", 11, false, 32);
        for (auto a : Shortcuts::all()) addRow (a);
        note = label ({}, 11, false, 32);
        note->setColour (juce::Label::textColourId, main.pal().record);
        addPill (new Pill ("Restore Defaults", [this] { capturing.reset(); message = {}; main.session.shortcuts.resetAll(); refresh(); }), { 18, y, 140, 32 });
        addPill (new Pill ("Done", [this] { close(); }), { getWidth() - 118, y, 100, 32 })->fill = main.pal().accent;
        y += 48;
        setSize (getWidth(), y);
        changed();
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (! capturing) return false;
        auto target = *capturing;
        auto& keys = main.session.shortcuts;
        if (k == juce::KeyPress::escapeKey) capturing.reset();
        else if (auto combo = KeyCombo::from (k); combo.mods & KeyCombo::ctrl) message = "Ctrl combinations are reserved for the menus. Try another key.";
        else
        {
            capturing.reset();
            auto lost = keys.set (combo, target);
            message = lost ? "That key was used by \"" + Shortcuts::title (*lost) + "\", so it moved to \"" + Shortcuts::title (target)
                               + "\". \"" + Shortcuts::title (*lost) + "\" has no key now."
                           : juce::String();
        }
        refresh();
        return true;
    }

    void changed() override
    {
        auto& keys = main.session.shortcuts;
        for (auto a : Shortcuts::all())
        {
            auto k = keys.key (a);
            auto& row = rows[(size_t) a];
            row.key->setButtonText (capturing == a ? "Press a key..." : k ? k->display() : juce::String ("None"));
            row.clear->setEnabled (k.has_value());
            row.reset->setEnabled (! (k == Shortcuts::defaultKey (a)));
        }
        if (note != nullptr) note->setText (message, juce::dontSendNotification);
    }

private:
    struct Row { Pill *key = nullptr, *clear = nullptr, *reset = nullptr; };
    std::array<Row, Shortcuts::count> rows;
    std::optional<ShortcutAction> capturing;
    juce::String message;
    juce::Label* note = nullptr;

    void addRow (ShortcutAction a)
    {
        auto top = y;
        auto textWidth = getWidth() - 36 - 220;
        auto detail = Shortcuts::detail (a);
        label (Shortcuts::title (a), 12, true, 18)->setSize (textWidth, 18);
        if (detail.isNotEmpty()) label (detail, 10, false, 26)->setSize (textWidth, 26);
        y = top + (detail.isEmpty() ? 34 : 52);

        auto x = getWidth() - 18 - 210;
        auto change = [this, a] { capturing = capturing == a ? std::nullopt : std::optional<ShortcutAction> (a); message = {}; grabKeyboardFocus(); refresh(); };
        auto assign = [this, a] (std::optional<KeyCombo> key) { main.session.shortcuts.set (key, a); message = {}; refresh(); };
        auto& row = rows[(size_t) a];
        row.key = addPill (new Pill ({}, change, [this, a] { return capturing == a; }), { x, top, 110, 28 });
        row.key->filledWhenOn = true;
        row.clear = addPill (new Pill ("Clear", [assign] { assign (std::nullopt); }), { x + 114, top, 44, 28 });
        row.reset = addPill (new Pill ("Reset", [assign, a] { assign (Shortcuts::defaultKey (a)); }), { x + 162, top, 48, 28 });
    }
};

} // namespace

void launchDialog (MainComponent& main, juce::Component* content, const juce::String& title)
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (content);
    o.dialogTitle = title;
    o.dialogBackgroundColour = main.pal().surface;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = &main;
    o.launchAsync();
}

void showCustomCleanUp (MainComponent& main, const ClipRef& ref) { launchDialog (main, new CustomCleanUp (main, ref), "Custom Clean Up"); }
void showSilenceOptions (MainComponent& main, const ClipRef& ref) { launchDialog (main, new SilenceOptions (main, ref), "Remove Silence"); }
void showShortcuts (MainComponent& main) { launchDialog (main, new ShortcutsEditor (main), "Keyboard Shortcuts"); }

void addClipActions (juce::PopupMenu& m, MainComponent& main, const ClipRef& ref)
{
    auto& s = main.session;
    auto* c = s.clip (ref);
    auto idle = ! s.busy();
    m.addItem ("Split at Playhead", [&s] { s.splitAtPlayhead(); });
    m.addItem ("Delete Clip", [&s] { s.deleteSelectedClip(); });
    if (c != nullptr && (c->fadeIn > 0 || c->fadeOut > 0))
        m.addItem ("Remove Fades", [&s, ref] { s.updateClip (ref, [] (Clip& cl) { cl.fadeIn = 0; cl.fadeOut = 0; }); });
    m.addSeparator();
    for (auto fix : { Session::QuickFix::cleanVoice, Session::QuickFix::removeHiss, Session::QuickFix::louder })
        m.addItem (Session::title (fix), idle, false, [&s, ref, fix] { s.quickFix (ref, fix); });
    m.addItem ("Remove Silence", [&s, ref] { s.removeSilenceAutomatically (ref); });
    m.addSeparator();
    for (auto mode : { Stems::Mode::vocalsAndMusic, Stems::Mode::four })
        m.addItem (Stems::title (mode), idle && Stems::available(), false, [&s, ref, mode] { s.splitStems (ref, mode); });
    m.addSeparator();
    m.addItem ("Custom Clean Up...", idle, false, [&main, ref] { showCustomCleanUp (main, ref); });
    m.addItem ("Remove Silence Options...", [&main, ref] { showSilenceOptions (main, ref); });
    if (c != nullptr && c->originalFile.isNotEmpty())
        m.addItem ("Undo All Clean-Up", idle, false, [&s, ref] { s.removeProcessing (ref); });
}
} // namespace timbra
