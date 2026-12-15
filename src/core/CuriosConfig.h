#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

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
    bool        showEquippedHud{false}; // Vanilla Curios has no HUD bar by default
    std::string panelSide{"left"};      // "left" or "right"
    int         maxVisibleSlots{8};     // rows per column before scrolling
    int         buttonOffsetX{0};       // fine-tune Curios toggle button X
    int         buttonOffsetY{0};       // fine-tune Curios toggle button Y
    int         panelOffsetX{0};        // fine-tune Curios panel X
    int         panelOffsetY{0};        // fine-tune Curios panel Y

    [[nodiscard]] nlohmann::json toJson() const;
    static CuriosConfig fromJson(nlohmann::json const& j, std::vector<std::string>* outWarnings = nullptr);
    static CuriosConfig loadOrCreate(
        std::filesystem::path const& path,
        std::vector<std::string>*    outWarnings = nullptr
    );
    bool save(std::filesystem::path const& path) const;
};

} // namespace levicurios::core
