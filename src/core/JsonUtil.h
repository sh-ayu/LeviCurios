#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "nlohmann/json.hpp"

namespace levicurios::core::jsonutil {

inline std::string readString(
    nlohmann::json const& obj,
    char const*           key,
    std::string           fallback,
    bool*                 outMismatch = nullptr
) {
    if (outMismatch) *outMismatch = false;
    if (!obj.is_object() || !key) return fallback;
    auto it = obj.find(key);
    if (it == obj.end()) return fallback;
    if (it->is_string()) {
        return it->get<std::string>();
    }
    if (outMismatch) *outMismatch = true;
    return fallback;
}

inline bool readBool(
    nlohmann::json const& obj,
    char const*           key,
    bool                  fallback,
    bool*                 outMismatch = nullptr
) {
    if (outMismatch) *outMismatch = false;
    if (!obj.is_object() || !key) return fallback;
    auto it = obj.find(key);
    if (it == obj.end()) return fallback;
    if (it->is_boolean()) {
        return it->get<bool>();
    }
    if (outMismatch) *outMismatch = true;
    return fallback;
}

inline int readInt(
    nlohmann::json const& obj,
    char const*           key,
    int                   fallback,
    bool*                 outMismatch = nullptr
) {
    if (outMismatch) *outMismatch = false;
    if (!obj.is_object() || !key) return fallback;
    auto it = obj.find(key);
    if (it == obj.end()) return fallback;
    if (!it->is_boolean()) {
        if (it->is_number_unsigned()) {
            auto u = it->get<std::uint64_t>();
            if (u <= static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
                return static_cast<int>(u);
            }
        } else if (it->is_number_integer()) {
            auto s = it->get<std::int64_t>();
            if (s >= static_cast<std::int64_t>(std::numeric_limits<int>::min())
                && s <= static_cast<std::int64_t>(std::numeric_limits<int>::max())) {
                return static_cast<int>(s);
            }
        }
    }
    if (outMismatch) *outMismatch = true;
    return fallback;
}

inline std::uint32_t readUint32(
    nlohmann::json const& obj,
    char const*           key,
    std::uint32_t         fallback,
    bool*                 outMismatch = nullptr
) {
    if (outMismatch) *outMismatch = false;
    if (!obj.is_object() || !key) return fallback;
    auto it = obj.find(key);
    if (it == obj.end()) return fallback;
    if (!it->is_boolean()) {
        if (it->is_number_unsigned()) {
            auto u = it->get<std::uint64_t>();
            if (u <= static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max())) {
                return static_cast<std::uint32_t>(u);
            }
        } else if (it->is_number_integer()) {
            auto s = it->get<std::int64_t>();
            if (s >= 0 && s <= static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max())) {
                return static_cast<std::uint32_t>(s);
            }
        }
    }
    if (outMismatch) *outMismatch = true;
    return fallback;
}

inline std::string fieldTypeName(nlohmann::json const& obj, char const* key) {
    if (!obj.is_object() || !key) return obj.type_name();
    auto it = obj.find(key);
    if (it == obj.end()) return "missing";
    return it->type_name();
}

// ---------------------------------------------------------------------------
// Packet payload schema parsers (shared by server, client, and host unit tests)
// ---------------------------------------------------------------------------

struct ParsedClientAction {
    bool         valid{false};
    std::string  action;
    std::string  slot;
    int          invSlot{-1};
    std::string  slotType;
    std::int32_t slotIndex{-1};
    bool         onlyIfEmpty{false};
    bool         quiet{false};
    bool         pickUpSwapped{false};
    std::string  error;
};

inline ParsedClientAction parseClientAction(nlohmann::json const& body) {
    ParsedClientAction out;
    if (!body.is_object()) {
        out.error = "payload is not an object";
        return out;
    }

    auto actIt = body.find("action");
    if (actIt == body.end() || !actIt->is_string()) {
        out.error = std::string("field 'action' must be string (got ") + fieldTypeName(body, "action") + ")";
        return out;
    }
    out.action = actIt->get<std::string>();
    if (out.action.empty()) {
        out.error = "field 'action' is empty";
        return out;
    }

    auto checkMismatch = [&](bool bad, char const* key, char const* expected) -> bool {
        if (!bad) return true;
        out.error = std::string("field '") + key + "' must be " + expected + " (got "
                  + fieldTypeName(body, key) + ")";
        return false;
    };

    if (out.action == "request_sync" || out.action == "open_form" || out.action == "equip_hand") {
        out.valid = true;
        return out;
    }

    if (out.action == "unequip_to_cursor" || out.action == "unequip" || out.action == "toggle") {
        auto slotIt = body.find("slot");
        if (slotIt == body.end() || !slotIt->is_string()) {
            out.error = std::string("field 'slot' must be string (got ") + fieldTypeName(body, "slot") + ")";
            return out;
        }
        out.slot = slotIt->get<std::string>();
        bool bad = false;
        out.quiet = readBool(body, "quiet", false, &bad);
        if (!checkMismatch(bad, "quiet", "boolean")) return out;
        out.valid = true;
        return out;
    }

    if (out.action == "equip_inv") {
        bool bad = false;
        out.invSlot = readInt(body, "invSlot", -1, &bad);
        if (!checkMismatch(bad, "invSlot", "integer")) return out;

        out.slotType = readString(body, "slotType", std::string{}, &bad);
        if (!checkMismatch(bad, "slotType", "string")) return out;

        out.slotIndex = readInt(body, "slotIndex", -1, &bad);
        if (!checkMismatch(bad, "slotIndex", "integer")) return out;

        out.onlyIfEmpty = readBool(body, "onlyIfEmpty", false, &bad);
        if (!checkMismatch(bad, "onlyIfEmpty", "boolean")) return out;

        out.quiet = readBool(body, "quiet", false, &bad);
        if (!checkMismatch(bad, "quiet", "boolean")) return out;

        out.pickUpSwapped = readBool(body, "pickUpSwapped", false, &bad);
        if (!checkMismatch(bad, "pickUpSwapped", "boolean")) return out;

        out.valid = true;
        return out;
    }

    out.error = "unknown action '" + out.action + "'";
    return out;
}

