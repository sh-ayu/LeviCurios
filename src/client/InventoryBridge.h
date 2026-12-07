#pragma once

#ifdef LEVI_CURIOS_CLIENT

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

class ContainerScreenController;

namespace levicurios::client {

struct VanillaHoverSnapshot {
    bool        controllerOpen{false};
    bool        hasCursorItem{false};
    std::string cursorItemId;
    int         cursorCount{0};
    int         cursorOriginInvSlot{-1};
    int         hoveredInvSlot{-1}; // 0..35 (0..8 hotbar, 9..35 main inventory), -1 if none
    std::string hoveredItemId;
};

class InventoryBridge {
public:
    static InventoryBridge& instance() noexcept;

    bool install() noexcept;
    void uninstall() noexcept;
    void reset() noexcept;

    [[nodiscard]] VanillaHoverSnapshot snapshot() const noexcept;

    // Places the currently held vanilla cursor item back to its origin slot, then asks the server to equip it.
    bool queuePlaceAndEquip(std::string slotType, std::uint32_t slotIndex) noexcept;

    // Picks up an item placed by the server into a vanilla inventory slot onto the vanilla mouse cursor.
    void queuePickUpFromInvSlot(int invSlot, std::string itemId) noexcept;

    // Clears any temporary visual-only slot suppression once server sync arrives.
    void clearHiddenVisualSlot() noexcept;

    // Hook dispatch helpers
    void enterHook() noexcept { mInFlight.fetch_add(1, std::memory_order_acq_rel); }
    void leaveHook() noexcept { mInFlight.fetch_sub(1, std::memory_order_acq_rel); }
    void onControllerOpen(ContainerScreenController* ctrl) noexcept;
    void onControllerLeave(ContainerScreenController* ctrl) noexcept;
    bool onControllerTickBefore(ContainerScreenController* ctrl) noexcept;
    void onControllerTickAfter(ContainerScreenController* ctrl) noexcept;
    void onSlotHovered(ContainerScreenController* ctrl, std::string const& collection, int index) noexcept;
    void onSlotUnhovered(ContainerScreenController* ctrl, std::string const& collection, int index) noexcept;
    void onBeforeTakePlace(ContainerScreenController* ctrl, std::string const& collection, int index) noexcept;
    void onAfterTakePlace(ContainerScreenController* ctrl, std::string const& collection, int index) noexcept;
    [[nodiscard]] bool shouldHideVisualSlot(
        ContainerScreenController const* ctrl,
        std::string const&               collection,
        int                              index
    ) const noexcept;

private:
    struct PendingPlaceAndEquip {
        std::string   originCollection;
        int           originIndex{-1};
        int           originInvSlot{-1};
        std::string   targetSlotType;
        std::uint32_t targetSlotIndex{0};
        bool          placed{false};
        int           waitTicks{0};
        int           resolvedInvSlot{-1};
    };

    struct PendingPickUp {
        int         invSlot{-1};
        std::string itemId;
        int         ticksLeft{0};
    };

    InventoryBridge() = default;
    void refreshState(ContainerScreenController& ctrl) noexcept;
    bool processPendingActions(ContainerScreenController& ctrl) noexcept;

    mutable std::mutex                  mMutex;
    ContainerScreenController*          mActiveController{nullptr};
    std::string                         mHoveredCollection;
    int                                 mHoveredIndex{-1};
    std::string                         mCursorOriginCollection;
    int                                 mCursorOriginIndex{-1};
    int                                 mCursorOriginInvSlot{-1};
    bool                                mPreTakeHadCursor{false};
    VanillaHoverSnapshot                mSnapshot;
    std::optional<PendingPlaceAndEquip> mPendingEquip;
    std::optional<PendingPickUp>        mPendingPickUp;
    std::atomic<int>                    mHiddenVisualInvSlot{-1};
    std::atomic<int>                    mHiddenVisualTicks{0};
    mutable std::atomic<int>            mHiddenVisualHits{0};
    std::atomic<bool>                   mPendingVisualRefresh{false};
    std::atomic<bool>                   mHooksInstalled{false};
    std::atomic<bool>                   mShutdown{false};
    std::atomic<int>                    mInFlight{0};
};

} // namespace levicurios::client

#endif // LEVI_CURIOS_CLIENT
