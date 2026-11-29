#include "Plugins.h"

namespace timbra
{
namespace
{
/// Stereo in and out on the first bus (sidechains off), the saved settings, then ready to play.
bool setUp (juce::AudioProcessor& p, const PluginEntry& entry, double rate, int block)
{
    juce::AudioProcessor::BusesLayout layout;
    for (bool input : { true, false })
        for (int i = 0; i < p.getBusCount (input); ++i)
            (input ? layout.inputBuses : layout.outputBuses).add (i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled());
    if (! p.setBusesLayout (layout)) return false;
    auto state = PluginEntry::decodeState (entry.state);
    if (state.getSize() > 0) p.setStateInformation (state.getData(), (int) state.getSize());
    p.setRateAndBufferSizeDetails (rate, block);
    p.prepareToPlay (rate, block);
    return true;
}
} // namespace

// MARK: project.json entries

bool PluginEntry::liveOnly() const
{
    for (auto* word : { "sonobus", "sonosaurus" })
        if (name.containsIgnoreCase (word) || maker.containsIgnoreCase (word)) return true;
    return false;
}

juce::var PluginEntry::toVar() const
{
    auto v = raw.isObject() ? raw.clone() : juce::var (new juce::DynamicObject());
    auto* o = v.getDynamicObject();
    o->setProperty ("id", id);
    o->setProperty ("name", name);
    o->setProperty ("maker", maker);
    for (auto* fourCC : { "type", "subtype", "manufacturer" }) o->setProperty (fourCC, 0);
    o->setProperty ("bypass", bypass);
    o->setProperty ("format", format);
    o->setProperty ("identifier", identifier);
    if (state.isEmpty()) o->removeProperty ("state"); else o->setProperty ("state", state);
    return v;
}

juce::String PluginEntry::encodeState (const juce::MemoryBlock& data)
{
    juce::MemoryOutputStream out;
    juce::Base64::convertToBase64 (out, data.getData(), data.getSize());
    return out.toString();
}

juce::MemoryBlock PluginEntry::decodeState (const juce::String& text)
{
    juce::MemoryOutputStream out;
    return juce::Base64::convertFromBase64 (out, text) ? out.getMemoryBlock() : juce::MemoryBlock();
}

std::optional<PluginEntry> PluginEntry::fromVar (const juce::var& v)
{
    if (! v.isObject() || v.getProperty ("format", {}).toString().isEmpty()) return std::nullopt;
    PluginEntry e;
    e.raw = v;
    e.id = v.getProperty ("id", {}).toString();
    e.name = v.getProperty ("name", {}).toString();
    e.maker = v.getProperty ("maker", {}).toString();
    e.format = v.getProperty ("format", {}).toString();
    e.identifier = v.getProperty ("identifier", {}).toString();
    e.state = v.getProperty ("state", {}).toString();
    e.bypass = (bool) v.getProperty ("bypass", false);
    return e;
}

PluginEntry PluginEntry::make (const juce::PluginDescription& d)
{
    PluginEntry e;
    e.id = newId();
    e.name = d.name;
    e.maker = d.manufacturerName;
    e.format = d.pluginFormatName;
    e.identifier = d.createIdentifierString();
    return e;
}

std::vector<PluginEntry> PluginEntry::hosted (const juce::var& list)
{
    std::vector<PluginEntry> entries;
    if (auto* items = list.getArray())
        for (auto& v : *items)
            if (auto e = fromVar (v)) entries.push_back (*e);
    return entries;
}

juce::var PluginEntry::replaceHosted (const juce::var& list, const std::vector<PluginEntry>& entries)
{
    juce::Array<juce::var> out;
    if (auto* items = list.getArray())
        for (auto& v : *items)
            if (! fromVar (v)) out.add (v);
    for (auto& e : entries) out.add (e.toVar());
    return out;
}

std::vector<PluginEntry> PluginEntry::exportable (const std::vector<PluginEntry>& entries)
{
    std::vector<PluginEntry> out;
    for (auto& e : entries)
        if (! e.bypass && ! e.liveOnly()) out.push_back (e);
    return out;
}

// MARK: chain

void PluginChain::prepare (double rate, int maxBlock) const
{
    for (auto& item : items)
    {
        item.processor->setRateAndBufferSizeDetails (rate, maxBlock);
        item.processor->prepareToPlay (rate, maxBlock);
    }
}

void PluginChain::process (juce::AudioBuffer<float>& buffer, int n) const
{
    juce::ScopedNoDenormals noDenormals;
    juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), n);
    juce::MidiBuffer midi;
    for (auto& item : items)
        if (! item.bypass) item.processor->processBlock (view, midi);
}

int PluginChain::latencySamples() const
{
    int total = 0;
    for (auto& item : items)
        if (! item.bypass) total += item.processor->getLatencySamples();
    return total;
}

double PluginChain::tailSeconds() const
{
    double tail = 0;
    for (auto& item : items)
        if (! item.bypass) tail = juce::jmax (tail, item.processor->getTailLengthSeconds());
    return juce::jmin (tail, maxTail);
}

// MARK: editor windows

/// A plugin's own screen (or generic sliders), kept hidden between uses.
class PluginWindow : public juce::DocumentWindow
{
public:
    PluginWindow (juce::AudioProcessor& p, const juce::String& title)
        : DocumentWindow (title + " - Master", juce::Colours::darkgrey, closeButton)
    {
        setUsingNativeTitleBar (true);
        auto* editor = p.createEditorAndMakeActive();
        setContentOwned (editor != nullptr ? editor : new juce::GenericAudioProcessorEditor (p), true);
        setResizable (editor != nullptr && editor->isResizable(), false);
        centreWithSize (getWidth(), getHeight());
    }
    void closeButtonPressed() override { setVisible (false); }
};

