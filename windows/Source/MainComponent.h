// The main window, laid out as in the designer's handoff: top bar (workspaces, Save, Export,
// devices), the workspace's tool ribbon, track cards beside the timeline, the inspector, the
// transport and the status bar.
#pragma once
#include "Session.h"
#include "Theme.h"

namespace timbra
{
class MainComponent;

/// A rounded button that can be "on" in a tint colour (ribbon, cards, transport).
class Pill : public juce::Button
{
public:
    Pill (const juce::String& text, std::function<void()> onClick = {}, std::function<bool()> isOn = {},
          juce::Colour tint = {}, bool round = false);
    void paintButton (juce::Graphics&, bool over, bool down) override;
    std::function<bool()> isOn;
    juce::Colour tint;
    bool round;
    bool filledWhenOn = false;
    const bool* dark = nullptr; // the theme flag to follow (set by whoever creates the pill)
    juce::Colour fill;          // solid colour (record / play)
    int fontSize = 13;
};

class TrackCard;
class RibbonStrip;
class LaneArea;
class Inspector;

class MainComponent : public juce::Component, private juce::ChangeListener, private juce::Timer,
                      public juce::FileDragAndDropTarget
{
public:
    MainComponent();
    ~MainComponent() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isDown) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    Session session;
    const Palette& pal() const { return palette (session.dark); }
    void refresh();                      // rebuild after a change

    // Vertical scroll shared by cards and lanes, horizontal scroll for lanes.
    double scrollY = 0, scrollX = 0;
    void layoutCards();
    /// Moves the view, kept within the content.
    void setScroll (double x, double y);
    void zoom (double factor);
    void showAudioSettings();
    void openProject();
    void saveProjectAs();
    void importAudio();
    void exportMix();

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void updateLiveText();
    void buildRibbon();
    void layoutRibbon();
    void updateScrollBars();
    void addTool (const juce::String& group, std::unique_ptr<Pill> b);
    void show (Pill& b) { b.dark = &session.dark; addAndMakeVisible (b); }
    std::unique_ptr<Pill> flagPill (const juce::String& text, bool Project::* flag);
    void editTarget (const std::function<void (Track&)>& change);
    bool runShortcut (const juce::KeyPress&);
    int heldKey = 0;                    // the shortcut key being held, so auto-repeat can be told from a new press

    juce::TooltipWindow tooltips { this, 500 };
    std::unique_ptr<juce::LookAndFeel_V4> lnf;

    // Top bar
    juce::OwnedArray<Pill> tabs;
    std::unique_ptr<Pill> saveButton, exportButton, deviceButton, micButton, themeButton, inspectorButton, fileMenu;
    juce::Label titleLabel;
    // Ribbon (scrolls sideways when the window is too narrow for every tool)
    juce::Viewport ribbonView;
    std::unique_ptr<RibbonStrip> ribbonStrip;
    juce::OwnedArray<Pill> ribbonButtons;
    juce::StringArray ribbonGroups;
    std::vector<int> ribbonGroupStarts;
    // Tracks
    juce::Component cardHost;           // clips the cards to the track column
    juce::OwnedArray<TrackCard> cards;
    std::unique_ptr<Pill> addTrackButton;
    std::unique_ptr<LaneArea> lanes;
    juce::ScrollBar vScroll { true }, hScroll { false };
    std::unique_ptr<Inspector> inspector;
    // Transport
    std::unique_ptr<Pill> recordButton, backButton, playButton, forwardButton, stopButton, metronomeButton, countInButton,
                          snapButton, loopButton, zoomOut, zoomIn;
    juce::Label timeLabel, tempoLabel;
    juce::Slider masterSlider;
    // Banner and status
    juce::Label banner;
    std::unique_ptr<Pill> bannerClose;
    juce::String statusText;
    std::optional<Workspace> builtFor;
    std::unique_ptr<juce::FileChooser> chooser;
    friend class RibbonStrip;
    friend class TrackCard;
    friend class LaneArea;
    friend class Inspector;
};
} // namespace timbra
