#include "Session.h"
#include "Export.h"
#include <set>

namespace timbra
{
namespace
{
juce::String stamp()
{
    return juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S");
}
juce::String safe (const juce::String& s)
{
    auto cleaned = s.replaceCharacters ("/:\\*?\"<>|", "---------");
    return cleaned.isEmpty() ? "Track" : cleaned;
}

/// Arming and monitoring are live state, not part of undo.
void takeLiveState (Project& to, const Project& from)
{
    for (auto& t : to.tracks)
    {
        auto i = from.indexOf (t.id);
        if (i < 0) continue;
        t.armed = from.tracks[(size_t) i].armed;
        t.monitor = from.tracks[(size_t) i].monitor;
    }
}

bool sameApartFromLiveState (const Project& a, Project b)
{
    takeLiveState (b, a);
    return a.toJSON() == b.toJSON();
}

std::unique_ptr<juce::PropertiesFile> openSettings()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "Timbra";
    o.filenameSuffix = ".settings";
    o.folderName = "Timbra";
    o.osxLibrarySubFolder = "Application Support";
    return std::make_unique<juce::PropertiesFile> (o);
}
} // namespace

Session::Session (bool openDevices) : settings (openSettings()), live (openDevices)
{
    dark = settings->getBoolValue ("dark", false);
    showInspector = settings->getBoolValue ("showInspector", true);
    inputOff = settings->getBoolValue ("inputOff", false);

    auto cache = settings->getFile().getSiblingFile ("plugins.xml");
    plugins = std::make_unique<PluginRack> (cache);
    plugins->rate = [this] { auto r = engine.deviceRate(); return r > 0 ? r : kRate; };
    plugins->onProblem = [this] (const juce::String& message) { tell (message); };
    plugins->onChange = [this] { publish(); };
    shortcuts.onChange = [this] { sendChangeMessage(); };
    engine.onSendError = [this] (const juce::String& message) { tell ("Also Send To stopped (" + message + ")."); };

    newProject();
    if (openDevices)
    {
        auto saved = settings->getXmlValue ("audioDevice");
        auto error = engine.openDevices (saved.get());
        if (error.isNotEmpty()) problem = "Couldn't open the audio device: " + error;
        setSendDevice (settings->getValue ("sendDevice"));
        if (! cache.existsAsFile()) plugins->scan();
    }
    if (live)
        if (auto pending = Recovery::pendingFolder (*settings); pending != juce::File())
        {
            recoverTakes (pending);
            Recovery::end (pending, settings.get());     // also when there was nothing left to recover
        }
}

Session::~Session()
{
    if (auto state = engine.devices.createStateXml()) settings->setValue ("audioDevice", state.get());
    settings->saveIfNeeded();
}

void Session::setDark (bool on)
{
    dark = on;
    settings->setValue ("dark", on);
    sendChangeMessage();
}

juce::File Session::projectsRoot()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Timbra");
}

juce::String Session::title() const
{
    return (folder == juce::File() ? juce::String ("Untitled") : folder.getFileName()) + (isDirty() ? " - Edited" : "");
}

// MARK: edits and undo

void Session::publish()
{
    engine.publish (proj, audioMap, plugins->sync (PluginEntry::hosted (proj.masterPlugins)));
    sendChangeMessage();
}

void Session::edit (const std::function<void (Project&)>& change, bool separateStep)
{
    auto before = proj;
    change (proj);
    if (sameApartFromLiveState (before, proj)) { publish(); return; }
    auto now = juce::Time::getMillisecondCounter();
    if (separateStep || undoStack.empty() || now - lastEdit > 600)
    {
        undoStack.push_back (before);
        if (undoStack.size() > 200) undoStack.erase (undoStack.begin());
    }
    lastEdit = separateStep ? 0 : now;
    redoStack.clear();
    publish();
}

void Session::editTrack (const juce::String& id, const std::function<void (Track&)>& change, bool separateStep)
{
    edit ([&] (Project& p) { if (auto i = p.indexOf (id); i >= 0) change (p.tracks[(size_t) i]); }, separateStep);
}

void Session::toggle (bool Project::* flag)
{
    edit ([flag] (Project& p) { p.*flag = ! (p.*flag); });
}

void Session::undo()
{
    if (! canUndo()) return;
    redoStack.push_back (proj);
    auto before = proj;
    proj = undoStack.back();
    takeLiveState (proj, before);
    undoStack.pop_back();
    lastEdit = 0;
    publish();
}

void Session::redo()
{
    if (! canRedo()) return;
    undoStack.push_back (proj);
    auto before = proj;
    proj = redoStack.back();
    takeLiveState (proj, before);
    redoStack.pop_back();
    lastEdit = 0;
    publish();
}

