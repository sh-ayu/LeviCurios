#include "net/Packets.h"
#include "mod/Entry.h"

#include <atomic>
#include <exception>
#include <mutex>

#include "ll/api/network/packet/PacketRegistrar.h"
#include "mc/world/actor/player/Player.h"

namespace levicurios::net {

namespace {

std::mutex           gHandlerMutex;
ServerPacketCallback gOnHello;
ServerPacketCallback gOnAction;
ClientPacketCallback gOnSync;
std::atomic<bool>    gRegistered{false};

class HelloHandler final : public ll::network::IPacketHandler {
public:
    void handle(
        NetworkIdentifier const&   netId,
        NetEventCallback&,
        ll::network::PacketSide,
        ll::network::Packet const& packet
    ) const override {
        try {
            auto const& pkt = static_cast<HelloPacket const&>(packet);
            if (!pkt.isValid()) {
                LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                    "Dropped invalid levicurios:hello packet (version={}, bodyType={})",
                    pkt.version,
                    pkt.body.type_name()
                );
                return;
            }
            ServerPacketCallback cb;
            {
                std::lock_guard lock(gHandlerMutex);
                cb = gOnHello;
            }
            if (cb) cb(netId, pkt.body);
        } catch (std::exception const& e) {
            LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                "Exception while handling levicurios:hello packet: {}",
                e.what()
            );
        } catch (...) {
            LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                "Unknown exception while handling levicurios:hello packet"
            );
        }
    }
};

class ActionHandler final : public ll::network::IPacketHandler {
public:
    void handle(
        NetworkIdentifier const&   netId,
        NetEventCallback&,
        ll::network::PacketSide,
        ll::network::Packet const& packet
    ) const override {
        try {
            auto const& pkt = static_cast<ActionPacket const&>(packet);
            if (!pkt.isValid()) {
                LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                    "Dropped invalid levicurios:action packet (version={}, bodyType={})",
                    pkt.version,
                    pkt.body.type_name()
                );
                return;
            }
            ServerPacketCallback cb;
            {
                std::lock_guard lock(gHandlerMutex);
                cb = gOnAction;
            }
            if (cb) cb(netId, pkt.body);
        } catch (std::exception const& e) {
            LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                "Exception while handling levicurios:action packet: {}",
                e.what()
            );
        } catch (...) {
            LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                "Unknown exception while handling levicurios:action packet"
            );
        }
    }
};

class SyncHandler final : public ll::network::IPacketHandler {
public:
    void handle(
        NetworkIdentifier const&,
        NetEventCallback&,
        ll::network::PacketSide,
        ll::network::Packet const& packet
    ) const override {
        try {
            auto const& pkt = static_cast<SyncStatePacket const&>(packet);
            if (!pkt.isValid()) {
                LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                    "Dropped invalid levicurios:sync packet (version={}, bodyType={})",
                    pkt.version,
                    pkt.body.type_name()
                );
                return;
            }
            ClientPacketCallback cb;
            {
                std::lock_guard lock(gHandlerMutex);
                cb = gOnSync;
            }
            if (cb) cb(pkt.body);
        } catch (std::exception const& e) {
            LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                "Exception while handling levicurios:sync packet: {}",
                e.what()
            );
        } catch (...) {
            LeviCuriosMod::getInstance().getSelf().getLogger().warn(
                "Unknown exception while handling levicurios:sync packet"
            );
        }
    }
};

HelloHandler  gHelloHandler;
ActionHandler gActionHandler;
#ifdef LEVI_CURIOS_CLIENT
SyncHandler   gSyncHandler;
#endif

} // namespace

void registerNetworkHandlers(
    ServerPacketCallback onHelloFromClient,
    ServerPacketCallback onActionFromClient,
    ClientPacketCallback onSyncFromServer
) {
    {
        std::lock_guard lock(gHandlerMutex);
        gOnHello  = std::move(onHelloFromClient);
        gOnAction = std::move(onActionFromClient);
        gOnSync   = std::move(onSyncFromServer);
    }

    HelloPacket     ensureHello;
    ActionPacket    ensureAction;
    SyncStatePacket ensureSync;
    (void)ensureHello;
    (void)ensureAction;
    (void)ensureSync;

    if (gRegistered.exchange(true)) return;

    auto& reg = ll::network::PacketRegistrar::getInstance();
    reg.registerHandler(
        ll::network::getPacketId<HelloPacket>,
        ll::network::getPacketRuntimeId<HelloPacket>,
        gHelloHandler,
        ll::network::PacketSide::Server
    );
    reg.registerHandler(
        ll::network::getPacketId<ActionPacket>,
        ll::network::getPacketRuntimeId<ActionPacket>,
        gActionHandler,
        ll::network::PacketSide::Server
    );
#ifdef LEVI_CURIOS_CLIENT
    reg.registerHandler(
        ll::network::getPacketId<SyncStatePacket>,
        ll::network::getPacketRuntimeId<SyncStatePacket>,
        gSyncHandler,
        ll::network::PacketSide::Client
    );
#endif
}

void unregisterNetworkHandlers() {
    {
        std::lock_guard lock(gHandlerMutex);
        gOnHello  = nullptr;
        gOnAction = nullptr;
        gOnSync   = nullptr;
    }
    if (!gRegistered.exchange(false)) return;

    auto& reg = ll::network::PacketRegistrar::getInstance();
    reg.unregisterHandler(ll::network::getPacketRuntimeId<HelloPacket>, ll::network::PacketSide::Server);
    reg.unregisterHandler(ll::network::getPacketRuntimeId<ActionPacket>, ll::network::PacketSide::Server);
#ifdef LEVI_CURIOS_CLIENT
    reg.unregisterHandler(ll::network::getPacketRuntimeId<SyncStatePacket>, ll::network::PacketSide::Client);
#endif
}

void sendSyncToPlayer(::Player const& player, nlohmann::json payload) {
    if (!SyncStatePacket::canSendTo(player)) return;
    SyncStatePacket pkt(std::move(payload));
    pkt.sendTo(player);
}

void sendHelloToServer(nlohmann::json payload) {
#ifdef LEVI_CURIOS_CLIENT
    if (!HelloPacket::canSendToServer()) return;
    HelloPacket pkt(std::move(payload));
    pkt.sendToServer();
#else
    (void)payload;
#endif
}

void sendActionToServer(nlohmann::json payload) {
#ifdef LEVI_CURIOS_CLIENT
    if (!ActionPacket::canSendToServer()) return;
    ActionPacket pkt(std::move(payload));
    pkt.sendToServer();
#else
    (void)payload;
#endif
}

} // namespace levicurios::net
