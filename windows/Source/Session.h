// The app's state and every action (docs/WINDOWS-PORTING.md §2, `Session.swift` on the Mac):
// the project, undo, selection, files, transport and recording. The UI only calls this.
#pragma once
#include "Engine.h"
#include <set>

namespace timbra
{
enum class Workspace { record, edit, mix };

struct ClipRef
{
    juce::String track, clip;
    bool valid() const { return track.isNotEmpty() && clip.isNotEmpty(); }
    bool operator== (const ClipRef& o) const { return track == o.track && clip == o.clip; }
};

class Session : public juce::ChangeBroadcaster
{
public:
    explicit Session (bool openDevices = true);
    ~Session() override;

    Engine engine;
    std::unique_ptr<juce::PropertiesFile> settings;

    // Project and edits
    const Project& project() const { return proj; }
    /// Changes the project as one edit (undoable; quick successive edits coalesce).
    void edit (const std::function<void (Project&)>& change, bool separateStep = false);
    void undo();
    void redo();
    bool canUndo() const { return ! undoStack.empty() && ! engine.isRecording(); }
    bool canRedo() const { return ! redoStack.empty() && ! engine.isRecording(); }
    Track* track (const juce::String& id);
    const Clip* clip (const ClipRef& ref) const;

    // Selection and view
    juce::String selectedTrack;
    ClipRef selection;
    Workspace workspace = Workspace::record;
    double pixelsPerSecond = 80;
    bool showInspector = true;
    const Track* targetTrack() const;          // selected, else the first

    // Files
    juce::File folder;
    bool isUntitled = true;
    juce::File audioFolder() const { return folder.getChildFile ("Audio"); }
    static juce::File projectsRoot();
    bool isDirty() const { return proj.toJSON() != savedJSON; }
    juce::String title() const;
    void newProject();
    bool open (const juce::File& projectFolder);
    bool save();
    bool saveAs (const juce::File& newFolder);
    void importAudio (const juce::Array<juce::File>& files, const juce::String& trackId, double at);
    bool exportMix (const juce::File& file);
    const AudioMap& audio() const { return audioMap; }
    void loadAudio (const juce::String& file);

    // Tracks and clips
    void addTrack();
    void removeTrack (const juce::String& id);
    void moveTrack (const juce::String& id, const juce::String& before);
    void splitAtPlayhead();
    void deleteSelectedClip();
    void updateClip (const ClipRef& ref, const std::function<void (Clip&)>& change);

    // Transport
    void togglePlay();
    void stop();
    void returnToStart();
    void goToEnd();
    void setPosition (double t);
    double position() const { return engine.position(); }
    bool isPlaying() const { return engine.isPlaying(); }
    void toggleLoop() { edit ([] (Project& p) { p.loopEnabled = ! p.loopEnabled; }); }

    // Recording
    void toggleRecord();
    bool isRecording() const { return engine.isRecording(); }
    bool inputOff = false;
    void toggleInput();

    // Messages for the banner
    juce::String problem;
    void tell (const juce::String& message) { problem = message; sendChangeMessage(); }

    // Appearance
    bool dark = false;
    void setDark (bool on);

private:
    Project proj;
    juce::String savedJSON;
    std::vector<Project> undoStack, redoStack;
    juce::uint32 lastEdit = 0;
    AudioMap audioMap;
    std::set<juce::String> loading;
    juce::ThreadPool loader { 2 };

    void publish();
    void finishTakes (std::vector<Engine::TakeResult> results);
    static void carve (Track& t, double start, double end);
    static bool convertTo48k (const juce::File& file, juce::String& error);
};
} // namespace timbra
