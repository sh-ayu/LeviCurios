#include "api/CAbiImpl.h"

#include "game/CuriosManager.h"

#ifdef LEVI_CURIOS_CLIENT
#include "client/ClientController.h"
#endif

#include <string>
#include <vector>

namespace levicurios::api {

namespace {

bool apiRequestSlotType(LeviCuriosSlotRequest const* req) {
    if (!req || req->structSize < sizeof(LeviCuriosSlotRequest)) return false;
    if (!req->modName || !req->slotType) return false;

    core::SlotRequestEntry entry;
    entry.slotType  = req->slotType;
    entry.labelJa   = req->labelJa ? req->labelJa : "";
    entry.labelEn   = req->labelEn ? req->labelEn : "";
    entry.minCount  = req->minCount;
    entry.sortOrder = req->sortOrder;

    bool ok = game::CuriosManager::instance().registry().requestSlotType(req->modName, std::move(entry));
    if (ok) {
        game::CuriosManager::instance().syncAllOnlinePlayers();
    }
    return ok;
}

bool apiRegisterItem(LeviCuriosItemDesc const* desc) {
    if (!desc || desc->structSize < sizeof(LeviCuriosItemDesc)) return false;
    if (!desc->modName || !desc->itemId || !desc->compatibleSlots || desc->compatibleSlotCount == 0) return false;

    core::RegisteredItem item;
    item.modName              = desc->modName;
    item.itemId               = desc->itemId;
    item.displayName          = desc->displayName ? desc->displayName : desc->itemId;
    item.displayNameEn        = desc->displayNameEn ? desc->displayNameEn : item.displayName;
    item.summary              = desc->summary ? desc->summary : "";
    item.iconTexture          = desc->iconTexture ? desc->iconTexture : "";
    item.toggleable           = desc->toggleable;
    item.allowDuplicate       = desc->allowDuplicate;
    item.allowRightClickEquip = desc->allowRightClickEquip;
    item.dropRule             = static_cast<LeviCuriosDropRule>(desc->dropRule);
    item.userData             = desc->userData;
    item.canEquip             = desc->canEquip;
    item.canUnequip           = desc->canUnequip;
    item.onEquip              = desc->onEquip;
    item.onUnequip            = desc->onUnequip;
    item.onToggle             = desc->onToggle;
    item.onTick               = desc->onTick;

    item.compatibleSlots.reserve(desc->compatibleSlotCount);
    for (std::size_t i = 0; i < desc->compatibleSlotCount; ++i) {
        if (desc->compatibleSlots[i] && desc->compatibleSlots[i][0] != '\0') {
            item.compatibleSlots.emplace_back(desc->compatibleSlots[i]);
        }
    }

    bool ok = game::CuriosManager::instance().registry().registerItem(std::move(item));
    if (ok) {
        game::CuriosManager::instance().syncAllOnlinePlayers();
    }
    return ok;
}

void apiUnregisterMod(char const* modName) {
    if (!modName || modName[0] == '\0') return;
    game::CuriosManager::instance().registry().unregisterMod(modName);
    game::CuriosManager::instance().syncAllOnlinePlayers();
}

bool apiHasEquipped(::Player const* player, char const* itemId, bool requireEnabled) {
    if (!player || !itemId) return false;
    return game::CuriosManager::instance().hasEquipped(*player, itemId, requireEnabled);
}

bool apiHasEquippedInSlot(
    ::Player const* player,
    char const*     slotType,
    std::uint32_t   index,
    char const*     itemId,
    bool            requireEnabled
) {
    if (!player || !slotType || !itemId) return false;
    return game::CuriosManager::instance().hasEquippedInSlot(*player, slotType, index, itemId, requireEnabled);
}

std::uint32_t apiCountEquipped(::Player const* player) {
    if (!player) return 0;
    return game::CuriosManager::instance().countEquipped(*player);
}

std::uint32_t apiGetSlotCount(char const* slotType) {
    if (!slotType) return 0;
    return game::CuriosManager::instance().getSlotCount(slotType);
}

void apiForEachEquipped(::Player const* player, LeviCuriosEquipVisitor visitor, void* userData) {
    if (!player || !visitor) return;
    game::CuriosManager::instance().forEachEquipped(*player, visitor, userData);
}

bool apiHasCompanionClient(::Player const* player) {
    if (!player) return false;
    return game::CuriosManager::instance().hasCompanionClient(*player);
}

bool apiEquipStack(
    ::Player*          player,
    ::ItemStack const* stack,
    char const*        preferredSlotType,
    std::int32_t       preferredIndex,
    ::ItemStack*       outSwapped
) {
    if (!player || !stack) return false;
    return game::CuriosManager::instance().equipStack(
        *player,
        *stack,
        preferredSlotType ? std::string_view(preferredSlotType) : std::string_view{},
        preferredIndex,
        outSwapped
    );
}

bool apiUnequipSlot(::Player* player, char const* slotType, std::uint32_t index) {
    if (!player || !slotType) return false;
    return game::CuriosManager::instance().unequipSlot(*player, slotType, index);
}

bool apiToggleSlot(::Player* player, char const* slotType, std::uint32_t index) {
    if (!player || !slotType) return false;
    return game::CuriosManager::instance().toggleSlot(*player, slotType, index);
}

bool apiToggleByItemId(::Player* player, char const* itemId) {
    if (!player || !itemId) return false;
    return game::CuriosManager::instance().toggleByItemId(*player, itemId);
}

bool apiImportLegacySlot(
    ::Player*          player,
    char const*        slotType,
    std::uint32_t      index,
    ::ItemStack const* stack,
    bool               enabled
) {
    if (!player || !slotType || !stack) return false;
    return game::CuriosManager::instance().importLegacySlot(*player, slotType, index, *stack, enabled);
}

void apiOpenEquipmentForm(::Player* player) {
    if (!player) return;
    game::CuriosManager::instance().openEquipmentForm(*player);
}

void apiSyncPlayer(::Player const* player, bool force) {
    if (!player) return;
    game::CuriosManager::instance().syncPlayerState(*player, force);
}

bool apiClientIsSynced() {
#ifdef LEVI_CURIOS_CLIENT
    return client::isClientSynced();
#else
    return false;
#endif
}

bool apiClientHasEquipped(char const* itemId, bool requireEnabled) {
#ifdef LEVI_CURIOS_CLIENT
    return itemId ? client::clientHasEquipped(itemId, requireEnabled) : false;
#else
    (void)itemId;
    (void)requireEnabled;
    return false;
#endif
}

void apiClientForEachEquipped(LeviCuriosEquipVisitor visitor, void* userData) {
#ifdef LEVI_CURIOS_CLIENT
    if (visitor) client::clientForEachEquipped(visitor, userData);
#else
    (void)visitor;
    (void)userData;
#endif
}

static constexpr LeviCuriosApiV1 kApiV1{
    LEVI_CURIOS_ABI_VERSION,
    static_cast<std::uint32_t>(sizeof(LeviCuriosApiV1)),
    &apiRequestSlotType,
    &apiRegisterItem,
    &apiUnregisterMod,
    &apiHasEquipped,
    &apiHasEquippedInSlot,
    &apiCountEquipped,
    &apiGetSlotCount,
    &apiForEachEquipped,
    &apiHasCompanionClient,
    &apiEquipStack,
    &apiUnequipSlot,
    &apiToggleSlot,
    &apiToggleByItemId,
    &apiImportLegacySlot,
    &apiOpenEquipmentForm,
    &apiSyncPlayer,
    &apiClientIsSynced,
    &apiClientHasEquipped,
    &apiClientForEachEquipped,
};

} // namespace

LeviCuriosApiV1 const* getApiV1() noexcept { return &kApiV1; }

} // namespace levicurios::api

extern "C" LEVI_CURIOS_EXPORT LeviCuriosApiV1 const* levi_curios_get_api(uint32_t abiVersion) {
    if (abiVersion != LEVI_CURIOS_ABI_VERSION) return nullptr;
    return levicurios::api::getApiV1();
}
