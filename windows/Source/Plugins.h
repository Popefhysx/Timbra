// Master plugins: effects on everything you hear (VST3 on Windows). The chain the audio thread runs
// is an immutable list of prepared processors; the rack that creates, prepares and releases them
// lives on the message thread, like the project snapshot in Engine.h.
#pragma once
#include "Model.h"
#include <map>
#include <set>

namespace timbra
{
/// One entry of `masterPluginsValue` in project.json, shared with the Mac. The Mac saves Audio Unit
/// entries (type/subtype/manufacturer) that stay untouched here; entries made by this app carry
/// `format` and `identifier`, and zero FourCCs so the Mac still decodes the project (it just can't
/// load that plugin).
struct PluginEntry
{
    juce::String id, name, maker, format, identifier, state;   // state: standard base64 (the Mac decodes it as Data)
    bool bypass = false;
    juce::var raw;                                              // the stored object, to keep fields we don't know

    /// Plugins that only make sense live (SonoBus streams elsewhere); left out of exports.
    bool liveOnly() const;
    juce::var toVar() const;
    static std::optional<PluginEntry> fromVar (const juce::var&);
    static PluginEntry make (const juce::PluginDescription&);
    static std::vector<PluginEntry> hosted (const juce::var& list);
    /// `list` with its hosted entries replaced by `entries` (Mac entries stay where they are).
    static juce::var replaceHosted (const juce::var& list, const std::vector<PluginEntry>& entries);
    static std::vector<PluginEntry> exportable (const std::vector<PluginEntry>&);
    static juce::String encodeState (const juce::MemoryBlock&);
    static juce::MemoryBlock decodeState (const juce::String&);
    static constexpr size_t maxCount = 6;
};

/// The processors a render runs after the master volume, in order. Immutable once published.
class PluginChain
{
public:
    struct Item { juce::String id; std::shared_ptr<juce::AudioProcessor> processor; bool bypass = false; };
    explicit PluginChain (std::vector<Item> list = {}) : items (std::move (list)) {}

    void prepare (double rate, int maxBlock) const;
    /// Runs the first `n` frames of the (stereo) buffer through every active plugin.
    void process (juce::AudioBuffer<float>& buffer, int n) const;
    int latencySamples() const;
    double tailSeconds() const;

    static constexpr double maxTail = 10;

private:
    std::vector<Item> items;
};

class PluginWindow;

/// Message thread: finds, creates and holds the plugin instances the project asks for.
class PluginRack
{
public:
    explicit PluginRack (const juce::File& cacheFile);
    ~PluginRack();

    juce::KnownPluginList known;
    std::function<void (const juce::String&)> onProblem;
    std::function<void()> onChange;                  // an instance finished loading or a scan finished
    std::function<double()> rate;                    // the device's sample rate
    int maxBlock = 4096;

    /// Loads what `wanted` needs and drops what it no longer lists; returns the chain to publish now.
    std::shared_ptr<const PluginChain> sync (const std::vector<PluginEntry>& wanted);
    /// `entries` with each loaded instance's current settings.
    std::vector<PluginEntry> withState (std::vector<PluginEntry> entries) const;
    /// Fresh instances for an offline render (blocks). Names of the ones that couldn't load go to `skipped`.
    std::shared_ptr<const PluginChain> forExport (const std::vector<PluginEntry>& entries, juce::StringArray& skipped);
    void showEditor (const PluginEntry&);
    bool isLoaded (const juce::String& id) const { auto it = loaded.find (id); return it != loaded.end() && it->second != nullptr; }

    void scan();                                     // in the background; replaces the cached list
    bool isScanning() const { return scanning; }

private:
    juce::AudioPluginFormatManager formats;
    juce::File cache;
    juce::ThreadPool scanner { 1 };
    std::atomic<bool> scanning { false };
    std::map<juce::String, std::shared_ptr<juce::AudioProcessor>> loaded;   // null: couldn't load (retried after a rescan)
    std::set<juce::String> pending;
    std::map<juce::String, std::unique_ptr<PluginWindow>> windows;
    std::vector<PluginEntry> wantedNow;

    std::optional<juce::PluginDescription> find (const PluginEntry&) const;
    void arrived (const PluginEntry&, std::unique_ptr<juce::AudioPluginInstance>, const juce::String& error);
    void load (const PluginEntry&);
    void saveCache() const;

    JUCE_DECLARE_WEAK_REFERENCEABLE (PluginRack)
};
} // namespace timbra
