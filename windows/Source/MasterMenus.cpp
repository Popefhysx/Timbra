#include "MasterMenus.h"

namespace timbra
{
namespace
{
juce::PopupMenu pluginMenu (Session& s, const std::vector<PluginEntry>& chain, size_t i)
{
    auto& e = chain[i];
    juce::PopupMenu m;
    m.addItem ("Bypass", true, e.bypass, [&s, id = e.id, on = ! e.bypass] { s.setPluginBypass (id, on); });
    m.addItem ("Show Editor", s.plugins->isLoaded (e.id), false, [&s, e] { s.plugins->showEditor (e); });
    m.addItem ("Move Up", i > 0, false, [&s, id = e.id] { s.movePlugin (id, -1); });
    m.addItem ("Move Down", i + 1 < chain.size(), false, [&s, id = e.id] { s.movePlugin (id, 1); });
    m.addSeparator();
    m.addItem ("Remove", [&s, id = e.id] { s.removePlugin (id); });
    return m;
}

/// Installed effects, one submenu per maker.
juce::PopupMenu addMenu (Session& s, bool room)
{
    std::map<juce::String, juce::PopupMenu> byMaker;
    auto types = s.plugins->known.getTypes();
    for (auto& d : types)
        if (! d.isInstrument)
            byMaker[d.manufacturerName.isEmpty() ? "Other" : d.manufacturerName].addItem (d.name, room, false, [&s, d] { s.addPlugin (d); });
    juce::PopupMenu m;
    for (auto& [maker, items] : byMaker) m.addSubMenu (maker, items);
    if (byMaker.empty()) m.addItem (1, "No plugins found", false);
    return m;
}
} // namespace

bool pluginsActive (const Session& s)
{
    auto chain = PluginEntry::hosted (s.project().masterPlugins);
    return std::any_of (chain.begin(), chain.end(), [] (auto& e) { return ! e.bypass; });
}

void showPluginsMenu (Session& s)
{
    juce::PopupMenu m;
    auto chain = PluginEntry::hosted (s.project().masterPlugins);
    for (size_t i = 0; i < chain.size(); ++i)
        m.addSubMenu (chain[i].name + (s.plugins->isLoaded (chain[i].id) ? "" : " ..."), pluginMenu (s, chain, i));
    if (! chain.empty()) m.addSeparator();
    m.addSubMenu ("Add Plugin", addMenu (s, chain.size() < PluginEntry::maxCount));
    m.addItem (s.plugins->isScanning() ? "Scanning..." : "Rescan Plugins", ! s.plugins->isScanning(), false, [&s] { s.plugins->scan(); });
    m.showMenuAsync (juce::PopupMenu::Options());
}

void showSendMenu (Session& s)
{
    juce::PopupMenu m;
    auto current = s.engine.sendDeviceName();
    m.addItem ("Off", true, current.isEmpty(), [&s] { s.setSendDevice ({}); });
    m.addSeparator();
    for (auto& name : s.engine.outputDeviceNames())
        m.addItem (name, true, name == current, [&s, name] { s.setSendDevice (name); });
    m.showMenuAsync (juce::PopupMenu::Options());
}
} // namespace timbra
