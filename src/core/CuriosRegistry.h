#pragma once

#include "core/CuriosConfig.h"
#include "levicurios/CAbi.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace levicurios::core {

struct SlotTypeMeta {
    std::string   slotType;
    std::string   labelJa;
    std::string   labelEn;
    std::uint32_t count{0};
    std::int32_t  sortOrder{100};
};

struct ActiveSlotDescriptor {
    std::string   slotType;
    std::uint32_t index{0};
    std::string   slotKey; // "slotType:index"
    std::string   labelJa; // e.g. "頭" or "手 1" when count > 1
    std::string   labelEn;
};

struct RegisteredItem {
    std::string              modName;
    std::string              itemId;
    std::vector<std::string> compatibleSlots;
    std::string              displayName;
    std::string              displayNameEn;
    std::string              summary;
    std::string              iconTexture;
    bool                     toggleable{false};
    bool                     allowDuplicate{false};
    bool                     allowRightClickEquip{true};
    LeviCuriosDropRule       dropRule{LEVI_CURIOS_DROP_INHERIT_CONFIG};

    void*                    userData{nullptr};
    LeviCuriosCanCallback    canEquip{nullptr};
    LeviCuriosCanCallback    canUnequip{nullptr};
    LeviCuriosEventCallback  onEquip{nullptr};
    LeviCuriosEventCallback  onUnequip{nullptr};
    LeviCuriosToggleCallback onToggle{nullptr};
    LeviCuriosTickCallback   onTick{nullptr};
};

struct SlotRequestEntry {
    std::string   slotType;
    std::string   labelJa;
    std::string   labelEn;
    std::uint32_t minCount{1};
    std::int32_t  sortOrder{100};
};

class CuriosRegistry {
public:
    CuriosRegistry() = default;

    bool requestSlotType(std::string const& modName, SlotRequestEntry req);
    bool registerItem(RegisteredItem item);
    void unregisterMod(std::string_view modName);
    void clear();

    [[nodiscard]] std::vector<SlotTypeMeta>         resolveSlotTypes(CuriosConfig const& cfg) const;
    [[nodiscard]] std::vector<ActiveSlotDescriptor> resolveActiveSlots(CuriosConfig const& cfg) const;
    [[nodiscard]] std::uint32_t                     getSlotCount(std::string_view slotType, CuriosConfig const& cfg) const;

    [[nodiscard]] std::optional<RegisteredItem> findItem(std::string_view itemId) const;
    [[nodiscard]] bool                          isItemRegistered(std::string_view itemId) const;
    [[nodiscard]] bool                          canItemEquipInSlot(
        std::string_view    itemId,
        std::string_view    slotType,
        std::uint32_t       index,
        CuriosConfig const& cfg
    ) const;

    // Copies callback-capable item entries (snapshot) for safe lock-free invocation.
    [[nodiscard]] std::vector<RegisteredItem> allItemsSnapshot() const;
    [[nodiscard]] std::size_t                 registeredItemCount() const;
    [[nodiscard]] std::size_t                 registeredModCount() const;

    // Track active callback invocations so unregisterMod() waits for in-flight calls on other threads.
    class CallbackScope {
    public:
        explicit CallbackScope(CuriosRegistry& reg) noexcept;
        ~CallbackScope() noexcept;
        CallbackScope(CallbackScope const&)            = delete;
        CallbackScope& operator=(CallbackScope const&) = delete;

    private:
        CuriosRegistry& mReg;
    };

    [[nodiscard]] static std::string makeSlotKey(std::string_view slotType, std::uint32_t index);
    [[nodiscard]] static std::optional<std::pair<std::string, std::uint32_t>> parseSlotKey(std::string_view raw);

private:
    static SlotTypeMeta builtinMeta(std::string_view slotType);

    mutable std::mutex                                                            mMutex;
    std::unordered_map<std::string, std::unordered_map<std::string, SlotRequestEntry>> mSlotRequests;
    std::unordered_map<std::string, RegisteredItem>                               mItems;
    std::atomic<std::uint32_t>                                                    mInFlightCallbacks{0};
};

} // namespace levicurios::core
