#include "client/InventoryBridge.h"

#ifdef LEVI_CURIOS_CLIENT

#include "mod/Entry.h"
#include "net/Packets.h"
#include "mod/LLCompat.h"

#include <chrono>
#include <thread>
#include <utility>

#include "ll/api/memory/Hook.h"
#include "mc/client/gui/DirtyFlag.h"
#include "mc/client/gui/screens/controllers/ContainerScreenController.h"
#include "mc/client/gui/screens/controllers/CraftingScreenController.h"
#include "mc/world/containers/SlotData.h"
#include "mc/world/item/ItemStack.h"

using llcompat::raw;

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

bool readCursorItem(ContainerScreenController& ctrl, std::string& outId, int& outCount) noexcept {
    try {
        auto const& cursorSlot = ContainerScreenController::mCursorSlotData();
        auto const& cursorItem = ctrl._getItemStack(raw(cursorSlot.mCollectionName), cursorSlot.mCollectionIndex);
        if (!cursorItem.isNull() && cursorItem.mCount > 0) {
            outId    = cursorItem.getTypeName();
            outCount = static_cast<int>(cursorItem.mCount);
            return true;
        }
    } catch (...) {
    }
    outId.clear();
    outCount = 0;
    return false;
}

bool resolveCollectionForInvSlot(
    ContainerScreenController& ctrl,
    int                        invSlot,
    std::string_view           expectedItemId,
    std::string&               outCol,
    int&                       outIdx
) noexcept {
    if (invSlot < 0 || invSlot >= 36) return false;

    auto tryCandidate = [&](std::string const& col, int idx) -> bool {
        try {
            auto const& st = ctrl._getItemStack(col, idx);
            if (!st.isNull() && st.mCount > 0 && st.getTypeName() == expectedItemId) {
                outCol = col;
                outIdx = idx;
                return true;
            }
        } catch (...) {
        }
        return false;
    };

    if (invSlot < 9) {
        if (tryCandidate("hotbar_items", invSlot)) return true;
        if (tryCandidate("combined_hotbar_and_inventory_items", invSlot)) return true;
    } else {
        if (tryCandidate("inventory_items", invSlot - 9)) return true;
        if (tryCandidate("combined_hotbar_and_inventory_items", invSlot)) return true;
    }
    return false;
}

