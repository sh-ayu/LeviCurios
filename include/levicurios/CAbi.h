#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
class Player;
class ItemStack;
extern "C" {
#else
typedef struct Player    Player;
typedef struct ItemStack ItemStack;
#endif

#define LEVI_CURIOS_ABI_VERSION 1u

#ifdef LEVI_CURIOS_BUILDING_DLL
#define LEVI_CURIOS_EXPORT __declspec(dllexport)
#else
#define LEVI_CURIOS_EXPORT __declspec(dllimport)
#endif

typedef enum LeviCuriosDropRule {
    LEVI_CURIOS_DROP_INHERIT_CONFIG = 0,
    LEVI_CURIOS_DROP_ALWAYS_KEEP    = 1,
    LEVI_CURIOS_DROP_ALWAYS_DROP    = 2,
    LEVI_CURIOS_DROP_DESTROY        = 3,
} LeviCuriosDropRule;

typedef struct LeviCuriosSlotRef {
    char const* slotType;
    uint32_t    index;
} LeviCuriosSlotRef;

typedef struct LeviCuriosSlotRequest {
    uint32_t    structSize;
    char const* modName;
    char const* slotType;
    char const* labelJa;
    char const* labelEn;
    uint32_t    minCount;
    int32_t     sortOrder;
} LeviCuriosSlotRequest;

typedef bool (*LeviCuriosCanCallback)(
    void*                    userData,
    Player*                  player,
    LeviCuriosSlotRef const* slot,
    ItemStack const*         stack
);

typedef void (*LeviCuriosEventCallback)(
    void*                    userData,
    Player*                  player,
    LeviCuriosSlotRef const* slot,
    ItemStack const*         stack
);

typedef void (*LeviCuriosToggleCallback)(
    void*                    userData,
    Player*                  player,
    LeviCuriosSlotRef const* slot,
    ItemStack const*         stack,
    bool                     enabled
);

typedef void (*LeviCuriosTickCallback)(
    void*                    userData,
    Player*                  player,
    LeviCuriosSlotRef const* slot,
    ItemStack const*         stack,
    bool                     enabled
);

typedef struct LeviCuriosItemDesc {
    uint32_t                 structSize;
    char const*              modName;
    char const*              itemId;
    char const* const*       compatibleSlots;
    size_t                   compatibleSlotCount;
    char const*              displayName;
    char const*              displayNameEn;
    char const*              summary;
    char const*              iconTexture;
    bool                     toggleable;
    bool                     allowDuplicate;
    bool                     allowRightClickEquip;
    uint8_t                  dropRule; // LeviCuriosDropRule
    void*                    userData;
    LeviCuriosCanCallback    canEquip;
    LeviCuriosCanCallback    canUnequip;
    LeviCuriosEventCallback  onEquip;
    LeviCuriosEventCallback  onUnequip;
    LeviCuriosToggleCallback onToggle;
    LeviCuriosTickCallback   onTick;
} LeviCuriosItemDesc;

typedef struct LeviCuriosEquippedView {
    char const*      slotType;
    uint32_t         slotIndex;
    char const*      itemId;
    bool             enabled;
    ItemStack const* stack; // Non-null on server; nullptr on client synced snapshot
} LeviCuriosEquippedView;

typedef bool (*LeviCuriosEquipVisitor)(void* userData, LeviCuriosEquippedView const* view);

typedef struct LeviCuriosApiV1 {
    uint32_t abiVersion;
    uint32_t structSize;

    // Registration (call during mod enable(), automatically cleaned up by unregisterMod in disable())
    bool (*requestSlotType)(LeviCuriosSlotRequest const* req);
    bool (*registerItem)(LeviCuriosItemDesc const* desc);
    void (*unregisterMod)(char const* modName);

    // Server-side queries
    bool (*hasEquipped)(Player const* player, char const* itemId, bool requireEnabled);
    bool (*hasEquippedInSlot)(
        Player const* player,
        char const*   slotType,
        uint32_t      index,
        char const*   itemId,
        bool          requireEnabled
    );
    uint32_t (*countEquipped)(Player const* player);
    uint32_t (*getSlotCount)(char const* slotType);
    void (*forEachEquipped)(Player const* player, LeviCuriosEquipVisitor visitor, void* userData);
    bool (*hasCompanionClient)(Player const* player);

    // Server-side mutations
    bool (*equipStack)(
        Player*          player,
        ItemStack const* stack,
        char const*      preferredSlotType,
        int32_t          preferredIndex,
        ItemStack*       outSwapped
    );
    bool (*unequipSlot)(Player* player, char const* slotType, uint32_t index);
    bool (*toggleSlot)(Player* player, char const* slotType, uint32_t index);
    bool (*toggleByItemId)(Player* player, char const* itemId);
    bool (*importLegacySlot)(
        Player*          player,
        char const*      slotType,
        uint32_t         index,
        ItemStack const* stack,
        bool             enabled
    );
    void (*openEquipmentForm)(Player* player);
    void (*syncPlayer)(Player const* player, bool force);

    // Client-side queries (returns false/no-op on dedicated server)
    bool (*clientIsSynced)(void);
    bool (*clientHasEquipped)(char const* itemId, bool requireEnabled);
    void (*clientForEachEquipped)(LeviCuriosEquipVisitor visitor, void* userData);
} LeviCuriosApiV1;

typedef LeviCuriosApiV1 const* (*LeviCuriosGetApiFn)(uint32_t abiVersion);

#ifdef LEVI_CURIOS_BUILDING_DLL
LEVI_CURIOS_EXPORT LeviCuriosApiV1 const* levi_curios_get_api(uint32_t abiVersion);
#endif

#ifdef __cplusplus
} // extern "C"
#endif
