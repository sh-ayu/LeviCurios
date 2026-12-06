#pragma once

#include "levicurios/CAbi.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

namespace levicurios {

enum class DropRule : std::uint8_t {
    InheritConfig = LEVI_CURIOS_DROP_INHERIT_CONFIG,
    AlwaysKeep    = LEVI_CURIOS_DROP_ALWAYS_KEEP,
    AlwaysDrop    = LEVI_CURIOS_DROP_ALWAYS_DROP,
    Destroy       = LEVI_CURIOS_DROP_DESTROY,
};

struct SlotRef {
    std::string   slotType;
    std::uint32_t index{0};
};

struct SlotRequest {
    std::string   slotType;
    std::string   labelJa;
    std::string   labelEn;
    std::uint32_t minCount{1};
    std::int32_t  sortOrder{100};
};

struct EquippedView {
    std::string_view slotType;
    std::uint32_t    slotIndex{0};
    std::string_view itemId;
    bool             enabled{true};
    ::ItemStack const* stack{nullptr};
};

struct ItemSpec {
    std::string              itemId;
    std::vector<std::string> compatibleSlots;
    std::string              displayName;
    std::string              displayNameEn;
    std::string              summary;
    std::string              iconTexture;
    bool                     toggleable{false};
    bool                     allowDuplicate{false};
    bool                     allowRightClickEquip{true};
    DropRule                 dropRule{DropRule::InheritConfig};

    std::function<bool(::Player&, SlotRef const&, ::ItemStack const&)>       canEquip;
    std::function<bool(::Player&, SlotRef const&, ::ItemStack const&)>       canUnequip;
    std::function<void(::Player&, SlotRef const&, ::ItemStack const&)>       onEquip;
    std::function<void(::Player&, SlotRef const&, ::ItemStack const&)>       onUnequip;
    std::function<void(::Player&, SlotRef const&, ::ItemStack const&, bool)> onToggle;
    std::function<void(::Player&, SlotRef const&, ::ItemStack const&, bool)> onTick;
};

// Resolves LeviCurios.dll dynamically without requiring an import library (.lib).
inline LeviCuriosApiV1 const* rawApi() noexcept {
    static LeviCuriosApiV1 const* cached = nullptr;
    if (cached) return cached;

    HMODULE mod = GetModuleHandleW(L"LeviCurios.dll");
    if (!mod) return nullptr;
    auto fn = reinterpret_cast<LeviCuriosGetApiFn>(GetProcAddress(mod, "levi_curios_get_api"));
    if (!fn) return nullptr;

    auto const* api = fn(LEVI_CURIOS_ABI_VERSION);
    if (!api || api->abiVersion != LEVI_CURIOS_ABI_VERSION || api->structSize < sizeof(LeviCuriosApiV1)) {
        return nullptr;
    }
    cached = api;
    return cached;
}

inline bool isAvailable() noexcept { return rawApi() != nullptr; }

// RAII handle for mod-owned slot requests, item definitions, and callback storage.
// Keep alive while the mod is enabled; call reset() or destroy during mod disable().
class ModRegistration {
public:
    ModRegistration() = default;
    explicit ModRegistration(std::string modName) : mModName(std::move(modName)) {}

    ModRegistration(ModRegistration const&)            = delete;
    ModRegistration& operator=(ModRegistration const&) = delete;

    ModRegistration(ModRegistration&& other) noexcept
    : mModName(std::move(other.mModName)),
      mCallbacks(std::move(other.mCallbacks)),
      mRegistered(other.mRegistered) {
        other.mRegistered = false;
    }

    ModRegistration& operator=(ModRegistration&& other) noexcept {
        if (this != &other) {
            reset();
            mModName          = std::move(other.mModName);
            mCallbacks        = std::move(other.mCallbacks);
            mRegistered       = other.mRegistered;
            other.mRegistered = false;
        }
        return *this;
    }

    ~ModRegistration() { reset(); }

    void reset() {
        if (mRegistered && !mModName.empty()) {
            if (auto const* api = rawApi()) {
                api->unregisterMod(mModName.c_str());
            }
            mRegistered = false;
        }
        mCallbacks.clear();
    }

    bool requestSlot(SlotRequest const& req) {
        auto const* api = rawApi();
        if (!api || mModName.empty() || req.slotType.empty()) return false;
        LeviCuriosSlotRequest cReq{};
        cReq.structSize = sizeof(cReq);
        cReq.modName    = mModName.c_str();
        cReq.slotType   = req.slotType.c_str();
        cReq.labelJa    = req.labelJa.empty() ? nullptr : req.labelJa.c_str();
        cReq.labelEn    = req.labelEn.empty() ? nullptr : req.labelEn.c_str();
        cReq.minCount   = req.minCount;
        cReq.sortOrder  = req.sortOrder;
        bool ok         = api->requestSlotType(&cReq);
        if (ok) mRegistered = true;
        return ok;
    }