Track* Session::track (const juce::String& id)
{
    auto i = proj.indexOf (id);
    return i < 0 ? nullptr : &proj.tracks[(size_t) i];
}

const Clip* Session::clip (const ClipRef& ref) const
{
    auto i = proj.indexOf (ref.track);
    if (i < 0) return nullptr;
    for (auto& c : proj.tracks[(size_t) i].clips) if (c.id == ref.clip) return &c;
    return nullptr;
}

const Track* Session::targetTrack() const
{
    auto i = proj.indexOf (selectedTrack);
    if (i >= 0) return &proj.tracks[(size_t) i];
    return proj.tracks.empty() ? nullptr : &proj.tracks.front();
}

// MARK: files

void Session::newProject()
{
    stop();
    proj = Project();
    Track t; t.name = "Track 1";
    proj.tracks.push_back (t);
    folder = juce::File();
    isUntitled = true;
    savedJSON = proj.toJSON();
    undoStack.clear(); redoStack.clear();
    audioMap.clear();
    loading.clear(); ++generation;
    selection = {};
    selectedTrack = {};
    engine.setPosition (0);
    publish();
}

bool Session::open (const juce::File& projectFolder)
{
    auto json = projectFolder.getChildFile ("project.json");
    if (! json.existsAsFile()) { tell ("That folder isn't a Timbra project (no project.json)."); return false; }
    juce::String error;
    auto p = Project::fromJSON (json.loadFileAsString(), error);
    if (error.isNotEmpty()) { tell (error); return false; }
    stop();
    // Opening never arms or monitors: a boosted input nobody is using is a constant hiss.
    for (auto& t : p.tracks) { t.armed = false; t.monitor = false; }
    proj = p;
    folder = projectFolder;
    isUntitled = false;
    savedJSON = proj.toJSON();
    undoStack.clear(); redoStack.clear();
    audioMap.clear();
    loading.clear(); ++generation;
    selection = {};
    engine.setPosition (0);
    for (auto& t : proj.tracks) for (auto& c : t.clips) loadAudio (c.file);
    publish();
    return true;
}

void Session::loadAudio (const juce::String& file)
{
    if (audioMap.count (file) > 0 || loading.count (file) > 0 || folder == juce::File()) return;
    loading.insert (file);
    auto path = audioFolder().getChildFile (file);
    loader.addJob ([this, file, path, gen = generation]
    {
        auto data = AudioData::load (path);
        juce::MessageManager::callAsync ([this, file, data, gen]
        {
            if (gen != generation) return;
            loading.erase (file);
            if (data == nullptr) return;
            audioMap[file] = data;
            publish();
        });
    });
}

bool Session::save()
{
    captureMasterState();
    if (folder == juce::File())
    {
        folder = projectsRoot().getChildFile ("Untitled " + stamp());
        isUntitled = true;
    }
    audioFolder().createDirectory();
    auto json = proj.toJSON();
    if (! folder.getChildFile ("project.json").replaceWithText (json)) { tell ("Couldn't save the project."); return false; }
    savedJSON = json;
    sendChangeMessage();
    return true;
}

bool Session::saveAs (const juce::File& newFolder)
{
    stop();
    if (folder != juce::File() && isUntitled)
    {
        if (newFolder != folder)
        {
            newFolder.deleteRecursively();
            newFolder.getParentDirectory().createDirectory();
            // A move can't cross drives on Windows; copy and remove instead.
            if (! folder.moveFileTo (newFolder) && ! (folder.copyDirectoryTo (newFolder) && folder.deleteRecursively()))
            { tell ("Couldn't move the project to " + newFolder.getFullPathName()); return false; }
        }
    }
    else
    {
        newFolder.getChildFile ("Audio").createDirectory();
        if (folder != juce::File())
            for (auto& t : proj.tracks)
                for (auto& c : t.clips)
                    for (auto& name : { c.file, c.originalFile })
                        if (name.isNotEmpty())
                        {
                            auto dest = newFolder.getChildFile ("Audio").getChildFile (name);
                            if (! dest.existsAsFile()) audioFolder().getChildFile (name).copyFileTo (dest);
                        }
    }
    folder = newFolder;
    isUntitled = false;
    return save();
}

