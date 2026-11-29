#include "MainComponent.h"
#include "MasterMenus.h"
#include "Dialogs.h"
#include "Export.h"

namespace timbra
{
namespace
{
juce::String formatTime (double t)
{
    auto a = std::abs (t);
    auto m = (int) a / 60, s = (int) a % 60, ms = (int) ((a - std::floor (a)) * 1000);
    return (t < -0.0005 ? "-" : "") + juce::String (m) + ":" + juce::String (s).paddedLeft ('0', 2) + "." + juce::String (ms).paddedLeft ('0', 3);
}

/// Horizontal level meter, -60…0 dB, green → yellow → red.
void drawMeter (juce::Graphics& g, juce::Rectangle<float> r, float level, const Palette& p)
{
    g.setColour (p.text.withAlpha (0.08f));
    g.fillRoundedRectangle (r, r.getHeight() / 2);
    auto db = juce::Decibels::gainToDecibels (level, -60.0f);
    auto frac = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
    if (frac <= 0) return;
    juce::ColourGradient grad (p.meterGreen, r.getX(), 0, p.meterRed, r.getRight(), 0, false);
    grad.addColour (0.7, p.meterGreen);
    grad.addColour (0.85, p.meterYellow);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r.withWidth (r.getWidth() * frac), r.getHeight() / 2);
}

struct ScrollGlue : juce::ScrollBar::Listener
{
    std::function<void (double)> moved;
    void scrollBarMoved (juce::ScrollBar*, double start) override { if (moved) moved (start); }
};
} // namespace

// MARK: Pill

Pill::Pill (const juce::String& text, std::function<void()> onClick, std::function<bool()> on, juce::Colour t, bool r)
    : juce::Button (text), isOn (std::move (on)), tint (t), round (r)
{
    this->onClick = std::move (onClick);
    setWantsKeyboardFocus (false);      // Space and Return stay with the transport shortcuts
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void Pill::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto& p = palette (dark != nullptr && *dark);
    auto b = getLocalBounds().toFloat().reduced (0.5f);
    auto on = isOn && isOn();
    auto t = tint.isTransparent() ? p.accent : tint;
    auto radius = round ? b.getHeight() / 2 : 8.0f;
    juce::Colour bg = p.surface, fg = p.text, line = p.border;
    if (! fill.isTransparent()) { bg = fill; fg = juce::Colours::white; line = juce::Colours::transparentBlack; }
    else if (on && filledWhenOn) { bg = t; fg = juce::Colours::white; line = juce::Colours::transparentBlack; }
    else if (on) { bg = t.withAlpha (0.14f); fg = t; line = t.withAlpha (0.4f); }
    if (over) bg = bg.overlaidWith (p.text.withAlpha (0.05f));
    if (down) bg = bg.overlaidWith (p.text.withAlpha (0.1f));
    if (! isEnabled()) fg = fg.withAlpha (0.4f);
    g.setColour (bg);
    g.fillRoundedRectangle (b, radius);
    if (! line.isTransparent()) { g.setColour (line); g.drawRoundedRectangle (b, radius, 1.0f); }
    g.setColour (fg);
    g.setFont (font ((float) fontSize, true));
    g.drawFittedText (getButtonText(), getLocalBounds().reduced (6, 0), juce::Justification::centred, 1);
}

// MARK: Track card

class TrackCard : public juce::Component
{
public:
    TrackCard (MainComponent& m, const juce::String& id) : main (m), trackId (id)
    {
        auto& s = main.session;
        auto track = [this]() -> Track* { return main.session.track (trackId); };
        name.setEditable (false, true, false);
        name.setFont (font (15, true));
        name.onTextChange = [this] { auto v = name.getText(); main.session.editTrack (trackId, [&] (Track& t) { t.name = v; }); };
        addAndMakeVisible (name);

        auto toggle = [this] (const std::function<void (Track&)>& f) { main.session.editTrack (trackId, f); };
        arm = std::make_unique<Pill> ("", [=, &s] { if (! s.isRecording()) toggle ([] (Track& t) { t.armed = ! t.armed; }); },
                                      [track] { auto* t = track(); return t != nullptr && t->armed; }, palette (false).record, true);
        arm->filledWhenOn = true;
        arm->setTooltip ("Arm for recording");
        mute = std::make_unique<Pill> ("M", [=] { toggle ([] (Track& t) { t.mute = ! t.mute; }); },
                                       [track] { auto* t = track(); return t != nullptr && t->mute; }, palette (false).mute);
        mute->filledWhenOn = true; mute->setTooltip ("Mute");
        solo = std::make_unique<Pill> ("S", [=] { toggle ([] (Track& t) { t.solo = ! t.solo; }); },
                                       [track] { auto* t = track(); return t != nullptr && t->solo; }, palette (false).solo);
        solo->filledWhenOn = true; solo->setTooltip ("Solo");
        fx = std::make_unique<Pill> ("FX", [this] { main.session.selectedTrack = trackId; main.session.showInspector = true; main.refresh(); },
                                     [track] { auto* t = track(); return t != nullptr && t->anyFX(); });
        fx->setTooltip ("Effects for this track (in the inspector)");
        monitor = std::make_unique<Pill> ("Mon", [=] { toggle ([] (Track& t) { t.monitor = ! t.monitor; }); },
                                          [track] { auto* t = track(); return t != nullptr && t->monitor; });
        monitor->filledWhenOn = true;
        monitor->setTooltip ("Monitor: hear this track's input live, with its effects. Use headphones.");
        for (auto* b : { arm.get(), mute.get(), solo.get(), fx.get(), monitor.get() })
        {
            b->dark = &main.session.dark;
            addAndMakeVisible (b);
        }

        input.onChange = [this]
        {
            auto id = input.getSelectedId();
            main.session.editTrack (trackId, [id] (Track& t)
            {
                if (id == 100) t.stereo = true; else if (id > 0) { t.stereo = false; t.inputChannel = id - 1; }
            });
        };
        input.setTooltip ("Which input of the interface this track records");
        addAndMakeVisible (input);
        boost.addItemList ({ "Boost off", "+6", "+12", "+18", "+24" }, 1);
        boost.onChange = [this] { auto v = (float) ((boost.getSelectedId() - 1) * 6); main.session.editTrack (trackId, [v] (Track& t) { t.boost = v; }); };
        boost.setTooltip ("Raises a quiet input (e.g. a dynamic mic) before the effects");
        addAndMakeVisible (boost);
        volume.setSliderStyle (juce::Slider::LinearHorizontal);
        volume.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        volume.setRange (0, 1);
        volume.onValueChange = [this] { auto g = Gain::gain (volume.getValue()); main.session.editTrack (trackId, [g] (Track& t) { t.volume = g; }); };
        volume.onDragEnd = [] {};
        addAndMakeVisible (volume);
        update();
    }

    void update()
    {
        auto* t = main.session.track (trackId);
        if (t == nullptr) return;
        name.setText (t->name, juce::dontSendNotification);
        input.clear (juce::dontSendNotification);
        auto n = juce::jmax (2, main.session.engine.inputChannels());
        for (int c = 0; c < n; ++c) input.addItem ("In " + juce::String (c + 1), c + 1);
        input.addItem ("Stereo 1+2", 100);
        input.setSelectedId (t->stereo ? 100 : t->inputChannel + 1, juce::dontSendNotification);
        boost.setSelectedId ((int) std::round (t->boost / 6) + 1, juce::dontSendNotification);
        if (! volume.isMouseButtonDown()) volume.setValue (Gain::position (t->volume), juce::dontSendNotification);
        volume.setTooltip ("Volume " + Gain::dbText (t->volume));
        name.setColour (juce::Label::textColourId, t->mute ? main.pal().secondary : main.pal().text);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto& p = main.pal();
        auto* t = main.session.track (trackId);
        auto b = getLocalBounds().toFloat().reduced (2, 5);
        auto selected = main.session.selectedTrack == trackId;
        auto recording = t != nullptr && t->armed && main.session.isRecording();
        g.setColour (p.surface);
        g.fillRoundedRectangle (b, 14);
        g.setColour (recording ? p.record : selected ? p.accent : p.border);
        g.drawRoundedRectangle (b, 14, recording || selected ? 1.5f : 1.0f);
        auto index = main.session.project().indexOf (trackId);
        auto c = p.wave (index);
        auto badge = juce::Rectangle<float> (12, 14, 22, 22);
        g.setColour (c.withAlpha (0.16f));
        g.fillRoundedRectangle (badge, 6);
        g.setColour (c);
        g.setFont (font (12, true));
        g.drawText (juce::String (index + 1), badge, juce::Justification::centred);
        // level meter beside the buttons
        float level = 0;
        if (t != nullptr)
        {
            if (t->armed || t->monitor)
            {
                level = main.session.engine.inputLevel (t->stereo ? 0 : t->inputChannel);
                if (t->stereo) level = juce::jmax (level, main.session.engine.inputLevel (1));
                level *= t->boostGain();
            }
            else level = lastLevel;
        }
        drawMeter (g, juce::Rectangle<float> ((float) meterX, 52, (float) getWidth() - meterX - 14, 6), level, p);
    }

