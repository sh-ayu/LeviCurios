#pragma once

#ifdef LEVI_CURIOS_CLIENT

#include <atomic>
#include <mutex>
#include <string>

class ContainerScreenController;

namespace levicurios::client {

struct VanillaHoverSnapshot {
    bool        controllerOpen{false};
    bool        hasCursorItem{false};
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

    // Hook dispatch helpers
    void enterHook() noexcept { mInFlight.fetch_add(1, std::memory_order_acq_rel); }
    void leaveHook() noexcept { mInFlight.fetch_sub(1, std::memory_order_acq_rel); }
    void onControllerOpen(ContainerScreenController* ctrl) noexcept;
    void onControllerLeave(ContainerScreenController* ctrl) noexcept;
    void onControllerTick(ContainerScreenController* ctrl) noexcept;
    void onSlotHovered(ContainerScreenController* ctrl, std::string const& collection, int index) noexcept;
    void onSlotUnhovered(ContainerScreenController* ctrl, std::string const& collection, int index) noexcept;

private:
    InventoryBridge() = default;
    void refreshState(ContainerScreenController& ctrl) noexcept;

    mutable std::mutex         mMutex;
    ContainerScreenController* mActiveController{nullptr};
    std::string                mHoveredCollection;
    int                        mHoveredIndex{-1};
    VanillaHoverSnapshot       mSnapshot;
    std::atomic<bool>          mHooksInstalled{false};
    std::atomic<bool>          mShutdown{false};
    std::atomic<int>           mInFlight{0};
};

} // namespace levicurios::client

#endif // LEVI_CURIOS_CLIENT