bool Session::convertTo48k (const juce::File& file, juce::String& error)
{
    auto data = AudioData::load (file);
    if (data == nullptr) { error = "Can't read " + file.getFileName(); return false; }
    if (data->rate == kRate) return true;
    auto ratio = data->rate / kRate;
    auto channels = data->buffer.getNumChannels();
    auto outLen = (int) std::floor (data->buffer.getNumSamples() / ratio);
    juce::AudioBuffer<float> out (channels, outLen);
    for (int c = 0; c < channels; ++c)
    {
        juce::LagrangeInterpolator interp;
        interp.process (ratio, data->buffer.getReadPointer (c), out.getWritePointer (c), outLen);
    }
    auto temp = file.getSiblingFile (file.getFileNameWithoutExtension() + " 48k.tmp");
    if (! writeWav (temp, out, kRate)) { error = "Can't write " + temp.getFullPathName(); return false; }
    if (! temp.moveFileTo (file)) { error = "Can't replace " + file.getFileName(); return false; }
    return true;
}

void Session::importAudio (const juce::Array<juce::File>& files, const juce::String& trackId, double at)
{
    if (folder == juce::File() && ! save()) return;
    audioFolder().createDirectory();
    juce::StringArray failed;
    edit ([&] (Project& p)
    {
        auto ti = p.indexOf (trackId);
        if (ti < 0) { Track t; t.name = "Track " + juce::String ((int) p.tracks.size() + 1); p.tracks.push_back (t); ti = (int) p.tracks.size() - 1; }
        bool first = true;
        for (auto& f : files)
        {
            auto data = AudioData::load (f);
            if (data == nullptr) { failed.add (f.getFileName()); continue; }
            auto name = f.getFileNameWithoutExtension() + ".wav";
            auto dest = audioFolder().getChildFile (name);
            for (int n = 2; dest.existsAsFile(); ++n) dest = audioFolder().getChildFile (f.getFileNameWithoutExtension() + " " + juce::String (n) + ".wav");
            if (! writeWav (dest, data->buffer, data->rate)) { failed.add (f.getFileName()); continue; }
            juce::String error;
            if (! convertTo48k (dest, error)) { failed.add (f.getFileName()); continue; }
            auto length = data->buffer.getNumSamples() / data->rate;
            Clip c;
            c.file = dest.getFileName();
            c.fileLength = length; c.start = at; c.duration = length;
            if (first) p.tracks[(size_t) ti].clips.push_back (c);
            else { Track t; t.name = f.getFileNameWithoutExtension(); t.clips.push_back (c); p.tracks.push_back (t); }
            first = false;
            loadAudio (c.file);
        }
    }, true);
    if (! failed.isEmpty())
        tell ("Couldn't import " + failed.joinIntoString (", ") + ". Timbra reads WAV, AIFF, FLAC, OGG, MP3" + (m4aSupported ? juce::String (" and M4A.") : juce::String (".")));
    save();
}

bool Session::exportMix (const juce::File& file)
{
    if (proj.duration() <= 0) { tell ("There's nothing to export yet."); return false; }
    stop();
    // Make sure every clip's audio is loaded (an export right after opening).
    AudioMap all = audioMap;
    for (auto& t : proj.tracks)
        for (auto& c : t.clips)
            if (all.count (c.file) == 0) all[c.file] = AudioData::load (audioFolder().getChildFile (c.file));
    auto w = makeExportWriter (file);
    if (w == nullptr) { tell ("Can't write " + file.getFullPathName()); return false; }
    auto skipped = renderMaster (all, [&] (const juce::AudioBuffer<float>& b, int n) { w->writeFromAudioSampleBuffer (b, 0, n); });
    if (! skipped.isEmpty()) tell ("Exported without " + skipped.joinIntoString (", ") + " (couldn't load).");
    return true;
}

juce::StringArray Session::renderMaster (const AudioMap& audio, const std::function<void (const juce::AudioBuffer<float>&, int)>& sink)
{
    captureMasterState();
    juce::StringArray skipped;
    auto chain = plugins->forExport (PluginEntry::hosted (proj.masterPlugins), skipped);
    Engine::render (proj, audio, 0, Engine::exportLength (proj, chain.get()), sink, chain.get());
    return skipped;
}

// MARK: master plugins and Also Send To

void Session::captureMasterState()
{
    auto hosted = PluginEntry::hosted (proj.masterPlugins);
    if (! hosted.empty()) proj.masterPlugins = PluginEntry::replaceHosted (proj.masterPlugins, plugins->withState (hosted));
}

void Session::editPlugins (const std::function<void (std::vector<PluginEntry>&)>& change)
{
    captureMasterState();   // so undoing a removal brings the plugin back as it was
    edit ([&] (Project& p)
    {
        auto list = PluginEntry::hosted (p.masterPlugins);
        change (list);
        p.masterPlugins = PluginEntry::replaceHosted (p.masterPlugins, list);
    }, true);
}

