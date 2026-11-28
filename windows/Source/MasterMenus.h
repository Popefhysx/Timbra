// The Mix ribbon's Master group: the plugin chain menu and the Also Send To device menu.
#pragma once
#include "Session.h"

namespace timbra
{
void showPluginsMenu (Session& session);
void showSendMenu (Session& session);
/// True while at least one plugin is switched on (the ribbon button's lit state).
bool pluginsActive (const Session& session);
} // namespace timbra
