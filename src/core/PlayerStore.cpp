#include "core/PlayerStore.h"

#include <cctype>
#include <fstream>

namespace levicurios::core {

PlayerStore::PlayerStore(std::filesystem::path rootDir) : mRootDir(std::move(rootDir)) {}

std::string PlayerStore::sanitizeId(std::string_view raw, std::string_view fallback) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char ch : raw) {
        if (std::isalnum(ch) || ch == '-' || ch == '_') {
            out.push_back(static_cast<char>(ch));
        } else if (ch == ' ' || ch == '.' || ch == '/' || ch == '\\') {
            out.push_back('_');
        }
    }
    if (out.empty()) out = std::string(fallback);
    return out;
}

std::filesystem::path PlayerStore::playerFilePath(std::string_view worldId, std::string_view playerUuid) const {
    return mRootDir / "worlds" / sanitizeId(worldId, "default") / "players"
         / (sanitizeId(playerUuid, "unknown") + ".json");
}

PlayerLoadout PlayerStore::load(std::string_view worldId, std::string_view playerUuid) const {
    auto            path = playerFilePath(worldId, playerUuid);
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return {};

    std::ifstream in(path);
    if (!in) return {};
    auto parsed = nlohmann::json::parse(in, nullptr, false, true);
    if (parsed.is_discarded()) return {};
    return PlayerLoadout::fromJson(parsed);
}

bool PlayerStore::save(std::string_view worldId, std::string_view playerUuid, PlayerLoadout const& loadout) const {
    auto            path = playerFilePath(worldId, playerUuid);
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);

    auto tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << loadout.toJson().dump(2) << "\n";
        if (!out.good()) return false;
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::copy_file(tmp, path, std::filesystem::copy_options::overwrite_existing, ec);
        std::filesystem::remove(tmp, ec);
        return !ec;
    }
    return true;
}

} // namespace levicurios::core