void Session::addPlugin (const juce::PluginDescription& plugin)
{
    editPlugins ([&] (auto& list) { if (list.size() < PluginEntry::maxCount) list.push_back (PluginEntry::make (plugin)); });
}

void Session::removePlugin (const juce::String& id)
{
    editPlugins ([&] (auto& list) { list.erase (std::remove_if (list.begin(), list.end(), [&] (auto& e) { return e.id == id; }), list.end()); });
}

void Session::setPluginBypass (const juce::String& id, bool bypass)
{
    editPlugins ([&] (auto& list) { for (auto& e : list) if (e.id == id) e.bypass = bypass; });
}

void Session::movePlugin (const juce::String& id, int by)
{
    editPlugins ([&] (auto& list)
    {
        auto it = std::find_if (list.begin(), list.end(), [&] (auto& e) { return e.id == id; });
        auto to = (int) (it - list.begin()) + by;
        if (it != list.end() && to >= 0 && to < (int) list.size()) std::iter_swap (it, list.begin() + to);
    });
}

void Session::setSendDevice (const juce::String& name)
{
    settings->setValue ("sendDevice", name);
    auto error = engine.openSend (name);
    if (error.isNotEmpty()) tell (error); else sendChangeMessage();
}

// MARK: tracks and clips

void Session::addTrack()
{
    edit ([] (Project& p)
    {
        Track t;
        t.name = "Track " + juce::String ((int) p.tracks.size() + 1);
        // Same input as the track above: most people overdub with the one mic plugged in.
        if (! p.tracks.empty()) { t.inputChannel = p.tracks.back().inputChannel; t.stereo = p.tracks.back().stereo; }
        p.tracks.push_back (t);
    }, true);
}

void Session::removeTrack (const juce::String& id)
{
    if (isRecording()) return;
    edit ([&] (Project& p) { p.tracks.erase (std::remove_if (p.tracks.begin(), p.tracks.end(), [&] (auto& t) { return t.id == id; }), p.tracks.end()); }, true);
}

void Session::moveTrack (const juce::String& id, const juce::String& before)
{
    auto from = proj.indexOf (id), to = proj.indexOf (before);
    if (isRecording() || from < 0 || to < 0 || from == to) return;
    edit ([&] (Project& p)
    {
        auto t = p.tracks[(size_t) from];
        p.tracks.erase (p.tracks.begin() + from);
        p.tracks.insert (p.tracks.begin() + to, t);
    }, true);
}

void Session::splitAtPlayhead()
{
    auto t = position();
    edit ([&] (Project& p)
    {
        for (auto& track : p.tracks)
        {
            if (selection.valid() ? track.id != selection.track : (selectedTrack.isNotEmpty() && track.id != selectedTrack)) continue;
            std::vector<Clip> out;
            for (auto& c : track.clips)
            {
                bool target = ! selection.valid() || c.id == selection.clip;
                if (target && t > c.start + 0.01 && t < c.end() - 0.01)
                {
                    auto [a, b] = c.split (t);
                    out.push_back (a); out.push_back (b);
                }
                else out.push_back (c);
            }
            track.clips = out;
        }
    }, true);
}

void Session::deleteSelectedClip()
{
    if (! selection.valid()) return;
    auto ref = selection;
    edit ([&] (Project& p)
    {
        auto i = p.indexOf (ref.track);
        if (i < 0) return;
        auto& clips = p.tracks[(size_t) i].clips;
        clips.erase (std::remove_if (clips.begin(), clips.end(), [&] (auto& c) { return c.id == ref.clip; }), clips.end());
    }, true);
    selection = {};
}

void Session::updateClip (const ClipRef& ref, const std::function<void (Clip&)>& change)
{
    edit ([&] (Project& p)
    {
        auto i = p.indexOf (ref.track);
        if (i < 0) return;
        for (auto& c : p.tracks[(size_t) i].clips)
            if (c.id == ref.clip) { change (c); c.normalise(); }
    });
}

// MARK: transport

void Session::togglePlay()
{
    if (isRecording()) { toggleRecord(); return; }
    if (isPlaying()) engine.stop(); else engine.play (position());
    sendChangeMessage();
}

void Session::stop()
{
    if (isRecording()) { toggleRecord(); return; }
    engine.stop();
    sendChangeMessage();
}

void Session::returnToStart()
{
    if (isRecording()) toggleRecord();
    engine.setPosition (proj.loopEnabled ? proj.loopStart : 0);
    sendChangeMessage();
}

void Session::goToEnd() { setPosition (proj.duration()); }

void Session::setPosition (double t)
{
    engine.setPosition (proj.snapped (juce::jmax (0.0, t)));
    sendChangeMessage();
}

