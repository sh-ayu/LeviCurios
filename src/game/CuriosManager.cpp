#include "game/CuriosManager.h"

#include "core/JsonUtil.h"
#include "mod/Entry.h"
#include "net/Packets.h"
#include "mod/LLCompat.h"

#include <algorithm>
#include <exception>
#include <format>
#include <vector>

#include "ll/api/form/SimpleForm.h"
#include "ll/api/service/Bedrock.h"
#include "mc/deps/nbt/CompoundTag.h"
#include "mc/deps/nbt/Tag.h"
#include "mc/world/PlayerUIContainer.h"
#include "mc/world/actor/player/Inventory.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/actor/player/PlayerUISlot.h"
#include "mc/world/containers/managers/models/ContainerManagerModel.h"
#include "mc/world/item/ItemStack.h"
#include "mc/world/item/SaveContext.h"
#include "mc/world/item/SaveContextFactory.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/Spawner.h"

using llcompat::raw;

namespace levicurios::game {

namespace {

std::string slotLabelFor(core::CuriosRegistry const& reg, core::CuriosConfig const& cfg, std::string_view slotType, std::uint32_t index) {
    for (auto const& s : reg.resolveActiveSlots(cfg)) {
        if (s.slotType == slotType && s.index == index) {
            return s.labelJa;
        }
    }
    return core::CuriosRegistry::makeSlotKey(slotType, index);
}

int findEmptyPlayerInvSlot(::Player& player) {
    auto& inv  = player.getInventory();
    int   size = std::min(inv.getContainerSize(), 36);
    // Prefer main inventory (9..35) first so hotbar isn't cluttered, then hotbar (0..8)
    for (int i = 9; i < size; ++i) {
        if (inv.getItem(i).isNull()) return i;
    }
    for (int i = 0; i < std::min(size, 9); ++i) {
        if (inv.getItem(i).isNull()) return i;
    }
    return -1;
}

void flushInventoryAndContainer(::Player& player) {
    player.sendInventory(false);
    if (auto cm = player.mContainerManager.get()) {
        cm->broadcastChanges();
    }
}

} // namespace

CuriosManager& CuriosManager::instance() {
    static CuriosManager inst;
    return inst;
}

void CuriosManager::init(std::filesystem::path const& dataDir, core::CuriosConfig const& cfg) {
    std::lock_guard lock(mMutex);
    mDataDir       = dataDir;
    mConfig        = cfg;
    mStore         = std::make_unique<core::PlayerStore>(dataDir);
    mActiveWorldId = "default";
    mServerTick    = 0;
    mStates.clear();
}

void CuriosManager::shutdown() {
    saveAllDirty();
    {
        std::lock_guard lock(mMutex);
        mStates.clear();
        mStore.reset();
    }
    mRegistry.clear();
}

core::CuriosConfig CuriosManager::configSnapshot() const {
    std::lock_guard lock(mMutex);
    return mConfig;
}

bool CuriosManager::reloadConfig() {
    std::filesystem::path cfgPath;
    {
        std::lock_guard lock(mMutex);
        if (mDataDir.empty()) return false;
        cfgPath = mDataDir / "config.json";
    }
    try {
        std::vector<std::string> warnings;
        auto                     loaded = core::CuriosConfig::loadOrCreate(cfgPath, &warnings);
        auto&                    logger = LeviCuriosMod::getInstance().getSelf().getLogger();
        for (auto const& w : warnings) {
            logger.warn("config.json (reload): {}", w);
        }
        {
            std::lock_guard lock(mMutex);
            mConfig = std::move(loaded);
        }
        syncAllOnlinePlayers();
        return true;
    } catch (std::exception const& e) {
        LeviCuriosMod::getInstance().getSelf().getLogger().warn("Failed to reload config.json: {}", e.what());
        return false;
    } catch (...) {
        LeviCuriosMod::getInstance().getSelf().getLogger().warn("Failed to reload config.json (unknown error)");
        return false;
    }
}

std::string CuriosManager::serializeStack(::ItemStack const& stack) {
    if (stack.isNull()) return {};
    ::ItemStack single = stack.clone();
    single.set(1);
    auto ctx = ::SaveContextFactory::createCloneSaveContext();
    if (!ctx) return {};
    auto tag = single.save(*ctx);
    if (!tag) return {};
    return tag->toSnbt(::SnbtFormat::Minimize, 0);
}

::ItemStack CuriosManager::deserializeStack(std::string_view itemId, std::string_view snbt) {
    if (!snbt.empty()) {
        if (auto parsed = ::CompoundTag::fromSnbt(snbt)) {
            auto st = ::ItemStack::fromTag(*parsed);
            if (!st.isNull()) {
                if (st.mCount <= 0) st.set(1);
                return st;
            }
        }
    }
    ::ItemStack fallback;
    if (!itemId.empty()) {
        fallback.reinit(itemId, 1, 0);
    }
    return fallback;
}

bool CuriosManager::giveStackToPlayer(::Player& player, ::ItemStack const& stack) {
    if (stack.isNull()) return false;
    ::ItemStack copy = stack.clone();
    if (player.addAndRefresh(copy)) {
        return true;
    }
    if (auto level = ll::service::getLevel()) {
        level->getSpawner().spawnItem(player.getDimensionBlockSource(), copy, &player, player.getPosition(), 0);
        return true;
    }
    return false;
}

std::string CuriosManager::detectCurrentWorldId() const {
    if (auto level = ll::service::getLevel()) {
        auto id = level->getLevelId();
        if (!id.empty()) return core::PlayerStore::sanitizeId(id, "default");
    }
    return "default";
}

void CuriosManager::ensureWorldContext() {
    auto worldId = detectCurrentWorldId();
    std::lock_guard lock(mMutex);
    if (worldId == mActiveWorldId) return;

    if (mStore) {
        for (auto& [uuid, st] : mStates) {
            if (st.dirty) {
                mStore->save(mActiveWorldId, uuid, st.loadout);
                st.dirty = false;
            }
        }
    }
    mStates.clear();
    mActiveWorldId = std::move(worldId);
}

PlayerRuntimeState& CuriosManager::getOrLoadLocked(::Player const& player) {
    auto uuid = player.getUuid().asString();
    auto it   = mStates.find(uuid);
    if (it != mStates.end()) return it->second;

    PlayerRuntimeState state{};
    if (mStore) {
        state.loadout = mStore->load(mActiveWorldId, uuid);
    }
    auto [inserted, _] = mStates.emplace(std::move(uuid), std::move(state));
    return inserted->second;
}

void CuriosManager::savePlayerLocked(std::string const& uuid, PlayerRuntimeState& state) {
    if (!mStore) return;
    if (mStore->save(mActiveWorldId, uuid, state.loadout)) {
        state.dirty = false;
    }
}

void CuriosManager::loadPlayer(::Player const& player) {
    ensureWorldContext();
    {
        std::lock_guard lock(mMutex);
        (void)getOrLoadLocked(player);
    }
    syncPlayerState(player, false);
}

void CuriosManager::saveAndUnload(::Player const& player) {
    auto uuid = player.getUuid().asString();
    std::lock_guard lock(mMutex);
    auto it = mStates.find(uuid);
    if (it == mStates.end()) return;
    if (mStore && it->second.dirty) {
        mStore->save(mActiveWorldId, uuid, it->second.loadout);
    }
    mStates.erase(it);
}

void CuriosManager::saveAllDirty() {
    std::lock_guard lock(mMutex);
    if (!mStore) return;
    for (auto& [uuid, st] : mStates) {
        if (st.dirty) {
            mStore->save(mActiveWorldId, uuid, st.loadout);
            st.dirty = false;
        }
    }
}

void CuriosManager::tickServer() {
    ensureWorldContext();
    ++mServerTick;
    if ((mServerTick % 600) == 0) {
        saveAllDirty();
    }

    auto level = ll::service::getLevel();
    if (!level) return;

    // Fast path: check whether any registered item defines an onTick callback.
    auto items = mRegistry.allItemsSnapshot();
    std::unordered_map<std::string, core::RegisteredItem> tickable;
    for (auto& it : items) {
        if (it.onTick) {
            tickable.emplace(it.itemId, std::move(it));
        }
    }
    if (tickable.empty()) return;

    struct PendingTick {
        ::Player*            player;
        std::string          slotType;
        std::uint32_t        index;
        std::string          itemId;
        std::string          snbt;
        bool                 enabled;
        core::RegisteredItem def;
    };
    std::vector<PendingTick> batch;

    level->forEachPlayer([&](::Player& player) {
        std::lock_guard lock(mMutex);
        auto&           st = getOrLoadLocked(player);
        for (auto const& [rawKey, rec] : st.loadout.rawSlots()) {
            auto defIt = tickable.find(rec.itemId);
            if (defIt == tickable.end()) continue;
            auto parsed = core::CuriosRegistry::parseSlotKey(rawKey);
            if (!parsed) continue;
            batch.push_back(PendingTick{
                &player,
                parsed->first,
                parsed->second,
                rec.itemId,
                rec.snbt,
                rec.enabled,
                defIt->second,
            });
        }
        return true;
    });

    if (batch.empty()) return;

    core::CuriosRegistry::CallbackScope scope(mRegistry);
    for (auto const& entry : batch) {
        auto              stack = deserializeStack(entry.itemId, entry.snbt);
        LeviCuriosSlotRef ref{entry.slotType.c_str(), entry.index};
        entry.def.onTick(entry.def.userData, entry.player, &ref, &stack, entry.enabled);
    }
}

bool CuriosManager::hasEquipped(::Player const& player, std::string_view itemId, bool requireEnabled) {
    ensureWorldContext();
    if (!mRegistry.isItemRegistered(itemId)) return false;
    std::lock_guard lock(mMutex);
    auto&           st = getOrLoadLocked(player);
    return st.loadout.hasEquipped(itemId, requireEnabled);
}

bool CuriosManager::hasEquippedInSlot(
    ::Player const&  player,
    std::string_view slotType,
    std::uint32_t    index,
    std::string_view itemId,
    bool             requireEnabled
) {
    ensureWorldContext();
    if (!mRegistry.isItemRegistered(itemId)) return false;
    std::lock_guard lock(mMutex);
    auto&           st = getOrLoadLocked(player);
    return st.loadout.hasEquippedInSlot(slotType, index, itemId, requireEnabled);
}

std::uint32_t CuriosManager::countEquipped(::Player const& player) {
    ensureWorldContext();
    std::lock_guard lock(mMutex);
    auto&           st = getOrLoadLocked(player);
    return st.loadout.countActiveEquipped(mRegistry, mConfig);
}

std::uint32_t CuriosManager::getSlotCount(std::string_view slotType) const {
    auto cfg = configSnapshot();
    return mRegistry.getSlotCount(slotType, cfg);
}

bool CuriosManager::hasCompanionClient(::Player const& player) {
    ensureWorldContext();
    std::lock_guard lock(mMutex);
    auto&           st = getOrLoadLocked(player);
    return st.hasCompanionClient;
}

void CuriosManager::forEachEquipped(::Player const& player, LeviCuriosEquipVisitor visitor, void* userData) {
    if (!visitor) return;
    ensureWorldContext();

    struct Entry {
        std::string   slotType;
        std::uint32_t index;
        std::string   itemId;
        std::string   snbt;
        bool          enabled;
    };
    std::vector<Entry> snapshot;
    {
        std::lock_guard lock(mMutex);
        auto&           st    = getOrLoadLocked(player);
        auto            slots = mRegistry.resolveActiveSlots(mConfig);
        for (auto const& s : slots) {
            if (auto const* rec = st.loadout.get(s.slotType, s.index)) {
                if (!mRegistry.isItemRegistered(rec->itemId)) continue;
                snapshot.push_back(Entry{s.slotType, s.index, rec->itemId, rec->snbt, rec->enabled});
            }
        }
    }

    for (auto const& e : snapshot) {
        auto                   stack = deserializeStack(e.itemId, e.snbt);
        LeviCuriosEquippedView view{
            e.slotType.c_str(),
            e.index,
            e.itemId.c_str(),
            e.enabled,
            &stack,
        };
        if (!visitor(userData, &view)) break;
    }
}

bool CuriosManager::equipStack(
    ::Player&          player,
    ::ItemStack const& stack,
    std::string_view   preferredSlotType,
    std::int32_t       preferredIndex,
    ::ItemStack*       outSwapped
) {
    if (stack.isNull()) return false;
    ensureWorldContext();

    auto itemId = stack.getTypeName();
    auto def    = mRegistry.findItem(itemId);
    if (!def) return false;

    auto snbt = serializeStack(stack);
    auto cfg  = configSnapshot();

    // Determine target slot and check canUnequip / canEquip callbacks outside the main lock.
    std::string                     targetType;
    std::uint32_t                   targetIndex{0};
    std::optional<core::EquippedRecord> existingAtTarget;
    {
        std::lock_guard lock(mMutex);
        auto&           st = getOrLoadLocked(player);

        if (!preferredSlotType.empty() && preferredIndex >= 0) {
            auto idx = static_cast<std::uint32_t>(preferredIndex);
            if (!mRegistry.canItemEquipInSlot(itemId, preferredSlotType, idx, cfg)) return false;
            if (!def->allowDuplicate) {
                if (auto ex = st.loadout.findEquipped(itemId)) {
                    if (ex->first != preferredSlotType || ex->second != idx) return false;
                }
            }
            if (auto const* cur = st.loadout.get(preferredSlotType, idx)) {
                if (!mRegistry.isItemRegistered(cur->itemId)) return false;
                existingAtTarget = *cur;
            }
            targetType  = std::string(preferredSlotType);
            targetIndex = idx;
        } else {
            // Simulate equipAuto target selection so we can validate canEquip/canUnequip before mutating.
            core::PlayerLoadout probe = st.loadout;
            auto                res   = probe.equipAuto(itemId, snbt, mRegistry, cfg);
            if (!res.equipped) return false;
            targetType       = res.slotType;
            targetIndex      = res.index;
            existingAtTarget = res.swappedOut;
        }
    }

    auto singleNew = stack.clone();
    singleNew.set(1);

    std::optional<core::RegisteredItem> swappedDef;
    ::ItemStack                         swappedStack;
    if (existingAtTarget.has_value()) {
        swappedDef   = mRegistry.findItem(existingAtTarget->itemId);
        swappedStack = deserializeStack(existingAtTarget->itemId, existingAtTarget->snbt);
        if (swappedDef && swappedDef->canUnequip) {
            core::CuriosRegistry::CallbackScope scope(mRegistry);
            LeviCuriosSlotRef                   ref{targetType.c_str(), targetIndex};
            if (!swappedDef->canUnequip(swappedDef->userData, &player, &ref, &swappedStack)) {
                return false;
            }
        }
    }

    if (def->canEquip) {
        core::CuriosRegistry::CallbackScope scope(mRegistry);
        LeviCuriosSlotRef                   ref{targetType.c_str(), targetIndex};
        if (!def->canEquip(def->userData, &player, &ref, &singleNew)) {
            return false;
        }
    }

    // Commit mutation under lock.
    core::EquipOpResult committed;
    {
        std::lock_guard lock(mMutex);
        auto&           st = getOrLoadLocked(player);
        committed          = st.loadout.equipInto(targetType, targetIndex, itemId, snbt, mRegistry, mConfig);
        if (!committed.equipped) return false;
        st.dirty = true;
        savePlayerLocked(player.getUuid().asString(), st);
    }

    if (committed.swappedOut.has_value()) {
        swappedStack = deserializeStack(committed.swappedOut->itemId, committed.swappedOut->snbt);
        if (outSwapped) {
            *outSwapped = swappedStack.clone();
        }
        if (swappedDef && swappedDef->onUnequip) {
            core::CuriosRegistry::CallbackScope scope(mRegistry);
            LeviCuriosSlotRef                   ref{committed.slotType.c_str(), committed.index};
            swappedDef->onUnequip(swappedDef->userData, &player, &ref, &swappedStack);
        }
    } else if (outSwapped) {
        *outSwapped = ::ItemStack::EMPTY_ITEM();
    }

    if (def->onEquip) {
        core::CuriosRegistry::CallbackScope scope(mRegistry);
        LeviCuriosSlotRef                   ref{committed.slotType.c_str(), committed.index};
        def->onEquip(def->userData, &player, &ref, &singleNew);
    }

    syncPlayerState(player, true);
    return true;
}

bool CuriosManager::equipFromSelectedHand(::Player& player) {
    auto const& held = player.getSelectedItem();
    if (held.isNull()) return false;

    auto def = mRegistry.findItem(held.getTypeName());
    if (!def) return false;

    ::ItemStack swapped;
    if (!equipStack(player, held, {}, -1, &swapped)) return false;

    if (held.mCount > 1) {
        ::ItemStack remaining = held.clone();
        remaining.remove(1);
        player.setSelectedItem(remaining);
        if (!swapped.isNull()) {
            giveStackToPlayer(player, swapped);
        }
    } else if (!swapped.isNull()) {
        swapped.serverInitNetId();
        player.setSelectedItem(swapped);
    } else {
        player.setSelectedItem(::ItemStack::EMPTY_ITEM());
    }
    flushInventoryAndContainer(player);

    // Re-sync after inventory mutation so bagItems reflects updated inventory immediately.
    syncPlayerState(player, true);

    player.sendMessage(std::format("§a[LeviCurios] §f{}§7 を装備しました。", def->displayName));
    return true;
}

bool CuriosManager::equipFromInventorySlot(
    ::Player&        player,
    int              invSlot,
    std::string_view targetSlot,
    std::int32_t     targetIndex,
    bool             onlyIfEmpty,
    bool             quiet,
    bool             pickUpSwapped
) {
    auto& inv  = player.getInventory();
    int   size = inv.getContainerSize();
    if (invSlot < 0 || invSlot >= size) return false;

    bool        fromCursor = false;
    ::ItemStack stack      = inv.getItem(invSlot).clone();
    if (stack.isNull()) {
        // Fallback if client's Place request is still in flight and item sits in PlayerUI cursor slot.
        auto const& uiCur = raw(player.mPlayerUIContainer).getItem(static_cast<int>(::PlayerUISlot::CursorSelected));
        if (!uiCur.isNull() && uiCur.mCount > 0) {
            stack      = uiCur.clone();
            fromCursor = true;
        } else {
            return false;
        }
    }

    auto def = mRegistry.findItem(stack.getTypeName());
    if (!def) return false;

    std::string  resolvedSlot(targetSlot);
    std::int32_t resolvedIndex = targetIndex;

    if (onlyIfEmpty && resolvedSlot.empty()) {
        ensureWorldContext();
        auto            cfg = configSnapshot();
        std::lock_guard lock(mMutex);
        auto&           st = getOrLoadLocked(player);
        if (!def->allowDuplicate && st.loadout.findEquipped(def->itemId).has_value()) {
            return false;
        }
        bool foundEmpty = false;
        for (auto const& stName : def->compatibleSlots) {
            auto count = mRegistry.getSlotCount(stName, cfg);
            for (std::uint32_t i = 0; i < count; ++i) {
                if (st.loadout.get(stName, i) == nullptr) {
                    resolvedSlot  = stName;
                    resolvedIndex = static_cast<std::int32_t>(i);
                    foundEmpty    = true;
                    break;
                }
            }
            if (foundEmpty) break;
        }
        if (!foundEmpty) return false;
    }

    ::ItemStack swapped;
    if (!equipStack(player, stack, resolvedSlot, resolvedIndex, &swapped)) {
        flushInventoryAndContainer(player);
        return false;
    }

    int         pickUpSlot = -1;
    std::string pickUpId;

    if (fromCursor) {
        if (stack.mCount > 1) {
            ::ItemStack remaining = stack.clone();
            remaining.remove(1);
            player.setPlayerUIItem(::PlayerUISlot::CursorSelected, remaining, true);
        } else {
            player.setPlayerUIItem(::PlayerUISlot::CursorSelected, ::ItemStack::EMPTY_ITEM(), true);
        }
        if (!swapped.isNull()) {
            swapped.serverInitNetId();
            int dstSlot = inv.getItem(invSlot).isNull() ? invSlot : findEmptyPlayerInvSlot(player);
            if (dstSlot >= 0) {
                inv.setItemWithForceBalance(dstSlot, swapped, true);
                if (pickUpSwapped) {
                    pickUpSlot = dstSlot;
                    pickUpId   = swapped.getTypeName();
                }
            } else {
                giveStackToPlayer(player, swapped);
            }
        }
    } else if (stack.mCount > 1) {
        inv.removeItem(invSlot, 1);
        if (!swapped.isNull()) {
            swapped.serverInitNetId();
            int emptySlot = findEmptyPlayerInvSlot(player);
            if (emptySlot >= 0) {
                inv.setItemWithForceBalance(emptySlot, swapped, true);
                if (pickUpSwapped) {
                    pickUpSlot = emptySlot;
                    pickUpId   = swapped.getTypeName();
                }
            } else {
                giveStackToPlayer(player, swapped);
            }
        }
    } else if (!swapped.isNull()) {
        swapped.serverInitNetId();
        inv.setItemWithForceBalance(invSlot, swapped, true);
        if (pickUpSwapped) {
            pickUpSlot = invSlot;
            pickUpId   = swapped.getTypeName();
        }
    } else {
        // Use FillingContainer::removeItem + clearSlot (not raw setItem(EMPTY_ITEM)) so the slot is cleanly freed
        // for future item pickups and SparseContainer/InventoryMenu bookkeeping.
        inv.removeItem(invSlot, 1);
        if (!inv.getItem(invSlot).isNull()) {
            inv.clearSlot(invSlot);
        }
    }
    flushInventoryAndContainer(player);

    if (pickUpSlot >= 0 && !pickUpId.empty()) {
        syncPlayerStateWithPickUp(player, pickUpSlot, pickUpId);
    } else {
        syncPlayerState(player, true);
    }

    if (!quiet) {
        player.sendMessage(std::format("§a[LeviCurios] §f{}§7 を装備しました。", def->displayName));
    }
    return true;
}

bool CuriosManager::unequipToCursor(::Player& player, std::string_view slotType, std::uint32_t index) {
    ensureWorldContext();

    core::EquippedRecord                existing;
    std::optional<core::RegisteredItem> def;
    {
        std::lock_guard lock(mMutex);
        auto&           st  = getOrLoadLocked(player);
        auto const*     rec = st.loadout.get(slotType, index);
        if (!rec) return false;
        def = mRegistry.findItem(rec->itemId);
        if (!def) return false;
        existing = *rec;
    }

    auto stack = deserializeStack(existing.itemId, existing.snbt);
    if (def->canUnequip) {
        core::CuriosRegistry::CallbackScope scope(mRegistry);
        std::string                         stStr(slotType);
        LeviCuriosSlotRef                   ref{stStr.c_str(), index};
        if (!def->canUnequip(def->userData, &player, &ref, &stack)) {
            return false;
        }
    }

    {
        std::lock_guard lock(mMutex);
        auto&           st  = getOrLoadLocked(player);
        auto            old = st.loadout.unequip(slotType, index);
        if (!old) return false;
        st.dirty = true;
        savePlayerLocked(player.getUuid().asString(), st);
    }

    int emptySlot = findEmptyPlayerInvSlot(player);
    if (emptySlot >= 0) {
        stack.serverInitNetId();
        player.getInventory().setItemWithForceBalance(emptySlot, stack, true);
        flushInventoryAndContainer(player);
    } else {
        giveStackToPlayer(player, stack);
        if (auto cm = player.mContainerManager.get()) {
            cm->broadcastChanges();
        }
    }

    if (def->onUnequip) {
        core::CuriosRegistry::CallbackScope scope(mRegistry);
        std::string                         stStr(slotType);
        LeviCuriosSlotRef                   ref{stStr.c_str(), index};
        def->onUnequip(def->userData, &player, &ref, &stack);
    }

    if (emptySlot >= 0) {
        syncPlayerStateWithPickUp(player, emptySlot, existing.itemId);
    } else {
        syncPlayerState(player, true);
    }
    return true;
}

bool CuriosManager::unequipSlot(::Player& player, std::string_view slotType, std::uint32_t index, bool quiet) {
    ensureWorldContext();

    core::EquippedRecord                existing;
    std::optional<core::RegisteredItem> def;
    {
        std::lock_guard lock(mMutex);
        auto&           st  = getOrLoadLocked(player);
        auto const*     rec = st.loadout.get(slotType, index);
        if (!rec) return false;
        def = mRegistry.findItem(rec->itemId);
        if (!def) return false; // Never drop or delete dormant unregistered items.
        existing = *rec;
    }

    auto stack = deserializeStack(existing.itemId, existing.snbt);
    if (def->canUnequip) {
        core::CuriosRegistry::CallbackScope scope(mRegistry);
        std::string                         stStr(slotType);
        LeviCuriosSlotRef                   ref{stStr.c_str(), index};
        if (!def->canUnequip(def->userData, &player, &ref, &stack)) {
            return false;
        }
    }

    {
        std::lock_guard lock(mMutex);
        auto&           st  = getOrLoadLocked(player);
        auto            old = st.loadout.unequip(slotType, index);
        if (!old) return false;
        st.dirty = true;
        savePlayerLocked(player.getUuid().asString(), st);
    }

    giveStackToPlayer(player, stack);
    if (auto cm = player.mContainerManager.get()) {
        cm->broadcastChanges();
    }

    if (def->onUnequip) {
        core::CuriosRegistry::CallbackScope scope(mRegistry);
        std::string                         stStr(slotType);
        LeviCuriosSlotRef                   ref{stStr.c_str(), index};
        def->onUnequip(def->userData, &player, &ref, &stack);
    }

    syncPlayerState(player, true);
    if (!quiet) {
        player.sendMessage(std::format("§e[LeviCurios] §f{}§7 を外しました。", def->displayName));
    }
    return true;
}

bool CuriosManager::toggleSlot(::Player& player, std::string_view slotType, std::uint32_t index) {
    ensureWorldContext();

    core::EquippedRecord                updated;
    std::optional<core::RegisteredItem> def;
    {
        std::lock_guard lock(mMutex);
        auto&           st = getOrLoadLocked(player);
        if (!st.loadout.toggle(slotType, index, mRegistry)) return false;
        auto const* rec = st.loadout.get(slotType, index);
        if (!rec) return false;
        updated = *rec;
        def     = mRegistry.findItem(updated.itemId);
        st.dirty = true;
        savePlayerLocked(player.getUuid().asString(), st);
    }

    if (def && def->onToggle) {
        auto                                stack = deserializeStack(updated.itemId, updated.snbt);
        core::CuriosRegistry::CallbackScope scope(mRegistry);
        std::string                         stStr(slotType);
        LeviCuriosSlotRef                   ref{stStr.c_str(), index};
        def->onToggle(def->userData, &player, &ref, &stack, updated.enabled);
    }

    syncPlayerState(player, true);
    if (def) {
        player.sendMessage(std::format(
            "§b[LeviCurios] §f{}§7 を {} に切り替えました。",
            def->displayName,
            updated.enabled ? "§aON" : "§cOFF"
        ));
    }
    return true;
}

bool CuriosManager::toggleByItemId(::Player& player, std::string_view itemId) {
    ensureWorldContext();
    std::optional<std::pair<std::string, std::uint32_t>> found;
    {
        std::lock_guard lock(mMutex);
        auto&           st = getOrLoadLocked(player);
        found              = st.loadout.findEquipped(itemId);
    }
    if (!found) return false;
    return toggleSlot(player, found->first, found->second);
}

bool CuriosManager::importLegacySlot(
    ::Player&          player,
    std::string_view   slotType,
    std::uint32_t      index,
    ::ItemStack const& stack,
    bool               enabled
) {
    if (stack.isNull()) return false;
    ensureWorldContext();

    auto itemId = stack.getTypeName();
    auto snbt   = serializeStack(stack);
    {
        std::lock_guard lock(mMutex);
        auto&           st = getOrLoadLocked(player);
        if (!st.loadout.importSlot(slotType, index, itemId, snbt, enabled)) return false;
        st.dirty = true;
        savePlayerLocked(player.getUuid().asString(), st);
    }
    syncPlayerState(player, false);
    return true;
}

int CuriosManager::clearPlayer(::Player& player, bool returnItems) {
    ensureWorldContext();

    struct Removed {
        std::string                         slotType;
        std::uint32_t                       index;
        core::EquippedRecord                rec;
        std::optional<core::RegisteredItem> def;
    };
    std::vector<Removed> removed;
    {
        std::lock_guard lock(mMutex);
        auto&           st    = getOrLoadLocked(player);
        auto            slots = mRegistry.resolveActiveSlots(mConfig);
        for (auto const& s : slots) {
            if (auto const* cur = st.loadout.get(s.slotType, s.index)) {
                auto def = mRegistry.findItem(cur->itemId);
                if (!def) continue; // Keep dormant items untouched.
                if (auto old = st.loadout.unequip(s.slotType, s.index)) {
                    removed.push_back(Removed{s.slotType, s.index, std::move(*old), std::move(def)});
                }
            }
        }
        if (!removed.empty()) {
            st.dirty = true;
            savePlayerLocked(player.getUuid().asString(), st);
        }
    }

    if (removed.empty()) return 0;

    core::CuriosRegistry::CallbackScope scope(mRegistry);
    for (auto const& r : removed) {
        auto stack = deserializeStack(r.rec.itemId, r.rec.snbt);
        if (returnItems) {
            giveStackToPlayer(player, stack);
        }
        if (r.def && r.def->onUnequip) {
            LeviCuriosSlotRef ref{r.slotType.c_str(), r.index};
            r.def->onUnequip(r.def->userData, &player, &ref, &stack);
        }
    }

    syncPlayerState(player, true);
    return static_cast<int>(removed.size());
}

void CuriosManager::handlePlayerDeath(::Player& player) {
    ensureWorldContext();
    auto cfg   = configSnapshot();
    auto level = ll::service::getLevel();
    if (!level) return;

    struct DeathItem {
        std::string                         slotType;
        std::uint32_t                       index;
        core::EquippedRecord                rec;
        std::optional<core::RegisteredItem> def;
        bool                                dropToWorld{false};
    };
    std::vector<DeathItem> toRemove;

    {
        std::lock_guard lock(mMutex);
        auto&           st    = getOrLoadLocked(player);
        auto            slots = mRegistry.resolveActiveSlots(mConfig);
        for (auto const& s : slots) {
            auto const* cur = st.loadout.get(s.slotType, s.index);
            if (!cur) continue;
            auto def = mRegistry.findItem(cur->itemId);
            if (!def) continue;

            bool shouldDrop    = false;
            bool shouldDestroy = false;
            switch (def->dropRule) {
                case LEVI_CURIOS_DROP_ALWAYS_KEEP:
                    break;
                case LEVI_CURIOS_DROP_ALWAYS_DROP:
                    shouldDrop = true;
                    break;
                case LEVI_CURIOS_DROP_DESTROY:
                    shouldDestroy = true;
                    break;
                case LEVI_CURIOS_DROP_INHERIT_CONFIG:
                default:
                    shouldDrop = cfg.dropAccessoriesOnDeath;
                    break;
            }
            if (!shouldDrop && !shouldDestroy) continue;

            if (auto old = st.loadout.unequip(s.slotType, s.index)) {
                toRemove.push_back(DeathItem{s.slotType, s.index, std::move(*old), std::move(def), shouldDrop});
            }
        }
        if (!toRemove.empty()) {
            st.dirty = true;
            savePlayerLocked(player.getUuid().asString(), st);
        }
    }

    if (toRemove.empty()) return;

    core::CuriosRegistry::CallbackScope scope(mRegistry);
    for (auto const& item : toRemove) {
        auto stack = deserializeStack(item.rec.itemId, item.rec.snbt);
        if (item.dropToWorld && !stack.isNull()) {
            level->getSpawner().spawnItem(player.getDimensionBlockSource(), stack, &player, player.getPosition(), 10);
        }
        if (item.def && item.def->onUnequip) {
            LeviCuriosSlotRef ref{item.slotType.c_str(), item.index};
            item.def->onUnequip(item.def->userData, &player, &ref, &stack);
        }
    }
    syncPlayerState(player, true);
}

void CuriosManager::openEquipmentForm(::Player& player) {
    ensureWorldContext();
    auto cfg         = configSnapshot();
    auto activeSlots = mRegistry.resolveActiveSlots(cfg);

    core::PlayerLoadout loadoutCopy;
    {
        std::lock_guard lock(mMutex);
        loadoutCopy = getOrLoadLocked(player).loadout;
    }

    ll::form::SimpleForm form("LeviCurios - アクセサリ装備");
    if (activeSlots.empty()) {
        form.setContent("現在有効なアクセサリスロットがありません。\n対応MODを導入するとスロットが追加されます。");
        form.appendButton("閉じる", [](::Player&) {});
        form.sendTo(player);
        return;
    }

    form.setContent(std::format(
        "装備中: {}/{} スロット\nスロットを選ぶと着脱・ON/OFF切替ができます。",
        loadoutCopy.countActiveEquipped(mRegistry, cfg),
        activeSlots.size()
    ));

    auto const& held = player.getSelectedItem();
    if (!held.isNull()) {
        if (auto def = mRegistry.findItem(held.getTypeName())) {
            form.appendButton(std::format("§a[+] 手持ちを装備: {}", def->displayName), [](::Player& p) {
                CuriosManager::instance().equipFromSelectedHand(p);
                CuriosManager::instance().openEquipmentForm(p);
            });
        }
    }

    for (auto const& slot : activeSlots) {
        auto const* rec = loadoutCopy.get(slot.slotType, slot.index);
        std::optional<core::RegisteredItem> def = rec ? mRegistry.findItem(rec->itemId) : std::nullopt;
        if (rec && def) {
            std::string statusText = def->toggleable ? (rec->enabled ? " §a[ON]" : " §c[OFF]") : "";
            std::string label =
                std::format("[{}] {}{}\n§8{}", slot.labelJa, def->displayName, statusText, def->summary);

            auto onSelect = [slotType = slot.slotType, slotIndex = slot.index, slotLabel = slot.labelJa](::Player& p) {
                core::EquippedRecord                cur;
                std::optional<core::RegisteredItem> d;
                {
                    auto&           mgr = CuriosManager::instance();
                    std::lock_guard lock(mgr.mMutex);
                    auto const*     r = mgr.getOrLoadLocked(p).loadout.get(slotType, slotIndex);
                    if (!r) {
                        mgr.openEquipmentForm(p);
                        return;
                    }
                    cur = *r;
                    d   = mgr.mRegistry.findItem(cur.itemId);
                }
                if (!d) {
                    CuriosManager::instance().openEquipmentForm(p);
                    return;
                }
                ll::form::SimpleForm sub(std::format("{} [{}]", d->displayName, slotLabel));
                sub.setContent(std::format("効果: {}\nMOD: {}\nID: {}", d->summary, d->modName, d->itemId));
                if (d->toggleable) {
                    sub.appendButton(
                        cur.enabled ? "§c効果をOFFにする" : "§a効果をONにする",
                        [slotType, slotIndex](::Player& p2) {
                            CuriosManager::instance().toggleSlot(p2, slotType, slotIndex);
                            CuriosManager::instance().openEquipmentForm(p2);
                        }
                    );
                }
                sub.appendButton("§e装備を外す", [slotType, slotIndex](::Player& p2) {
                    CuriosManager::instance().unequipSlot(p2, slotType, slotIndex);
                    CuriosManager::instance().openEquipmentForm(p2);
                });
                sub.appendButton("戻る", [](::Player& p2) { CuriosManager::instance().openEquipmentForm(p2); });
                sub.sendTo(p);
            };

            if (!def->iconTexture.empty()) {
                form.appendButton(label, def->iconTexture, "path", std::move(onSelect));
            } else {
                form.appendButton(label, std::move(onSelect));
            }
        } else {
            form.appendButton(std::format("[{}] §8(空き)", slot.labelJa), [](::Player& p) {
                p.sendMessage("§7対応アクセサリを手に持って右クリック、または /curios equip で装備できます。");
            });
        }
    }

    form.sendTo(player);
}

::Player* CuriosManager::findPlayerByNetId(::NetworkIdentifier const& netId) const {
    auto level = ll::service::getLevel();
    if (!level) return nullptr;
    ::Player* found = nullptr;
    level->forEachPlayer([&](::Player& p) {
        if (p.getNetworkIdentifier() == netId) {
            found = &p;
            return false;
        }
        return true;
    });
    return found;
}

nlohmann::json CuriosManager::buildSyncPayload(
    ::Player const&            player,
    core::PlayerLoadout const& loadout,
    core::CuriosConfig const&  cfg
) const {
    auto           activeSlots = mRegistry.resolveActiveSlots(cfg);
    nlohmann::json slotsArr    = nlohmann::json::array();
    for (auto const& slot : activeSlots) {
        nlohmann::json entry{
            {"slot",      slot.slotKey },
            {"slotType",  slot.slotType},
            {"slotIndex", slot.index   },
            {"label",     slot.labelJa },
            {"labelEn",   slot.labelEn },
        };
        if (auto const* rec = loadout.get(slot.slotType, slot.index)) {
            if (auto def = mRegistry.findItem(rec->itemId)) {
                entry["itemId"]  = def->itemId;
                entry["name"]    = def->displayName;
                entry["nameEn"]  = def->displayNameEn;
                entry["summary"] = def->summary;
                entry["icon"]    = def->iconTexture;
                entry["mod"]     = def->modName;
                entry["enabled"] = rec->enabled;
                entry["toggle"]  = def->toggleable;
            }
        }
        slotsArr.push_back(std::move(entry));
    }

    nlohmann::json bagArr = nlohmann::json::array();
    auto&          inv    = player.getInventory();
    int            invSz  = std::min(inv.getContainerSize(), 36);
    for (int s = 0; s < invSz && bagArr.size() < 36; ++s) {
        auto const& st = inv.getItem(s);
        if (st.isNull()) continue;
        auto def = mRegistry.findItem(st.getTypeName());
        if (!def) continue;

        std::string    slotLabel = "装飾";
        nlohmann::json compatArr = nlohmann::json::array();
        if (!def->compatibleSlots.empty()) {
            slotLabel = slotLabelFor(mRegistry, cfg, def->compatibleSlots.front(), 0);
            for (auto const& cs : def->compatibleSlots) {
                compatArr.push_back(cs);
            }
        }
        bagArr.push_back({
            {"invSlot",         s                   },
            {"itemId",          def->itemId         },
            {"name",            def->displayName    },
            {"nameEn",          def->displayNameEn  },
            {"summary",         def->summary        },
            {"icon",            def->iconTexture    },
            {"mod",             def->modName        },
            {"slotLabel",       slotLabel           },
            {"compatibleSlots", std::move(compatArr)},
        });
    }

    return nlohmann::json{
        {"slots",    std::move(slotsArr)},
        {"bagItems", std::move(bagArr)  },
    };
}

void CuriosManager::syncPlayerState(::Player const& player, bool force) {
    ensureWorldContext();
    core::PlayerLoadout loadoutCopy;
    core::CuriosConfig  cfgCopy;
    bool                shouldSend = false;
    {
        std::lock_guard lock(mMutex);
        auto&           st = getOrLoadLocked(player);
        shouldSend         = force || st.hasCompanionClient;
        if (shouldSend) {
            loadoutCopy = st.loadout;
            cfgCopy     = mConfig;
        }
    }
    if (!shouldSend) return;
    net::sendSyncToPlayer(player, buildSyncPayload(player, loadoutCopy, cfgCopy));
}

void CuriosManager::syncPlayerStateWithPickUp(::Player const& player, int pickUpInvSlot, std::string_view pickUpItemId) {
    ensureWorldContext();
    core::PlayerLoadout loadoutCopy;
    core::CuriosConfig  cfgCopy;
    {
        std::lock_guard lock(mMutex);
        auto&           st = getOrLoadLocked(player);
        loadoutCopy        = st.loadout;
        cfgCopy            = mConfig;
    }
    auto payload = buildSyncPayload(player, loadoutCopy, cfgCopy);
    if (pickUpInvSlot >= 0 && !pickUpItemId.empty()) {
        payload["pickUpInvSlot"] = pickUpInvSlot;
        payload["pickUpItemId"]  = std::string(pickUpItemId);
    }
    net::sendSyncToPlayer(player, std::move(payload));
}

void CuriosManager::syncAllOnlinePlayers() {
    auto level = ll::service::getLevel();
    if (!level) return;
    level->forEachPlayer([this](::Player& p) {
        syncPlayerState(p, false);
        return true;
    });
}

void CuriosManager::handleClientHello(::NetworkIdentifier const& netId, nlohmann::json const& body) {
    try {
        if (!body.is_object()) {
            LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                "Dropped malformed levicurios:hello payload (expected object, got {})",
                body.type_name()
            );
            return;
        }
        auto* player = findPlayerByNetId(netId);
        if (!player) return;
        ensureWorldContext();
        {
            std::lock_guard lock(mMutex);
            auto&           st    = getOrLoadLocked(*player);
            st.hasCompanionClient = true;
        }
        syncPlayerState(*player, true);
    } catch (std::exception const& e) {
        LeviCuriosMod::getInstance().getSelf().getLogger().warn("Error in handleClientHello: {}", e.what());
    } catch (...) {
        LeviCuriosMod::getInstance().getSelf().getLogger().warn("Unknown error in handleClientHello");
    }
}