bool findEmptySlotForPlaceBack(ContainerScreenController& ctrl, std::string& outCol, int& outIdx) noexcept {
    auto tryRange = [&](std::string const& col, int count) -> bool {
        for (int i = 0; i < count; ++i) {
            try {
                auto const& st = ctrl._getItemStack(col, i);
                if (st.isNull() || st.mCount == 0) {
                    outCol = col;
                    outIdx = i;
                    return true;
                }
            } catch (...) {
            }
        }
        return false;
    };
    if (tryRange("inventory_items", 27)) return true;
    if (tryRange("hotbar_items", 9)) return true;
    if (tryRange("combined_hotbar_and_inventory_items", 36)) return true;
    return false;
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
    bool      mutated = InventoryBridge::instance().onControllerTickBefore(this);
    auto      res     = origin();
    InventoryBridge::instance().onControllerTickAfter(this);
    if (mutated) {
        res = static_cast<::ui::DirtyFlag>(static_cast<uint>(res) | static_cast<uint>(::ui::DirtyFlag::UpdateBinds));
    }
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

LL_TYPE_INSTANCE_HOOK(
    CuriosContainerTakePlaceHook,
    ll::memory::HookPriority::Normal,
    ContainerScreenController,
    &ContainerScreenController::$_handleTakePlace,
    int,
    ::std::string const& collectionName,
    int                  collectionIndex,
    bool                 allItems
) {
    HookGuard guard;
    InventoryBridge::instance().onBeforeTakePlace(this, collectionName, collectionIndex);
    int res = origin(collectionName, collectionIndex, allItems);
    InventoryBridge::instance().onAfterTakePlace(this, collectionName, collectionIndex);
    return res;
}

LL_TYPE_INSTANCE_HOOK(
    CuriosContainerVisualItemHook,
    ll::memory::HookPriority::Normal,
    ContainerScreenController,
    &ContainerScreenController::_getVisualItemStack,
    ::ItemStackBase const&,
    ::std::string const& collectionName,
    int                  collectionIndex
) {
    HookGuard guard;
    if (InventoryBridge::instance().shouldHideVisualSlot(this, collectionName, collectionIndex)) {
        return ::ItemStack::EMPTY_ITEM();
    }
    return origin(collectionName, collectionIndex);
}

LL_TYPE_INSTANCE_HOOK(
    CuriosCraftingVisualItemHook,
    ll::memory::HookPriority::Normal,
    CraftingScreenController,
    &CraftingScreenController::$_getVisualItemStackImpl,
    ::ItemStackBase const&,
    ::std::string const& collectionName,
    int                  collectionIndex
) {
    HookGuard guard;
    if (InventoryBridge::instance().shouldHideVisualSlot(this, collectionName, collectionIndex)) {
        return ::ItemStack::EMPTY_ITEM();
    }
    return origin(collectionName, collectionIndex);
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
        ok = (CuriosContainerTakePlaceHook::hook() == 0) && ok;
        ok = (CuriosContainerVisualItemHook::hook() == 0) && ok;
        ok = (CuriosCraftingVisualItemHook::hook() == 0) && ok;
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
            CuriosCraftingVisualItemHook::unhook();
            CuriosContainerVisualItemHook::unhook();
            CuriosContainerTakePlaceHook::unhook();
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
    mCursorOriginCollection.clear();
    mCursorOriginIndex   = -1;
    mCursorOriginInvSlot = -1;
    mPreTakeHadCursor    = false;
    mSnapshot            = {};
    mPendingEquip.reset();
    mPendingPickUp.reset();
    mHiddenVisualInvSlot.store(-1, std::memory_order_release);
    mHiddenVisualTicks.store(0, std::memory_order_release);
    mPendingVisualRefresh.store(false, std::memory_order_release);
}

VanillaHoverSnapshot InventoryBridge::snapshot() const noexcept {
    std::lock_guard lock(mMutex);
    return mSnapshot;
}

bool InventoryBridge::queuePlaceAndEquip(std::string slotType, std::uint32_t slotIndex) noexcept {
    std::lock_guard lock(mMutex);
    if (!mActiveController || !mSnapshot.hasCursorItem) return false;
    if (mPendingEquip.has_value()) return false;

    PendingPlaceAndEquip op;
    op.originCollection = mCursorOriginCollection;
    op.originIndex      = mCursorOriginIndex;
    op.originInvSlot    = mCursorOriginInvSlot;
    op.targetSlotType   = std::move(slotType);
    op.targetSlotIndex  = slotIndex;
    mPendingEquip       = std::move(op);
    return true;
}

void InventoryBridge::queuePickUpFromInvSlot(int invSlot, std::string itemId) noexcept {
    if (invSlot < 0 || itemId.empty()) return;
    std::lock_guard lock(mMutex);
    if (!mActiveController) return;
    mPendingPickUp = PendingPickUp{invSlot, std::move(itemId), 20};
    mHiddenVisualInvSlot.store(invSlot, std::memory_order_release);
    mHiddenVisualTicks.store(8, std::memory_order_release);
    mHiddenVisualHits.store(0, std::memory_order_release);
}

void InventoryBridge::clearHiddenVisualSlot() noexcept {
    if (mHiddenVisualInvSlot.load(std::memory_order_acquire) >= 0) {
        // Keep the visual-only mask for 2 ticks so the accompanying InventoryContentPacket
        // has landed in ContainerModel before the slot becomes visible again.
        int cur = mHiddenVisualTicks.load(std::memory_order_acquire);
        if (cur > 2) {
            mHiddenVisualTicks.store(2, std::memory_order_release);
        }
    }
}

bool InventoryBridge::shouldHideVisualSlot(
    ContainerScreenController const* ctrl,
    std::string const&               collection,
    int                              index
) const noexcept {
    int hidden = mHiddenVisualInvSlot.load(std::memory_order_acquire);
    if (hidden < 0 || mShutdown.load(std::memory_order_acquire) || !ctrl) return false;
    if (mapCollectionToPlayerInvSlot(collection, index) == hidden) {
        mHiddenVisualHits.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    return false;
}

void InventoryBridge::onControllerOpen(ContainerScreenController* ctrl) noexcept {
    if (mShutdown.load(std::memory_order_acquire) || !ctrl) return;
    {
        std::lock_guard lock(mMutex);
        mActiveController = ctrl;
        mHoveredCollection.clear();
        mHoveredIndex = -1;
        mCursorOriginCollection.clear();
        mCursorOriginIndex   = -1;
        mCursorOriginInvSlot = -1;
        mPendingEquip.reset();
        mPendingPickUp.reset();
        mHiddenVisualInvSlot.store(-1, std::memory_order_release);
        mHiddenVisualTicks.store(0, std::memory_order_release);
        mPendingVisualRefresh.store(false, std::memory_order_release);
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
        mCursorOriginCollection.clear();
        mCursorOriginIndex   = -1;
        mCursorOriginInvSlot = -1;
        mPendingEquip.reset();
        mPendingPickUp.reset();
        mHiddenVisualInvSlot.store(-1, std::memory_order_release);
        mHiddenVisualTicks.store(0, std::memory_order_release);
        mPendingVisualRefresh.store(false, std::memory_order_release);
        mSnapshot = {};
    }
}

bool InventoryBridge::onControllerTickBefore(ContainerScreenController* ctrl) noexcept {
    if (mShutdown.load(std::memory_order_acquire) || !ctrl) return false;
    {
        std::lock_guard lock(mMutex);
        if (mActiveController != ctrl) {
            mActiveController = ctrl;
        }
    }
    return processPendingActions(*ctrl);
}

void InventoryBridge::onControllerTickAfter(ContainerScreenController* ctrl) noexcept {
    if (mShutdown.load(std::memory_order_acquire) || !ctrl) return;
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
        mHoveredIndex            = -1;
        mSnapshot.hoveredInvSlot = -1;
        mSnapshot.hoveredItemId.clear();
    }
}

void InventoryBridge::onBeforeTakePlace(
    ContainerScreenController* ctrl,
    std::string const&         collection,
    int                        index
) noexcept {
    if (mShutdown.load(std::memory_order_acquire) || !ctrl) return;
    std::string id;
    int         cnt       = 0;
    bool        hadCursor = readCursorItem(*ctrl, id, cnt);
    std::lock_guard lock(mMutex);
    mActiveController = ctrl;
    mPreTakeHadCursor = hadCursor;
    (void)collection;
    (void)index;
}

void InventoryBridge::onAfterTakePlace(
    ContainerScreenController* ctrl,
    std::string const&         collection,
    int                        index
) noexcept {
    if (mShutdown.load(std::memory_order_acquire) || !ctrl) return;
    std::string id;
    int         cnt       = 0;
    bool        nowCursor = readCursorItem(*ctrl, id, cnt);
    int         invSlot   = mapCollectionToPlayerInvSlot(collection, index);

    {
        std::lock_guard lock(mMutex);
        if (!nowCursor) {
            mCursorOriginCollection.clear();
            mCursorOriginIndex   = -1;
            mCursorOriginInvSlot = -1;
        } else if ((!mPreTakeHadCursor || mCursorOriginInvSlot < 0) && invSlot >= 0) {
            mCursorOriginCollection = collection;
            mCursorOriginIndex      = index;
            mCursorOriginInvSlot    = invSlot;
        }
    }
    refreshState(*ctrl);
}

namespace {

void markControllerBindsDirty(ContainerScreenController& ctrl) noexcept {
    ctrl.mNeedsUpdatedBinds = true;
    ctrl.mDirty = static_cast<::ui::DirtyFlag>(static_cast<uint>(ctrl.mDirty) | static_cast<uint>(::ui::DirtyFlag::UpdateBinds));
}

} // namespace

bool InventoryBridge::processPendingActions(ContainerScreenController& ctrl) noexcept {
    bool mutated = false;

    // Auto-expire visual-only slot mask after a short bound so no slot can ever remain hidden on failure.
    if (int hidden = mHiddenVisualInvSlot.load(std::memory_order_acquire); hidden >= 0) {
        int left = mHiddenVisualTicks.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (left <= 0) {
            int hits = mHiddenVisualHits.exchange(0, std::memory_order_acq_rel);
            mHiddenVisualInvSlot.store(-1, std::memory_order_release);
            mHiddenVisualTicks.store(0, std::memory_order_release);
            mPendingVisualRefresh.store(true, std::memory_order_release);
            if (hits == 0) {
                LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                    "InventoryBridge: visual slot mask for invSlot={} expired with 0 visual getter hits",
                    hidden
                );
            }
        }
    }
    if (mPendingVisualRefresh.exchange(false, std::memory_order_acq_rel)) {
        markControllerBindsDirty(ctrl);
        mutated = true;
    }

    // 1. Pending equip from vanilla cursor:
    //    Tick 0: place held item back using vanilla's canonical _handleTakePlace (never mutate ContainerModel directly)
    //    Tick 1: send equip_inv after the vanilla ItemStackRequest(Place) has been dispatched, preventing server races.
    std::optional<PendingPlaceAndEquip> equipOp;
    {
        std::lock_guard lock(mMutex);
        if (mPendingEquip.has_value()) {
            equipOp = *mPendingEquip;
        }
    }

    if (equipOp.has_value()) {
        if (!equipOp->placed) {
            std::string placeCol = equipOp->originCollection;
            int         placeIdx = equipOp->originIndex;
            int         placeInv = equipOp->originInvSlot;

            bool canUseOrigin = false;
            if (!placeCol.empty() && placeIdx >= 0 && placeInv >= 0) {
                try {
                    auto const& st = ctrl._getItemStack(placeCol, placeIdx);
                    if (st.isNull() || st.mCount == 0) {
                        canUseOrigin = true;
                    }
                } catch (...) {
                }
            }
            if (!canUseOrigin) {
                if (findEmptySlotForPlaceBack(ctrl, placeCol, placeIdx)) {
                    placeInv = mapCollectionToPlayerInvSlot(placeCol, placeIdx);
                } else {
                    placeInv = -1;
                }
            }

            if (placeInv < 0) {
                LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                    "InventoryBridge: no empty slot to place cursor item for equip"
                );
                std::lock_guard lock(mMutex);
                mPendingEquip.reset();
                return false;
            }

            std::string preId;
            int         preCnt = 0;
            readCursorItem(ctrl, preId, preCnt);
            if (preCnt <= 1) {
                // Visual-only mask on the destination slot while Place -> equip_inv completes,
                // leaving ContainerModel and ItemStackRequest simulation completely untouched.
                mHiddenVisualInvSlot.store(placeInv, std::memory_order_release);
                mHiddenVisualTicks.store(8, std::memory_order_release);
                mHiddenVisualHits.store(0, std::memory_order_release);
            }

            try {
                ctrl._handleTakePlace(placeCol, placeIdx, true);
                std::string remId;
                int         remCnt = 0;
                if (readCursorItem(ctrl, remId, remCnt)) {
                    ctrl._handlePlaceAll(placeCol, placeIdx);
                }
                markControllerBindsDirty(ctrl);
                mutated = true;
            } catch (...) {
            }

            {
                std::lock_guard lock(mMutex);
                mCursorOriginCollection.clear();
                mCursorOriginIndex   = -1;
                mCursorOriginInvSlot = -1;
                if (mPendingEquip.has_value()) {
                    mPendingEquip->placed          = true;
                    mPendingEquip->waitTicks       = 0;
                    mPendingEquip->resolvedInvSlot = placeInv;
                }
            }
            return mutated;
        }

        // Wait 1 tick so the vanilla Place ItemStackRequest arrives at the server before equip_inv.
        if (equipOp->waitTicks > 0) {
            std::lock_guard lock(mMutex);
            if (mPendingEquip.has_value()) {
                --mPendingEquip->waitTicks;
            }
            return false;
        }

        int           placeInv  = equipOp->resolvedInvSlot;
        std::string   slotType  = equipOp->targetSlotType;
        std::uint32_t slotIndex = equipOp->targetSlotIndex;
        {
            std::lock_guard lock(mMutex);
            mPendingEquip.reset();
        }
        if (placeInv >= 0) {
            net::sendActionToServer({
                {"action",        "equip_inv"                  },
                {"invSlot",       placeInv                     },
                {"slotType",      slotType                     },
                {"slotIndex",     static_cast<int>(slotIndex)  },
                {"quiet",         true                         },
                {"pickUpSwapped", true                         },
            });
        }
        return false;
    }

    // 2. Pending pick-up onto vanilla cursor after server unequip / swap
    std::optional<PendingPickUp> pickOp;
    {
        std::lock_guard lock(mMutex);
        if (mPendingPickUp.has_value()) {
            pickOp = *mPendingPickUp;
        }
    }
    if (pickOp.has_value()) {
        std::string curId;
        int         curCnt = 0;
        if (readCursorItem(ctrl, curId, curCnt)) {
            std::lock_guard lock(mMutex);
            mPendingPickUp.reset();
            return false;
        }

        std::string col;
        int         idx = -1;
        if (resolveCollectionForInvSlot(ctrl, pickOp->invSlot, pickOp->itemId, col, idx)) {
            bool picked = false;
            try {
                // Use vanilla's canonical click handler _handleTakePlace so selected slot state and
                // inventory_selected_icon_button bindings update identically to a real slot click.
                ctrl._handleTakePlace(col, idx, true);
                picked = readCursorItem(ctrl, curId, curCnt);
                if (!picked) {
                    ctrl._handleTakeAll(col, idx);
                    picked = readCursorItem(ctrl, curId, curCnt);
                }
                markControllerBindsDirty(ctrl);
                mutated = true;
            } catch (...) {
            }

            clearHiddenVisualSlot();
            if (mPendingVisualRefresh.exchange(false, std::memory_order_acq_rel)) {
                markControllerBindsDirty(ctrl);
                mutated = true;
            }

            if (!picked) {
                LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                    "InventoryBridge: failed to pick up unequipped item '{}' from {}[{}] (invSlot={})",
                    pickOp->itemId,
                    col,
                    idx,
                    pickOp->invSlot
                );
            }

            std::lock_guard lock(mMutex);
            if (picked) {
                mCursorOriginCollection = col;
                mCursorOriginIndex      = idx;
                mCursorOriginInvSlot    = pickOp->invSlot;
            }
            mPendingPickUp.reset();
        } else {
            bool expired = false;
            {
                std::lock_guard lock(mMutex);
                if (mPendingPickUp.has_value()) {
                    if (--mPendingPickUp->ticksLeft <= 0) {
                        mPendingPickUp.reset();
                        expired = true;
                    }
                }
            }
            if (expired) {
                LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                    "InventoryBridge: timed out waiting for '{}' in invSlot={}",
                    pickOp->itemId,
                    pickOp->invSlot
                );
            }
        }
    }

    return mutated;
}

void InventoryBridge::refreshState(ContainerScreenController& ctrl) noexcept {
    std::string hovCol;
    int         hovIdx  = -1;
    bool        prevHas = false;
    {
        std::lock_guard lock(mMutex);
        hovCol  = mHoveredCollection;
        hovIdx  = mHoveredIndex;
        prevHas = mSnapshot.hasCursorItem;
    }

    VanillaHoverSnapshot next{};
    next.controllerOpen = true;
    next.hasCursorItem  = readCursorItem(ctrl, next.cursorItemId, next.cursorCount);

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
        if (!next.hasCursorItem) {
            mCursorOriginCollection.clear();
            mCursorOriginIndex   = -1;
            mCursorOriginInvSlot = -1;
        } else if (!prevHas && mCursorOriginInvSlot < 0 && invSlot >= 0) {
            mCursorOriginCollection = hovCol;
            mCursorOriginIndex      = hovIdx;
            mCursorOriginInvSlot    = invSlot;
        }
        next.cursorOriginInvSlot = mCursorOriginInvSlot;
        mSnapshot                = std::move(next);
    }
}

} // namespace levicurios::client

#endif // LEVI_CURIOS_CLIENT
