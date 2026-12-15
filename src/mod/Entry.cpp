#include "mod/Entry.h"

#include <string>
#include <vector>

#include "core/CuriosConfig.h"
#include "game/CuriosCommands.h"
#include "game/CuriosEvents.h"
#include "game/CuriosManager.h"
#include "net/Packets.h"

#ifdef LEVI_CURIOS_CLIENT
#include "client/ClientController.h"
#endif

#include "ll/api/mod/RegisterHelper.h"

namespace levicurios {

LeviCuriosMod& LeviCuriosMod::getInstance() {
    static LeviCuriosMod instance;
    return instance;
}

bool LeviCuriosMod::load() {
    auto& logger  = getSelf().getLogger();
    auto  dataDir = getSelf().getDataDir();

    std::vector<std::string> configWarnings;
    auto cfg = core::CuriosConfig::loadOrCreate(dataDir / "config.json", &configWarnings);
    for (auto const& w : configWarnings) {
        logger.warn("config.json: {}", w);
    }
    game::CuriosManager::instance().init(dataDir, cfg);

    logger.info(
        "LeviCurios v1.0.1 loaded (abi={}, target={})",
        LEVI_CURIOS_ABI_VERSION,
#ifdef LEVI_CURIOS_CLIENT
        "client"
#else
        "server"
#endif
    );
    return true;
}

bool LeviCuriosMod::enable() {
    auto& logger = getSelf().getLogger();

    net::registerNetworkHandlers(
        [](NetworkIdentifier const& netId, nlohmann::json const& body) {
            game::CuriosManager::instance().handleClientHello(netId, body);
        },
        [](NetworkIdentifier const& netId, nlohmann::json const& body) {
            game::CuriosManager::instance().handleClientAction(netId, body);
        },
        [](nlohmann::json const& body) {
#ifdef LEVI_CURIOS_CLIENT
            client::onSyncPacketFromServer(body);
#else
            (void)body;
#endif
        }
    );

    game::registerCuriosEvents();
    game::registerCuriosCommands();

#ifdef LEVI_CURIOS_CLIENT
    client::registerClientController();
#endif

    logger.info("LeviCurios enabled successfully.");
    return true;
}

bool LeviCuriosMod::disable() {
    auto& logger = getSelf().getLogger();
#ifdef LEVI_CURIOS_CLIENT
    client::unregisterClientController();
#endif
    game::unregisterCuriosCommands();
    game::unregisterCuriosEvents();
    net::unregisterNetworkHandlers();
    game::CuriosManager::instance().shutdown();

    logger.info("LeviCurios disabled cleanly.");
    return true;
}

} // namespace levicurios

LL_REGISTER_MOD(levicurios::LeviCuriosMod, levicurios::LeviCuriosMod::getInstance());
