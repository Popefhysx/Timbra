#include "Model.h"

namespace timbra
{
const std::array<EQSettings::Band, 9>& EQSettings::bandInfo()
{
    static const std::array<Band, 9> b {{
        { "Sub-bass", "40", 20, 60, "Deep rumble, low-end power" },
        { "Bass", "120", 60, 250, "Warmth, body, punch" },
        { "Low mids", "350", 250, 500, "Thickness, muddiness" },
        { "Midrange", "700", 500, 1000, "Body, boxiness" },
        { "Upper mids", "1.4k", 1000, 2000, "Clarity, attack" },
        { "Presence", "2.8k", 2000, 4000, "Vocal intelligibility, definition" },
        { "High presence", "5k", 4000, 6000, "Brightness, articulation" },
        { "Treble", "8k", 6000, 10000, "Detail, sibilance" },
        { "Air", "14k", 10000, 20000, "Airiness, sparkle" },
    }};
    return b;
}

const std::array<juce::String, 5>& DelaySettings::noteNames()
{
    static const std::array<juce::String, 5> n { "1/2", "1/4", "1/8 dotted", "1/8", "1/16" };
    return n;
}

double DelaySettings::beats(int note)
{
    static const double b[] = { 2, 1, 0.75, 0.5, 0.25 };
    return b[juce::jlimit(0, 4, note)];
}

const std::array<juce::String, 7>& ReverbSettings::presetNames()
{
    static const std::array<juce::String, 7> p { "Small Room", "Medium Room", "Large Room", "Medium Hall", "Large Hall", "Plate", "Cathedral" };
    return p;
}

juce::String ClipProcessing::summary() const
{
    juce::StringArray parts;
    if (noise == "denoise") parts.add ("Denoised");
    if (noise == "voiceClean") parts.add ("Voice Clean");
    if (enhance) parts.add ("Enhanced");
    if (volume == "normalize") parts.add ("Normalized");
    if (volume == "gain" && gain != 0) parts.add ((gain > 0 ? "+" : "") + juce::String ((int) std::round (gain)) + " dB");
    return parts.joinIntoString (" · ");
}

void Clip::normalise()
{
    start = juce::jmax (0.0, start);
    if (fileLength > 0)
    {
        offset = juce::jlimit (0.0, juce::jmax (0.0, fileLength - 0.01), offset);
        duration = juce::jmin (juce::jmax (0.01, duration), fileLength - offset);
    }
    duration = juce::jmax (0.0, duration);
    fadeIn = juce::jlimit (0.0, duration, fadeIn);
    fadeOut = juce::jlimit (0.0, duration - fadeIn, fadeOut);
}

std::pair<Clip, Clip> Clip::split (double time) const
{
    auto left = *this, right = *this;
    left.duration = time - start; left.fadeOut = 0; left.normalise();
    right.id = newId();
    right.offset = offset + (time - start); right.start = time; right.duration = end() - time; right.fadeIn = 0; right.normalise();
    return { left, right };
}

bool Clip::operator== (const Clip& o) const
{
    return id == o.id && file == o.file && start == o.start && offset == o.offset && duration == o.duration
        && fadeIn == o.fadeIn && fadeOut == o.fadeOut && originalFile == o.originalFile;
}

double Project::duration() const
{
    double d = 0;
    for (auto& t : tracks)
        for (auto& c : t.clips) d = juce::jmax (d, c.end());
    return d;
}

bool Project::anySolo() const
{
    for (auto& t : tracks) if (t.solo) return true;
    return false;
}

int Project::indexOf (const juce::String& id) const
{
    for (size_t i = 0; i < tracks.size(); ++i) if (tracks[i].id == id) return (int) i;
    return -1;
}

// MARK: JSON helpers

namespace
{
using juce::var;

double num (const var& o, const char* key, double fallback)
{
    auto v = o.getProperty (key, var());
    return v.isVoid() || v.isUndefined() ? fallback : (double) v;
}
bool flag (const var& o, const char* key, bool fallback)
{
    auto v = o.getProperty (key, var());
    return v.isVoid() || v.isUndefined() ? fallback : (bool) v;
}
juce::String str (const var& o, const char* key, const juce::String& fallback = {})
{
    auto v = o.getProperty (key, var());
    return v.isString() ? v.toString() : fallback;
}

/// A copy of `o` without `known` keys, to keep fields from a newer or other version.
var leftovers (const var& o, std::initializer_list<const char*> known)
{
    auto* src = o.getDynamicObject();
    if (src == nullptr) return {};
    juce::DynamicObject::Ptr out = new juce::DynamicObject();
    for (auto& p : src->getProperties())
    {
        bool isKnown = false;
        for (auto* k : known) if (p.name.toString() == k) { isKnown = true; break; }
        if (! isKnown) out->setProperty (p.name, p.value);
    }
    return out->getProperties().isEmpty() ? var() : var (out.get());
}

void addExtra (juce::DynamicObject* o, const var& extra)
{
    if (auto* e = extra.getDynamicObject())
        for (auto& p : e->getProperties()) if (! o->hasProperty (p.name)) o->setProperty (p.name, p.value);
}

var floats (const float* v, int n)
{
    juce::Array<var> a;
    for (int i = 0; i < n; ++i) a.add (v[i]);
    return a;
}

Clip clipFrom (const var& o)
{
    Clip c;
    c.id = str (o, "id", c.id);
    c.file = str (o, "file");
    c.fileLength = num (o, "fileLength", 0);
    c.start = num (o, "start", 0);
    c.offset = num (o, "offset", 0);
    c.duration = num (o, "duration", 0);
    c.fadeIn = num (o, "fadeIn", 0);
    c.fadeOut = num (o, "fadeOut", 0);
    c.originalFile = str (o, "originalFile");
    c.cleanup = str (o, "cleanup");
    auto p = o.getProperty ("processingValue", var());
    if (p.isObject())
    {
        ClipProcessing s;
        s.noise = str (p, "noise");
        s.denoiseReduction = (float) num (p, "denoiseReduction", 15);
        s.voiceStrength = (float) num (p, "voiceStrength", 30);
        s.enhance = flag (p, "enhance", false);
        s.volume = str (p, "volume", "unchanged");
        s.gain = (float) num (p, "gain", 6);
        c.processing = s;
    }
    else if (c.cleanup.isNotEmpty())
    {
        ClipProcessing s; s.noise = c.cleanup; c.processing = s;
    }
    c.extra = leftovers (o, { "id", "file", "fileLength", "start", "offset", "duration", "fadeIn", "fadeOut",
                              "originalFile", "cleanup", "processingValue" });
    return c;
}

var clipTo (const Clip& c)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", c.id);
    o->setProperty ("file", c.file);
    o->setProperty ("fileLength", c.fileLength);
    o->setProperty ("start", c.start);
    o->setProperty ("offset", c.offset);
    o->setProperty ("duration", c.duration);
    o->setProperty ("fadeIn", c.fadeIn);
    o->setProperty ("fadeOut", c.fadeOut);
    if (c.originalFile.isNotEmpty()) o->setProperty ("originalFile", c.originalFile);
    if (c.processing)
    {
        auto* p = new juce::DynamicObject();
        if (c.processing->noise.isNotEmpty()) p->setProperty ("noise", c.processing->noise);
        p->setProperty ("denoiseReduction", c.processing->denoiseReduction);
        p->setProperty ("voiceStrength", c.processing->voiceStrength);
        p->setProperty ("enhance", c.processing->enhance);
        p->setProperty ("volume", c.processing->volume);
        p->setProperty ("gain", c.processing->gain);
        o->setProperty ("processingValue", var (p));
    }
    addExtra (o, c.extra);
    return var (o);
}

Track trackFrom (const var& o)
{
    Track t;
    t.id = str (o, "id", t.id);
    t.name = str (o, "name", "Track");
    t.inputChannel = (int) num (o, "inputChannel", 0);
    t.stereo = flag (o, "stereoInput", false);
    t.armed = flag (o, "armed", false);
    t.monitor = flag (o, "monitorOn", false);
    t.volume = (float) num (o, "volume", 1);
    t.pan = (float) num (o, "pan", 0);
    t.mute = flag (o, "mute", false);
    t.solo = flag (o, "solo", false);
    t.boost = (float) num (o, "boostValue", 0);
    auto g = o.getProperty ("gateSettings", var());
    if (g.isObject())
        t.gate = { flag (g, "enabled", false), (float) num (g, "threshold", -45), (int) num (g, "humHz", 0), flag (g, "lowCut", false) };
    auto e = o.getProperty ("eq", var());
    if (e.isObject())
    {
        t.eq.enabled = flag (e, "enabled", false);
        t.eq.low = (float) num (e, "low", 0); t.eq.mid = (float) num (e, "mid", 0); t.eq.high = (float) num (e, "high", 0);
        auto bands = e.getProperty ("bandGains", var());
        if (bands.isArray() && bands.size() == 9)
            for (int i = 0; i < 9; ++i) t.eq.bands[(size_t) i] = (float) (double) bands[i];
        else
            t.eq.bands = { 0, t.eq.low, 0, t.eq.mid, t.eq.mid, 0, 0, t.eq.high, t.eq.high };
    }
    auto c = o.getProperty ("comp", var());
    if (c.isObject())
        t.comp = { flag (c, "enabled", false), (float) num (c, "threshold", -20), (float) num (c, "headroom", 5), (float) num (c, "makeup", 0) };
    auto d = o.getProperty ("delaySettings", var());
    if (d.isObject())
        t.delay = { flag (d, "enabled", false), (int) num (d, "note", 2), (float) num (d, "feedback", 30), (float) num (d, "mix", 20), (float) num (d, "tone", 6000) };
    auto r = o.getProperty ("reverb", var());
    if (r.isObject())
        t.reverb = { flag (r, "enabled", false), (int) num (r, "preset", 1), (float) num (r, "mix", 25) };
    if (auto* clips = o.getProperty ("clips", var()).getArray())
        for (auto& cv : *clips) t.clips.push_back (clipFrom (cv));
    t.extra = leftovers (o, { "id", "name", "inputChannel", "stereoInput", "armed", "monitorOn", "volume", "pan", "mute", "solo",
                              "boostValue", "gateSettings", "eq", "comp", "delaySettings", "reverb", "clips" });
    return t;
}

var trackTo (const Track& t)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", t.id);
    o->setProperty ("name", t.name);
    o->setProperty ("inputChannel", t.inputChannel);
    if (t.stereo) o->setProperty ("stereoInput", true);
    o->setProperty ("armed", t.armed);
    if (t.monitor) o->setProperty ("monitorOn", true);
    o->setProperty ("volume", t.volume);
    o->setProperty ("pan", t.pan);
    o->setProperty ("mute", t.mute);
    o->setProperty ("solo", t.solo);
    if (t.boost != 0) o->setProperty ("boostValue", t.boost);
    if (t.gate.active() || t.gate.threshold != -45)
    {
        auto* g = new juce::DynamicObject();
        g->setProperty ("enabled", t.gate.enabled); g->setProperty ("threshold", t.gate.threshold);
        g->setProperty ("humHz", t.gate.humHz); g->setProperty ("lowCut", t.gate.lowCut);
        o->setProperty ("gateSettings", var (g));
    }
    auto* e = new juce::DynamicObject();
    e->setProperty ("enabled", t.eq.enabled);
    e->setProperty ("low", t.eq.low); e->setProperty ("mid", t.eq.mid); e->setProperty ("high", t.eq.high);
    e->setProperty ("bandGains", floats (t.eq.bands.data(), 9));
    o->setProperty ("eq", var (e));
    auto* c = new juce::DynamicObject();
    c->setProperty ("enabled", t.comp.enabled); c->setProperty ("threshold", t.comp.threshold);
    c->setProperty ("headroom", t.comp.headroom); c->setProperty ("makeup", t.comp.makeup);
    o->setProperty ("comp", var (c));
    auto* d = new juce::DynamicObject();
    d->setProperty ("enabled", t.delay.enabled); d->setProperty ("note", t.delay.note); d->setProperty ("feedback", t.delay.feedback);
    d->setProperty ("mix", t.delay.mix); d->setProperty ("tone", t.delay.tone);
    o->setProperty ("delaySettings", var (d));
    auto* r = new juce::DynamicObject();
    r->setProperty ("enabled", t.reverb.enabled); r->setProperty ("preset", t.reverb.preset); r->setProperty ("mix", t.reverb.mix);
    o->setProperty ("reverb", var (r));
    juce::Array<var> clips;
    for (auto& cl : t.clips) clips.add (clipTo (cl));
    o->setProperty ("clips", clips);
    addExtra (o, t.extra);
    return var (o);
}
} // namespace

