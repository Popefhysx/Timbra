// The Custom Clean Up and Remove Silence Options windows (as on the Mac).
#pragma once
#include "Session.h"

namespace timbra
{
class MainComponent;
void showCustomCleanUp (MainComponent& main, const ClipRef& ref);
void showSilenceOptions (MainComponent& main, const ClipRef& ref);
/// The clip actions shared by the right-click menu, the Edit ribbon and the inspector.
void addClipActions (juce::PopupMenu& m, MainComponent& main, const ClipRef& ref);
} // namespace timbra