void CuriosManager::handleClientAction(::NetworkIdentifier const& netId, nlohmann::json const& body) {
    try {
        auto parsedAction = core::jsonutil::parseClientAction(body);
        if (!parsedAction.valid) {
            LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                "Dropped malformed levicurios:action payload: {}",
                parsedAction.error
            );
            return;
        }

        auto* player = findPlayerByNetId(netId);
        if (!player) return;

        auto const& action = parsedAction.action;
        if (action == "request_sync") {
            {
                std::lock_guard lock(mMutex);
                getOrLoadLocked(*player).hasCompanionClient = true;
            }
            syncPlayerState(*player, true);
            return;
        }
        if (action == "open_form") {
            openEquipmentForm(*player);
            return;
        }
        if (action == "equip_hand") {
            equipFromSelectedHand(*player);
            return;
        }
        if (action == "unequip_to_cursor") {
            if (auto parsed = core::CuriosRegistry::parseSlotKey(parsedAction.slot)) {
                unequipToCursor(*player, parsed->first, parsed->second);
            }
            return;
        }
        if (action == "equip_inv") {
            equipFromInventorySlot(
                *player,
                parsedAction.invSlot,
                parsedAction.slotType,
                parsedAction.slotIndex,
                parsedAction.onlyIfEmpty,
                parsedAction.quiet,
                parsedAction.pickUpSwapped
            );
            return;
        }
        if (action == "unequip") {
            if (auto parsed = core::CuriosRegistry::parseSlotKey(parsedAction.slot)) {
                unequipSlot(*player, parsed->first, parsed->second, parsedAction.quiet);
            }
            return;
        }
        if (action == "toggle") {
            if (auto parsed = core::CuriosRegistry::parseSlotKey(parsedAction.slot)) {
                toggleSlot(*player, parsed->first, parsed->second);
            }
            return;
        }
    } catch (std::exception const& e) {
        LeviCuriosMod::getInstance().getSelf().getLogger().warn("Error in handleClientAction: {}", e.what());
    } catch (...) {
        LeviCuriosMod::getInstance().getSelf().getLogger().warn("Unknown error in handleClientAction");
    }
}

} // namespace levicurios::game
