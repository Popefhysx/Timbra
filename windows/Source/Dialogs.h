// The Custom Clean Up and Remove Silence Options windows (as on the Mac).
#pragma once
#include "Session.h"

namespace timbra
{
class MainComponent;
void showCustomCleanUp (MainComponent& main, const ClipRef& ref);
void showSilenceOptions (MainComponent& main, const ClipRef& ref);
void showShortcuts (MainComponent& main);
/// Opens `content` (which the window takes over) as a dialog centred on the main window.
void launchDialog (MainComponent& main, juce::Component* content, const juce::String& title);
/// The clip actions shared by the right-click menu, the Edit ribbon and the inspector.
void addClipActions (juce::PopupMenu& m, MainComponent& main, const ClipRef& ref);
} // namespace timbra