    bool registerItem(ItemSpec spec) {
        auto const* api = rawApi();
        if (!api || mModName.empty() || spec.itemId.empty()) return false;

        auto cbBlock        = std::make_unique<CallbackBlock>();
        cbBlock->canEquip   = std::move(spec.canEquip);
        cbBlock->canUnequip = std::move(spec.canUnequip);
        cbBlock->onEquip    = std::move(spec.onEquip);
        cbBlock->onUnequip  = std::move(spec.onUnequip);
        cbBlock->onToggle   = std::move(spec.onToggle);
        cbBlock->onTick     = std::move(spec.onTick);

        std::vector<char const*> slotPtrs;
        slotPtrs.reserve(spec.compatibleSlots.size());
        for (auto const& s : spec.compatibleSlots) {
            slotPtrs.push_back(s.c_str());
        }

        LeviCuriosItemDesc desc{};
        desc.structSize           = sizeof(desc);
        desc.modName              = mModName.c_str();
        desc.itemId               = spec.itemId.c_str();
        desc.compatibleSlots      = slotPtrs.empty() ? nullptr : slotPtrs.data();
        desc.compatibleSlotCount  = slotPtrs.size();
        desc.displayName          = spec.displayName.empty() ? nullptr : spec.displayName.c_str();
        desc.displayNameEn        = spec.displayNameEn.empty() ? nullptr : spec.displayNameEn.c_str();
        desc.summary              = spec.summary.empty() ? nullptr : spec.summary.c_str();
        desc.iconTexture          = spec.iconTexture.empty() ? nullptr : spec.iconTexture.c_str();
        desc.toggleable           = spec.toggleable;
        desc.allowDuplicate       = spec.allowDuplicate;
        desc.allowRightClickEquip = spec.allowRightClickEquip;
        desc.dropRule             = static_cast<std::uint8_t>(spec.dropRule);
        desc.userData             = cbBlock.get();
        desc.canEquip             = cbBlock->canEquip ? &thunkCanEquip : nullptr;
        desc.canUnequip           = cbBlock->canUnequip ? &thunkCanUnequip : nullptr;
        desc.onEquip              = cbBlock->onEquip ? &thunkOnEquip : nullptr;
        desc.onUnequip            = cbBlock->onUnequip ? &thunkOnUnequip : nullptr;
        desc.onToggle             = cbBlock->onToggle ? &thunkOnToggle : nullptr;
        desc.onTick               = cbBlock->onTick ? &thunkOnTick : nullptr;

        if (!api->registerItem(&desc)) return false;
        mCallbacks.push_back(std::move(cbBlock));
        mRegistered = true;
        return true;
    }

private:
    struct CallbackBlock {
        std::function<bool(::Player&, SlotRef const&, ::ItemStack const&)>       canEquip;
        std::function<bool(::Player&, SlotRef const&, ::ItemStack const&)>       canUnequip;
        std::function<void(::Player&, SlotRef const&, ::ItemStack const&)>       onEquip;
        std::function<void(::Player&, SlotRef const&, ::ItemStack const&)>       onUnequip;
        std::function<void(::Player&, SlotRef const&, ::ItemStack const&, bool)> onToggle;
        std::function<void(::Player&, SlotRef const&, ::ItemStack const&, bool)> onTick;
    };

    static SlotRef toRef(LeviCuriosSlotRef const* s) {
        return SlotRef{s && s->slotType ? std::string(s->slotType) : std::string{}, s ? s->index : 0u};
    }

    static bool thunkCanEquip(void* ud, ::Player* p, LeviCuriosSlotRef const* s, ::ItemStack const* st) {
        auto* b = static_cast<CallbackBlock*>(ud);
        return (b && b->canEquip && p && st) ? b->canEquip(*p, toRef(s), *st) : true;
    }
    static bool thunkCanUnequip(void* ud, ::Player* p, LeviCuriosSlotRef const* s, ::ItemStack const* st) {
        auto* b = static_cast<CallbackBlock*>(ud);
        return (b && b->canUnequip && p && st) ? b->canUnequip(*p, toRef(s), *st) : true;
    }
    static void thunkOnEquip(void* ud, ::Player* p, LeviCuriosSlotRef const* s, ::ItemStack const* st) {
        auto* b = static_cast<CallbackBlock*>(ud);
        if (b && b->onEquip && p && st) b->onEquip(*p, toRef(s), *st);
    }
    static void thunkOnUnequip(void* ud, ::Player* p, LeviCuriosSlotRef const* s, ::ItemStack const* st) {
        auto* b = static_cast<CallbackBlock*>(ud);
        if (b && b->onUnequip && p && st) b->onUnequip(*p, toRef(s), *st);
    }
    static void thunkOnToggle(void* ud, ::Player* p, LeviCuriosSlotRef const* s, ::ItemStack const* st, bool en) {
        auto* b = static_cast<CallbackBlock*>(ud);
        if (b && b->onToggle && p && st) b->onToggle(*p, toRef(s), *st, en);
    }
    static void thunkOnTick(void* ud, ::Player* p, LeviCuriosSlotRef const* s, ::ItemStack const* st, bool en) {
        auto* b = static_cast<CallbackBlock*>(ud);
        if (b && b->onTick && p && st) b->onTick(*p, toRef(s), *st, en);
    }

