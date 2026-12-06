#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>

#include "nlohmann/json.hpp"

namespace levicurios::core {

struct CuriosConfig {
    int schemaVersion{1};

    // Server / gameplay
    bool                                          dropAccessoriesOnDeath{false};
    bool                                          allowRightClickEquip{true};
    std::unordered_map<std::string, std::uint32_t> slotOverrides;

    // Client UI & controls (kept in shared config for singleplayer/client compatibility)
    int         openMenuKeyVk{0x4B}; // 'K'
    bool        enableClientOverlay{true};
    bool        showEquippedHud{true};
    std::string panelSide{"left"};   // "left" or "right"
    int         maxVisibleSlots{8};  // scroll inside panel when active slots exceed this

    [[nodiscard]] nlohmann::json toJson() const;
    static CuriosConfig          fromJson(nlohmann::json const& j);
    static CuriosConfig          loadOrCreate(std::filesystem::path const& path);
    bool                         save(std::filesystem::path const& path) const;
};

} // namespace levicurios::core