// MARK: recording

void Session::toggleInput()
{
    if (! inputOff && isRecording()) { tell ("Stop recording before switching the input off."); return; }
    inputOff = ! inputOff;
    settings->setValue ("inputOff", inputOff);
    if (inputOff) edit ([] (Project& p) { for (auto& t : p.tracks) { t.armed = false; t.monitor = false; } });
    sendChangeMessage();
}

void Session::toggleRecord()
{
    if (isRecording())
    {
        stopTimer();
        finishTakes (engine.stopRecording());
        Recovery::end (folder, live ? settings.get() : nullptr);     // only once the takes are in the saved project
        return;
    }
    workspace = Workspace::record;
    std::vector<Engine::TakeRequest> requests;
    if (folder == juce::File() && ! save()) return;
    auto audio = audioFolder();
    audio.createDirectory();
    int channels = 0;
    for (auto& t : proj.tracks)
    {
        if (! t.armed) continue;
        Engine::TakeRequest r;
        r.trackId = t.id;
        if (t.stereo) r.channels = { 0, 1 }; else r.channels = { t.inputChannel };
        r.file = audio.getChildFile (safe (t.name) + " " + stamp() + ".wav");
        channels += (int) r.channels.size();
        requests.push_back (r);
    }
    if (requests.empty()) { tell ("Arm a track (the round button on the track) to record."); return; }
    auto freeBytes = audio.getBytesFreeOnVolume();
    if (! DiskLimits::canStart (freeBytes, channels))
    {
        tell ("Your disk is nearly full (" + juce::File::descriptionOfSizeInBytes (freeBytes) + " free). Free some space first.");
        return;
    }
    if (inputOff) { inputOff = false; settings->setValue ("inputOff", false); }
    auto error = engine.startRecording (requests, position(), proj.countIn, proj.barLength());
    if (error.isNotEmpty()) { tell (error); return; }
    std::vector<Recovery::Take> pending;
    for (auto& r : requests) pending.push_back ({ r.trackId, r.file.getFileName(), engine.recordStart() });
    Recovery::begin (folder, pending, live ? settings.get() : nullptr);
    startTimer (1000);
    if (DiskLimits::shouldWarn (freeBytes, channels))
        tell ("Only about " + juce::String ((int) DiskLimits::minutesLeft (freeBytes, channels)) + " minutes of recording space are left on this disk.");
    else sendChangeMessage();
}

void Session::timerCallback()
{
    if (! isRecording()) { stopTimer(); return; }
    if (! DiskLimits::mustStop (folder.getBytesFreeOnVolume())) return;
    toggleRecord();
    tell ("Recording stopped because the disk is almost full. Everything up to that point was kept.");
}

void Session::toggleListen()
{
    if (auto* t = targetTrack())
    {
        auto id = t->id;
        editTrack (id, [] (Track& x) { x.monitor = ! x.monitor; });
    }
}

void Session::carve (Track& t, double start, double end)
{
    std::vector<Clip> out;
    for (auto& c : t.clips)
    {
        if (c.end() <= start || c.start >= end) { out.push_back (c); continue; }
        if (start - c.start >= 0.01) out.push_back (c.split (start).first);
        if (c.end() - end >= 0.01) out.push_back (c.split (end).second);
    }
    t.clips = out;
}

int Session::finishTakes (std::vector<Engine::TakeResult> results)
{
    auto latency = engine.latencySeconds();
    juce::StringArray problems;
    int added = 0;
    edit ([&] (Project& p)
    {
        for (auto& r : results)
        {
            juce::String error;
            if (! convertTo48k (r.file, error)) { problems.add (error); continue; }
            auto data = AudioData::load (r.file);
            if (data == nullptr) { problems.add ("Can't read " + r.file.getFileName()); continue; }
            if (data->buffer.getNumSamples() == 0) { r.file.deleteFile(); continue; }
            auto length = data->buffer.getNumSamples() / kRate;
            Clip c;
            c.file = r.file.getFileName();
            c.fileLength = length;
            // What was heard at time T reached the input `latency` later.
            c.start = r.start - latency;
            if (c.start < 0) { c.offset = -c.start; c.start = 0; }
            c.duration = length - c.offset;
            auto ti = p.indexOf (r.trackId);
            if (ti < 0) continue;
            carve (p.tracks[(size_t) ti], c.start, c.end());
            p.tracks[(size_t) ti].clips.push_back (c);
            audioMap[c.file] = data;
            ++added;
        }
    }, true);
    save();
    if (! problems.isEmpty()) tell (problems.joinIntoString ("; "));
    sendChangeMessage();
    return added;
}

