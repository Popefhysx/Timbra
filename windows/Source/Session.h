// The app's state and every action (docs/WINDOWS-PORTING.md §2, `Session.swift` on the Mac):
// the project, undo, selection, files, transport and recording. The UI only calls this.
#pragma once
#include "Engine.h"
#include "Plugins.h"
#include "Cleanup.h"
#include "Stems.h"
#include "Recovery.h"
#include "Shortcuts.h"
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

class Session : public juce::ChangeBroadcaster, private juce::Timer
{
public:
    explicit Session (bool openDevices = true);
    ~Session() override;

    Engine engine;
    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<PluginRack> plugins;
    Shortcuts shortcuts { *settings };

    // Project and edits
    const Project& project() const { return proj; }
    /// Changes the project as one edit (undoable; quick successive edits coalesce).
    void edit (const std::function<void (Project&)>& change, bool separateStep = false);
    /// Changes one track as one edit.
    void editTrack (const juce::String& id, const std::function<void (Track&)>& change, bool separateStep = false);
    /// Flips a project flag (one undoable edit).
    void toggle (bool Project::* flag);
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

    // Master plugins (saved in the project) and Also Send To (a setting of this computer)
    void addPlugin (const juce::PluginDescription& plugin);
    void removePlugin (const juce::String& id);
    void setPluginBypass (const juce::String& id, bool bypass);
    void movePlugin (const juce::String& id, int by);
    void setSendDevice (const juce::String& name);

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
    void toggleLoop() { toggle (&Project::loopEnabled); }
    void toggleListen();                       // the Mon button of the target track
    void perform (ShortcutAction);

    // Recording
    void toggleRecord();
    bool isRecording() const { return engine.isRecording(); }
    bool inputOff = false;
    void toggleInput();
    /// After a crash or power loss mid-take: opens that project, repairs the half-written WAVs and
    /// puts them back on their tracks. Returns how many came back.
    int recoverTakes (const juce::File& projectFolder);

    // Clean-up (non-destructive: works from the original recording, which is always kept)
    enum class QuickFix { cleanVoice, removeHiss, louder };
    static juce::String title (QuickFix);
    std::atomic<double> progress { -1 };          // -1 = idle
    juce::String progressLabel;
    bool busy() const { return progress.load() >= 0; }
    void process (const ClipRef& ref, const ClipProcessing& settings, bool noiseFromLoop = false,
                  std::function<void (bool)> done = {});
    void quickFix (const ClipRef& ref, QuickFix fix);
    void removeProcessing (const ClipRef& ref);
    std::optional<juce::Range<double>> loopNoiseRange (const ClipRef& ref) const;

    // Remove Silence
    /// (cuts, seconds removed), or nothing while the waveform is still loading.
    std::optional<std::pair<int, double>> silencePreview (const ClipRef& ref, const SilenceSettings& s) const;
    void removeSilence (const ClipRef& ref, const SilenceSettings& s);
    void removeSilenceAutomatically (const ClipRef& ref);
    float autoSilenceThreshold (const ClipRef& ref) const;

    // Split Stems
    void splitStems (const ClipRef& ref, Stems::Mode mode);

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
    int generation = 0;                        // bumped per opened project, so stale loads are dropped
    juce::ThreadPool loader { 2 };

    void publish();
    void editPlugins (const std::function<void (std::vector<PluginEntry>&)>& change);
    /// Writes each loaded plugin's current settings into the project (they live in the plugin, not the model).
    void captureMasterState();
    /// Renders the whole mix through fresh instances of the master plugins; returns the ones that couldn't load.
    juce::StringArray renderMaster (const AudioMap& audio, const std::function<void (const juce::AudioBuffer<float>&, int)>& sink);
    const bool live;                           // the real app, not a self-test copy: it remembers take recovery in the settings
    int finishTakes (std::vector<Engine::TakeResult> results);     // returns how many takes were added
    void timerCallback() override;             // while recording: stops the take if the disk is nearly full
    static void carve (Track& t, double start, double end);
    std::vector<const Clip*> silenceTargets (const ClipRef& ref, const SilenceSettings& s) const;
    static bool convertTo48k (const juce::File& file, juce::String& error);
};
} // namespace timbra
