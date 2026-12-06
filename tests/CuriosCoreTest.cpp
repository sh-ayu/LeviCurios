#include "core/CuriosConfig.h"
#include "core/CuriosLoadout.h"
#include "core/CuriosRegistry.h"
#include "core/PlayerStore.h"
#include "levicurios/Api.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>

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

} // namespace

int main() {
    testSlotKeyParsing();
    testRegistryResolutionAndUnregister();
    testLoadoutEquipToggleAndDormantProtection();
    testConfigBackwardCompat();
    testPlayerStoreWorldIsolation();
    testPublicHeaderCompileAndNullSafety();
    std::cout << "All LeviCurios core tests passed!\n";
    return 0;
}
