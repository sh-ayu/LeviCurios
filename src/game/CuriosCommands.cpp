#include "game/CuriosCommands.h"

#include "game/CuriosManager.h"

#include <format>
#include <string>

#include "ll/api/command/CommandHandle.h"
#include "ll/api/command/CommandRegistrar.h"
#include "ll/api/event/EventBus.h"
#include "ll/api/event/ListenerBase.h"
#include "ll/api/event/command/ServerCommandRegisterEvent.h"
#include "ll/api/service/Bedrock.h"
#include "mc/server/commands/CommandOrigin.h"
#include "mc/server/commands/CommandOutput.h"
#include "mc/server/commands/CommandPermissionLevel.h"
#include "mc/world/actor/player/Player.h"

namespace levicurios::game {

struct SlotArgParam {
    std::string target;
};

namespace {

ll::event::ListenerPtr gCmdRegisterListener;

::Player* originPlayer(CommandOrigin const& origin) {
    auto* entity = origin.getEntity();
    if (!entity || !entity->isType(::ActorType::Player)) return nullptr;
    return static_cast<::Player*>(entity);
}

void registerCommandsNow() {
    if (!ll::service::getCommandRegistry(false)) return;

    auto& registrar = ll::command::CommandRegistrar::getServerInstance();
    auto& cmd       = registrar.getOrCreateCommand(
        "curios",
        "Manage universal accessory slots (LeviCurios)",
        CommandPermissionLevel::Any
    );
    cmd.alias("acc");

    // /curios -> open equipment form
    cmd.overload().execute([](CommandOrigin const& origin, CommandOutput& output) {
        auto* player = originPlayer(origin);
        if (!player) {
            output.error("This command can only be used by a player.");
            return;
        }
        CuriosManager::instance().openEquipmentForm(*player);
    });

    // /curios equip -> equip item in selected hand
    cmd.overload().text("equip").execute([](CommandOrigin const& origin, CommandOutput& output) {
        auto* player = originPlayer(origin);
        if (!player) {
            output.error("Player only.");
            return;
        }
        if (!CuriosManager::instance().equipFromSelectedHand(*player)) {
            output.error("手に装備可能なアクセサリを持っていません。");
        }
    });

    // /curios unequip <slot>  (e.g. head, hands:0, hands_1)
    cmd.overload<SlotArgParam>().text("unequip").required("target").execute(
        [](CommandOrigin const& origin, CommandOutput& output, SlotArgParam const& param) {
            auto* player = originPlayer(origin);
            if (!player) {
                output.error("Player only.");
                return;
            }
            auto parsed = core::CuriosRegistry::parseSlotKey(param.target);
            if (!parsed) {
                output.error("無効なスロット指定です (例: head, hands:0, feet)");
                return;
            }
            if (!CuriosManager::instance().unequipSlot(*player, parsed->first, parsed->second)) {
                output.error("指定スロットは空か、外せませんでした。");
            }
        }
    );

    // /curios toggle <slot>
    cmd.overload<SlotArgParam>().text("toggle").required("target").execute(
        [](CommandOrigin const& origin, CommandOutput& output, SlotArgParam const& param) {
            auto* player = originPlayer(origin);
            if (!player) {
                output.error("Player only.");
                return;
            }
            auto parsed = core::CuriosRegistry::parseSlotKey(param.target);
            if (!parsed) {
                output.error("無効なスロット指定です (例: head, hands:0, feet)");
                return;
            }
            if (!CuriosManager::instance().toggleSlot(*player, parsed->first, parsed->second)) {
                output.error("指定スロットにトグル可能なアクセサリがありません。");
            }
        }
    );

    // /curios list
    cmd.overload().text("list").execute([](CommandOrigin const& origin, CommandOutput& output) {
        auto& mgr   = CuriosManager::instance();
        auto  cfg   = mgr.configSnapshot();
        auto  slots = mgr.registry().resolveActiveSlots(cfg);

        auto* player = originPlayer(origin);
        if (!player) {
            output.success(
                "LeviCurios: {} mods, {} items, {} active slots.",
                mgr.registry().registeredModCount(),
                mgr.registry().registeredItemCount(),
                slots.size()
            );
            return;
        }

        player->sendMessage(std::format(
            "§b=== LeviCurios 装備スロット ({} MOD / {} アイテム登録済) ===",
            mgr.registry().registeredModCount(),
            mgr.registry().registeredItemCount()
        ));
        if (slots.empty()) {
            player->sendMessage("§7有効なスロットがありません。");
            return;
        }
        std::unordered_map<std::string, std::pair<std::string, bool>> equippedMap;
        mgr.forEachEquipped(
            *player,
            [](void* ud, LeviCuriosEquippedView const* v) -> bool {
                auto& m = *static_cast<std::unordered_map<std::string, std::pair<std::string, bool>>*>(ud);
                m[core::CuriosRegistry::makeSlotKey(v->slotType, v->slotIndex)] = {v->itemId, v->enabled};
                return true;
            },
            &equippedMap
        );

        for (auto const& s : slots) {
            auto it = equippedMap.find(s.slotKey);
            if (it != equippedMap.end()) {
                auto def = mgr.registry().findItem(it->second.first);
                if (def) {
                    player->sendMessage(std::format(
                        "§7[{} / {}] §f{} §8({}) {}",
                        s.labelJa,
                        s.slotKey,
                        def->displayName,
                        def->modName,
                        def->toggleable ? (it->second.second ? "§aON" : "§cOFF") : ""
                    ));
                    continue;
                }
            }
            player->sendMessage(std::format("§7[{} / {}] §8(空き)", s.labelJa, s.slotKey));
        }
    });

    // /curios clear  (returns all equipped accessories to player's inventory; OP or self)
    cmd.overload().text("clear").execute([](CommandOrigin const& origin, CommandOutput& output) {
        auto* player = originPlayer(origin);
        if (!player) {
            output.error("Player only.");
            return;
        }
        int n = CuriosManager::instance().clearPlayer(*player, true);
        output.success("{} 個のアクセサリを外しました。", n);
    });

    // /curios reload (OP / GameDirectors+)
    cmd.overload().text("reload").execute([](CommandOrigin const& origin, CommandOutput& output) {
        if (origin.getPermissionsLevel() < CommandPermissionLevel::GameDirectors) {
            output.error("権限が不足しています (OP権限が必要です)。");
            return;
        }
        if (CuriosManager::instance().reloadConfig()) {
            output.success("LeviCurios の config.json を再読み込みしました。");
        } else {
            output.error("config.json の再読み込みに失敗しました。");
        }
    });
}

} // namespace

void registerCuriosCommands() {
    auto& bus = ll::event::EventBus::getInstance();
    if (!gCmdRegisterListener) {
        gCmdRegisterListener = bus.emplaceListener<ll::event::command::ServerCommandRegisterEvent>(
            [](auto const&) { registerCommandsNow(); }
        );
    }
    if (ll::service::getCommandRegistry(false)) {
        registerCommandsNow();
    }
}

void unregisterCuriosCommands() {
    if (gCmdRegisterListener) {
        ll::event::EventBus::getInstance().removeListener(gCmdRegisterListener);
        gCmdRegisterListener.reset();
    }
}

} // namespace levicurios::game