int Session::recoverTakes (const juce::File& projectFolder)
{
    auto pending = Recovery::read (projectFolder);
    if (pending.empty() || ! open (projectFolder)) { Recovery::end (projectFolder, nullptr); return 0; }
    isUntitled = projectFolder.getParentDirectory() == projectsRoot() && projectFolder.getFileName().startsWith ("Untitled");
    std::vector<Engine::TakeResult> results;
    for (auto& t : pending)
    {
        auto file = audioFolder().getChildFile (t.file);
        auto alreadyThere = [&] { for (auto& tr : proj.tracks) for (auto& c : tr.clips) if (c.file == t.file) return true; return false; };
        if (! file.existsAsFile() || alreadyThere()) continue;
        Recovery::repairWav (file);
        results.push_back ({ t.trackId, file, t.start, {} });
    }
    edit ([&] (Project& p)
    {
        for (auto& r : results)
            if (p.indexOf (r.trackId) < 0) { Track t; t.id = r.trackId; t.name = "Recovered take"; p.tracks.push_back (t); }
    }, true);
    auto recovered = finishTakes (results);
    Recovery::end (projectFolder, nullptr);
    if (recovered > 0) tell ("Timbra was closed while recording. Recovered " + juce::String (recovered) + (recovered == 1 ? " take" : " takes") + " from that recording.");
    return recovered;
}
} // namespace timbra

// MARK: clean-up

