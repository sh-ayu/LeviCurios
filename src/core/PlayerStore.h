#pragma once

#include "core/CuriosLoadout.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace levicurios::core {

class PlayerStore {
public:
    explicit PlayerStore(std::filesystem::path rootDir);

    [[nodiscard]] std::filesystem::path playerFilePath(std::string_view worldId, std::string_view playerUuid) const;

    [[nodiscard]] PlayerLoadout load(std::string_view worldId, std::string_view playerUuid) const;
    bool save(std::string_view worldId, std::string_view playerUuid, PlayerLoadout const& loadout) const;

    [[nodiscard]] static std::string sanitizeId(std::string_view raw, std::string_view fallback = "default");

private:
    std::filesystem::path mRootDir;
};

} // namespace levicurios::core