    void resized() override
    {
        name.setBounds (40, 12, getWidth() - 56, 26);
        auto x = 12;
        for (auto* b : { arm.get(), mute.get(), solo.get(), fx.get(), monitor.get() })
        {
            auto w = b == fx.get() ? 32 : b == monitor.get() ? 40 : 26;
            b->setBounds (x, 42, w, 26);
            x += w + 5;
        }
        meterX = x + 4;
        input.setBounds (12, 76, 96, 24);
        boost.setBounds (112, 76, 74, 24);
        volume.setBounds (190, 76, getWidth() - 204, 24);
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        main.session.selectedTrack = trackId;
        main.refresh();
    }

    float lastLevel = 0;
    juce::String trackId;

private:
    MainComponent& main;
    juce::Label name;
    std::unique_ptr<Pill> arm, mute, solo, fx, monitor;
    juce::ComboBox input, boost;
    juce::Slider volume;
    int meterX = 180;
};

// MARK: Lanes (ruler, clips, playhead)

class LaneArea : public juce::Component
{
public:
    explicit LaneArea (MainComponent& m) : main (m) {}

    double timeAt (float x) const { return (x - inset + main.scrollX) / main.session.pixelsPerSecond; }
    float xAt (double t) const { return (float) (t * main.session.pixelsPerSecond - main.scrollX + inset); }

    void paint (juce::Graphics& g) override
    {
        auto& p = main.pal();
        auto& s = main.session;
        auto& proj = s.project();
        g.fillAll (p.background);
        auto pps = s.pixelsPerSecond;

        // Ruler
        g.setColour (p.surface);
        g.fillRect (0, 0, getWidth(), Layout::ruler);
        g.setColour (p.border);
        g.drawHorizontalLine (Layout::ruler - 1, 0, (float) getWidth());
        g.setFont (font (12, true));
        auto bars = proj.snap || proj.metronome;
        auto unit = bars ? proj.barLength() : 1.0;
        auto every = juce::jmax (1, (int) std::ceil (60.0 / (unit * pps)));
        auto first = (int) std::floor (timeAt (0) / unit);
        for (int k = first; ; ++k)
        {
            auto x = xAt (k * unit);
            if (x > getWidth()) break;
            if (k < 0) continue;
            auto major = k % every == 0;
            g.setColour (p.secondary.withAlpha (0.6f));
            g.drawVerticalLine ((int) x, major ? 34.0f : 44.0f, (float) Layout::ruler - 4);
            if (major)
            {
                g.setColour (p.text);
                g.drawText (bars ? juce::String (k + 1) : formatTime (k * unit).dropLastCharacters (4), (int) x + 3, 10, 60, 18, juce::Justification::left);
            }
        }
        if (proj.loopEnabled)
        {
            g.setColour (p.accent.withAlpha (0.45f));
            g.fillRoundedRectangle (xAt (proj.loopStart), Layout::ruler - 10.0f, (float) ((proj.loopEnd - proj.loopStart) * pps), 6.0f, 3.0f);
        }

        // Lanes and clips
        for (size_t i = 0; i < proj.tracks.size(); ++i)
        {
            auto& t = proj.tracks[i];
            auto y = Layout::ruler + (int) i * Layout::row - (int) main.scrollY;
            if (y > getHeight() || y + Layout::row < Layout::ruler) continue;
            if (s.selectedTrack == t.id) { g.setColour (p.accent.withAlpha (0.04f)); g.fillRect (0, y, getWidth(), Layout::row); }
            if (bars && proj.barLength() * pps > 6)
            {
                g.setColour (p.border);
                for (auto k = juce::jmax (0, first); ; ++k) { auto x = xAt (k * proj.barLength()); if (x > getWidth()) break; g.drawVerticalLine ((int) x, (float) y, (float) (y + Layout::row)); }
            }
            auto colour = p.wave ((int) i);
            for (auto& c : t.clips)
            {
                auto r = juce::Rectangle<float> (xAt (c.start), (float) y + 6, (float) juce::jmax (6.0, c.duration * pps), (float) Layout::row - 12);
                if (r.getRight() < 0 || r.getX() > getWidth()) continue;
                auto selected = s.selection == ClipRef { t.id, c.id };
                g.setColour (colour.withAlpha (0.14f));
                g.fillRoundedRectangle (r, 12);
                g.setColour (selected ? colour : colour.withAlpha (0.3f));
                g.drawRoundedRectangle (r, 12, selected ? 2.0f : 1.0f);
                g.setColour (colour);
                g.setFont (font (11, true));
                g.drawText (juce::File::createFileWithoutCheckingPath (c.file).getFileNameWithoutExtension(),
                            r.reduced (10, 4).removeFromTop (16).toNearestInt(), juce::Justification::left, true);
                auto found = s.audio().find (c.file);
                if (found != s.audio().end() && found->second != nullptr)
                    drawPeaks (g, r.reduced (4, 18), found->second->peaks, c, colour, pps);
                if (c.fadeIn > 0 || c.fadeOut > 0)
                {
                    g.setColour (colour.withAlpha (0.7f));
                    if (c.fadeIn > 0) g.drawLine (r.getX(), r.getBottom(), r.getX() + (float) (c.fadeIn * pps), r.getY(), 1.5f);
                    if (c.fadeOut > 0) g.drawLine (r.getRight() - (float) (c.fadeOut * pps), r.getY(), r.getRight(), r.getBottom(), 1.5f);
                }
                if (c.processing && ! c.processing->isEmpty())
                {
                    g.setFont (font (10, true));
                    g.drawText (c.processing->summary(), r.reduced (12, 6).removeFromBottom (14).toNearestInt(), juce::Justification::left, true);
                }
            }
            // Live take while recording
            if (s.isRecording() && t.armed)
            {
                auto peaks = s.engine.livePeaks (t.id);
                auto secs = peaks.size() * AudioData::peakBlock / juce::jmax (1.0, s.engine.deviceRate());
                auto r = juce::Rectangle<float> (xAt (s.engine.recordStart()), (float) y + 6, (float) juce::jmax (1.0, secs * pps), (float) Layout::row - 12);
                g.setColour (p.record.withAlpha (0.12f));
                g.fillRoundedRectangle (r, 12);
                Clip live; live.duration = secs;
                drawPeaks (g, r.reduced (4, 10), peaks, live, p.record, pps, s.engine.deviceRate());
            }
        }
        // Playhead
        auto x = xAt (s.position());
        auto c = s.isRecording() ? p.record : p.accent;
        g.setColour (c);
        g.fillRect (x - 1, (float) Layout::ruler - 18, 2.0f, (float) getHeight());
        juce::Path head;
        head.addTriangle (x - 7, (float) Layout::ruler - 20, x + 7, (float) Layout::ruler - 20, x, (float) Layout::ruler - 8);
        g.fillPath (head);
    }

    void drawPeaks (juce::Graphics& g, juce::Rectangle<float> r, const std::vector<float>& peaks, const Clip& c, juce::Colour colour,
                    double pps, double peakRate = kRate)
    {
        if (peaks.empty()) return;
        auto perSecond = peakRate / AudioData::peakBlock;
        auto mid = r.getCentreY();
        g.setColour (colour);
        for (float x = 2; x < r.getWidth() - 2; x += 3.5f)
        {
            auto t0 = x / pps, t1 = (x + 3.5) / pps;
            auto i0 = (int) ((c.offset + t0) * perSecond), i1 = juce::jmax (i0 + 1, (int) ((c.offset + t1) * perSecond));
            if (i0 >= (int) peaks.size()) break;
            float v = 0;
            for (int i = juce::jmax (0, i0); i < juce::jmin (i1, (int) peaks.size()); ++i) v = juce::jmax (v, peaks[(size_t) i]);
            auto gain = 1.0;
            if (c.fadeIn > 0 && t0 < c.fadeIn) gain *= t0 / c.fadeIn;
            if (c.fadeOut > 0 && t0 > c.duration - c.fadeOut) gain *= juce::jmax (0.0, (c.duration - t0) / c.fadeOut);
            auto h = juce::jmax (1.0f, (float) juce::jmin (1.0, std::sqrt ((double) v) * gain) * (r.getHeight() / 2 - 2));
            g.fillRoundedRectangle (r.getX() + x, mid - h, 2.0f, h * 2, 1.0f);
        }
    }