namespace timbra
{
juce::String Session::title (QuickFix f)
{
    switch (f)
    {
        case QuickFix::cleanVoice: return "Clean Up Voice";
        case QuickFix::removeHiss: return "Remove Hiss & Hum";
        case QuickFix::louder: return "Make Louder";
    }
    return {};
}

std::optional<juce::Range<double>> Session::loopNoiseRange (const ClipRef& ref) const
{
    auto* c = clip (ref);
    if (c == nullptr || proj.loopEnd <= proj.loopStart) return std::nullopt;
    auto a = juce::jmax (proj.loopStart, c->start), b = juce::jmin (proj.loopEnd, c->end());
    if (b - a < 0.2) return std::nullopt;
    return juce::Range<double> (c->offset + a - c->start, c->offset + b - c->start);
}

void Session::process (const ClipRef& ref, const ClipProcessing& settings, bool noiseFromLoop, std::function<void (bool)> done)
{
    auto* c = clip (ref);
    if (isRecording() || busy() || c == nullptr || folder == juce::File()) { if (done) done (false); return; }
    if (settings.isEmpty()) { removeProcessing (ref); if (done) done (true); return; }
    std::optional<juce::Range<double>> range;
    if (settings.noise == "denoise" && noiseFromLoop)
    {
        range = loopNoiseRange (ref);
        if (! range) { tell ("Put the loop region over a part of this clip that is only noise (at least 0.2 s), then try again."); if (done) done (false); return; }
    }
    if (settings.noise == "voiceClean" && VoiceClean::tool() == juce::File())
    {
        tell ("Voice Clean isn't installed in this copy of Timbra."); if (done) done (false); return;
    }
    auto source = c->originalFile.isNotEmpty() ? c->originalFile : c->file;
    auto current = c->file;
    auto base = juce::File::createFileWithoutCheckingPath (source).getFileNameWithoutExtension() + " processed";
    auto name = base + ".wav";
    for (int n = 2; audioFolder().getChildFile (name).existsAsFile(); ++n) name = base + " " + juce::String (n) + ".wav";
    auto src = audioFolder().getChildFile (source), dest = audioFolder().getChildFile (name);
    progress.store (0);
    juce::Thread::launch ([this, src, dest, settings, range, source, current, name, done]
    {
        auto error = renderProcessing (src, dest, settings, range, [this] (double p) { progress.store (juce::jlimit (0.0, 1.0, p)); });
        auto data = error.isEmpty() ? AudioData::load (dest) : nullptr;
        juce::MessageManager::callAsync ([this, error, data, dest, source, current, name, settings, done]
        {
            progress.store (-1);
            if (error.isNotEmpty() || data == nullptr)
            {
                dest.deleteFile();
                tell (error.isNotEmpty() ? error : "The cleaned recording couldn't be read.");
                if (done) done (false);
                return;
            }
            audioMap[name] = data;
            edit ([&] (Project& p)
            {
                for (auto& t : p.tracks)
                    for (auto& cl : t.clips)
                        if (cl.file == current) { cl.file = name; cl.originalFile = source; cl.processing = settings; }
            }, true);
            save();
            if (done) done (true);
        });
    });
}

void Session::quickFix (const ClipRef& ref, QuickFix fix)
{
    auto* c = clip (ref);
    if (c == nullptr) return;
    if (busy()) { tell ("Still working on the last clean-up. Try again in a moment."); return; }
    auto s = c->processing.value_or (ClipProcessing());
    auto before = s;
    switch (fix)
    {
        case QuickFix::cleanVoice: s.noise = "voiceClean"; s.enhance = true; break;
        case QuickFix::removeHiss: s.noise = "denoise"; break;
        case QuickFix::louder: s.volume = "normalize"; break;
    }
    if (c->processing && s.noise == before.noise && s.enhance == before.enhance && s.volume == before.volume)
    { tell (title (fix) + " is already on this clip."); return; }
    progressLabel = fix == QuickFix::cleanVoice ? "Cleaning up the voice" : fix == QuickFix::removeHiss ? "Removing hiss and hum" : "Making it louder";
    process (ref, s, false, [this] (bool ok) { if (ok) tell ({}); });
}

void Session::removeProcessing (const ClipRef& ref)
{
    auto* c = clip (ref);
    if (c == nullptr || c->originalFile.isEmpty()) return;
    auto file = c->file, original = c->originalFile;
    edit ([&] (Project& p)
    {
        for (auto& t : p.tracks)
            for (auto& cl : t.clips)
                if (cl.file == file) { cl.file = original; cl.originalFile = {}; cl.processing.reset(); }
    }, true);
    loadAudio (original);
    save();
}

// MARK: Remove Silence

std::vector<const Clip*> Session::silenceTargets (const ClipRef& ref, const SilenceSettings& s) const
{
    std::vector<const Clip*> out;
    auto i = proj.indexOf (ref.track);
    if (i < 0) return out;
    for (auto& c : proj.tracks[(size_t) i].clips) if (s.wholeTrack || c.id == ref.clip) out.push_back (&c);
    return out;
}

std::optional<std::pair<int, double>> Session::silencePreview (const ClipRef& ref, const SilenceSettings& s) const
{
    int cuts = 0; double seconds = 0;
    for (auto* c : silenceTargets (ref, s))
    {
        auto it = audioMap.find (c->file);
        if (it == audioMap.end() || it->second == nullptr) return std::nullopt;
        auto kept = SilenceRemoval::keptRanges (*c, it->second->peaks, s);
        double total = 0;
        for (auto& r : kept) total += r.getLength();
        seconds += c->duration - total;
        auto leading = ! kept.empty() && kept.front().getStart() > 0, trailing = ! kept.empty() && kept.back().getEnd() < c->duration;
        cuts += juce::jmax (0, (int) kept.size() - 1) + (leading ? 1 : 0) + (trailing ? 1 : 0);
        if (kept.empty()) cuts += 1;
    }
    return std::make_pair (cuts, seconds);
}

float Session::autoSilenceThreshold (const ClipRef& ref) const
{
    auto* c = clip (ref);
    if (c == nullptr) return -50;
    auto it = audioMap.find (c->file);
    return it == audioMap.end() || it->second == nullptr ? -50.0f : SilenceRemoval::autoThreshold (*c, it->second->peaks);
}

void Session::removeSilenceAutomatically (const ClipRef& ref)
{
    auto* c = clip (ref);
    if (c == nullptr || audioMap.count (c->file) == 0) { tell ("Still reading this clip's waveform. Try again in a moment."); return; }
    SilenceSettings s;
    s.threshold = autoSilenceThreshold (ref);
    auto preview = silencePreview (ref, s);
    if (! preview || preview->first == 0) { tell ("No silence long enough to cut in this clip."); return; }
    removeSilence (ref, s);
    tell ("Cut " + juce::String (preview->first) + " silent part" + (preview->first == 1 ? "" : "s") + " ("
          + juce::String (preview->second, 1) + " s). Ctrl+Z to undo.");
}

void Session::removeSilence (const ClipRef& ref, const SilenceSettings& s)
{
    auto ti = proj.indexOf (ref.track);
    if (isRecording() || ti < 0) return;
    std::set<juce::String> targets;
    for (auto* c : silenceTargets (ref, s)) targets.insert (c->id);
    auto clips = proj.tracks[(size_t) ti].clips;
    std::sort (clips.begin(), clips.end(), [] (auto& a, auto& b) { return a.start < b.start; });
    std::vector<Clip> out;
    std::vector<std::pair<double, double>> removedBefore;     // (at, amount), for closing gaps
    const double fade = 0.01;
    for (auto& clip : clips)
    {
        auto it = audioMap.find (clip.file);
        if (targets.count (clip.id) == 0 || it == audioMap.end() || it->second == nullptr) { out.push_back (clip); continue; }
        auto kept = SilenceRemoval::keptRanges (clip, it->second->peaks, s);
        if (kept.size() == 1 && kept[0].getStart() == 0 && kept[0].getEnd() == clip.duration) { out.push_back (clip); continue; }
        double cursor = 0;
        for (size_t n = 0; n < kept.size(); ++n)
        {
            auto& r = kept[n];
            if (r.getStart() > cursor) removedBefore.push_back ({ clip.start + cursor, r.getStart() - cursor });
            cursor = r.getEnd();
            auto piece = clip;
            if (n > 0) piece.id = newId();
            piece.start = clip.start + r.getStart();
            piece.offset = clip.offset + r.getStart();
            piece.duration = r.getLength();
            piece.fadeIn = r.getStart() == 0 ? clip.fadeIn : juce::jmin (fade, piece.duration / 4);
            piece.fadeOut = r.getEnd() >= clip.duration ? clip.fadeOut : juce::jmin (fade * 3, piece.duration / 4);
            piece.normalise();
            out.push_back (piece);
        }
        if (cursor < clip.duration) removedBefore.push_back ({ clip.start + cursor, clip.duration - cursor });
    }
    if (s.closeGaps)
        for (auto& c : out)
        {
            double shift = 0;
            for (auto& [at, amount] : removedBefore) if (at < c.start + 1e-9) shift += amount;
            c.start = juce::jmax (0.0, c.start - shift);
        }
    edit ([&] (Project& p) { p.tracks[(size_t) ti].clips = out; }, true);
    if (targets.count (selection.clip) == 0) selection = {};
}

// MARK: Split Stems

void Session::splitStems (const ClipRef& ref, Stems::Mode mode)
{
    auto* c = clip (ref);
    auto ti = proj.indexOf (ref.track);
    if (isRecording() || c == nullptr || ti < 0 || folder == juce::File()) return;
    if (busy()) { tell ("Still working on the last job. Try again in a moment."); return; }
    if (! Stems::available()) { tell ("Split Stems isn't installed in this copy of Timbra."); return; }
    auto clipCopy = *c;
    auto trackName = proj.tracks[(size_t) ti].name;
    auto base = safe (trackName) + " " + juce::File::createFileWithoutCheckingPath (c->file).getFileNameWithoutExtension();
    auto audio = audioFolder();
    auto src = audio.getChildFile (c->file);
    progressLabel = "Splitting stems";
    progress.store (0);
    juce::Thread::launch ([this, ref, mode, clipCopy, trackName, base, audio, src]
    {
        std::vector<Stems::Output> results;
        auto error = Stems::split (src, clipCopy.offset, clipCopy.duration, mode, [&] (const juce::String& name)
        {
            auto file = audio.getChildFile (base + " " + name.toLowerCase() + ".wav");
            for (int n = 2; file.existsAsFile(); ++n) file = audio.getChildFile (base + " " + name.toLowerCase() + " " + juce::String (n) + ".wav");
            return file;
        }, [this] (double p) { progress.store (juce::jlimit (0.0, 1.0, p)); }, results);
        juce::MessageManager::callAsync ([this, ref, error, results, clipCopy, trackName]
        {
            progress.store (-1);
            if (error.isNotEmpty()) { tell (error); return; }
            if (proj.indexOf (ref.track) < 0)
            {
                for (auto& r : results) r.file.deleteFile();
                tell ("The track was removed while splitting, so the stems were discarded.");
                return;
            }
            juce::StringArray names;
            edit ([&] (Project& p)
            {
                auto t = p.indexOf (ref.track);
                std::vector<Track> fresh;
                for (auto& r : results)
                {
                    Track track;
                    track.name = trackName + " " + r.name;
                    track.volume = p.tracks[(size_t) t].volume;
                    track.pan = p.tracks[(size_t) t].pan;
                    Clip cl;
                    cl.file = r.file.getFileName(); cl.fileLength = clipCopy.duration;
                    cl.start = clipCopy.start; cl.duration = clipCopy.duration;
                    cl.fadeIn = clipCopy.fadeIn; cl.fadeOut = clipCopy.fadeOut;
                    track.clips.push_back (cl);
                    fresh.push_back (track);
                    names.add (r.name);
                    loadAudio (cl.file);
                }
                p.tracks[(size_t) t].mute = true;
                p.tracks.insert (p.tracks.begin() + t + 1, fresh.begin(), fresh.end());
            }, true);
            save();
            tell ("Split into " + names.joinIntoString (", ") + " on new tracks. The original track is muted; Ctrl+Z undoes it.");
        });
    });
}
} // namespace timbra
