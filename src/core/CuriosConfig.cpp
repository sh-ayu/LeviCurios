#include "core/CuriosConfig.h"

#include <algorithm>
#include <fstream>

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

CuriosConfig CuriosConfig::fromJson(nlohmann::json const& j) {
    CuriosConfig cfg;
    if (!j.is_object()) return cfg;

    cfg.schemaVersion          = j.value("schemaVersion", cfg.schemaVersion);
    cfg.dropAccessoriesOnDeath = j.value("dropAccessoriesOnDeath", cfg.dropAccessoriesOnDeath);
    cfg.allowRightClickEquip   = j.value("allowRightClickEquip", cfg.allowRightClickEquip);

    if (auto it = j.find("slotOverrides"); it != j.end() && it->is_object()) {
        for (auto const& [k, v] : it->items()) {
            if (!k.empty() && v.is_number_integer()) {
                int raw = v.get<int>();
                cfg.slotOverrides[k] = static_cast<std::uint32_t>(std::clamp(raw, 0, 32));
            }
        }
    }

    cfg.openMenuKeyVk       = std::clamp(j.value("openMenuKeyVk", cfg.openMenuKeyVk), 0, 255);
    cfg.enableClientOverlay = j.value("enableClientOverlay", cfg.enableClientOverlay);
    cfg.showEquippedHud     = j.value("showEquippedHud", cfg.showEquippedHud);
    auto side               = j.value("panelSide", cfg.panelSide);
    cfg.panelSide           = (side == "right") ? "right" : "left";
    cfg.maxVisibleSlots     = std::clamp(j.value("maxVisibleSlots", cfg.maxVisibleSlots), 4, 20);
    cfg.buttonOffsetX       = std::clamp(j.value("buttonOffsetX", cfg.buttonOffsetX), -300, 300);
    cfg.buttonOffsetY       = std::clamp(j.value("buttonOffsetY", cfg.buttonOffsetY), -300, 300);
    cfg.panelOffsetX        = std::clamp(j.value("panelOffsetX", cfg.panelOffsetX), -300, 300);
    cfg.panelOffsetY        = std::clamp(j.value("panelOffsetY", cfg.panelOffsetY), -300, 300);
    return cfg;
}

CuriosConfig CuriosConfig::loadOrCreate(std::filesystem::path const& path) {
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
        std::ifstream in(path);
        if (in) {
            auto parsed = nlohmann::json::parse(in, nullptr, false, true);
            if (!parsed.is_discarded() && parsed.is_object()) {
                auto cfg = fromJson(parsed);
                // Re-save if newer fields were missing so users can discover them.
                if (parsed.size() < cfg.toJson().size()) {
                    cfg.save(path);
                }
                return cfg;
            }
        }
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
