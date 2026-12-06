#pragma once

#ifdef LEVI_CURIOS_CLIENT

#include "nlohmann/json.hpp"

namespace levicurios::client::ui {

void installCuriosOverlay();
void uninstallCuriosOverlay();
void updateOverlaySyncState(nlohmann::json const& payload);
void resetOverlayState();
void notifyInventoryScreenOpened();

} // namespace levicurios::client::ui

#endif // LEVI_CURIOS_CLIENT
