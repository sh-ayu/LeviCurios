#pragma once

#include "core/CuriosConfig.h"
#include "core/CuriosLoadout.h"
#include "core/CuriosRegistry.h"
#include "core/PlayerStore.h"
#include "levicurios/CAbi.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

#include "nlohmann/json.hpp"

class ItemStack;
class NetworkIdentifier;
class Player;

namespace levicurios::game {

struct PlayerRuntimeState {
    core::PlayerLoadout loadout;
    bool                dirty{false};
    bool                hasCompanionClient{false};
};

class CuriosManager {
public:
    static CuriosManager& instance();

    void init(std::filesystem::path const& dataDir, core::CuriosConfig const& cfg);
    void shutdown();

    [[nodiscard]] core::CuriosConfig configSnapshot() const;
    bool                             reloadConfig();

    [[nodiscard]] core::CuriosRegistry&       registry() noexcept { return mRegistry; }
    [[nodiscard]] core::CuriosRegistry const& registry() const noexcept { return mRegistry; }

    // ItemStack <-> SNBT helpers preserving full NBT
    static std::string serializeStack(::ItemStack const& stack);
    static ::ItemStack deserializeStack(std::string_view itemId, std::string_view snbt);
    static bool        giveStackToPlayer(::Player& player, ::ItemStack const& stack);

    // Player lifecycle & persistence
    void ensureWorldContext();
    void loadPlayer(::Player const& player);
    void saveAndUnload(::Player const& player);
    void saveAllDirty();
    void tickServer();

    // Authoritative queries (thread-safe)
    [[nodiscard]] bool          hasEquipped(::Player const& player, std::string_view itemId, bool requireEnabled);
    [[nodiscard]] bool          hasEquippedInSlot(
        ::Player const&  player,
        std::string_view slotType,
        std::uint32_t    index,
        std::string_view itemId,
        bool             requireEnabled
    );
    [[nodiscard]] std::uint32_t countEquipped(::Player const& player);
    [[nodiscard]] std::uint32_t getSlotCount(std::string_view slotType) const;
    [[nodiscard]] bool          hasCompanionClient(::Player const& player);
    void                        forEachEquipped(::Player const& player, LeviCuriosEquipVisitor visitor, void* userData);

    // Authoritative slot mutations
    bool equipStack(
        ::Player&          player,
        ::ItemStack const& stack,
        std::string_view   preferredSlotType = {},
        std::int32_t       preferredIndex    = -1,
        ::ItemStack*       outSwapped        = nullptr
    );
    bool equipFromSelectedHand(::Player& player);
    bool equipFromInventorySlot(
        ::Player&        player,
        int              invSlot,
        std::string_view targetSlot    = {},
        std::int32_t     targetIndex   = -1,
        bool             onlyIfEmpty   = false,
        bool             quiet         = false,
        bool             pickUpSwapped = false
    );
    bool unequipToCursor(::Player& player, std::string_view slotType, std::uint32_t index);
    bool unequipSlot(::Player& player, std::string_view slotType, std::uint32_t index, bool quiet = false);
    bool toggleSlot(::Player& player, std::string_view slotType, std::uint32_t index);
    bool toggleByItemId(::Player& player, std::string_view itemId);
    bool importLegacySlot(
        ::Player&          player,
        std::string_view   slotType,
        std::uint32_t      index,
        ::ItemStack const& stack,
        bool               enabled
    );
    int  clearPlayer(::Player& player, bool returnItems);
    void handlePlayerDeath(::Player& player);

    // Vanilla-compatible form UI
    void openEquipmentForm(::Player& player);

    // Companion protocol handlers
    void handleClientHello(::NetworkIdentifier const& netId, nlohmann::json const& body);
    void handleClientAction(::NetworkIdentifier const& netId, nlohmann::json const& body);
    void syncPlayerState(::Player const& player, bool force = false);
    void syncPlayerStateWithPickUp(::Player const& player, int pickUpInvSlot, std::string_view pickUpItemId);
    void syncAllOnlinePlayers();

private:
    CuriosManager() = default;

    std::string         detectCurrentWorldId() const;
    PlayerRuntimeState& getOrLoadLocked(::Player const& player);
    void                savePlayerLocked(std::string const& uuid, PlayerRuntimeState& state);
    ::Player*           findPlayerByNetId(::NetworkIdentifier const& netId) const;
    nlohmann::json      buildSyncPayload(::Player const& player, core::PlayerLoadout const& loadout, core::CuriosConfig const& cfg) const;

    mutable std::mutex                                  mMutex;
    std::filesystem::path                               mDataDir;
    core::CuriosConfig                                  mConfig;
    core::CuriosRegistry                                mRegistry;
    std::unique_ptr<core::PlayerStore>                  mStore;
    std::string                                         mActiveWorldId{"default"};
    std::unordered_map<std::string, PlayerRuntimeState> mStates;
    std::uint64_t                                       mServerTick{0};
};

} // namespace levicurios::game