    std::string                                 mModName;
    std::vector<std::unique_ptr<CallbackBlock>> mCallbacks;
    bool                                        mRegistered{false};
};

// ---------------- Server-side convenience helpers ----------------

inline bool hasEquipped(::Player const& player, std::string_view itemId, bool requireEnabled = true) {
    auto const* api = rawApi();
    if (!api) return false;
    std::string id(itemId);
    return api->hasEquipped(&player, id.c_str(), requireEnabled);
}

inline std::uint32_t countEquipped(::Player const& player) {
    auto const* api = rawApi();
    return api ? api->countEquipped(&player) : 0u;
}

inline std::uint32_t getSlotCount(std::string_view slotType) {
    auto const* api = rawApi();
    if (!api) return 0u;
    std::string st(slotType);
    return api->getSlotCount(st.c_str());
}

inline bool hasCompanionClient(::Player const& player) {
    auto const* api = rawApi();
    return api && api->hasCompanionClient(&player);
}

template <class Fn>
inline void forEachEquipped(::Player const& player, Fn&& fn) {
    auto const* api = rawApi();
    if (!api) return;
    struct Ctx {
        Fn& fn;
    } ctx{fn};
    api->forEachEquipped(
        &player,
        [](void* ud, LeviCuriosEquippedView const* v) -> bool {
            auto& c = *static_cast<Ctx*>(ud);
            EquippedView view{
                v && v->slotType ? std::string_view(v->slotType) : std::string_view{},
                v ? v->slotIndex : 0u,
                v && v->itemId ? std::string_view(v->itemId) : std::string_view{},
                v ? v->enabled : false,
                v ? v->stack : nullptr,
            };
            if constexpr (std::is_same_v<std::invoke_result_t<Fn, EquippedView const&>, bool>) {
                return c.fn(view);
            } else {
                c.fn(view);
                return true;
            }
        },
        &ctx
    );
}

inline bool equipStack(
    ::Player&              player,
    ::ItemStack const&     stack,
    std::string_view       preferredSlotType = {},
    std::int32_t           preferredIndex    = -1,
    ::ItemStack*           outSwapped        = nullptr
) {
    auto const* api = rawApi();
    if (!api) return false;
    std::string pref(preferredSlotType);
    return api->equipStack(
        &player,
        &stack,
        pref.empty() ? nullptr : pref.c_str(),
        preferredIndex,
        outSwapped
    );
}

inline bool unequipSlot(::Player& player, std::string_view slotType, std::uint32_t index) {
    auto const* api = rawApi();
    if (!api) return false;
    std::string st(slotType);
    return api->unequipSlot(&player, st.c_str(), index);
}

inline bool toggleSlot(::Player& player, std::string_view slotType, std::uint32_t index) {
    auto const* api = rawApi();
    if (!api) return false;
    std::string st(slotType);
    return api->toggleSlot(&player, st.c_str(), index);
}

inline bool toggleByItemId(::Player& player, std::string_view itemId) {
    auto const* api = rawApi();
    if (!api) return false;
    std::string id(itemId);
    return api->toggleByItemId(&player, id.c_str());
}

inline bool importLegacySlot(
    ::Player&          player,
    std::string_view   slotType,
    std::uint32_t      index,
    ::ItemStack const& stack,
    bool               enabled = true
) {
    auto const* api = rawApi();
    if (!api) return false;
    std::string st(slotType);
    return api->importLegacySlot(&player, st.c_str(), index, &stack, enabled);
}

inline void openEquipmentForm(::Player& player) {
    if (auto const* api = rawApi()) api->openEquipmentForm(&player);
}

inline void syncPlayer(::Player const& player, bool force = false) {
    if (auto const* api = rawApi()) api->syncPlayer(&player, force);
}

// ---------------- Client-side convenience helpers ----------------

namespace client {

inline bool isSynced() {
    auto const* api = rawApi();
    return api && api->clientIsSynced();
}

inline bool hasEquipped(std::string_view itemId, bool requireEnabled = true) {
    auto const* api = rawApi();
    if (!api) return false;
    std::string id(itemId);
    return api->clientHasEquipped(id.c_str(), requireEnabled);
}

template <class Fn>
inline void forEachEquipped(Fn&& fn) {
    auto const* api = rawApi();
    if (!api) return;
    struct Ctx {
        Fn& fn;
    } ctx{fn};
    api->clientForEachEquipped(
        [](void* ud, LeviCuriosEquippedView const* v) -> bool {
            auto& c = *static_cast<Ctx*>(ud);
            EquippedView view{
                v && v->slotType ? std::string_view(v->slotType) : std::string_view{},
                v ? v->slotIndex : 0u,
                v && v->itemId ? std::string_view(v->itemId) : std::string_view{},
                v ? v->enabled : false,
                nullptr,
            };
            if constexpr (std::is_same_v<std::invoke_result_t<Fn, EquippedView const&>, bool>) {
                return c.fn(view);
            } else {
                c.fn(view);
                return true;
            }
        },
        &ctx
    );
}

} // namespace client

} // namespace levicurios