// MARK: rack

PluginRack::PluginRack (const juce::File& cacheFile) : cache (cacheFile)
{
    juce::addDefaultFormatsToManager (formats);
    if (auto xml = juce::parseXML (cache)) known.recreateFromXml (*xml);
}

PluginRack::~PluginRack() = default;

std::shared_ptr<const PluginChain> PluginRack::sync (const std::vector<PluginEntry>& wanted)
{
    wantedNow = wanted;
    std::set<juce::String> ids;
    for (auto& e : wanted) ids.insert (e.id);
    for (auto it = loaded.begin(); it != loaded.end();)
    {
        if (ids.count (it->first) > 0) { ++it; continue; }
        windows.erase (it->first);
        it = loaded.erase (it);
    }
    std::vector<PluginChain::Item> items;
    for (auto& e : wanted)
    {
        auto it = loaded.find (e.id);
        if (it == loaded.end()) load (e);
        else if (it->second != nullptr) items.push_back ({ e.id, it->second, e.bypass });
    }
    return std::make_shared<const PluginChain> (std::move (items));
}

std::vector<PluginEntry> PluginRack::withState (std::vector<PluginEntry> entries) const
{
    for (auto& e : entries)
        if (auto it = loaded.find (e.id); it != loaded.end() && it->second != nullptr)
        {
            juce::MemoryBlock state;
            it->second->getStateInformation (state);
            e.state = PluginEntry::encodeState (state);
        }
    return entries;
}

std::shared_ptr<const PluginChain> PluginRack::forExport (const std::vector<PluginEntry>& entries, juce::StringArray& skipped)
{
    std::vector<PluginChain::Item> items;
    for (auto& e : PluginEntry::exportable (entries))
    {
        std::unique_ptr<juce::AudioPluginInstance> instance;
        juce::String error;
        if (auto d = find (e)) instance = formats.createPluginInstance (*d, kRate, maxBlock, error);
        if (instance != nullptr && setUp (*instance, e, kRate, maxBlock))
        {
            instance->setNonRealtime (true);
            items.push_back ({ e.id, std::move (instance), false });
        }
        else skipped.add (e.name);
    }
    return std::make_shared<const PluginChain> (std::move (items));
}

void PluginRack::showEditor (const PluginEntry& e)
{
    auto it = loaded.find (e.id);
    if (it == loaded.end() || it->second == nullptr) return;
    auto& window = windows[e.id];
    if (window == nullptr) window = std::make_unique<PluginWindow> (*it->second, e.name);
    window->setVisible (true);
    window->toFront (true);
}

std::optional<juce::PluginDescription> PluginRack::find (const PluginEntry& e) const
{
    if (auto exact = known.getTypeForIdentifierString (e.identifier)) return *exact;
    // The same plugin installed somewhere else (a project moved between computers).
    for (auto& d : known.getTypes())
        if (d.pluginFormatName == e.format && d.name == e.name && d.manufacturerName == e.maker) return d;
    return std::nullopt;
}

void PluginRack::load (const PluginEntry& e)
{
    if (pending.count (e.id) > 0) return;
    auto d = find (e);
    if (! d)
    {
        loaded[e.id] = nullptr;
        if (onProblem) onProblem ("Couldn't find " + e.name + ". Rescan the plugins if it was just installed.");
        return;
    }
    pending.insert (e.id);
    formats.createPluginInstanceAsync (*d, rate(), maxBlock,
        [weak = juce::WeakReference<PluginRack> (this), e] (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
        {
            if (weak != nullptr) weak->arrived (e, std::move (instance), error);
        });
}

void PluginRack::arrived (const PluginEntry& e, std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
{
    pending.erase (e.id);
    if (std::none_of (wantedNow.begin(), wantedNow.end(), [&] (auto& w) { return w.id == e.id; })) return;   // removed while loading
    if (instance == nullptr || ! setUp (*instance, e, rate(), maxBlock))
    {
        loaded[e.id] = nullptr;
        if (onProblem) onProblem ("Couldn't load " + e.name + (error.isEmpty() ? "" : " (" + error + ")") + ".");
        return;
    }
    loaded[e.id] = std::move (instance);
    if (onChange) onChange();
}

// MARK: scanning

void PluginRack::scan()
{
    if (scanning.exchange (true)) return;
    scanner.addJob ([this, weak = juce::WeakReference<PluginRack> (this)]
    {
        juce::KnownPluginList found;
        for (auto* format : formats.getFormats())
        {
            // The pedal file marks the plugin being scanned, so one that crashes the scan is skipped next time.
            juce::PluginDirectoryScanner directories (found, *format, format->getDefaultLocationsToSearch(), true,
                                                      cache.withFileExtension ("crashed"));
            juce::String name;
            while (directories.scanNextFile (true, name)) {}
        }
        juce::MessageManager::callAsync ([weak, xml = found.createXml()->toString()]
        {
            if (weak == nullptr) return;
            if (auto parsed = juce::parseXML (xml)) weak->known.recreateFromXml (*parsed);
            weak->saveCache();
            weak->scanning = false;
            for (auto it = weak->loaded.begin(); it != weak->loaded.end();)
                it = it->second == nullptr ? weak->loaded.erase (it) : std::next (it);
            if (weak->onChange) weak->onChange();
        });
    });
}

void PluginRack::saveCache() const
{
    cache.getParentDirectory().createDirectory();
    if (auto xml = known.createXml()) cache.replaceWithText (xml->toString());
}
} // namespace timbra
