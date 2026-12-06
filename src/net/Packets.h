#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "ll/api/network/packet/Packet.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/deps/core/utility/ReadOnlyBinaryStream.h"
#include "nlohmann/json.hpp"

class Player;

namespace levicurios::net {

inline constexpr std::uint16_t kProtocolVersion = 1;
inline constexpr std::uint64_t kMaxServerBody   = 256u * 1024u;
inline constexpr std::uint64_t kMaxClientBody   = 16u * 1024u;

template <class Derived, std::uint64_t MaxBody>
class CuriosJsonPacket : public ll::network::PacketBase<Derived> {
public:
    static constexpr bool Optional = true;

    std::uint16_t  version{kProtocolVersion};
    nlohmann::json body{nlohmann::json::object()};

    CuriosJsonPacket() = default;
    explicit CuriosJsonPacket(nlohmann::json payload) : body(std::move(payload)) {}

    void write(::BinaryStream& stream) const override {
        stream.writeUnsignedShort(version, "version", "");
        stream.writeString(body.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), "body", "");
    }

    [[nodiscard]] ::Bedrock::Result<void> read(::ReadOnlyBinaryStream& stream) override {
        auto ver = stream.getUnsignedShort();
        if (!ver) return nonstd::make_unexpected(ver.error());
        version = ver.value();

        auto str = stream.getString(MaxBody);
        if (!str) return nonstd::make_unexpected(str.error());
        body = nlohmann::json::parse(str.value(), nullptr, false);
        return {};
    }

    [[nodiscard]] bool isValid() const noexcept { return version == kProtocolVersion && body.is_object(); }
};

class HelloPacket final : public CuriosJsonPacket<HelloPacket, kMaxClientBody> {
public:
    static constexpr std::string_view CustomPacketId = "levicurios:hello";
    using CuriosJsonPacket::CuriosJsonPacket;
};

class ActionPacket final : public CuriosJsonPacket<ActionPacket, kMaxClientBody> {
public:
    static constexpr std::string_view CustomPacketId = "levicurios:action";
    using CuriosJsonPacket::CuriosJsonPacket;
};

class SyncStatePacket final : public CuriosJsonPacket<SyncStatePacket, kMaxServerBody> {
public:
    static constexpr std::string_view CustomPacketId = "levicurios:sync";
    using CuriosJsonPacket::CuriosJsonPacket;
};

using ServerPacketCallback = std::function<void(NetworkIdentifier const&, nlohmann::json const&)>;
using ClientPacketCallback = std::function<void(nlohmann::json const&)>;

void registerNetworkHandlers(
    ServerPacketCallback onHelloFromClient,
    ServerPacketCallback onActionFromClient,
    ClientPacketCallback onSyncFromServer
);

void unregisterNetworkHandlers();

void sendSyncToPlayer(::Player const& player, nlohmann::json payload);
void sendHelloToServer(nlohmann::json payload);
void sendActionToServer(nlohmann::json payload);

} // namespace levicurios::net
