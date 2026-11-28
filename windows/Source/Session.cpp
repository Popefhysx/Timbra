#include "Session.h"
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
} // namespace

Session::Session (bool openDevices)
{
    juce::PropertiesFile::Options o;
    o.applicationName = "Timbra";
    o.filenameSuffix = ".settings";
    o.folderName = "Timbra";
    o.osxLibrarySubFolder = "Application Support";
    settings = std::make_unique<juce::PropertiesFile> (o);
    dark = settings->getBoolValue ("dark", false);
    showInspector = settings->getBoolValue ("showInspector", true);
    inputOff = settings->getBoolValue ("inputOff", false);

    newProject();
    if (openDevices)
    {
        auto saved = settings->getXmlValue ("audioDevice");
        auto error = engine.openDevices (saved.get());
        if (error.isNotEmpty()) problem = "Couldn't open the audio device: " + error;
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
    engine.publish (proj, audioMap);
    sendChangeMessage();
}

void Session::edit (const std::function<void (Project&)>& change, bool separateStep)
{
    auto before = proj;
    change (proj);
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

void Session::undo()
{
    if (! canUndo()) return;
    redoStack.push_back (proj);
    proj = undoStack.back();
    undoStack.pop_back();
    lastEdit = 0;
    publish();
}

void Session::redo()
{
    if (! canRedo()) return;
    undoStack.push_back (proj);
    proj = redoStack.back();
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
    juce::Component::SafePointer<juce::Component> none;
    loader.addJob ([this, file, path]
    {
        auto data = AudioData::load (path);
        juce::MessageManager::callAsync ([this, file, data]
        {
            loading.erase (file);
            audioMap[file] = data;
            publish();
        });
    });
}

bool Session::save()
{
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
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (temp.createOutputStream().release(), kRate, (unsigned) channels, 24, {}, 0));
        if (w == nullptr) { error = "Can't write " + temp.getFullPathName(); return false; }
        w->writeFromAudioSampleBuffer (out, 0, outLen);
    }
    return temp.moveFileTo (file);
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
        auto cursor = at;
        for (auto& f : files)
        {
            auto data = AudioData::load (f);
            if (data == nullptr) { failed.add (f.getFileName()); continue; }
            auto name = f.getFileNameWithoutExtension() + ".wav";
            auto dest = audioFolder().getChildFile (name);
            for (int n = 2; dest.existsAsFile(); ++n) dest = audioFolder().getChildFile (f.getFileNameWithoutExtension() + " " + juce::String (n) + ".wav");
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (dest.createOutputStream().release(), data->rate,
                                                                                  (unsigned) data->buffer.getNumChannels(), 24, {}, 0));
                if (w == nullptr) { failed.add (f.getFileName()); continue; }
                w->writeFromAudioSampleBuffer (data->buffer, 0, data->buffer.getNumSamples());
            }
            juce::String error;
            if (! convertTo48k (dest, error)) { failed.add (f.getFileName()); continue; }
            auto length = data->buffer.getNumSamples() / data->rate;
            Clip c;
            c.file = dest.getFileName();
            c.fileLength = length; c.start = cursor; c.duration = length;
            p.tracks[(size_t) ti].clips.push_back (c);
            cursor += length;
            loadAudio (c.file);
        }
    }, true);
    if (! failed.isEmpty())
        tell ("Couldn't import " + failed.joinIntoString (", ") + ". Timbra reads WAV, AIFF, FLAC, OGG and MP3.");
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
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (file.createOutputStream().release(), kRate, 2, 24, {}, 0));
    if (w == nullptr) { tell ("Can't write " + file.getFullPathName()); return false; }
    bool reverb = false;
    for (auto& t : proj.tracks) reverb = reverb || (t.reverb.enabled && proj.isAudible (t));
    Engine::render (proj, all, 0, proj.duration() + (reverb ? 3.0 : 0.05),
                    [&] (const juce::AudioBuffer<float>& b, int n) { w->writeFromAudioSampleBuffer (b, 0, n); });
    return true;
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
                    auto a = c, b = c;
                    a.duration = t - c.start; a.fadeOut = 0; a.normalise();
                    b.id = juce::Uuid().toDashedString().toUpperCase();
                    b.offset = c.offset + (t - c.start); b.start = t; b.duration = c.end() - t; b.fadeIn = 0; b.normalise();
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
        finishTakes (engine.stopRecording());
        return;
    }
    workspace = Workspace::record;
    std::vector<Engine::TakeRequest> requests;
    if (folder == juce::File() && ! save()) return;
    auto audio = audioFolder();
    audio.createDirectory();
    // Keep 300 MB free; stop if the disk fills.
    if (audio.getBytesFreeOnVolume() < 300'000'000) { tell ("The disk is too full to record."); return; }
    for (auto& t : proj.tracks)
    {
        if (! t.armed) continue;
        Engine::TakeRequest r;
        r.trackId = t.id;
        if (t.stereo) r.channels = { 0, 1 }; else r.channels = { t.inputChannel };
        r.file = audio.getChildFile (safe (t.name) + " " + stamp() + ".wav");
        requests.push_back (r);
    }
    if (requests.empty()) { tell ("Arm a track (the round button on the track) to record."); return; }
    if (inputOff) { inputOff = false; settings->setValue ("inputOff", false); }
    auto error = engine.startRecording (requests, position(), proj.countIn, proj.barLength());
    if (error.isNotEmpty()) tell (error);
    sendChangeMessage();
}

void Session::carve (Track& t, double start, double end)
{
    std::vector<Clip> out;
    for (auto& c : t.clips)
    {
        if (c.end() <= start || c.start >= end) { out.push_back (c); continue; }
        if (c.start < start) { auto a = c; a.duration = start - c.start; a.fadeOut = 0; a.normalise(); out.push_back (a); }
        if (c.end() > end)
        {
            auto b = c;
            b.id = juce::Uuid().toDashedString().toUpperCase();
            b.offset = c.offset + (end - c.start); b.start = end; b.duration = c.end() - end; b.fadeIn = 0; b.normalise();
            out.push_back (b);
        }
    }
    t.clips = out;
}

void Session::finishTakes (std::vector<Engine::TakeResult> results)
{
    auto latency = engine.latencySeconds();
    juce::StringArray problems;
    edit ([&] (Project& p)
    {
        for (auto& r : results)
        {
            juce::String error;
            if (! convertTo48k (r.file, error)) { problems.add (error); continue; }
            auto data = AudioData::load (r.file);
            if (data == nullptr || data->buffer.getNumSamples() == 0) { problems.add (r.file.getFileName() + " is empty"); continue; }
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
        }
    }, true);
    save();
    if (! problems.isEmpty()) tell (problems.joinIntoString ("; "));
    sendChangeMessage();
}
} // namespace timbra