    // Hit testing: which clip, and whether on its left/right edge.
    struct Hit { ClipRef ref; int edge = 0; Clip clip; };
    std::optional<Hit> hitClip (juce::Point<float> pt) const
    {
        auto& proj = main.session.project();
        auto row = (int) std::floor ((pt.y - Layout::ruler + main.scrollY) / Layout::row);
        if (pt.y < Layout::ruler || row < 0 || row >= (int) proj.tracks.size()) return std::nullopt;
        auto& t = proj.tracks[(size_t) row];
        for (auto it = t.clips.rbegin(); it != t.clips.rend(); ++it)
        {
            auto x0 = xAt (it->start), x1 = xAt (it->end());
            if (pt.x >= x0 && pt.x <= x1)
                return Hit { { t.id, it->id }, pt.x - x0 < 7 ? -1 : x1 - pt.x < 7 ? 1 : 0, *it };
        }
        return std::nullopt;
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        auto h = hitClip (e.position);
        setMouseCursor (h && h->edge != 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto& s = main.session;
        drag.reset();
        if (e.position.y < Layout::ruler) { s.setPosition (timeAt (e.position.x)); return; }
        auto h = hitClip (e.position);
        auto row = (int) std::floor ((e.position.y - Layout::ruler + main.scrollY) / Layout::row);
        if (row >= 0 && row < (int) s.project().tracks.size()) s.selectedTrack = s.project().tracks[(size_t) row].id;
        if (h)
        {
            s.selection = h->ref;
            if (e.mods.isPopupMenu()) { showClipMenu (h->ref); main.refresh(); return; }
            drag = *h;
        }
        else
        {
            s.selection = {};
            s.setPosition (timeAt (e.position.x));
        }
        main.refresh();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! drag || e.getDistanceFromDragStartX() == 0) return;
        auto& s = main.session;
        auto d = e.getDistanceFromDragStartX() / s.pixelsPerSecond;
        auto o = drag->clip;
        auto& proj = s.project();
        s.updateClip (drag->ref, [&] (Clip& c)
        {
            if (drag->edge == 0) c.start = juce::jmax (0.0, proj.snapped (o.start + d));
            else if (drag->edge < 0)
            {
                auto delta = juce::jlimit (-o.offset, o.duration - 0.05, proj.snapped (o.start + d) - o.start);
                c.offset = o.offset + delta; c.start = o.start + delta; c.duration = o.duration - delta;
            }
            else c.duration = juce::jlimit (0.05, o.fileLength - o.offset, proj.snapped (o.end() + d) - o.start);
        });
    }

    void mouseUp (const juce::MouseEvent&) override { drag.reset(); }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        if (std::abs (w.deltaX) > std::abs (w.deltaY)) main.setScroll (main.scrollX - w.deltaX * 400, main.scrollY);
        else main.setScroll (main.scrollX, main.scrollY - w.deltaY * 300);
    }

    void showClipMenu (const ClipRef& ref)
    {
        juce::PopupMenu m;
        addClipActions (m, main, ref);
        m.showMenuAsync (juce::PopupMenu::Options());
    }

    static constexpr float inset = 12;

private:
    MainComponent& main;
    std::optional<Hit> drag;
};

// MARK: Inspector

class Inspector : public juce::Component
{
public:
    explicit Inspector (MainComponent& m) : main (m)
    {
        for (auto name : { "Track", "Clip", "Mix" })
        {
            auto i = tabs.size();
            auto* b = tabs.add (new Pill (name, [this, i] { tab = i; sync(); }, [this, i] { return tab == i; }));
            b->filledWhenOn = true;
            b->dark = &main.session.dark;
            addAndMakeVisible (b);
        }
        view.setViewedComponent (&body, false);
        view.setScrollBarsShown (true, false);
        view.setScrollBarThickness (8);
        addAndMakeVisible (view);
    }

    void followWorkspace (Workspace w) { tab = w == Workspace::record ? 0 : w == Workspace::edit ? 1 : 2; sync(); }

    /// Rebuilds only when the structure changed (and never under a slider being dragged); otherwise updates the values in place.
    void sync()
    {
        if (structure() != builtStructure && ! sliderDown()) rebuild();
        else for (auto& r : refreshers) r();
        body.repaint();
    }

    void rebuild()
    {
        items.clear();
        labels.clear();
        refreshers.clear();
        meters = false;
        y = 4;
        builtStructure = structure();
        auto& s = main.session;
        if (tab == 1)
        {
            if (auto* c = s.clip (s.selection))
            {
                heading (juce::File::createFileWithoutCheckingPath (c->file).getFileNameWithoutExtension());
                text ("Start " + formatTime (c->start) + "   Length " + formatTime (c->duration));
                auto ref = s.selection;
                auto maxFade = juce::jmax (0.01, juce::jmin (10.0, c->duration / 2));
                auto fade = [this, ref] (double Clip::* member) { return [this, ref, member] { auto* c = main.session.clip (ref); return c != nullptr ? c->*member : 0.0; }; };
                auto seconds = [] (double v) { return juce::String (v, 2) + " s"; };
                slider ("Fade in", 0, maxFade, fade (&Clip::fadeIn), [this, ref] (double v) { main.session.updateClip (ref, [v] (Clip& c) { c.fadeIn = v; }); }, seconds);
                slider ("Fade out", 0, maxFade, fade (&Clip::fadeOut), [this, ref] (double v) { main.session.updateClip (ref, [v] (Clip& c) { c.fadeOut = v; }); }, seconds);
                heading ("Clean-up");
                text (c->processing && ! c->processing->isEmpty() ? c->processing->summary() : juce::String ("Original recording"));
                for (auto fix : { Session::QuickFix::cleanVoice, Session::QuickFix::removeHiss, Session::QuickFix::louder })
                    button (Session::title (fix), [&s, ref, fix] { s.quickFix (ref, fix); });
                button ("Remove Silence", [&s, ref] { s.removeSilenceAutomatically (ref); });
                button ("Custom Clean Up...", [this, ref] { showCustomCleanUp (main, ref); });
                button ("Remove Silence Options...", [this, ref] { showSilenceOptions (main, ref); });
                if (c->originalFile.isNotEmpty()) button ("Undo All Clean-Up", [&s, ref] { s.removeProcessing (ref); });
                heading ("Split Stems");
                button ("Vocals + Music", [&s, ref] { s.splitStems (ref, Stems::Mode::vocalsAndMusic); });
                button ("Vocals, Drums, Bass, Other", [&s, ref] { s.splitStems (ref, Stems::Mode::four); });
                if (! Stems::available()) text ("Split Stems isn't installed in this copy of Timbra.");
                y += 6;
                button ("Split at Playhead", [&s] { s.splitAtPlayhead(); });
                button ("Delete Clip", [&s] { s.deleteSelectedClip(); });
            }
            else
            {
                heading ("No clip selected");
                text ("Click a clip on the timeline to see its position and fades here.");
            }
        }
        else if (tab == 2)
        {
            heading ("Master");
            slider ("Volume", 0, 1, [this] { return Gain::position (main.session.project().masterVolume); },
                    [this] (double v) { main.session.edit ([v] (Project& p) { p.masterVolume = Gain::gain (v); }); },
                    [] (double v) { return Gain::dbText (Gain::gain (v)); });
            meters = true;
            meterY = y + 4;
            y += 40;
            button ("Plugins...", [&s = main.session] { showPluginsMenu (s); });
            button ("Also Send To...", [&s = main.session] { showSendMenu (s); });
        }
        if (tab == 0 || (tab == 2 && s.targetTrack() != nullptr))
            trackControls();
        body.setSize (width(), y + 20);
        body.repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto& p = main.pal();
        g.fillAll (p.surface);
        g.setColour (p.border);
        g.drawVerticalLine (0, 0, (float) getHeight());
    }

