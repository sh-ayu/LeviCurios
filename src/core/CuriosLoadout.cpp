#include "core/CuriosLoadout.h"
#include "core/JsonUtil.h"

namespace levicurios::core {

EquippedRecord const* PlayerLoadout::get(std::string_view slotType, std::uint32_t index) const noexcept {
    auto key = CuriosRegistry::makeSlotKey(slotType, index);
    auto it  = mSlots.find(key);
    return it == mSlots.end() ? nullptr : &it->second;
}

EquippedRecord* PlayerLoadout::getMutable(std::string_view slotType, std::uint32_t index) noexcept {
    auto key = CuriosRegistry::makeSlotKey(slotType, index);
    auto it  = mSlots.find(key);
    return it == mSlots.end() ? nullptr : &it->second;
}

bool PlayerLoadout::hasEquipped(std::string_view itemId, bool requireEnabled) const noexcept {
    for (auto const& [_, rec] : mSlots) {
        if (rec.itemId == itemId && (!requireEnabled || rec.enabled)) {
            return true;
        }
    }
    return false;
}

bool PlayerLoadout::hasEquippedInSlot(
    std::string_view slotType,
    std::uint32_t    index,
    std::string_view itemId,
    bool             requireEnabled
) const noexcept {
    auto const* rec = get(slotType, index);
    return rec && rec->itemId == itemId && (!requireEnabled || rec->enabled);
}

std::optional<std::pair<std::string, std::uint32_t>> PlayerLoadout::findEquipped(std::string_view itemId) const {
    for (auto const& [key, rec] : mSlots) {
        if (rec.itemId == itemId) {
            if (auto parsed = CuriosRegistry::parseSlotKey(key)) {
                return parsed;
            }
        }
    }
    return std::nullopt;
}

std::uint32_t PlayerLoadout::countEquipped() const noexcept {
    return static_cast<std::uint32_t>(mSlots.size());
}

std::uint32_t PlayerLoadout::countActiveEquipped(CuriosRegistry const& reg, CuriosConfig const& cfg) const {
    std::uint32_t count = 0;
    for (auto const& slot : reg.resolveActiveSlots(cfg)) {
        if (auto const* rec = get(slot.slotType, slot.index)) {
            if (reg.isItemRegistered(rec->itemId)) ++count;
        }
    }
    return count;
}

EquipOpResult PlayerLoadout::equipAuto(
    std::string_view      itemId,
    std::string           snbt,
    CuriosRegistry const& reg,
    CuriosConfig const&   cfg
) {
    EquipOpResult res{};
    auto          def = reg.findItem(itemId);
    if (!def) return res;

    // If duplicates are disallowed and the item is already equipped, replace in-place.
    if (!def->allowDuplicate) {
        if (auto existing = findEquipped(itemId)) {
            auto key       = CuriosRegistry::makeSlotKey(existing->first, existing->second);
            res.swappedOut = mSlots[key];
            mSlots[key]    = EquippedRecord{std::string(itemId), std::move(snbt), true};
            res.equipped   = true;
            res.slotType   = existing->first;
            res.index      = existing->second;
            return res;
        }
    }

    // Build ordered list of compatible active slots.
    std::vector<std::pair<std::string, std::uint32_t>> candidates;
    for (auto const& st : def->compatibleSlots) {
        auto count = reg.getSlotCount(st, cfg);
        for (std::uint32_t i = 0; i < count; ++i) {
            candidates.emplace_back(st, i);
        }
    }
    if (candidates.empty()) return res;

    // 1. Prefer an empty slot (never overwrite preserved/unregistered items if an empty slot exists).
    for (auto const& [st, idx] : candidates) {
        auto key = CuriosRegistry::makeSlotKey(st, idx);
        if (mSlots.find(key) == mSlots.end()) {
            mSlots.emplace(std::move(key), EquippedRecord{std::string(itemId), std::move(snbt), true});
            res.equipped = true;
            res.slotType = st;
            res.index    = idx;
            return res;
        }
    }

    // 2. All compatible slots full: swap with the first slot holding a registered item (protect preserved items).
    for (auto const& [st, idx] : candidates) {
        auto key = CuriosRegistry::makeSlotKey(st, idx);
        auto it  = mSlots.find(key);
        if (it != mSlots.end() && reg.isItemRegistered(it->second.itemId)) {
            res.swappedOut = std::move(it->second);
            it->second     = EquippedRecord{std::string(itemId), std::move(snbt), true};
            res.equipped   = true;
            res.slotType   = st;
            res.index      = idx;
            return res;
        }
    }

    return res;
}

EquipOpResult PlayerLoadout::equipInto(
    std::string_view      slotType,
    std::uint32_t         index,
    std::string_view      itemId,
    std::string           snbt,
    CuriosRegistry const& reg,
    CuriosConfig const&   cfg
) {
    EquipOpResult res{};
    auto          def = reg.findItem(itemId);
    if (!def || !reg.canItemEquipInSlot(itemId, slotType, index, cfg)) return res;

    if (!def->allowDuplicate) {
        if (auto existing = findEquipped(itemId)) {
            if (existing->first != slotType || existing->second != index) {
                return res;
            }
        }
    }

    auto key = CuriosRegistry::makeSlotKey(slotType, index);
    if (auto it = mSlots.find(key); it != mSlots.end()) {
        // Protect dormant/unregistered mod items from accidental overwrite.
        if (!reg.isItemRegistered(it->second.itemId)) return res;
        res.swappedOut = std::move(it->second);
        it->second     = EquippedRecord{std::string(itemId), std::move(snbt), true};
    } else {
        mSlots.emplace(std::move(key), EquippedRecord{std::string(itemId), std::move(snbt), true});
    }

    res.equipped = true;
    res.slotType = std::string(slotType);
    res.index    = index;
    return res;
}

bool PlayerLoadout::importSlot(
    std::string_view slotType,
    std::uint32_t    index,
    std::string      itemId,
    std::string      snbt,
    bool             enabled
) {
    if (slotType.empty() || itemId.empty()) return false;
    auto key = CuriosRegistry::makeSlotKey(slotType, index);
    if (mSlots.find(key) != mSlots.end()) return false;
    mSlots.emplace(std::move(key), EquippedRecord{std::move(itemId), std::move(snbt), enabled});
    return true;
}

std::optional<EquippedRecord> PlayerLoadout::unequip(std::string_view slotType, std::uint32_t index) {
    auto key = CuriosRegistry::makeSlotKey(slotType, index);
    auto it  = mSlots.find(key);
    if (it == mSlots.end()) return std::nullopt;
    auto old = std::move(it->second);
    mSlots.erase(it);
    return old;
}

bool PlayerLoadout::toggle(std::string_view slotType, std::uint32_t index, CuriosRegistry const& reg) {
    auto* rec = getMutable(slotType, index);
    if (!rec) return false;
    auto def = reg.findItem(rec->itemId);
    if (!def || !def->toggleable) return false;
    rec->enabled = !rec->enabled;
    return true;
}

bool PlayerLoadout::toggleByItemId(std::string_view itemId, CuriosRegistry const& reg) {
    auto slot = findEquipped(itemId);
    if (!slot) return false;
    return toggle(slot->first, slot->second, reg);
}

void PlayerLoadout::clear() { mSlots.clear(); }

nlohmann::json PlayerLoadout::toJson() const {
    nlohmann::json slotsObj = nlohmann::json::object();
    for (auto const& [key, rec] : mSlots) {
        nlohmann::json entry{
            {"itemId",  rec.itemId },
            {"enabled", rec.enabled},
        };
        if (!rec.snbt.empty()) {
            entry["snbt"] = rec.snbt;
        }
        slotsObj[key] = std::move(entry);
    }
    return nlohmann::json{
        {"schemaVersion", 1                  },
        {"slots",         std::move(slotsObj)},
    };
}

PlayerLoadout PlayerLoadout::fromJson(nlohmann::json const& j) {
    PlayerLoadout out;
    if (!j.is_object()) return out;
    auto it = j.find("slots");
    if (it == j.end() || !it->is_object()) return out;

    for (auto const& [rawKey, val] : it->items()) {
        if (!val.is_object()) continue;
        auto parsedKey = CuriosRegistry::parseSlotKey(rawKey);
        if (!parsedKey) continue;
        auto itemId = jsonutil::readString(val, "itemId", {});
        if (itemId.empty()) continue;

        EquippedRecord rec;
        rec.itemId  = std::move(itemId);
        rec.snbt    = jsonutil::readString(val, "snbt", {});
        rec.enabled = jsonutil::readBool(val, "enabled", true);
        out.mSlots[CuriosRegistry::makeSlotKey(parsedKey->first, parsedKey->second)] = std::move(rec);
    }
    return out;
}

} // namespace levicurios::core
