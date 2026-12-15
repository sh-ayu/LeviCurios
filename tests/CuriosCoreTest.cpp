// xmake's release mode appends -DNDEBUG after add_undefines, so force assertions on here.
#undef NDEBUG

#include "core/CuriosConfig.h"
#include "core/CuriosLoadout.h"
#include "core/CuriosRegistry.h"
#include "core/JsonUtil.h"
#include "core/PlayerStore.h"
#include "levicurios/Api.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#define REQUIRE(expr)                                                                                  \
    do {                                                                                               \
        if (!(expr)) {                                                                                 \
            std::cerr << "TEST FAILED at " << __FILE__ << ":" << __LINE__ << ": " #expr << "\n";       \
            std::exit(1);                                                                              \
        }                                                                                              \
    } while (0)

#undef assert
#define assert(expr) REQUIRE(expr)

using namespace levicurios::core;

namespace {

void testSlotKeyParsing() {
    auto p1 = CuriosRegistry::parseSlotKey("hands:1");
    assert(p1 && p1->first == "hands" && p1->second == 1u);

    auto p2 = CuriosRegistry::parseSlotKey("hands_0");
    assert(p2 && p2->first == "hands" && p2->second == 0u);

    auto p3 = CuriosRegistry::parseSlotKey("head");
    assert(p3 && p3->first == "head" && p3->second == 0u);

    auto p4 = CuriosRegistry::parseSlotKey("");
    assert(!p4);
}

void testRegistryResolutionAndUnregister() {
    CuriosRegistry reg;
    CuriosConfig   cfg;

    assert(reg.requestSlotType("ModA", {"head", "", "", 1, 10}));
    assert(reg.requestSlotType("ModA", {"hands", "", "", 2, 60}));
    assert(reg.requestSlotType("ModB", {"hands", "", "", 1, 60}));
    assert(reg.requestSlotType("ModB", {"back", "", "", 1, 30}));

    // Max across mods: head=1, back=1, hands=2
    auto slots = reg.resolveActiveSlots(cfg);
    assert(slots.size() == 4);
    assert(slots[0].slotKey == "head:0");
    assert(slots[1].slotKey == "back:0");
    assert(slots[2].slotKey == "hands:0");
    assert(slots[3].slotKey == "hands:1");

    // Config override forces back=0 and ring=2
    cfg.slotOverrides["back"] = 0;
    cfg.slotOverrides["ring"] = 2;
    assert(reg.getSlotCount("back", cfg) == 0);
    assert(reg.getSlotCount("ring", cfg) == 2);

    // Unregister ModB removes its requests and items cleanly
    RegisteredItem pack;
    pack.modName         = "ModB";
    pack.itemId          = "modb:backpack";
    pack.compatibleSlots = {"back"};
    pack.displayName     = "Backpack";
    assert(reg.registerItem(pack));
    assert(reg.isItemRegistered("modb:backpack"));

    reg.unregisterMod("ModB");
    assert(!reg.isItemRegistered("modb:backpack"));
    cfg.slotOverrides.clear();
    assert(reg.getSlotCount("back", cfg) == 0);
    assert(reg.getSlotCount("hands", cfg) == 2);
}

void testLoadoutEquipToggleAndDormantProtection() {
    CuriosRegistry reg;
    CuriosConfig   cfg;
    reg.requestSlotType("Artifacts", {"feet", "", "", 1, 80});
    reg.requestSlotType("Artifacts", {"hands", "", "", 2, 60});
    reg.requestSlotType("Artifacts", {"curio", "", "", 1, 100});

    RegisteredItem hoppers;
    hoppers.modName         = "Artifacts";
    hoppers.itemId          = "artifacts:bunny_hoppers";
    hoppers.compatibleSlots = {"feet", "curio"};
    hoppers.displayName     = "Bunny Hoppers";
    hoppers.toggleable      = false;
    reg.registerItem(hoppers);

    RegisteredItem ring;
    ring.modName         = "RingsMod";
    ring.itemId          = "rings:luck_ring";
    ring.compatibleSlots = {"hands"};
    ring.displayName     = "Luck Ring";
    ring.toggleable      = true;
    ring.allowDuplicate  = true;
    reg.registerItem(ring);

    RegisteredItem claw;
    claw.modName         = "Artifacts";
    claw.itemId          = "artifacts:power_glove";
    claw.compatibleSlots = {"hands"};
    claw.displayName     = "Power Glove";
    claw.toggleable      = true;
    claw.allowDuplicate  = false;
    reg.registerItem(claw);

    PlayerLoadout lo;
    // Auto-equip Bunny Hoppers -> feet:0 with full SNBT preserved
    auto r1 = lo.equipAuto("artifacts:bunny_hoppers", "{Name:\"artifacts:bunny_hoppers\",tag:{Custom:1}}", reg, cfg);
    assert(r1.equipped && r1.slotType == "feet" && r1.index == 0u && !r1.swappedOut);
    assert(lo.hasEquipped("artifacts:bunny_hoppers", true));

    // Non-toggleable cannot toggle
    assert(!lo.toggle("feet", 0, reg));

    // Duplicate-allowed ring equips into hands:0 then hands:1
    auto r2 = lo.equipAuto("rings:luck_ring", "{Name:\"rings:luck_ring\"}", reg, cfg);
    assert(r2.equipped && r2.slotType == "hands" && r2.index == 0u);
    auto r3 = lo.equipAuto("rings:luck_ring", "{Name:\"rings:luck_ring\"}", reg, cfg);
    assert(r3.equipped && r3.slotType == "hands" && r3.index == 1u);

    // Toggle hands:0 off -> still equipped(requireEnabled=false)
    assert(lo.toggle("hands", 0, reg));
    assert(lo.hasEquippedInSlot("hands", 0, "rings:luck_ring", false));
    assert(!lo.hasEquippedInSlot("hands", 0, "rings:luck_ring", true));

    // Duplicate-disallowed power_glove swaps hands:0, then blocks equipping into hands:1
    auto r4 = lo.equipAuto("artifacts:power_glove", "{Name:\"artifacts:power_glove\"}", reg, cfg);
    assert(r4.equipped && r4.slotType == "hands" && r4.index == 0u && r4.swappedOut.has_value());
    auto r5 = lo.equipInto("hands", 1, "artifacts:power_glove", "{}", reg, cfg);
    assert(!r5.equipped);

    // JSON round-trip preserves SNBT and dormant unregistered items
    auto json     = lo.toJson();
    auto restored = PlayerLoadout::fromJson(json);
    assert(restored.get("feet", 0)->snbt == "{Name:\"artifacts:bunny_hoppers\",tag:{Custom:1}}");

    // Simulate RingsMod being temporarily uninstalled: hands:1 holds dormant rings:luck_ring
    reg.unregisterMod("RingsMod");
    assert(!reg.isItemRegistered("rings:luck_ring"));
    // Attempting to equip into dormant slot must fail (protect user data)
    auto r6 = restored.equipInto("hands", 1, "artifacts:power_glove", "{}", reg, cfg);
    assert(!r6.equipped);
    // Serializing again still keeps the dormant item intact
    auto json2     = restored.toJson();
    auto restored2 = PlayerLoadout::fromJson(json2);
    assert(restored2.get("hands", 1) != nullptr && restored2.get("hands", 1)->itemId == "rings:luck_ring");
}

void testConfigBackwardCompat() {
    nlohmann::json partial = {
        {"dropAccessoriesOnDeath", true},
        {"panelSide",              "right"},
        {"slotOverrides",          {{"ring", 4}, {"invalid", 999}}},
    };
    auto cfg = CuriosConfig::fromJson(partial);
    assert(cfg.dropAccessoriesOnDeath == true);
    assert(cfg.allowRightClickEquip == true); // default preserved
    assert(cfg.openMenuKeyVk == 0x4B);        // default preserved
    assert(cfg.showEquippedHud == false);     // vanilla Curios default: no HUD bar
    assert(cfg.buttonOffsetX == 0 && cfg.buttonOffsetY == 0);
    assert(cfg.panelSide == "right");
    assert(cfg.slotOverrides.at("ring") == 4u);
    assert(cfg.slotOverrides.at("invalid") == 32u); // clamped
}

void testPlayerStoreWorldIsolation() {
    auto tmpRoot = std::filesystem::temp_directory_path() / "levicurios_unit_test_store";
    std::error_code ec;
    std::filesystem::remove_all(tmpRoot, ec);

    PlayerStore store(tmpRoot);

    PlayerLoadout worldA;
    worldA.importSlot("head", 0, "artifacts:snorkel", "{Name:\"artifacts:snorkel\"}", true);
    assert(store.save("World Alpha", "1111-2222-3333", worldA));

    PlayerLoadout worldB;
    worldB.importSlot("feet", 0, "artifacts:flippers", "{Name:\"artifacts:flippers\"}", false);
    assert(store.save("World Beta", "1111-2222-3333", worldB));

    auto loadedA = store.load("World Alpha", "1111-2222-3333");
    auto loadedB = store.load("World Beta", "1111-2222-3333");

    assert(loadedA.hasEquipped("artifacts:snorkel", true));
    assert(!loadedA.hasEquipped("artifacts:flippers", false));
    assert(loadedB.hasEquipped("artifacts:flippers", false));
    assert(!loadedB.hasEquipped("artifacts:flippers", true));
    assert(!loadedB.hasEquipped("artifacts:snorkel", false));

    // Path traversal sanitization
    auto safe = PlayerStore::sanitizeId("../../evil/world");
    assert(safe.find('/') == std::string::npos && safe.find('\\') == std::string::npos);

    std::filesystem::remove_all(tmpRoot, ec);
}

void testPublicHeaderCompileAndNullSafety() {
    // Without LeviCurios.dll loaded in the test host process, all wrapper queries fail safely.
    assert(!levicurios::isAvailable());
    assert(!levicurios::client::isSynced());
    assert(!levicurios::client::hasEquipped("artifacts:bunny_hoppers"));
    assert(levicurios::getSlotCount("head") == 0u);

    levicurios::ModRegistration reg("TestMod");
    assert(!reg.requestSlot({"head", "頭", "Head", 1, 10}));
    levicurios::ModRegistration moved = std::move(reg);
    moved.reset();
}

void testConfigTypeMismatchAndMalformedFile() {
    nlohmann::json badTypes = {
        {"schemaVersion",          "one"                                         },
        {"dropAccessoriesOnDeath", 123                                           },
        {"allowRightClickEquip",   "false"                                       },
        {"openMenuKeyVk",          "K"                                           },
        {"enableClientOverlay",    "true"                                        },
        {"showEquippedHud",        1                                             },
        {"panelSide",              42                                            },
        {"maxVisibleSlots",        "8"                                           },
        {"buttonOffsetX",          true                                          },
        {"buttonOffsetY",          1.5                                           },
        {"panelOffsetX",           nlohmann::json::array({1, 2})                 },
        {"panelOffsetY",           nullptr                                       },
        {"slotOverrides",          {{"ring", "two"}, {"feet", 2}, {"bad", true}} },
    };

    std::vector<std::string> warnings;
    auto                     cfg = CuriosConfig::fromJson(badTypes, &warnings);
    assert(cfg.schemaVersion == 1);
    assert(cfg.dropAccessoriesOnDeath == false);
    assert(cfg.allowRightClickEquip == true);
    assert(cfg.openMenuKeyVk == 0x4B);
    assert(cfg.enableClientOverlay == true);
    assert(cfg.showEquippedHud == false);
    assert(cfg.panelSide == "left");
    assert(cfg.maxVisibleSlots == 8);
    assert(cfg.buttonOffsetX == 0 && cfg.buttonOffsetY == 0);
    assert(cfg.panelOffsetX == 0 && cfg.panelOffsetY == 0);
    assert(cfg.slotOverrides.size() == 1);
    assert(cfg.slotOverrides.at("feet") == 2u);
    assert(warnings.size() >= 12);

    // Non-object slotOverrides and non-object root must not throw
    std::vector<std::string> w2;
    auto                     cfg2 = CuriosConfig::fromJson(nlohmann::json{{"slotOverrides", "not_object"}}, &w2);
    assert(cfg2.slotOverrides.empty() && !w2.empty());

    std::vector<std::string> w3;
    auto                     cfg3 = CuriosConfig::fromJson(nlohmann::json::array({1, 2, 3}), &w3);
    assert(cfg3.openMenuKeyVk == 0x4B && !w3.empty());

    // File-level loadOrCreate with type mismatch and with broken JSON syntax
    auto            tmpDir = std::filesystem::temp_directory_path() / "levicurios_unit_test_config";
    std::error_code ec;
    std::filesystem::remove_all(tmpDir, ec);
    std::filesystem::create_directories(tmpDir, ec);

    auto typedPath = tmpDir / "typed_bad.json";
    {
        std::ofstream out(typedPath, std::ios::binary | std::ios::trunc);
        out << R"({"openMenuKeyVk":"K","enableClientOverlay":"true","panelSide":"right"})";
    }
    std::vector<std::string> fileWarnings;
    auto                     loadedTyped = CuriosConfig::loadOrCreate(typedPath, &fileWarnings);
    assert(loadedTyped.openMenuKeyVk == 0x4B);
    assert(loadedTyped.enableClientOverlay == true);
    assert(loadedTyped.panelSide == "right");
    assert(fileWarnings.size() == 2);

    auto brokenPath = tmpDir / "broken.json";
    {
        std::ofstream out(brokenPath, std::ios::binary | std::ios::trunc);
        out << "{ not valid json";
    }
    std::vector<std::string> brokenWarnings;
    auto                     loadedBroken = CuriosConfig::loadOrCreate(brokenPath, &brokenWarnings);
    assert(loadedBroken.openMenuKeyVk == 0x4B);
    assert(!brokenWarnings.empty());

    std::filesystem::remove_all(tmpDir, ec);
}

void testPacketActionJsonTypeMismatch() {
    // Exact review reproducers: must never throw and must be rejected
    auto r1 = jsonutil::parseClientAction(nlohmann::json{{"action", 1}});
    assert(!r1.valid && !r1.error.empty());

    auto r2 = jsonutil::parseClientAction(nlohmann::json{{"action", "equip_inv"}, {"invSlot", "x"}});
    assert(!r2.valid && !r2.error.empty());

    auto r3 = jsonutil::parseClientAction(nlohmann::json{{"action", "equip_inv"}, {"invSlot", 0}, {"slotType", 123}});
    assert(!r3.valid && !r3.error.empty());

    auto r4 = jsonutil::parseClientAction(nlohmann::json{{"action", "equip_inv"}, {"invSlot", 0}, {"slotIndex", "0"}});
    assert(!r4.valid && !r4.error.empty());

    auto r5 = jsonutil::parseClientAction(nlohmann::json{{"action", "equip_inv"}, {"invSlot", 0}, {"quiet", "yes"}});
    assert(!r5.valid && !r5.error.empty());

    auto r6 = jsonutil::parseClientAction(nlohmann::json{{"action", "unequip"}, {"slot", 42}});
    assert(!r6.valid && !r6.error.empty());

    auto r7 = jsonutil::parseClientAction(nlohmann::json{{"action", "unequip_to_cursor"}, {"slot", nullptr}});
    assert(!r7.valid && !r7.error.empty());

    auto r8 = jsonutil::parseClientAction(nlohmann::json{{"action", "toggle"}, {"slot", true}});
    assert(!r8.valid && !r8.error.empty());

    auto r9 = jsonutil::parseClientAction(nlohmann::json::array({1, 2}));
    assert(!r9.valid && !r9.error.empty());

    auto r10 = jsonutil::parseClientAction(nlohmann::json{{"action", "unknown_op"}});
    assert(!r10.valid && !r10.error.empty());

    // Valid actions still parse accurately
    auto ok1 = jsonutil::parseClientAction(nlohmann::json{
        {"action",        "equip_inv"},
        {"invSlot",       3          },
        {"slotType",      "feet"     },
        {"slotIndex",     0          },
        {"onlyIfEmpty",   false      },
        {"quiet",         true       },
        {"pickUpSwapped", true       },
    });
    assert(ok1.valid && ok1.action == "equip_inv" && ok1.invSlot == 3 && ok1.slotType == "feet" && ok1.slotIndex == 0);
    assert(!ok1.onlyIfEmpty && ok1.quiet && ok1.pickUpSwapped);

    auto ok2 = jsonutil::parseClientAction(nlohmann::json{{"action", "unequip"}, {"slot", "feet:0"}, {"quiet", true}});
    assert(ok2.valid && ok2.action == "unequip" && ok2.slot == "feet:0" && ok2.quiet);

    auto ok3 = jsonutil::parseClientAction(nlohmann::json{{"action", "request_sync"}});
    assert(ok3.valid && ok3.action == "request_sync");
}

void testSyncPayloadAndLoadoutTypeMismatch() {
    nlohmann::json badSync = {
        {"slots",
         nlohmann::json::array({
             123,
             {
                 {"slot", "feet:0"},
                 {"slotType", "feet"},
                 {"slotIndex", "zero"},
                 {"label", 99},
                 {"itemId", 456},
                 {"enabled", "yes"},
                 {"toggle", 1},
             },
             {
                 {"slot", "head:0"},
                 {"slotType", "head"},
                 {"slotIndex", 0},
                 {"itemId", "artifacts:snorkel"},
                 {"enabled", false},
                 {"toggle", true},
             },
         })},
        {"bagItems",
         nlohmann::json::array({
             {{"invSlot", "0"}, {"itemId", "artifacts:snorkel"}, {"compatibleSlots", nlohmann::json::array({1, "head"})}},
             {{"invSlot", 2}, {"itemId", "artifacts:flippers"}, {"compatibleSlots", nlohmann::json::array({"feet", 9})}},
         })},
        {"pickUpInvSlot", "bad"},
        {"pickUpItemId",  777  },
    };

    std::vector<std::string> warnings;
    auto                     parsed = jsonutil::parseSyncPayload(badSync, &warnings);
    assert(parsed.valid);
    assert(!warnings.empty());
    assert(parsed.slots.size() == 2);
    assert(!parsed.slots[0].occupied && parsed.slots[0].slotIndex == 0u && parsed.slots[0].enabled == true);
    assert(parsed.slots[1].occupied && parsed.slots[1].itemId == "artifacts:snorkel" && !parsed.slots[1].enabled);
    assert(parsed.bag.size() == 1 && parsed.bag[0].invSlot == 2 && parsed.bag[0].compatibleSlots.size() == 1);
    assert(!parsed.pickUpInvSlot.has_value());

    // Non-object sync payload
    std::vector<std::string> w2;
    auto                     parsed2 = jsonutil::parseSyncPayload(nlohmann::json::array(), &w2);
    assert(!parsed2.valid && !w2.empty());

    // Malformed PlayerLoadout JSON
    nlohmann::json badLoadout = {
        {"slots",
         {
             {"head:0", {{"itemId", 123}, {"enabled", "yes"}, {"snbt", 999}}},
             {"feet:0", {{"itemId", "artifacts:flippers"}, {"enabled", "bad"}, {"snbt", 42}}},
         }},
    };
    auto lo = PlayerLoadout::fromJson(badLoadout);
    assert(lo.get("head", 0) == nullptr);
    assert(lo.get("feet", 0) != nullptr && lo.get("feet", 0)->itemId == "artifacts:flippers");
    assert(lo.get("feet", 0)->enabled == true && lo.get("feet", 0)->snbt.empty());
}

} // namespace

int main() {
    testSlotKeyParsing();
    testRegistryResolutionAndUnregister();
    testLoadoutEquipToggleAndDormantProtection();
    testConfigBackwardCompat();
    testConfigTypeMismatchAndMalformedFile();
    testPacketActionJsonTypeMismatch();
    testSyncPayloadAndLoadoutTypeMismatch();
    testPlayerStoreWorldIsolation();
    testPublicHeaderCompileAndNullSafety();
    std::cout << "All LeviCurios core tests passed!\n";
    return 0;
}
