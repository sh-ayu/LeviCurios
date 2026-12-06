#pragma once

#include "core/CuriosConfig.h"
#include "core/CuriosRegistry.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "nlohmann/json.hpp"

namespace levicurios::core {

struct EquippedRecord {
    std::string itemId;
    std::string snbt; // Serialized CompoundTag (SNBT) preserving full ItemStack NBT
    bool        enabled{true};
};

struct EquipOpResult {
    bool                          equipped{false};
    std::string                   slotType;
    std::uint32_t                 index{0};
    std::optional<EquippedRecord> swappedOut;
};

class PlayerLoadout {
public:
    PlayerLoadout() = default;

    [[nodiscard]] EquippedRecord const* get(std::string_view slotType, std::uint32_t index) const noexcept;
    [[nodiscard]] EquippedRecord*       getMutable(std::string_view slotType, std::uint32_t index) noexcept;

    [[nodiscard]] bool hasEquipped(std::string_view itemId, bool requireEnabled = true) const noexcept;
    [[nodiscard]] bool hasEquippedInSlot(
        std::string_view slotType,
        std::uint32_t    index,
        std::string_view itemId,
        bool             requireEnabled = true
    ) const noexcept;

    [[nodiscard]] std::optional<std::pair<std::string, std::uint32_t>> findEquipped(std::string_view itemId) const;
    [[nodiscard]] std::uint32_t                                        countEquipped() const noexcept;
    [[nodiscard]] std::uint32_t countActiveEquipped(CuriosRegistry const& reg, CuriosConfig const& cfg) const;

    // Auto-selects an empty compatible slot, or swaps with the primary compatible slot.
    EquipOpResult equipAuto(
        std::string_view      itemId,
        std::string           snbt,
        CuriosRegistry const& reg,
        CuriosConfig const&   cfg
    );

    // Equips into a specific slot if compatible and valid.
    EquipOpResult equipInto(
        std::string_view      slotType,
        std::uint32_t         index,
        std::string_view      itemId,
        std::string           snbt,
        CuriosRegistry const& reg,
        CuriosConfig const&   cfg
    );

    // Imports a slot record directly (used for legacy data migration without overwriting occupied slots).
    bool importSlot(
        std::string_view slotType,
        std::uint32_t    index,
        std::string      itemId,
        std::string      snbt,
        bool             enabled
    );

    std::optional<EquippedRecord> unequip(std::string_view slotType, std::uint32_t index);
    bool                          toggle(std::string_view slotType, std::uint32_t index, CuriosRegistry const& reg);
    bool                          toggleByItemId(std::string_view itemId, CuriosRegistry const& reg);
    void                          clear();

    [[nodiscard]] std::unordered_map<std::string, EquippedRecord> const& rawSlots() const noexcept { return mSlots; }

    [[nodiscard]] nlohmann::json toJson() const;
    static PlayerLoadout         fromJson(nlohmann::json const& j);

private:
    // Map key: "slotType:index"
    std::unordered_map<std::string, EquippedRecord> mSlots;
};

} // namespace levicurios::core