    void paintBody (juce::Graphics& g)
    {
        auto& p = main.pal();
        g.fillAll (p.surface);
        for (auto& l : labels) { g.setColour (l.heading ? p.text : p.secondary); g.setFont (font (l.heading ? 15.0f : 12.0f, l.heading)); g.drawFittedText (l.text, l.bounds, juce::Justification::topLeft, 3); }
        if (tab == 2 && meters)
        {
            auto [l, r] = main.session.engine.masterLevel();
            drawMeter (g, { 80, (float) meterY, (float) width() - 100, 6 }, l, p);
            drawMeter (g, { 80, (float) meterY + 14, (float) width() - 100, 6 }, r, p);
        }
    }

    void resized() override
    {
        auto w = (getWidth() - 24) / 3;
        for (int i = 0; i < tabs.size(); ++i) tabs[i]->setBounds (12 + i * w, 12, w - 4, 30);
        view.setBounds (1, 50, getWidth() - 1, getHeight() - 50);
        if (body.getWidth() != width()) rebuild();
    }

private:
    struct Body : juce::Component
    {
        explicit Body (Inspector& i) : owner (i) {}
        void paint (juce::Graphics& g) override { owner.paintBody (g); }
        Inspector& owner;
    };
    int width() const { return juce::jmax (100, view.getWidth() - 10); }

    struct Text { juce::String text; juce::Rectangle<int> bounds; bool heading; };

    void heading (const juce::String& t) { labels.push_back ({ t, { 14, y, width() - 28, 22 }, true }); y += 30; }
    void text (const juce::String& t) { labels.push_back ({ t, { 14, y, width() - 28, 34 }, false }); y += 36; }

    /// What decides the layout; a change here needs a rebuild, anything else only new values.
    juce::String structure() const
    {
        auto& s = main.session;
        juce::String k (tab);
        k << "|" << width() << (int) s.dark;
        if (tab == 1)
        {
            if (auto* c = s.clip (s.selection))
                k << s.selection.track << s.selection.clip << c->file << formatTime (c->start) << formatTime (c->duration)
                  << (c->processing ? c->processing->summary() : juce::String()) << (int) c->originalFile.isNotEmpty() << (int) Stems::available();
        }
        else if (auto* t = s.targetTrack())
            k << t->id << t->name << (int) t->armed << t->gate.humHz << (int) t->gate.enabled << (int) t->eq.enabled
              << (int) t->comp.enabled << (int) t->delay.enabled << (int) t->reverb.enabled;
        return k;
    }

    bool sliderDown() const
    {
        for (auto* c : items)
            if (auto* s = dynamic_cast<juce::Slider*> (c); s != nullptr && s->isMouseButtonDown()) return true;
        return false;
    }

    void slider (const juce::String& label, double lo, double hi, std::function<double()> get, std::function<void (double)> set,
                 std::function<juce::String (double)> show)
    {
        labels.push_back ({ label, { 14, y + 4, 70, 18 }, false });
        auto* s = new juce::Slider();
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s->setRange (lo, hi);
        s->setValue (get(), juce::dontSendNotification);
        auto* v = new juce::Label ({}, show (get()));
        v->setJustificationType (juce::Justification::centredRight);
        v->setFont (font (12));
        v->setColour (juce::Label::textColourId, main.pal().text);
        s->onValueChange = [s, v, set, show] { v->setText (show (s->getValue()), juce::dontSendNotification); set (s->getValue()); };
        s->setBounds (84, y, width() - 160, 26);
        v->setBounds (width() - 74, y, 60, 26);
        body.addAndMakeVisible (s);
        body.addAndMakeVisible (v);
        items.add (s);
        items.add (v);
        refreshers.push_back ([s, v, get, show]
        {
            if (s->isMouseButtonDown()) return;
            s->setValue (get(), juce::dontSendNotification);
            v->setText (show (s->getValue()), juce::dontSendNotification);
        });
        y += 32;
    }

    void toggle (const juce::String& label, std::function<bool()> on, std::function<void()> flip)
    {
        auto* b = new Pill (label, flip, on);
        b->dark = &main.session.dark;
        b->filledWhenOn = true;
        b->setBounds (14, y, width() - 28, 30);
        body.addAndMakeVisible (b);
        items.add (b);
        y += 36;
    }

    void button (const juce::String& label, std::function<void()> action)
    {
        auto* b = new Pill (label, action);
        b->dark = &main.session.dark;
        b->setBounds (14, y, width() - 28, 30);
        body.addAndMakeVisible (b);
        items.add (b);
        y += 36;
    }

    void trackControls()
    {
        auto* target = main.session.targetTrack();
        if (target == nullptr) { heading ("Add a track to start."); return; }
        auto id = target->id;
        auto name = target->name;
        auto change = [this, id] (const std::function<void (Track&)>& f) { main.session.editTrack (id, f); };
        auto read = [this, id] (auto f)
        {
            using R = decltype (f (std::declval<const Track&>()));
            return [this, id, f] { auto* t = main.session.track (id); return t != nullptr ? f (*t) : R {}; };
        };
        auto db = [] (double v) { return juce::String ((int) v) + " dB"; };
        auto percent = [] (double v) { return juce::String ((int) v) + " %"; };
        y += 6;
        heading (name);
        if (tab == 0)
        {
            slider ("Boost", 0, 24, read ([] (const Track& t) { return (double) t.boost; }), [change] (double v) { change ([v] (Track& t) { t.boost = (float) std::round (v); }); },
                    [] (double v) { return v < 0.5 ? juce::String ("Off") : "+" + juce::String ((int) std::round (v)) + " dB"; });
            toggle (target->armed ? "Armed" : "Arm", read ([] (const Track& t) { return t.armed; }), [change] { change ([] (Track& t) { t.armed = ! t.armed; }); });
            toggle ("Monitor", read ([] (const Track& t) { return t.monitor; }), [change] { change ([] (Track& t) { t.monitor = ! t.monitor; }); });
        }
        slider ("Volume", 0, 1, read ([] (const Track& t) { return Gain::position (t.volume); }), [change] (double v) { change ([v] (Track& t) { t.volume = Gain::gain (v); }); },
                [] (double v) { return Gain::dbText (Gain::gain (v)); });
        slider ("Pan", -1, 1, read ([] (const Track& t) { return (double) t.pan; }), [change] (double v) { change ([v] (Track& t) { t.pan = (float) v; }); },
                [] (double v) { return std::abs (v) < 0.005 ? juce::String ("C") : (v < 0 ? "L" : "R") + juce::String ((int) std::round (std::abs (v) * 100)); });
        heading ("Effects");
        auto& now = *target;
        toggle ("Noise Gate", read ([] (const Track& t) { return t.gate.enabled; }), [change] { change ([] (Track& t) { t.gate.enabled = ! t.gate.enabled; }); });
        if (now.gate.enabled)
            slider ("Threshold", -80, -10, read ([] (const Track& t) { return (double) t.gate.threshold; }), [change] (double v) { change ([v] (Track& t) { t.gate.threshold = (float) v; }); }, db);
        toggle ("Low Cut (80 Hz)", read ([] (const Track& t) { return t.gate.lowCut; }), [change] { change ([] (Track& t) { t.gate.lowCut = ! t.gate.lowCut; }); });
        toggle (now.gate.humHz == 0 ? juce::String ("Hum Filter: Off") : "Hum Filter: " + juce::String (now.gate.humHz) + " Hz", read ([] (const Track& t) { return t.gate.humHz != 0; }),
                [change] { change ([] (Track& t) { t.gate.humHz = t.gate.humHz == 0 ? 50 : t.gate.humHz == 50 ? 60 : 0; }); });
        toggle ("EQ (9-Band)", read ([] (const Track& t) { return t.eq.enabled; }), [change] { change ([] (Track& t) { t.eq.enabled = ! t.eq.enabled; }); });
        if (now.eq.enabled)
            for (size_t b = 0; b < 9; ++b)
                slider (EQSettings::bandInfo()[b].shortName, -12, 12, read ([b] (const Track& t) { return (double) t.eq.bands[b]; }),
                        [change, b] (double v) { change ([v, b] (Track& t) { t.eq.bands[b] = (float) (std::round (v * 2) / 2); }); },
                        [] (double v) { return juce::String (v, 1) + " dB"; });
        toggle ("Compressor", read ([] (const Track& t) { return t.comp.enabled; }), [change] { change ([] (Track& t) { t.comp.enabled = ! t.comp.enabled; }); });
        if (now.comp.enabled)
        {
            slider ("Threshold", -40, 0, read ([] (const Track& t) { return (double) t.comp.threshold; }), [change] (double v) { change ([v] (Track& t) { t.comp.threshold = (float) v; }); }, db);
            slider ("Makeup", 0, 20, read ([] (const Track& t) { return (double) t.comp.makeup; }), [change] (double v) { change ([v] (Track& t) { t.comp.makeup = (float) v; }); }, db);
        }
        toggle ("Delay (Sync)", read ([] (const Track& t) { return t.delay.enabled; }), [change] { change ([] (Track& t) { t.delay.enabled = ! t.delay.enabled; }); });
        if (now.delay.enabled)
        {
            slider ("Repeats", 0, 90, read ([] (const Track& t) { return (double) t.delay.feedback; }), [change] (double v) { change ([v] (Track& t) { t.delay.feedback = (float) v; }); }, percent);
            slider ("Mix", 0, 100, read ([] (const Track& t) { return (double) t.delay.mix; }), [change] (double v) { change ([v] (Track& t) { t.delay.mix = (float) v; }); }, percent);
        }
        toggle ("Reverb", read ([] (const Track& t) { return t.reverb.enabled; }), [change] { change ([] (Track& t) { t.reverb.enabled = ! t.reverb.enabled; }); });
        if (now.reverb.enabled)
            slider ("Mix", 0, 100, read ([] (const Track& t) { return (double) t.reverb.mix; }), [change] (double v) { change ([v] (Track& t) { t.reverb.mix = (float) v; }); }, percent);
        y += 10;
        button ("Delete Track", [this, id]
        {
            auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon)
                               .withTitle ("Delete this track?")
                               .withMessage ("Its clips are removed from the project. The recordings stay on disk.")
                               .withButton ("Delete Track").withButton ("Cancel");
            juce::AlertWindow::showAsync (options, [this, id] (int r) { if (r == 1) main.session.removeTrack (id); });
        });
    }

    MainComponent& main;
    juce::OwnedArray<Pill> tabs;
    juce::OwnedArray<juce::Component> items;
    std::vector<Text> labels;
    std::vector<std::function<void()>> refreshers;
    juce::String builtStructure;
    int tab = 0, y = 4, meterY = 0;
    juce::Viewport view;
    Body body { *this };
    bool meters = false;
};

