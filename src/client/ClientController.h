#pragma once

#include "levicurios/CAbi.h"

#include <string_view>

#include "nlohmann/json.hpp"

namespace levicurios::client {

void registerClientController();
void unregisterClientController();
void onSyncPacketFromServer(nlohmann::json const& payload);

// Client-side synced loadout query API (exposed via C ABI)
[[nodiscard]] bool isClientSynced();
[[nodiscard]] bool clientHasEquipped(std::string_view itemId, bool requireEnabled);
void               clientForEachEquipped(LeviCuriosEquipVisitor visitor, void* userData);

} // namespace levicurios::client
