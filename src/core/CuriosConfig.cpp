#include "core/CuriosConfig.h"
#include "core/JsonUtil.h"

#include <algorithm>
#include <fstream>
#include <limits>

namespace levicurios::core {

nlohmann::json CuriosConfig::toJson() const {
    nlohmann::json overrides = nlohmann::json::object();
    for (auto const& [k, v] : slotOverrides) {
        overrides[k] = v;
    }
    return nlohmann::json{
        {"schemaVersion",          schemaVersion         },
        {"dropAccessoriesOnDeath", dropAccessoriesOnDeath},
        {"allowRightClickEquip",   allowRightClickEquip  },
        {"slotOverrides",          std::move(overrides)  },
        {"openMenuKeyVk",          openMenuKeyVk         },
        {"enableClientOverlay",    enableClientOverlay   },
        {"showEquippedHud",        showEquippedHud       },
        {"panelSide",              panelSide             },
        {"maxVisibleSlots",        maxVisibleSlots       },
        {"buttonOffsetX",          buttonOffsetX         },
        {"buttonOffsetY",          buttonOffsetY         },
        {"panelOffsetX",           panelOffsetX          },
        {"panelOffsetY",           panelOffsetY          },
    };
}

CuriosConfig CuriosConfig::fromJson(nlohmann::json const& j, std::vector<std::string>* outWarnings) {
    CuriosConfig cfg;
    auto         warn = [&](std::string msg) {
        if (outWarnings) outWarnings->push_back(std::move(msg));
    };
    auto warnType = [&](char const* key, char const* expected) {
        warn(
            std::string("key '") + key + "' expected " + expected + " but got " + jsonutil::fieldTypeName(j, key)
            + "; using default"
        );
    };

    if (!j.is_object()) {
        warn(std::string("config root expected object but got ") + j.type_name() + "; using defaults");
        return cfg;
    }

    bool bad = false;

    cfg.schemaVersion = jsonutil::readInt(j, "schemaVersion", cfg.schemaVersion, &bad);
    if (bad) warnType("schemaVersion", "integer");

    cfg.dropAccessoriesOnDeath = jsonutil::readBool(j, "dropAccessoriesOnDeath", cfg.dropAccessoriesOnDeath, &bad);
    if (bad) warnType("dropAccessoriesOnDeath", "boolean");

    cfg.allowRightClickEquip = jsonutil::readBool(j, "allowRightClickEquip", cfg.allowRightClickEquip, &bad);
    if (bad) warnType("allowRightClickEquip", "boolean");

    if (auto it = j.find("slotOverrides"); it != j.end()) {
        if (!it->is_object()) {
            warnType("slotOverrides", "object");
        } else {
            for (auto const& [k, v] : it->items()) {
                if (k.empty()) continue;
                int raw = 0;
                bool ok = false;
                if (!v.is_boolean()) {
                    if (v.is_number_unsigned()) {
                        auto u = v.get<std::uint64_t>();
                        if (u <= static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
                            raw = static_cast<int>(u);
                            ok  = true;
                        }
                    } else if (v.is_number_integer()) {
                        auto s = v.get<std::int64_t>();
                        if (s >= static_cast<std::int64_t>(std::numeric_limits<int>::min())
                            && s <= static_cast<std::int64_t>(std::numeric_limits<int>::max())) {
                            raw = static_cast<int>(s);
                            ok  = true;
                        }
                    }
                }
                if (ok) {
                    cfg.slotOverrides[k] = static_cast<std::uint32_t>(std::clamp(raw, 0, 32));
                } else {
                    warn(
                        std::string("key 'slotOverrides.") + k + "' expected integer but got " + v.type_name()
                        + "; ignoring entry"
                    );
                }
            }
        }
    }

    int openKey = jsonutil::readInt(j, "openMenuKeyVk", cfg.openMenuKeyVk, &bad);
    if (bad) warnType("openMenuKeyVk", "integer");
    cfg.openMenuKeyVk = std::clamp(openKey, 0, 255);

    cfg.enableClientOverlay = jsonutil::readBool(j, "enableClientOverlay", cfg.enableClientOverlay, &bad);
    if (bad) warnType("enableClientOverlay", "boolean");

    cfg.showEquippedHud = jsonutil::readBool(j, "showEquippedHud", cfg.showEquippedHud, &bad);
    if (bad) warnType("showEquippedHud", "boolean");

    auto side = jsonutil::readString(j, "panelSide", cfg.panelSide, &bad);
    if (bad) {
        warnType("panelSide", "string");
    } else if (side != "left" && side != "right") {
        warn("key 'panelSide' expected \"left\" or \"right\"; using \"left\"");
    }
    cfg.panelSide = (side == "right") ? "right" : "left";

    int maxVis = jsonutil::readInt(j, "maxVisibleSlots", cfg.maxVisibleSlots, &bad);
    if (bad) warnType("maxVisibleSlots", "integer");
    cfg.maxVisibleSlots = std::clamp(maxVis, 4, 20);

    int btnX = jsonutil::readInt(j, "buttonOffsetX", cfg.buttonOffsetX, &bad);
    if (bad) warnType("buttonOffsetX", "integer");
    cfg.buttonOffsetX = std::clamp(btnX, -300, 300);

    int btnY = jsonutil::readInt(j, "buttonOffsetY", cfg.buttonOffsetY, &bad);
    if (bad) warnType("buttonOffsetY", "integer");
    cfg.buttonOffsetY = std::clamp(btnY, -300, 300);

    int panX = jsonutil::readInt(j, "panelOffsetX", cfg.panelOffsetX, &bad);
    if (bad) warnType("panelOffsetX", "integer");
    cfg.panelOffsetX = std::clamp(panX, -300, 300);

    int panY = jsonutil::readInt(j, "panelOffsetY", cfg.panelOffsetY, &bad);
    if (bad) warnType("panelOffsetY", "integer");
    cfg.panelOffsetY = std::clamp(panY, -300, 300);

    return cfg;
}

CuriosConfig CuriosConfig::loadOrCreate(std::filesystem::path const& path, std::vector<std::string>* outWarnings) {
    auto warn = [&](std::string msg) {
        if (outWarnings) outWarnings->push_back(std::move(msg));
    };

    try {
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            std::ifstream in(path);
            if (in) {
                auto parsed = nlohmann::json::parse(in, nullptr, false, true);
                if (!parsed.is_discarded() && parsed.is_object()) {
                    std::vector<std::string> parseWarnings;
                    auto                     cfg = fromJson(parsed, &parseWarnings);
                    bool                     hadTypeWarnings = !parseWarnings.empty();
                    if (outWarnings) {
                        outWarnings->insert(outWarnings->end(), parseWarnings.begin(), parseWarnings.end());
                    }
                    // Re-save if newer fields were missing and the file had no type errors.
                    if (!hadTypeWarnings && parsed.size() < cfg.toJson().size()) {
                        cfg.save(path);
                    }
                    return cfg;
                }
                warn("failed to parse config.json as a JSON object; using defaults without overwriting file");
                return CuriosConfig{};
            }
            warn("failed to open config.json for reading; using defaults");
            return CuriosConfig{};
        }
    } catch (std::exception const& e) {
        warn(std::string("unexpected error reading config.json: ") + e.what() + "; using defaults");
        return CuriosConfig{};
    } catch (...) {
        warn("unknown error reading config.json; using defaults");
        return CuriosConfig{};
    }

    CuriosConfig def;
    def.save(path);
    return def;
}

bool CuriosConfig::save(std::filesystem::path const& path) const {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    auto tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << toJson().dump(2) << "\n";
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
