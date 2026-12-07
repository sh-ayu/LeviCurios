# LeviCurios

[日本語](README.ja.md)

![LeviCurios icon](assets/icon.png)

A universal accessory slots library mod (Curios / Trinkets-style) for Minecraft Bedrock Edition **1.26.60** on **LeviLamina 26.60.x** (`client` and `server` / BDS).

## Features

- **Dynamic slot registry**: Mods declare the slot types and minimum counts they need (`head`, `necklace`, `back`, `body`, `belt`, `hands`, `ring`, `feet`, `charm`, `curio`, or custom types). LeviCurios merges requests using the maximum requested count, with server-side overrides via `config.json`.
- **Full NBT persistence & world isolation**: Equipped `ItemStack` instances are stored as complete SNBT (preserving enchantments, custom names, lore, durability, and custom NBT) in per-world files (`data/worlds/<worldId>/players/<uuid>.json`). Unregistered items from temporarily disabled mods are preserved dormant instead of deleted.
- **Stable two-layer DLL API (no `.lib` link required)**:
  - [`include/levicurios/CAbi.h`](include/levicurios/CAbi.h): Versioned C ABI (`levi_curios_get_api`) safe across DLL and allocator boundaries.
  - [`include/levicurios/Api.hpp`](include/levicurios/Api.hpp): Header-only C++20 wrapper with automatic `GetProcAddress` binding, RAII `ModRegistration` cleanup, and both server-side and client-synced loadout queries.
- **Vanilla-faithful Curios inventory UI (`client`)**:
  - Small Curios toggle button anchored to the live player preview box (`UIControl` visual tree).
  - Classic vanilla bevel panel with 18×18 recessed slots, 10 built-in body-part silhouettes (no resource pack required), vanilla tooltips, automatic multi-column / scrollbar layout, and vanilla-like inventory controls (click/drag to pick up, equip, or swap; Shift+Left-Click to quick equip/unequip; Right-Click to toggle).
  - Automatically attaches to the left of the inventory when closed, and flips to the right of the inventory while the recipe/creative book is open.
- **Vanilla client & BDS compatibility**:
  - Custom companion packets use `Optional = true`, so vanilla Bedrock clients can join servers without errors.
  - Built-in `/curios` (alias `/acc`) command, `SimpleForm` equipment UI, and right-click equipping work for both companion and vanilla clients.

## Compatibility & Installation

Targets Minecraft Bedrock **1.26.60** (Windows x64) with **LeviLamina 26.60.7+** (built against `26.60.10`).

- **LeviLauncher**: [Install LeviCurios](levilauncher://install/github.com/sh-ayu/LeviCurios?version=1.0.1)
- **lip**:
  ```powershell
  lip install github.com/sh-ayu/LeviCurios
  ```
- **Manual install**: Download `LeviCurios-client-windows-x64.zip` (for Minecraft for Windows) or `LeviCurios-server-windows-x64.zip` (for BDS) from [Releases](https://github.com/sh-ayu/LeviCurios/releases), extract the `LeviCurios` folder into `mods/`, and restart.

> Note: When no dependent accessory mods are installed and `slotOverrides` is empty, the Curios button and panel stay hidden so your vanilla inventory remains uncluttered.

## Commands

| Command | Permission | Description |
| --- | --- | --- |
| `/curios` (`/acc`) | Any | Open the accessory equipment form UI |
| `/curios equip` | Any | Equip the registered accessory in your selected hand |
| `/curios unequip <slot>` | Any | Unequip a slot (e.g. `head`, `hands:0`, `feet`) |
| `/curios toggle <slot>` | Any | Toggle a toggleable accessory ON/OFF |
| `/curios list` | Any | List active slots and equipped accessories |
| `/curios clear` | Any | Unequip all your accessories back to inventory |
| `/curios reload` | OP | Reload `data/config.json` |

## Configuration (`mods/LeviCurios/data/config.json`)

| Key | Default | Description |
| --- | --- | --- |
| `dropAccessoriesOnDeath` | `false` | Default death drop rule when an item uses `InheritConfig` |
| `allowRightClickEquip` | `true` | Allow equipping registered accessories by right-clicking in hand |
| `slotOverrides` | `{}` | Map of `slotType -> count` to force slot counts (e.g. `{"ring": 2}`) |
| `openMenuKeyVk` | `75` (`K`) | Client hotkey (Win32 VK) to open the fallback equipment form |
| `enableClientOverlay` | `true` | Enable the Curios inventory button and side panel on client |
| `showEquippedHud` | `false` | Optional bottom-right equipped icons HUD bar |
| `panelSide` | `"left"` | Preferred side (`"left"` or `"right"`) when recipe book is closed |
| `maxVisibleSlots` | `8` | Rows per column before enabling scrolling |
| `buttonOffsetX` / `buttonOffsetY` | `0` | Pixel offset to fine-tune toggle button position |
| `panelOffsetX` / `panelOffsetY` | `0` | Pixel offset to fine-tune panel position |

## Developer Quick Start

1. Declare dependency in your mod's `manifest.json`:
   ```json
   "dependencies": [
     { "name": "LeviCurios", "version": ">=1.0.0" }
   ]
   ```
2. Copy or include [`include/levicurios/CAbi.h`](include/levicurios/CAbi.h) and [`include/levicurios/Api.hpp`](include/levicurios/Api.hpp). No `.lib` linking is required.
3. Register slots and items in `enable()`, and keep `levicurios::ModRegistration` alive until `disable()`:
   ```cpp
   #include "levicurios/Api.hpp"

   levicurios::ModRegistration gCuriosReg("MyMod");

   // In enable():
   gCuriosReg.requestSlot({"ring", "指輪", "Ring", 2, 70});
   gCuriosReg.registerItem({
       .itemId          = "mymod:lucky_ring",
       .compatibleSlots = {"ring", "curio"},
       .displayName     = "Lucky Ring",
       .summary         = "Grants a luck bonus while worn.",
       .iconTexture     = "textures/items/lucky_ring",
       .toggleable      = true,
       .onEquip         = [](Player& p, levicurios::SlotRef const&, ItemStack const&) { /* ... */ },
       .onUnequip       = [](Player& p, levicurios::SlotRef const&, ItemStack const&) { /* ... */ },
   });

   // Server-side query:
   if (levicurios::hasEquipped(player, "mymod:lucky_ring")) { /* ... */ }

   // Client-side synced query (LL_PLAT_C):
   if (levicurios::client::hasEquipped("mymod:lucky_ring")) { /* ... */ }

   // In disable():
   gCuriosReg.reset();
   ```

## Building

Requires xmake 3.x and `clang-cl` on Windows x64:

```powershell
# Unit tests
xmake f -m release --target_type=client -y
xmake build levicurios_tests
xmake run levicurios_tests

# Client DLL + ZIP (bin/client/LeviCurios-client-windows-x64.zip)
xmake f -m release --target_type=client -y
xmake build LeviCurios

# Server (BDS) DLL + ZIP (bin/server/LeviCurios-server-windows-x64.zip)
xmake f -m release --target_type=server -y
xmake build LeviCurios
```

## Credits & License

Inspired by [Curios API](https://github.com/TheIllusiveC4/Curios) for Java Edition. This is an independent, unofficial Bedrock Edition implementation written from scratch under the [MIT License](LICENSE), containing no upstream code or assets.