// MARK: Ribbon

class RibbonStrip : public juce::Component
{
public:
    explicit RibbonStrip (MainComponent& m) : main (m) {}

    void paint (juce::Graphics& g) override
    {
        g.setFont (font (11));
        g.setColour (main.pal().secondary);
        for (size_t i = 0; i < main.ribbonGroupStarts.size(); ++i)
            g.drawText (main.ribbonGroups[(int) i], main.ribbonButtons[main.ribbonGroupStarts[i]]->getX(), 6, 220, 16, juce::Justification::left);
    }

private:
    MainComponent& main;
};

// MARK: Main component

static ScrollGlue vGlue, hGlue;

MainComponent::MainComponent()
{
    lnf = std::make_unique<juce::LookAndFeel_V4>();
    setLookAndFeel (lnf.get());
    session.addChangeListener (this);
    setWantsKeyboardFocus (true);

    // Top bar
    const char* names[] = { "Record", "Edit", "Mix" };
    for (int i = 0; i < 3; ++i)
    {
        auto w = (Workspace) i;
        auto* b = tabs.add (new Pill (names[i], [this, w] { session.workspace = w; refresh(); }, [this, w] { return session.workspace == w; },
                                      i == 0 ? palette (false).record : i == 1 ? palette (false).accent : palette (false).mixGreen));
        b->filledWhenOn = true;
        b->fontSize = 14;
        b->setTooltip (juce::String ("Ctrl+") + juce::String (i + 1));
        show (*b);
    }
    fileMenu = std::make_unique<Pill> ("File", [this]
    {
        juce::PopupMenu m;
        m.addItem ("New Project", [this] { session.newProject(); });
        m.addItem ("Open Project...", [this] { openProject(); });
        m.addItem ("Save As...", [this] { saveProjectAs(); });
        m.addSeparator();
        m.addItem ("Import Audio...", [this] { importAudio(); });
        m.addSeparator();
        m.addItem ("Keyboard Shortcuts...", [this] { showShortcuts (*this); });
        if (session.folder != juce::File()) m.addItem ("Show Project in Explorer", [this] { session.folder.revealToUser(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (fileMenu.get()));
    });
    saveButton = std::make_unique<Pill> ("Save", [this] { if (session.save()) refresh(); });
    saveButton->setTooltip ("Save the project (Ctrl+S): every track and edit, to keep working on it");
    exportButton = std::make_unique<Pill> ("Export", [this] { exportMix(); });
    exportButton->setTooltip ("Make one finished WAV" + juce::String (m4aSupported ? " or M4A" : "") + " of the mix, to share or upload");
    deviceButton = std::make_unique<Pill> ("Audio Device", [this] { showAudioSettings(); });
    micButton = std::make_unique<Pill> ("Mic On", [this] { session.toggleInput(); }, [this] { return session.inputOff; }, palette (false).record);
    micButton->filledWhenOn = true;
    themeButton = std::make_unique<Pill> ("Dark", [this] { session.setDark (! session.dark); });
    inspectorButton = std::make_unique<Pill> ("Inspector", [this] { session.showInspector = ! session.showInspector; session.settings->setValue ("showInspector", session.showInspector); resized(); repaint(); },
                                              [this] { return session.showInspector; });
    for (auto* b : { fileMenu.get(), saveButton.get(), exportButton.get(), deviceButton.get(), micButton.get(), themeButton.get(), inspectorButton.get() })
        show (*b);
    titleLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (titleLabel);

    ribbonStrip = std::make_unique<RibbonStrip> (*this);
    ribbonView.setViewedComponent (ribbonStrip.get(), false);
    ribbonView.setScrollBarsShown (false, true);
    ribbonView.setScrollBarThickness (8);
    addAndMakeVisible (ribbonView);

    // Tracks
    addTrackButton = std::make_unique<Pill> ("+ Add", [this] { session.addTrack(); });
    show (*addTrackButton);
    cardHost.setInterceptsMouseClicks (false, true);
    addAndMakeVisible (cardHost);
    lanes = std::make_unique<LaneArea> (*this);
    addAndMakeVisible (*lanes);
    inspector = std::make_unique<Inspector> (*this);
    addAndMakeVisible (*inspector);
    addAndMakeVisible (vScroll);
    addAndMakeVisible (hScroll);
    vGlue.moved = [this] (double v) { setScroll (scrollX, v); };
    hGlue.moved = [this] (double v) { setScroll (v, scrollY); };
    vScroll.addListener (&vGlue);
    hScroll.addListener (&hGlue);

    // Transport
    recordButton = std::make_unique<Pill> ("REC", [this] { session.toggleRecord(); }, std::function<bool()>(), juce::Colour(), true);
    recordButton->fill = palette (false).record;
    backButton = std::make_unique<Pill> ("|<", [this] { session.returnToStart(); }, std::function<bool()>(), juce::Colour(), true);
    playButton = std::make_unique<Pill> ("PLAY", [this] { session.togglePlay(); }, std::function<bool()>(), juce::Colour(), true);
    playButton->fill = palette (false).accent;
    forwardButton = std::make_unique<Pill> (">>", [this] { session.setPosition (session.position() + 5); }, std::function<bool()>(), juce::Colour(), true);
    stopButton = std::make_unique<Pill> ("STOP", [this] { session.stop(); }, std::function<bool()>(), juce::Colour(), true);
    metronomeButton = flagPill ("Click", &Project::metronome);
    countInButton = flagPill ("Count-in", &Project::countIn);
    snapButton = flagPill ("Snap", &Project::snap);
    loopButton = flagPill ("Loop", &Project::loopEnabled);
    zoomOut = std::make_unique<Pill> ("-", [this] { zoom (1 / 1.5); });
    zoomIn = std::make_unique<Pill> ("+", [this] { zoom (1.5); });
    for (auto* b : { recordButton.get(), backButton.get(), playButton.get(), forwardButton.get(), stopButton.get(), metronomeButton.get(),
                     countInButton.get(), snapButton.get(), loopButton.get(), zoomOut.get(), zoomIn.get() })
        show (*b);
    timeLabel.setFont (font (20, false));
    addAndMakeVisible (timeLabel);
    tempoLabel.setEditable (false, true, false);
    tempoLabel.setTooltip ("Tempo (double-click to type)");
    tempoLabel.onTextChange = [this] { auto v = tempoLabel.getText().getDoubleValue(); if (v >= 30 && v <= 300) session.edit ([v] (Project& p) { p.tempo = v; }); refresh(); };
    addAndMakeVisible (tempoLabel);
    masterSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    masterSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    masterSlider.setRange (0, 1);
    masterSlider.onValueChange = [this] { auto g = Gain::gain (masterSlider.getValue()); session.edit ([g] (Project& p) { p.masterVolume = g; }); };
    masterSlider.setTooltip ("Master volume");
    addAndMakeVisible (masterSlider);

    banner.setJustificationType (juce::Justification::centredLeft);
    addChildComponent (banner);
    bannerClose = std::make_unique<Pill> ("x", [this] { session.problem = {}; refresh(); });
    show (*bannerClose);
    bannerClose->setVisible (false);

    if (session.problem.isEmpty() && session.engine.deviceName() == "No audio device")
        session.problem = "No audio device is open. Click Audio Device to choose one.";
    refresh();
    startTimerHz (30);
    setSize (1400, 840);
}

MainComponent::~MainComponent()
{
    vScroll.removeListener (&vGlue);
    hScroll.removeListener (&hGlue);
    session.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*) { refresh(); }

std::unique_ptr<Pill> MainComponent::flagPill (const juce::String& text, bool Project::* flag)
{
    return std::make_unique<Pill> (text, [this, flag] { session.toggle (flag); }, [this, flag] { return session.project().*flag; });
}

void MainComponent::editTarget (const std::function<void (Track&)>& change)
{
    if (auto* t = session.targetTrack())
    {
        auto id = t->id;
        session.editTrack (id, change);
    }
}

void MainComponent::refresh()
{
    auto& p = pal();
    // Colours that follow the theme
    lnf->setColourScheme (session.dark ? juce::LookAndFeel_V4::getDarkColourScheme() : juce::LookAndFeel_V4::getLightColourScheme());
    for (auto id : { juce::Slider::thumbColourId, juce::Slider::trackColourId }) lnf->setColour (id, p.accent);
    lnf->setColour (juce::Slider::backgroundColourId, p.muted);
    lnf->setColour (juce::Label::textColourId, p.text);
    lnf->setColour (juce::ComboBox::backgroundColourId, p.surface);
    lnf->setColour (juce::ComboBox::outlineColourId, p.border);
    lnf->setColour (juce::ComboBox::textColourId, p.text);
    lnf->setColour (juce::PopupMenu::backgroundColourId, p.surface);
    lnf->setColour (juce::PopupMenu::textColourId, p.text);
    lnf->setColour (juce::PopupMenu::highlightedBackgroundColourId, p.accentSoft);
    lnf->setColour (juce::PopupMenu::highlightedTextColourId, p.text);
    lnf->setColour (juce::TooltipWindow::backgroundColourId, p.surface);
    lnf->setColour (juce::TooltipWindow::textColourId, p.text);
    lnf->setColour (juce::Slider::textBoxTextColourId, p.text);
    lnf->setColour (juce::Slider::textBoxOutlineColourId, p.border);
    lnf->setColour (juce::Slider::textBoxBackgroundColourId, p.background);
    themeButton->setButtonText (session.dark ? "Light" : "Dark");
    micButton->setButtonText (session.inputOff ? "Mic Off" : "Mic On");
    auto& keys = session.shortcuts;
    micButton->setTooltip (keys.hint ("Switch the input off when you're not using it, so the interface makes no noise", ShortcutAction::inputOnOff));
    recordButton->setTooltip (keys.hint ("Record armed tracks", ShortcutAction::record));
    backButton->setTooltip (keys.hint ("Back to the start", ShortcutAction::returnToStart));
    playButton->setTooltip (keys.hint ("Play / Pause", ShortcutAction::playPause));
    saveButton->setButtonText (session.isDirty() || session.folder == juce::File() ? "Save" : "Saved");
    titleLabel.setText (session.title(), juce::dontSendNotification);
    titleLabel.setColour (juce::Label::textColourId, p.secondary);
    tempoLabel.setText (juce::String (session.project().tempo, 0) + " BPM  " + juce::String (session.project().beatsPerBar) + "/4", juce::dontSendNotification);
    if (! masterSlider.isMouseButtonDown()) masterSlider.setValue (Gain::position (session.project().masterVolume), juce::dontSendNotification);

    // Track cards follow the project's tracks.
    auto& tracks = session.project().tracks;
    bool same = cards.size() == (int) tracks.size();
    for (int i = 0; same && i < cards.size(); ++i) same = cards[i]->trackId == tracks[(size_t) i].id;
    if (! same)
    {
        cards.clear();
        for (auto& t : tracks) cardHost.addAndMakeVisible (cards.add (new TrackCard (*this, t.id)));
    }
    for (auto* c : cards) c->update();

    if (builtFor != session.workspace)
    {
        buildRibbon();
        inspector->followWorkspace (session.workspace);
        builtFor = session.workspace;
    }
    else inspector->sync();

    updateLiveText();
    banner.setText (session.problem, juce::dontSendNotification);
    banner.setColour (juce::Label::backgroundColourId, p.surface);
    banner.setColour (juce::Label::outlineColourId, p.border);
    banner.setVisible (session.problem.isNotEmpty());
    bannerClose->setVisible (session.problem.isNotEmpty());
    resized();
    repaint();
}

void MainComponent::addTool (const juce::String& group, std::unique_ptr<Pill> b)
{
    if (ribbonGroups.isEmpty() || ribbonGroups[ribbonGroups.size() - 1] != group)
    {
        ribbonGroups.add (group);
        ribbonGroupStarts.push_back (ribbonButtons.size());
    }
    b->dark = &session.dark;
    ribbonStrip->addAndMakeVisible (*b);
    ribbonButtons.add (b.release());
}

void MainComponent::buildRibbon()
{
    ribbonButtons.clear();
    ribbonGroups.clear();
    ribbonGroupStarts.clear();
    auto& s = session;
    auto trackFlag = [this] (std::function<bool (const Track&)> f) { return [this, f] { auto* t = session.targetTrack(); return t != nullptr && f (*t); }; };
    switch (s.workspace)
    {
        case Workspace::record:
        {
            auto arm = std::make_unique<Pill> ("Arm", [=] { editTarget ([] (Track& t) { t.armed = ! t.armed; }); }, trackFlag ([] (auto& t) { return t.armed; }), palette (false).record);
            addTool ("Recording", std::move (arm));
            addTool ("Recording", std::make_unique<Pill> ("Disarm All", [this] { session.edit ([] (Project& p) { for (auto& t : p.tracks) t.armed = false; }); }));
            addTool ("Recording", std::make_unique<Pill> ("Add Track", [this] { session.addTrack(); }));
            addTool ("Monitoring", std::make_unique<Pill> ("Monitor", [=] { editTarget ([] (Track& t) { t.monitor = ! t.monitor; }); }, trackFlag ([] (auto& t) { return t.monitor; })));
            addTool ("Monitoring", std::make_unique<Pill> ("Mic On/Off", [this] { session.toggleInput(); }, [this] { return ! session.inputOff; }));
            addTool ("Recording Tools", flagPill ("Count-in", &Project::countIn));
            addTool ("Recording Tools", flagPill ("Metronome", &Project::metronome));
            break;
        }
        case Workspace::edit:
            addTool ("Edit", std::make_unique<Pill> ("Split", [this] { session.splitAtPlayhead(); }));
            addTool ("Edit", std::make_unique<Pill> ("Delete", [this] { session.deleteSelectedClip(); }));
            addTool ("Edit", std::make_unique<Pill> ("Undo", [this] { session.undo(); }));
            addTool ("Edit", std::make_unique<Pill> ("Redo", [this] { session.redo(); }));
            {
                auto withClip = [this] (std::function<void (const ClipRef&)> f)
                {
                    return [this, f] { if (session.selection.valid()) f (session.selection); else session.tell ("Select a clip first."); };
                };
                addTool ("Clean-up", std::make_unique<Pill> ("Clean Up Voice", withClip ([this] (auto& r) { session.quickFix (r, Session::QuickFix::cleanVoice); })));
                addTool ("Clean-up", std::make_unique<Pill> ("Remove Hiss & Hum", withClip ([this] (auto& r) { session.quickFix (r, Session::QuickFix::removeHiss); })));
                addTool ("Clean-up", std::make_unique<Pill> ("Make Louder", withClip ([this] (auto& r) { session.quickFix (r, Session::QuickFix::louder); })));
                addTool ("Clean-up", std::make_unique<Pill> ("Remove Silence", withClip ([this] (auto& r) { session.removeSilenceAutomatically (r); })));
                addTool ("Clean-up", std::make_unique<Pill> ("Split Stems", withClip ([this] (auto& r)
                {
                    juce::PopupMenu m;
                    m.addItem ("Vocals + Music", [this, r] { session.splitStems (r, Stems::Mode::vocalsAndMusic); });
                    m.addItem ("Vocals, Drums, Bass, Other", [this, r] { session.splitStems (r, Stems::Mode::four); });
                    m.showMenuAsync (juce::PopupMenu::Options());
                })));
                addTool ("Clean-up", std::make_unique<Pill> ("Custom...", withClip ([this] (auto& r) { showCustomCleanUp (*this, r); })));
            }
            addTool ("Timeline", flagPill ("Snap", &Project::snap));
            addTool ("Timeline", flagPill ("Loop", &Project::loopEnabled));
            addTool ("Timeline", std::make_unique<Pill> ("Loop Start Here", [this] { auto t = session.position(); session.edit ([t] (Project& p) { p.loopStart = t; if (p.loopEnd <= t) p.loopEnd = t + 4; }); }));
            addTool ("Timeline", std::make_unique<Pill> ("Loop End Here", [this] { auto t = session.position(); session.edit ([t] (Project& p) { p.loopEnd = juce::jmax (p.loopStart + 0.1, t); }); }));
            break;
        case Workspace::mix:
            addTool ("Channel", std::make_unique<Pill> ("Mute", [=] { editTarget ([] (Track& t) { t.mute = ! t.mute; }); }, trackFlag ([] (auto& t) { return t.mute; }), palette (false).mute));
            addTool ("Channel", std::make_unique<Pill> ("Solo", [=] { editTarget ([] (Track& t) { t.solo = ! t.solo; }); }, trackFlag ([] (auto& t) { return t.solo; }), palette (false).solo));
            addTool ("Track Effects", std::make_unique<Pill> ("Noise Gate", [=] { editTarget ([] (Track& t) { t.gate.enabled = ! t.gate.enabled; }); }, trackFlag ([] (auto& t) { return t.gate.enabled; })));
            addTool ("Track Effects", std::make_unique<Pill> ("EQ", [=] { editTarget ([] (Track& t) { t.eq.enabled = ! t.eq.enabled; }); }, trackFlag ([] (auto& t) { return t.eq.enabled; })));
            addTool ("Track Effects", std::make_unique<Pill> ("Compressor", [=] { editTarget ([] (Track& t) { t.comp.enabled = ! t.comp.enabled; }); }, trackFlag ([] (auto& t) { return t.comp.enabled; })));
            addTool ("Track Effects", std::make_unique<Pill> ("Delay", [=] { editTarget ([] (Track& t) { t.delay.enabled = ! t.delay.enabled; }); }, trackFlag ([] (auto& t) { return t.delay.enabled; })));
            addTool ("Track Effects", std::make_unique<Pill> ("Reverb", [=] { editTarget ([] (Track& t) { t.reverb.enabled = ! t.reverb.enabled; }); }, trackFlag ([] (auto& t) { return t.reverb.enabled; })));
            {
                auto plugins = std::make_unique<Pill> ("Plugins", [this] { showPluginsMenu (session); }, [this] { return pluginsActive (session); });
                plugins->setTooltip ("VST3 effects on everything you hear");
                addTool ("Master", std::move (plugins));
                auto send = std::make_unique<Pill> ("Also Send To", [this] { showSendMenu (session); }, [this] { return ! session.engine.sendDeviceName().isEmpty(); });
                send->setTooltip ("Copy the output to a second device (vMix, OBS)");
                addTool ("Master", std::move (send));
            }
            break;
    }
}

void MainComponent::layoutCards()
{
    for (int i = 0; i < cards.size(); ++i)
        cards[i]->setBounds (10, i * Layout::row - (int) scrollY, Layout::trackColumn - 20, Layout::row);
}

void MainComponent::zoom (double factor)
{
    session.pixelsPerSecond = juce::jlimit (5.0, 800.0, session.pixelsPerSecond * factor);
    setScroll (scrollX, scrollY);
}

void MainComponent::setScroll (double x, double y)
{
    scrollX = x;
    scrollY = y;
    updateScrollBars();
    lanes->repaint();
}

void MainComponent::updateScrollBars()
{
    auto height = juce::jmax ((double) lanes->getHeight(), (double) session.project().tracks.size() * Layout::row + Layout::ruler + 40);
    auto width = juce::jmax ((double) lanes->getWidth(), (std::max ({ session.project().duration(), session.project().loopEnd, session.position() }) + 60) * session.pixelsPerSecond);
    scrollX = juce::jlimit (0.0, width - lanes->getWidth(), scrollX);
    scrollY = juce::jlimit (0.0, height - lanes->getHeight(), scrollY);
    vScroll.setRangeLimits (0, height);
    vScroll.setCurrentRange (scrollY, lanes->getHeight(), juce::dontSendNotification);
    hScroll.setRangeLimits (0, width);
    hScroll.setCurrentRange (scrollX, lanes->getWidth(), juce::dontSendNotification);
    layoutCards();
}

void MainComponent::layoutRibbon()
{
    int x = 14;
    for (int i = 0; i < ribbonButtons.size(); ++i)
    {
        bool startsGroup = std::find (ribbonGroupStarts.begin(), ribbonGroupStarts.end(), i) != ribbonGroupStarts.end();
        if (startsGroup && i > 0) x += 22;
        auto w = juce::jmax (60, juce::GlyphArrangement::getStringWidthInt (font (13, true), ribbonButtons[i]->getButtonText()) + 26);
        ribbonButtons[i]->setBounds (x, 26, w, 30);
        x += w + 6;
    }
    ribbonStrip->setSize (x + 8, Layout::ribbon - ribbonView.getScrollBarThickness());
}

void MainComponent::resized()
{
    auto b = getLocalBounds();
    // Top bar
    auto top = b.removeFromTop (Layout::topBar).reduced (14, 12);
    for (auto* t : tabs) { t->setBounds (top.removeFromLeft (t == tabs[0] ? 96 : 80)); top.removeFromLeft (6); }
    top.removeFromLeft (10);
    inspectorButton->setBounds (top.removeFromRight (84)); top.removeFromRight (6);
    themeButton->setBounds (top.removeFromRight (60)); top.removeFromRight (6);
    micButton->setBounds (top.removeFromRight (76)); top.removeFromRight (6);
    deviceButton->setBounds (top.removeFromRight (110)); top.removeFromRight (6);
    exportButton->setBounds (top.removeFromRight (76)); top.removeFromRight (6);
    saveButton->setBounds (top.removeFromRight (70)); top.removeFromRight (6);
    fileMenu->setBounds (top.removeFromRight (56)); top.removeFromRight (6);
    titleLabel.setBounds (top);

    // Ribbon
    ribbonView.setBounds (b.removeFromTop (Layout::ribbon));
    layoutRibbon();

    // Bottom
    auto status = b.removeFromBottom (Layout::status);
    juce::ignoreUnused (status);
    auto transport = b.removeFromBottom (Layout::transport).reduced (20, 13);
    recordButton->setBounds (transport.removeFromLeft (84)); transport.removeFromLeft (14);
    for (auto* t : { backButton.get(), playButton.get(), forwardButton.get(), stopButton.get() })
    { t->setBounds (transport.removeFromLeft (t == playButton.get() ? 80 : 56)); transport.removeFromLeft (6); }
    transport.removeFromLeft (16);
    timeLabel.setBounds (transport.removeFromLeft (150));
    zoomIn->setBounds (transport.removeFromRight (34)); transport.removeFromRight (4);
    zoomOut->setBounds (transport.removeFromRight (34)); transport.removeFromRight (12);
    loopButton->setBounds (transport.removeFromRight (60)); transport.removeFromRight (10);
    masterSlider.setBounds (transport.removeFromRight (120)); transport.removeFromRight (10);
    if (transport.getWidth() > 330)
    {
        for (auto* t : { metronomeButton.get(), countInButton.get(), snapButton.get() })
        { t->setVisible (true); t->setBounds (transport.removeFromLeft (t == countInButton.get() ? 82 : 58)); transport.removeFromLeft (6); }
        tempoLabel.setVisible (true);
        tempoLabel.setBounds (transport.removeFromLeft (110));
    }
    else
    {
        for (auto* t : { metronomeButton.get(), countInButton.get(), snapButton.get() }) t->setVisible (false);
        tempoLabel.setVisible (false);
    }

    // Body
    if (session.showInspector) inspector->setBounds (b.removeFromRight (Layout::inspector));
    inspector->setVisible (session.showInspector);
    auto column = b.removeFromLeft (Layout::trackColumn);
    addTrackButton->setBounds (column.getRight() - 86, column.getY() + 16, 72, 28);
    vScroll.setBounds (b.removeFromRight (12));
    hScroll.setBounds (b.removeFromBottom (12));
    lanes->setBounds (b);
    cardHost.setBounds (column.getX(), lanes->getY() + Layout::ruler, column.getWidth(), lanes->getHeight() - Layout::ruler);
    updateScrollBars();

    auto bannerArea = juce::Rectangle<int> (lanes->getX() + 40, lanes->getBottom() - 64, juce::jmin (620, lanes->getWidth() - 80), 44);
    banner.setBounds (bannerArea);
    bannerClose->setBounds (bannerArea.getRight() - 36, bannerArea.getY() + 8, 28, 28);
}

void MainComponent::paint (juce::Graphics& g)
{
    auto& p = pal();
    g.fillAll (p.background);
    auto b = getLocalBounds();
    g.setColour (p.surface);
    g.fillRect (b.removeFromTop (Layout::topBar + Layout::ribbon));
    g.setColour (p.border);
    g.drawHorizontalLine (Layout::topBar, 0, (float) getWidth());
    g.drawHorizontalLine (Layout::topBar + Layout::ribbon - 1, 0, (float) getWidth());
    // Tracks header
    g.setColour (p.text);
    g.setFont (font (18, true));
    g.drawText ("Tracks", 16, Layout::topBar + Layout::ribbon + 16, 120, 28, juce::Justification::left);
    // Transport and status
    auto bottom = getLocalBounds().removeFromBottom (Layout::transport + Layout::status);
    g.setColour (p.surface);
    g.fillRect (bottom);
    g.setColour (p.border);
    g.drawHorizontalLine (bottom.getY(), 0, (float) getWidth());
    g.drawHorizontalLine (getHeight() - Layout::status, 0, (float) getWidth());
    g.setColour (p.secondary);
    g.setFont (font (11));
    g.drawText (statusText, 16, getHeight() - Layout::status, getWidth() - 32, Layout::status, juce::Justification::left);
    timeLabel.setColour (juce::Label::textColourId, session.isRecording() ? p.record : p.text);
}

void MainComponent::timerCallback()
{
    updateLiveText();
    for (auto* c : cards) c->lastLevel = juce::jmax (c->lastLevel * 0.8f, session.engine.trackLevel (c->trackId));
    session.engine.decayMeters();
    // Follow the playhead while playing.
    if (session.isPlaying())
    {
        auto x = session.position() * session.pixelsPerSecond;
        if (x > scrollX + lanes->getWidth() - 40 || x < scrollX) setScroll (x - 40, scrollY);
    }
    lanes->repaint();
    for (auto* c : cards) c->repaint();
    inspector->repaint();
    repaint (0, getHeight() - Layout::transport - Layout::status, getWidth(), Layout::transport + Layout::status);
}

void MainComponent::updateLiveText()
{
    if (session.busy())
    {
        banner.setText (session.progressLabel + "... " + juce::String ((int) (session.progress.load() * 100)) + "%", juce::dontSendNotification);
        banner.setVisible (true);
    }
    else if (session.problem.isEmpty() && banner.isVisible() && ! bannerClose->isVisible()) banner.setVisible (false);
    timeLabel.setText (formatTime (session.position()) + (getWidth() > 1300 ? " / " + formatTime (session.project().duration()) : juce::String()), juce::dontSendNotification);
    auto free = (session.folder == juce::File() ? Session::projectsRoot().getParentDirectory() : session.folder).getBytesFreeOnVolume();
    statusText = (session.inputOff ? juce::String ("Input off") : session.engine.deviceName())
               + "  -  " + juce::String (session.engine.deviceRate() / 1000.0, 1) + " kHz  -  48 kHz 24-bit recordings  -  Disk: "
               + juce::File::descriptionOfSizeInBytes (free) + " free";
    playButton->setButtonText (session.isPlaying() && ! session.isRecording() ? "PAUSE" : "PLAY");
    recordButton->setButtonText (session.isRecording() ? "STOP REC" : "REC");
}

bool MainComponent::keyPressed (const juce::KeyPress& k)
{
    auto cmd = k.getModifiers().isCommandDown();
    auto shift = k.getModifiers().isShiftDown();
    auto c = k.getTextCharacter();
    if (cmd && (c == 'z' || c == 'Z' || k.getKeyCode() == 'Z')) { if (shift) session.redo(); else session.undo(); return true; }
    if (cmd && (k.getKeyCode() == 'Y')) { session.redo(); return true; }
    if (cmd && k.getKeyCode() == 'S') { if (shift) saveProjectAs(); else session.save(); return true; }
    if (cmd && k.getKeyCode() == 'O') { openProject(); return true; }
    if (cmd && k.getKeyCode() == 'I') { importAudio(); return true; }
    if (cmd && k.getKeyCode() == 'E') { exportMix(); return true; }
    if (cmd && k.getKeyCode() == 'T') { session.addTrack(); return true; }
    if (cmd && k.getKeyCode() >= '1' && k.getKeyCode() <= '3') { session.workspace = (Workspace) (k.getKeyCode() - '1'); refresh(); return true; }
    return ! cmd && runShortcut (k);
}

bool MainComponent::runShortcut (const juce::KeyPress& k)
{
    auto action = session.shortcuts.actionFor (k);
    auto typing = dynamic_cast<juce::TextInputTarget*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr;
    if (! action || typing || juce::Component::getCurrentlyModalComponent() != nullptr) return false;
    auto repeated = k.getKeyCode() == heldKey;
    heldKey = k.getKeyCode();
    if (! repeated || Shortcuts::repeats (*action)) session.perform (*action);
    return true;
}

bool MainComponent::keyStateChanged (bool)
{
    if (heldKey != 0 && ! juce::KeyPress::isKeyCurrentlyDown (heldKey)) heldKey = 0;
    return false;
}

void MainComponent::filesDropped (const juce::StringArray& files, int x, int y)
{
    auto local = lanes->getLocalPoint (this, juce::Point<int> (x, y));
    auto row = (int) std::floor ((local.y - Layout::ruler + scrollY) / Layout::row);
    auto& tracks = session.project().tracks;
    auto id = row >= 0 && row < (int) tracks.size() ? tracks[(size_t) row].id : juce::String();
    juce::Array<juce::File> list;
    for (auto& f : files) list.add (juce::File (f));
    session.importAudio (list, id, session.project().snapped (juce::jmax (0.0, lanes->timeAt ((float) local.x))));
}

void MainComponent::showAudioSettings()
{
    auto* selector = new juce::AudioDeviceSelectorComponent (session.engine.devices, 1, 8, 2, 2, false, false, false, false);
    selector->setSize (520, 420);
    launchDialog (*this, selector, "Audio Device");
}

void MainComponent::openProject()
{
    chooser = std::make_unique<juce::FileChooser> ("Open a Timbra project folder", Session::projectsRoot());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) session.open (fc.getResult()); });
}

void MainComponent::saveProjectAs()
{
    chooser = std::make_unique<juce::FileChooser> ("Save the project as", Session::projectsRoot().getChildFile ("My Project"));
    chooser->launchAsync (juce::FileBrowserComponent::saveMode,
                          [this] (const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) session.saveAs (fc.getResult()); });
}

void MainComponent::importAudio()
{
    chooser = std::make_unique<juce::FileChooser> ("Import audio", juce::File(), juce::String ("*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg") + (m4aSupported ? ";*.m4a" : ""));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto* t = session.targetTrack();
                              session.importAudio (fc.getResults(), t != nullptr ? t->id : juce::String(), session.position());
                          });
}

void MainComponent::exportMix()
{
    auto name = session.isUntitled ? juce::String ("Mix") : session.folder.getFileName();
    chooser = std::make_unique<juce::FileChooser> (m4aSupported ? "Export the mix (name it .wav or .m4a)" : "Export the mix",
                                                   juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (name + ".wav"),
                                                   m4aSupported ? "*.wav;*.m4a" : "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              if (! (m4aSupported && f.hasFileExtension ("m4a"))) f = f.withFileExtension ("wav");
                              if (session.exportMix (f)) f.revealToUser();
                          });
}
} // namespace timbra