juce::String Project::toJSON() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("version", version);
    o->setProperty ("sampleRate", sampleRate);
    o->setProperty ("masterVolume", masterVolume);
    o->setProperty ("loopEnabled", loopEnabled);
    o->setProperty ("loopStart", loopStart);
    o->setProperty ("loopEnd", loopEnd);
    o->setProperty ("tempoValue", tempo);
    o->setProperty ("beatsPerBarValue", beatsPerBar);
    o->setProperty ("metronomeValue", metronome);
    o->setProperty ("countInValue", countIn);
    o->setProperty ("snapValue", snap);
    if (masterPlugins.isArray() && masterPlugins.size() > 0) o->setProperty ("masterPluginsValue", masterPlugins);
    juce::Array<var> ts;
    for (auto& t : tracks) ts.add (trackTo (t));
    o->setProperty ("tracks", ts);
    addExtra (o, extra);
    return juce::JSON::toString (var (o), false);
}

Project Project::fromJSON (const juce::String& text, juce::String& error)
{
    Project p;
    auto o = juce::JSON::parse (text);
    if (! o.isObject()) { error = "project.json isn't valid."; return p; }
    p.version = (int) num (o, "version", 1);
    p.sampleRate = num (o, "sampleRate", kRate);
    p.masterVolume = (float) num (o, "masterVolume", 1);
    p.loopEnabled = flag (o, "loopEnabled", false);
    p.loopStart = num (o, "loopStart", 0);
    p.loopEnd = num (o, "loopEnd", 8);
    p.tempo = juce::jlimit (30.0, 300.0, num (o, "tempoValue", 120));
    p.beatsPerBar = juce::jlimit (1, 12, (int) num (o, "beatsPerBarValue", 4));
    p.metronome = flag (o, "metronomeValue", false);
    p.countIn = flag (o, "countInValue", false);
    p.snap = flag (o, "snapValue", false);
    p.masterPlugins = o.getProperty ("masterPluginsValue", var());
    if (auto* ts = o.getProperty ("tracks", var()).getArray())
        for (auto& tv : *ts) p.tracks.push_back (trackFrom (tv));
    p.extra = leftovers (o, { "version", "sampleRate", "masterVolume", "loopEnabled", "loopStart", "loopEnd", "tempoValue",
                              "beatsPerBarValue", "metronomeValue", "countInValue", "snapValue", "masterPluginsValue", "tracks" });
    return p;
}
} // namespace timbra
