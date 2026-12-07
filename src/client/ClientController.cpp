#include "client/ClientController.h"

#ifdef LEVI_CURIOS_CLIENT

#include "client/CuriosOverlay.h"
#include "client/InventoryBridge.h"
#include "game/CuriosManager.h"
#include "net/Packets.h"

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include "ll/api/event/EventBus.h"
#include "ll/api/event/ListenerBase.h"
#include "ll/api/event/world/ClientLevelTickEvent.h"
#include "ll/api/service/Bedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"

namespace levicurios::client {

namespace {

struct ClientEquippedEntry {
    std::string   slotType;
    std::uint32_t slotIndex{0};
    std::string   itemId;
    bool          enabled{true};
};

std::mutex                       gSyncMutex;
bool                             gSynced{false};
std::vector<ClientEquippedEntry> gEquipped;

ll::event::ListenerPtr gClientTickListener;
bool                   gPrevMenuKeyDown{false};
bool                   gPrevInventoryOpen{false};
int                    gHelloAttempts{0};
int                    gClientTickCounter{0};

bool isGameWindowForeground() {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

void resetClientState() {
    gPrevMenuKeyDown   = false;
    gPrevInventoryOpen = false;
    gHelloAttempts     = 0;
    {
        std::lock_guard lock(gSyncMutex);
        gSynced = false;
        gEquipped.clear();
    }
    ui::resetOverlayState();
    InventoryBridge::instance().reset();
}

} // namespace

void onSyncPacketFromServer(nlohmann::json const& payload) {
    std::vector<ClientEquippedEntry> next;
    if (auto it = payload.find("slots"); it != payload.end() && it->is_array()) {
        for (auto const& entry : *it) {
            if (!entry.is_object()) continue;
            auto itemId = entry.value("itemId", std::string{});
            if (itemId.empty()) continue;
            next.push_back(ClientEquippedEntry{
                entry.value("slotType", std::string{}),
                entry.value("slotIndex", 0u),
                std::move(itemId),
                entry.value("enabled", true),
            });
        }
    }
    {
        std::lock_guard lock(gSyncMutex);
        gSynced   = true;
        gEquipped = std::move(next);
    }
    if (payload.contains("pickUpInvSlot") && payload.contains("pickUpItemId")) {
        int         slot = payload.value("pickUpInvSlot", -1);
        std::string id   = payload.value("pickUpItemId", std::string{});
        if (slot >= 0 && !id.empty()) {
            InventoryBridge::instance().queuePickUpFromInvSlot(slot, std::move(id));
        } else {
            InventoryBridge::instance().clearHiddenVisualSlot();
        }
    } else {
        InventoryBridge::instance().clearHiddenVisualSlot();
    }
    ui::updateOverlaySyncState(payload);
}

bool isClientSynced() {
    std::lock_guard lock(gSyncMutex);
    return gSynced;
}

bool clientHasEquipped(std::string_view itemId, bool requireEnabled) {
    std::lock_guard lock(gSyncMutex);
    for (auto const& e : gEquipped) {
        if (e.itemId == itemId && (!requireEnabled || e.enabled)) {
            return true;
        }
    }
    return false;
}

void clientForEachEquipped(LeviCuriosEquipVisitor visitor, void* userData) {
    if (!visitor) return;
    std::vector<ClientEquippedEntry> snap;
    {
        std::lock_guard lock(gSyncMutex);
        snap = gEquipped;
    }
    for (auto const& e : snap) {
        LeviCuriosEquippedView view{
            e.slotType.c_str(),
            e.slotIndex,
            e.itemId.c_str(),
            e.enabled,
            nullptr,
        };
        if (!visitor(userData, &view)) break;
    }
}

void registerClientController() {
    resetClientState();
    InventoryBridge::instance().install();
    ui::installCuriosOverlay();
    auto& bus = ll::event::EventBus::getInstance();

    gClientTickListener = bus.emplaceListener<ll::event::world::ClientLevelTickEvent>([](auto&) {
        ++gClientTickCounter;
        auto ci = ll::service::getClientInstance();
        if (!ci || ci->isPreGame()) {
            resetClientState();
            return;
        }

        auto* lp = ci->getLocalPlayer();
        if (!lp) {
            resetClientState();
            return;
        }

        bool synced = isClientSynced();
        if (!synced && gHelloAttempts < 20 && (gClientTickCounter % 20) == 0) {
            ++gHelloAttempts;
            net::sendHelloToServer({
                {"version", "1.0.0"},
                {"abi",     LEVI_CURIOS_ABI_VERSION},
            });
        }

        auto cfg        = game::CuriosManager::instance().configSnapshot();
        auto screenName = ci->getScreenName();
        bool invOpen    = screenName.find("inventory_screen") != std::string::npos;
        if (invOpen && !gPrevInventoryOpen) {
            ui::notifyInventoryScreenOpened();
        }
        gPrevInventoryOpen = invOpen;

        bool inHud = (screenName == "hud_screen") && ci->isInGameInputEnabled() && isGameWindowForeground();
        if (!inHud) {
            gPrevMenuKeyDown = false;
            return;
        }

        if (cfg.enableClientOverlay && cfg.openMenuKeyVk > 0 && cfg.openMenuKeyVk < 256) {
            bool menuDown = (GetAsyncKeyState(cfg.openMenuKeyVk) & 0x8000) != 0;
            if (menuDown && !gPrevMenuKeyDown) {
                net::sendActionToServer({{"action", "open_form"}});
            }
            gPrevMenuKeyDown = menuDown;
        }
    });
}

void unregisterClientController() {
    ui::uninstallCuriosOverlay();
    InventoryBridge::instance().uninstall();
    if (gClientTickListener) {
        ll::event::EventBus::getInstance().removeListener(gClientTickListener);
        gClientTickListener.reset();
    }
    resetClientState();
}

} // namespace levicurios::client

#endif // LEVI_CURIOS_CLIENT