struct ParsedSyncSlot {
    std::string   slotKey;
    std::string   slotType;
    std::uint32_t slotIndex{0};
    std::string   label;
    std::string   itemId;
    bool          occupied{false};
    std::string   name;
    std::string   summary;
    std::string   icon;
    std::string   modName;
    bool          enabled{true};
    bool          toggleable{false};
};

struct ParsedSyncBagItem {
    int                      invSlot{-1};
    std::string              itemId;
    std::string              icon;
    std::vector<std::string> compatibleSlots;
};

struct ParsedSyncPayload {
    bool                           valid{false};
    std::vector<ParsedSyncSlot>    slots;
    std::vector<ParsedSyncBagItem> bag;
    std::optional<int>             pickUpInvSlot;
    std::string                    pickUpItemId;
};

inline ParsedSyncPayload parseSyncPayload(
    nlohmann::json const&     payload,
    std::vector<std::string>* outWarnings = nullptr
) {
    ParsedSyncPayload out;
    auto warn = [&](std::string msg) {
        if (outWarnings) outWarnings->push_back(std::move(msg));
    };

    if (!payload.is_object()) {
        warn(std::string("sync payload is not an object (got ") + payload.type_name() + ")");
        return out;
    }
    out.valid = true;

    if (auto it = payload.find("slots"); it != payload.end()) {
        if (!it->is_array()) {
            warn(std::string("sync field 'slots' is not an array (got ") + it->type_name() + ")");
        } else {
            for (auto const& entry : *it) {
                if (!entry.is_object()) {
                    warn("sync 'slots' element is not an object");
                    continue;
                }
                bool           bad = false;
                ParsedSyncSlot s;
                s.slotKey = readString(entry, "slot", {}, &bad);
                if (bad) warn("sync slot field 'slot' has invalid type");
                s.slotType = readString(entry, "slotType", {}, &bad);
                if (bad) warn("sync slot field 'slotType' has invalid type");
                s.slotIndex = readUint32(entry, "slotIndex", 0u, &bad);
                if (bad) warn("sync slot field 'slotIndex' has invalid type");
                s.label = readString(entry, "label", {}, &bad);
                if (bad) warn("sync slot field 'label' has invalid type");
                s.itemId = readString(entry, "itemId", {}, &bad);
                if (bad) warn("sync slot field 'itemId' has invalid type");
                s.occupied = !s.itemId.empty();
                s.name     = readString(entry, "name", {}, &bad);
                if (bad) warn("sync slot field 'name' has invalid type");
                s.summary = readString(entry, "summary", {}, &bad);
                if (bad) warn("sync slot field 'summary' has invalid type");
                s.icon = readString(entry, "icon", {}, &bad);
                if (bad) warn("sync slot field 'icon' has invalid type");
                s.modName = readString(entry, "mod", {}, &bad);
                if (bad) warn("sync slot field 'mod' has invalid type");
                s.enabled = readBool(entry, "enabled", true, &bad);
                if (bad) warn("sync slot field 'enabled' has invalid type");
                s.toggleable = readBool(entry, "toggle", false, &bad);
                if (bad) warn("sync slot field 'toggle' has invalid type");
                out.slots.push_back(std::move(s));
            }
        }
    }

    if (auto it = payload.find("bagItems"); it != payload.end()) {
        if (!it->is_array()) {
            warn(std::string("sync field 'bagItems' is not an array (got ") + it->type_name() + ")");
        } else {
            for (auto const& entry : *it) {
                if (!entry.is_object()) {
                    warn("sync 'bagItems' element is not an object");
                    continue;
                }
                bool              bad = false;
                ParsedSyncBagItem b;
                b.invSlot = readInt(entry, "invSlot", -1, &bad);
                if (bad) warn("sync bagItem field 'invSlot' has invalid type");
                b.itemId = readString(entry, "itemId", {}, &bad);
                if (bad) warn("sync bagItem field 'itemId' has invalid type");
                b.icon = readString(entry, "icon", {}, &bad);
                if (bad) warn("sync bagItem field 'icon' has invalid type");
                if (auto cit = entry.find("compatibleSlots"); cit != entry.end()) {
                    if (!cit->is_array()) {
                        warn("sync bagItem field 'compatibleSlots' is not an array");
                    } else {
                        for (auto const& cs : *cit) {
                            if (cs.is_string()) {
                                b.compatibleSlots.push_back(cs.get<std::string>());
                            } else {
                                warn("sync bagItem 'compatibleSlots' element is not a string");
                            }
                        }
                    }
                }
                if (b.invSlot >= 0 && !b.itemId.empty()) {
                    out.bag.push_back(std::move(b));
                }
            }
        }
    }

    if (payload.contains("pickUpInvSlot") || payload.contains("pickUpItemId")) {
        bool badSlot = false;
        bool badId   = false;
        int  slot    = readInt(payload, "pickUpInvSlot", -1, &badSlot);
        auto id      = readString(payload, "pickUpItemId", {}, &badId);
        if (badSlot) warn("sync field 'pickUpInvSlot' has invalid type");
        if (badId) warn("sync field 'pickUpItemId' has invalid type");
        if (!badSlot && !badId && slot >= 0 && !id.empty()) {
            out.pickUpInvSlot = slot;
            out.pickUpItemId  = std::move(id);
        }
    }

    return out;
}

} // namespace levicurios::core::jsonutil
