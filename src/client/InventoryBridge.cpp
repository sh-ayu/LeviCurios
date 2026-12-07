#include "client/InventoryBridge.h"

#ifdef LEVI_CURIOS_CLIENT

#include <chrono>
#include <thread>

#include "ll/api/memory/Hook.h"
#include "mc/client/gui/screens/controllers/ContainerScreenController.h"
#include "mc/world/containers/SlotData.h"
#include "mc/world/item/ItemStack.h"

namespace levicurios::client {

namespace {

int mapCollectionToPlayerInvSlot(std::string const& collection, int index) noexcept {
    if (index < 0) return -1;
    if (collection == "hotbar_items") {
        return index < 9 ? index : -1;
    }
    if (collection == "inventory_items") {
        return index < 27 ? (index + 9) : -1;
    }
    if (collection == "combined_hotbar_and_inventory_items") {
        return index < 36 ? index : -1;
    }
    return -1;
}

struct HookGuard {
    HookGuard() noexcept { InventoryBridge::instance().enterHook(); }
    ~HookGuard() noexcept { InventoryBridge::instance().leaveHook(); }
};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-variable"

LL_TYPE_INSTANCE_HOOK(
    CuriosContainerOpenHook,
    ll::memory::HookPriority::Normal,
    ContainerScreenController,
    &ContainerScreenController::$onOpen,
    void
) {
    HookGuard guard;
    origin();
    InventoryBridge::instance().onControllerOpen(this);
}

LL_TYPE_INSTANCE_HOOK(
    CuriosContainerLeaveHook,
    ll::memory::HookPriority::Normal,
    ContainerScreenController,
    &ContainerScreenController::$onLeave,
    void
) {
    HookGuard guard;
    InventoryBridge::instance().onControllerLeave(this);
    origin();
}

LL_TYPE_INSTANCE_HOOK(
    CuriosContainerTickHook,
    ll::memory::HookPriority::Normal,
    ContainerScreenController,
    &ContainerScreenController::$tick,
    ::ui::DirtyFlag
) {
    HookGuard guard;
    auto      res = origin();
    InventoryBridge::instance().onControllerTick(this);
    return res;
}

LL_TYPE_INSTANCE_HOOK(
    CuriosContainerHoverHook,
    ll::memory::HookPriority::Normal,
    ContainerScreenController,
    &ContainerScreenController::$_onContainerSlotHovered,
    ::ui::ViewRequest,
    ::std::string const& collectionName,
    int                  index
) {
    HookGuard guard;
    InventoryBridge::instance().onSlotHovered(this, collectionName, index);
    return origin(collectionName, index);
}

LL_TYPE_INSTANCE_HOOK(
    CuriosContainerUnhoverHook,
    ll::memory::HookPriority::Normal,
    ContainerScreenController,
    &ContainerScreenController::$_onContainerSlotUnhovered,
    ::ui::ViewRequest,
    ::std::string const& collectionName,
    int                  index
) {
    HookGuard guard;
    InventoryBridge::instance().onSlotUnhovered(this, collectionName, index);
    return origin(collectionName, index);
}

#pragma clang diagnostic pop

} // namespace

InventoryBridge& InventoryBridge::instance() noexcept {
    static InventoryBridge inst;
    return inst;
}

bool InventoryBridge::install() noexcept {
    mShutdown.store(false, std::memory_order_release);
    if (mHooksInstalled.load(std::memory_order_acquire)) return true;

    bool ok = true;
    try {
        ok = (CuriosContainerOpenHook::hook() == 0) && ok;
        ok = (CuriosContainerLeaveHook::hook() == 0) && ok;
        ok = (CuriosContainerTickHook::hook() == 0) && ok;
        ok = (CuriosContainerHoverHook::hook() == 0) && ok;
        ok = (CuriosContainerUnhoverHook::hook() == 0) && ok;
    } catch (...) {
        ok = false;
    }
    mHooksInstalled.store(ok, std::memory_order_release);
    return ok;
}

void InventoryBridge::uninstall() noexcept {
    mShutdown.store(true, std::memory_order_release);
    reset();

    for (int i = 0; i < 200 && mInFlight.load(std::memory_order_acquire) > 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    if (mHooksInstalled.exchange(false, std::memory_order_acq_rel)) {
        try {
            CuriosContainerUnhoverHook::unhook();
            CuriosContainerHoverHook::unhook();
            CuriosContainerTickHook::unhook();
            CuriosContainerLeaveHook::unhook();
            CuriosContainerOpenHook::unhook();
        } catch (...) {
        }
    }
}

void InventoryBridge::reset() noexcept {
    std::lock_guard lock(mMutex);
    mActiveController = nullptr;
    mHoveredCollection.clear();
    mHoveredIndex = -1;
    mSnapshot     = {};
}

VanillaHoverSnapshot InventoryBridge::snapshot() const noexcept {
    std::lock_guard lock(mMutex);
    return mSnapshot;
}

void InventoryBridge::onControllerOpen(ContainerScreenController* ctrl) noexcept {
    if (mShutdown.load(std::memory_order_acquire) || !ctrl) return;
    {
        std::lock_guard lock(mMutex);
        mActiveController = ctrl;
        mHoveredCollection.clear();
        mHoveredIndex            = -1;
        mSnapshot                = {};
        mSnapshot.controllerOpen = true;
    }
    refreshState(*ctrl);
}

void InventoryBridge::onControllerLeave(ContainerScreenController* ctrl) noexcept {
    std::lock_guard lock(mMutex);
    if (mActiveController == ctrl) {
        mActiveController = nullptr;
        mHoveredCollection.clear();
        mHoveredIndex = -1;
        mSnapshot     = {};
    }
}

void InventoryBridge::onControllerTick(ContainerScreenController* ctrl) noexcept {
    if (mShutdown.load(std::memory_order_acquire) || !ctrl) return;
    {
        std::lock_guard lock(mMutex);
        if (mActiveController != ctrl) {
            mActiveController = ctrl;
        }
    }
    refreshState(*ctrl);
}

void InventoryBridge::onSlotHovered(
    ContainerScreenController* ctrl,
    std::string const&         collection,
    int                        index
) noexcept {
    if (mShutdown.load(std::memory_order_acquire) || !ctrl) return;
    {
        std::lock_guard lock(mMutex);
        mActiveController  = ctrl;
        mHoveredCollection = collection;
        mHoveredIndex      = index;
    }
    refreshState(*ctrl);
}

void InventoryBridge::onSlotUnhovered(
    ContainerScreenController* ctrl,
    std::string const&         collection,
    int                        index
) noexcept {
    std::lock_guard lock(mMutex);
    if (mActiveController != ctrl) return;
    if (mHoveredCollection == collection && mHoveredIndex == index) {
        mHoveredCollection.clear();
        mHoveredIndex             = -1;
        mSnapshot.hoveredInvSlot  = -1;
        mSnapshot.hoveredItemId.clear();
    }
}

void InventoryBridge::refreshState(ContainerScreenController& ctrl) noexcept {
    std::string hovCol;
    int         hovIdx = -1;
    {
        std::lock_guard lock(mMutex);
        hovCol = mHoveredCollection;
        hovIdx = mHoveredIndex;
    }

    VanillaHoverSnapshot next{};
    next.controllerOpen = true;

    try {
        auto const& cursorSlot = ContainerScreenController::mCursorSlotData();
        auto const& cursorItem = ctrl._getItemStack(cursorSlot.mCollectionName.get(), cursorSlot.mCollectionIndex);
        next.hasCursorItem     = !cursorItem.isNull() && cursorItem.mCount > 0;
    } catch (...) {
    }

    int invSlot = mapCollectionToPlayerInvSlot(hovCol, hovIdx);
    if (invSlot >= 0) {
        try {
            auto const& item = ctrl._getItemStack(hovCol, hovIdx);
            if (!item.isNull() && item.mCount > 0) {
                next.hoveredInvSlot = invSlot;
                next.hoveredItemId  = item.getTypeName();
            }
        } catch (...) {
        }
    }

    std::lock_guard lock(mMutex);
    if (mActiveController == &ctrl) {
        mSnapshot = std::move(next);
    }
}

} // namespace levicurios::client

#endif // LEVI_CURIOS_CLIENT
