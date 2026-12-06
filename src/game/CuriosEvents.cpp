#include "game/CuriosEvents.h"

#include "game/CuriosManager.h"

#include <vector>

#include "ll/api/event/EventBus.h"
#include "ll/api/event/ListenerBase.h"
#include "ll/api/event/player/PlayerDieEvent.h"
#include "ll/api/event/player/PlayerDisconnectEvent.h"
#include "ll/api/event/player/PlayerJoinEvent.h"
#include "ll/api/event/player/PlayerUseItemEvent.h"
#include "ll/api/event/world/ServerLevelTickEvent.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/item/ItemStack.h"

namespace levicurios::game {

namespace {
std::vector<ll::event::ListenerPtr> gListeners;
} // namespace

void registerCuriosEvents() {
    auto& bus = ll::event::EventBus::getInstance();

    gListeners.push_back(bus.emplaceListener<ll::event::player::PlayerJoinEvent>([](auto& ev) {
        auto& mgr = CuriosManager::instance();
        mgr.loadPlayer(ev.self());
        mgr.syncPlayerState(ev.self(), true);
    }));

    gListeners.push_back(bus.emplaceListener<ll::event::player::PlayerDisconnectEvent>([](auto& ev) {
        CuriosManager::instance().saveAndUnload(ev.self());
    }));

    gListeners.push_back(bus.emplaceListener<ll::event::world::ServerLevelTickEvent>([](auto&) {
        CuriosManager::instance().tickServer();
    }));

    gListeners.push_back(bus.emplaceListener<ll::event::player::PlayerUseItemEvent>([](auto& ev) {
        auto& mgr = CuriosManager::instance();
        auto  cfg = mgr.configSnapshot();
        if (!cfg.allowRightClickEquip) return;

        auto const& item = ev.item();
        if (item.isNull()) return;
        auto def = mgr.registry().findItem(item.getTypeName());
        if (!def || !def->allowRightClickEquip) return;

        auto&       player = ev.self();
        auto const& held   = player.getSelectedItem();
        if (held.isNull() || held.getTypeName() != item.getTypeName()) return;

        if (mgr.equipFromSelectedHand(player)) {
            ev.cancel();
        }
    }));

    gListeners.push_back(bus.emplaceListener<ll::event::player::PlayerDieEvent>([](auto& ev) {
        CuriosManager::instance().handlePlayerDeath(ev.self());
    }));
}

void unregisterCuriosEvents() {
    auto& bus = ll::event::EventBus::getInstance();
    for (auto& l : gListeners) {
        bus.removeListener(l);
    }
    gListeners.clear();
}

} // namespace levicurios::game
