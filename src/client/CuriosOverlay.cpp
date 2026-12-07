#include "client/CuriosOverlay.h"

#ifdef LEVI_CURIOS_CLIENT

#include "client/InventoryBridge.h"
#include "client/NativePainter.h"
#include "client/SlotIcons.h"
#include "game/CuriosManager.h"
#include "net/Packets.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include "ll/api/event/EventBus.h"
#include "ll/api/event/ListenerBase.h"
#include "ll/api/event/input/MouseInputEvent.h"
#include "ll/api/event/render/UIRenderEvent.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/service/Bedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/gui/GuiData.h"
#include "mc/client/gui/controls/CustomRenderComponent.h"
#include "mc/client/gui/controls/SpriteComponent.h"
#include "mc/client/gui/controls/TextComponent.h"
#include "mc/client/gui/controls/UIControl.h"
#include "mc/client/gui/controls/VisualTree.h"
#include "mc/client/gui/controls/renderers/InventoryItemRenderer.h"
#include "mc/client/gui/screens/ComponentRenderBatch.h"
#include "mc/client/gui/screens/ScreenView.h"
#include "mc/client/gui/screens/UIScene.h"
#include "mc/client/renderer/screen/MinecraftUIRenderContext.h"
#include "mc/deps/input/MouseAction.h"

namespace levicurios::client::ui {

namespace {

struct SyncedSlot {
    std::string   slotKey;
    std::string   slotType;
    std::uint32_t slotIndex{0};
    std::string   label;
    bool          occupied{false};
    std::string   itemId;
    std::string   name;
    std::string   summary;
    std::string   icon;
    std::string   modName;
    bool          enabled{true};
    bool          toggleable{false};
};

struct SyncedBagItem {
    int                      invSlot{-1};
    std::string              itemId;
    std::string              icon;
    std::vector<std::string> compatibleSlots;
};

struct OverlayModel {
    bool                       connected{false};
    std::vector<SyncedSlot>    slots;
    std::vector<SyncedBagItem> bag;
};

enum class HitKind : std::uint8_t {
    None,
    TogglePanelBtn,
    CurioSlot,
};

struct HitTarget {
    UiRect        rect;
    HitKind       kind{HitKind::None};
    std::string   slotKey;
    std::string   slotType;
    std::uint32_t slotIndex{0};
    bool          occupied{false};
    bool          toggleable{false};
};

struct HitLayout {
    bool                   active{false};
    UiRect                 buttonRect{};
    bool                   panelVisible{false};
    UiRect                 panelRect{};
    int                    maxScrollRow{0};
    std::vector<HitTarget> targets;

    [[nodiscard]] bool containsInteractive(float x, float y) const noexcept {
        if (buttonRect.contains(x, y)) return true;
        if (panelVisible && panelRect.contains(x, y)) return true;
        return false;
    }
};

std::mutex             gModelMutex;
OverlayModel           gModel;
std::mutex             gLayoutMutex;
HitLayout              gLayout;

std::atomic<float>     gInvGuiScale{1.0f};
std::atomic<float>     gMouseX{-1000.0f};
std::atomic<float>     gMouseY{-1000.0f};
std::atomic<bool>      gPanelOpen{false};
std::atomic<int>       gScrollRow{0};
std::atomic<bool>          gLeftDown{false};
std::atomic<bool>          gRightDown{false};
std::atomic<bool>          gSwallowNextLeftUp{false};
std::atomic<bool>          gDragStartedOutside{false};
std::atomic<std::uint64_t> gUnequipGuardUntilMs{0};

std::uint64_t monotonicMs() noexcept {
    using namespace std::chrono;
    return static_cast<std::uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

ll::event::ListenerPtr gBeforeRenderListener;
ll::event::ListenerPtr gRenderListener;
ll::event::ListenerPtr gMouseListener;

std::atomic<bool> gRenderHooksInstalled{false};
std::atomic<bool> gRenderHooksActive{false};
std::atomic<int>  gRenderHookInFlight{0};

struct PendingRenderFrame {
    bool                        active{false};
    bool                        rendered{false};
    bool                        inSharedMesh{false};
    ::ScreenView*               view{nullptr};
    ::MinecraftUIRenderContext* ctx{nullptr};
    OverlayModel                model{};
    core::CuriosConfig          cfg{};
};

thread_local PendingRenderFrame gPendingFrame{};

struct RenderHookGuard {
    RenderHookGuard() noexcept { gRenderHookInFlight.fetch_add(1, std::memory_order_acq_rel); }
    ~RenderHookGuard() noexcept { gRenderHookInFlight.fetch_sub(1, std::memory_order_acq_rel); }
};

bool isOverlayForegroundControl(::UIControl const* ctrl) noexcept {
    std::shared_ptr<::UIControl> holder;
    int                          hop = 0;
    while (ctrl && hop++ < 16) {
        auto const& name = ctrl->mName.get();
        if (name == "inventory_selected_icon_button" || name == "flying_item_renderer") {
            return true;
        }
        holder = ctrl->mParent.lock();
        ctrl   = holder.get();
    }
    return false;
}

bool batchContainsOverlayForeground(::ComponentRenderBatch const& batch) noexcept {
    for (auto* c : batch.mCustomRenderInstances.get()) {
        if (c && isOverlayForegroundControl(&c->mOwner)) return true;
    }
    for (auto* s : batch.mSpriteInstances.get()) {
        if (s && isOverlayForegroundControl(&s->mOwner)) return true;
    }
    for (auto* t : batch.mTextInstances.get()) {
        if (t && isOverlayForegroundControl(&t->mOwner)) return true;
    }
    return false;
}

bool isInventoryLikeScreen(std::string const& screenName) {
    return screenName.find("inventory_screen") != std::string::npos;
}

bool isShiftDown() noexcept { return (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0; }

std::vector<std::string> wrapUtf8(NativePainter const& p, std::string const& s, float maxW, float scale) {
    std::vector<std::string> lines;
    if (s.empty()) return lines;
    std::string cur;
    std::size_t i = 0;
    while (i < s.size()) {
        unsigned char c   = static_cast<unsigned char>(s[i]);
        std::size_t   len = 1;
        if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        if (i + len > s.size()) break;
        auto        ch   = s.substr(i, len);
        std::string next = cur + ch;
        if (!cur.empty() && p.textWidth(next, scale) > maxW) {
            lines.push_back(std::move(cur));
            cur = ch;
        } else {
            cur = std::move(next);
        }
        i += len;
    }
    if (!cur.empty()) lines.push_back(std::move(cur));
    return lines;
}

// Vanilla Minecraft tooltip (#100010 body + purple inner border)
void drawVanillaTooltip(
    NativePainter&     p,
    UiRect             screen,
    float              mx,
    float              my,
    std::string const& title,
    std::string const& tag,
    std::string const& summary,
    std::string const& modName,
    std::string const& hint
) {
    constexpr float kPadX    = 4.0f;
    constexpr float kPadY    = 4.0f;
    constexpr float kMaxBody = 172.0f;
    constexpr float kScaleT  = 1.0f;
    constexpr float kScaleB  = 0.85f;

    auto bodyLines = wrapUtf8(p, summary, kMaxBody, kScaleB);

    float titleW = p.textWidth(title, kScaleT) + (tag.empty() ? 0.0f : (6.0f + p.textWidth(tag, kScaleB)));
    float boxW   = std::max(titleW, p.textWidth(hint, kScaleB));
    if (!modName.empty()) {
        boxW = std::max(boxW, p.textWidth(modName, kScaleB));
    }
    for (auto const& l : bodyLines) {
        boxW = std::max(boxW, p.textWidth(l, kScaleB));
    }
    boxW = std::clamp(boxW + kPadX * 2.0f + 4.0f, 52.0f, kMaxBody + kPadX * 2.0f + 4.0f);

    float titleH = p.lineHeight(kScaleT) + 1.0f;
    float bodyH  = static_cast<float>(bodyLines.size()) * (p.lineHeight(kScaleB) + 1.0f);
    float modH   = modName.empty() ? 0.0f : (p.lineHeight(kScaleB) + 2.0f);
    float hintH  = hint.empty() ? 0.0f : (p.lineHeight(kScaleB) + 2.0f);
    float boxH   = kPadY * 2.0f + titleH + bodyH + modH + hintH + 2.0f;

    float tx = std::floor(mx + 12.0f);
    float ty = std::floor(my - 12.0f);
    if (tx + boxW > screen.w - 4.0f) tx = std::floor(mx - boxW - 10.0f);
    if (tx < 4.0f) tx = 4.0f;
    if (ty + boxH > screen.h - 4.0f) ty = std::floor(screen.h - boxH - 4.0f);
    if (ty < 4.0f) ty = 4.0f;

    UiRect box{tx, ty, boxW, boxH};
    auto const kBg     = UiColor::hex(0x100010, 0.94f);
    auto const kPurpHi = UiColor::hex(0x5000FF, 0.50f);
    auto const kPurpLo = UiColor::hex(0x28007F, 0.50f);

    p.fillRect({box.x + 1.0f, box.y, box.w - 2.0f, box.h}, kBg);
    p.fillRect({box.x, box.y + 1.0f, box.w, box.h - 2.0f}, kBg);
    p.fillRect({box.x + 1.0f, box.y + 1.0f, box.w - 2.0f, 1.0f}, kPurpHi);
    p.fillRect({box.x + 1.0f, box.bottom() - 2.0f, box.w - 2.0f, 1.0f}, kPurpLo);
    p.fillRect({box.x + 1.0f, box.y + 2.0f, 1.0f, box.h - 4.0f}, kPurpHi);
    p.fillRect({box.right() - 2.0f, box.y + 2.0f, 1.0f, box.h - 4.0f}, kPurpHi);

    float cy = box.y + kPadY + 1.0f;
    p.drawText(title, box.x + kPadX + 2.0f, cy, UiColor::hex(0xFFFFFF), kScaleT, true);
    if (!tag.empty()) {
        p.drawText(tag, box.right() - kPadX - 2.0f, cy + 1.0f, UiColor::hex(0xAAAAAA), kScaleB, true, Align::Right);
    }
    cy += titleH + 1.0f;

    for (auto const& l : bodyLines) {
        p.drawText(l, box.x + kPadX + 2.0f, cy, UiColor::hex(0xAAAAAA), kScaleB, true);
        cy += p.lineHeight(kScaleB) + 1.0f;
    }

    if (!modName.empty()) {
        cy += 1.0f;
        p.drawText(modName, box.x + kPadX + 2.0f, cy, UiColor::hex(0x5555FF), kScaleB, true);
        cy += p.lineHeight(kScaleB) + 1.0f;
    }

    if (!hint.empty()) {
        cy += 1.0f;
        p.drawText(hint, box.x + kPadX + 2.0f, cy, UiColor::hex(0x7F7F7F), kScaleB, true);
    }
}

void clearHitLayout() {
    {
        std::lock_guard lock(gLayoutMutex);
        gLayout = {};
    }
    gLeftDown.store(false, std::memory_order_relaxed);
    gRightDown.store(false, std::memory_order_relaxed);
    gDragStartedOutside.store(false, std::memory_order_relaxed);
}

struct InventoryAnchors {
    bool   valid{false};
    UiRect invRect{};
    UiRect playerBox{};
    bool   hasRecipeBook{false};
    UiRect recipeBookRect{};
};

std::optional<UiRect> readControlRect(::UIControl const* ctrl) {
    if (!ctrl || !ctrl->mIsVisibleInTree) return std::nullopt;
    auto sz = ctrl->mSize.get();
    if (sz.x <= 1.0f || sz.y <= 1.0f) return std::nullopt;

    glm::vec2 pos{0.0f, 0.0f};
    if (!ctrl->mCachedPositionDirty) {
        pos = ctrl->mCachedPosition.get();
    } else {
        ::UIControl const* cur = ctrl;
        int                hop = 0;
        while (cur && hop++ < 32) {
            pos += cur->mParentRelativePosition.get();
            auto parent = cur->mParent.lock();
            cur         = parent.get();
        }
    }
    return UiRect{pos.x, pos.y, sz.x, sz.y};
}

InventoryAnchors resolveInventoryAnchors(::ScreenView& view, UiRect screen) {
    InventoryAnchors out{};

    auto const& tree = view.mVisualTree.get();
    if (!tree) {
        constexpr float kInvW = 176.0f;
        constexpr float kInvH = 166.0f;
        float           lx    = std::floor((screen.w - kInvW) * 0.5f);
        float           ty    = std::floor((screen.h - kInvH) * 0.5f);
        out.valid             = true;
        out.invRect           = {lx, ty, kInvW, kInvH};
        out.playerBox         = {lx + 26.0f, ty + 8.0f, 52.0f, 70.0f};
        return out;
    }

    auto findVisible = [&](std::string const& name) -> std::optional<UiRect> {
        auto ctrl = tree->getControlByName(name, true);
        return readControlRect(ctrl.get());
    };

    auto invRect  = findVisible("player_inventory");
    auto playerBg = findVisible("player_bg");
    if (!playerBg) playerBg = findVisible("player_preview_border");
    auto armorPanel = findVisible("player_armor_panel");
    auto recipeBook = findVisible("recipe_book");

    if (!invRect && !playerBg && !armorPanel) {
        return out;
    }

    if (invRect) {
        out.invRect = *invRect;
    } else if (armorPanel) {
        out.invRect = {armorPanel->x, armorPanel->y, 176.0f, 166.0f};
    } else {
        out.invRect = {playerBg->x - 26.0f, playerBg->y - 8.0f, 176.0f, 166.0f};
    }

    if (playerBg) {
        out.playerBox = *playerBg;
    } else if (armorPanel) {
        out.playerBox = {armorPanel->x + 26.0f, armorPanel->y + 8.0f, 52.0f, 70.0f};
    } else {
        out.playerBox = {out.invRect.x + 26.0f, out.invRect.y + 8.0f, 52.0f, 70.0f};
    }

    if (recipeBook && recipeBook->w > 24.0f && recipeBook->x < out.invRect.x) {
        out.hasRecipeBook  = true;
        out.recipeBookRect = *recipeBook;
    }

    out.valid = true;
    return out;
}

bool canItemEquipInSlotType(std::string_view itemId, std::string_view slotType) {
    if (itemId.empty() || slotType.empty()) return false;
    std::lock_guard lock(gModelMutex);
    for (auto const& b : gModel.bag) {
        if (b.itemId == itemId) {
            return std::find(b.compatibleSlots.begin(), b.compatibleSlots.end(), slotType) != b.compatibleSlots.end();
        }
    }
    // Fallback: check local registry directly (singleplayer / local client registration)
    if (auto def = game::CuriosManager::instance().registry().findItem(itemId)) {
        return std::find(def->compatibleSlots.begin(), def->compatibleSlots.end(), slotType)
            != def->compatibleSlots.end();
    }
    return false;
}

// Returns true if the hovered player inventory item is a registered accessory with an open compatible Curios slot.
bool canQuickShiftEquip(int invSlot, std::string_view itemId) {
    if (invSlot < 0 || itemId.empty()) return false;
    std::lock_guard lock(gModelMutex);
    if (!gModel.connected || gModel.slots.empty()) return false;

    // Look up compatible slots from synced bagItems (or match by itemId in case inventory changed slightly).
    SyncedBagItem const* matched = nullptr;
    for (auto const& b : gModel.bag) {
        if (b.invSlot == invSlot && b.itemId == itemId) {
            matched = &b;
            break;
        }
    }
    if (!matched) {
        for (auto const& b : gModel.bag) {
            if (b.itemId == itemId) {
                matched = &b;
                break;
            }
        }
    }
    if (!matched || matched->compatibleSlots.empty()) return false;

    for (auto const& cs : matched->compatibleSlots) {
        for (auto const& s : gModel.slots) {
            if (s.slotType == cs && !s.occupied) {
                return true;
            }
        }
    }
    return false;
}

void renderCuriosInventoryUi(
    NativePainter&            p,
    ::ScreenView&             view,
    UiRect                    screen,
    OverlayModel const&       model,
    core::CuriosConfig const& cfg
) {
    if (model.slots.empty()) {
        clearHitLayout();
        return;
    }

    auto anchors = resolveInventoryAnchors(view, screen);
    if (!anchors.valid) {
        clearHitLayout();
        return;
    }

    float mx        = gMouseX.load(std::memory_order_relaxed);
    float my        = gMouseY.load(std::memory_order_relaxed);
    bool  panelOpen = gPanelOpen.load(std::memory_order_relaxed);
    bool  onRight   = (cfg.panelSide == "right");
    auto  bridge    = InventoryBridge::instance().snapshot();
    bool  hasCursor = bridge.hasCursorItem;

    int equippedCount = 0;
    for (auto const& s : model.slots) {
        if (s.occupied) ++equippedCount;
    }
    int totalSlots = static_cast<int>(model.slots.size());

    HitLayout newLayout;
    newLayout.active = true;

    bool        hasTip = false;
    std::string tipTitle, tipTag, tipSummary, tipMod, tipHint;

    // 1. Curios toggle button anchored directly to live player preview box
    constexpr float kBtnSize = 14.0f;
    float           btnX     = std::clamp(
        std::floor(anchors.playerBox.x + 2.0f + static_cast<float>(cfg.buttonOffsetX)),
        2.0f,
        std::max(2.0f, screen.w - kBtnSize - 2.0f)
    );
    float btnY = std::clamp(
        std::floor(anchors.playerBox.y + 2.0f + static_cast<float>(cfg.buttonOffsetY)),
        2.0f,
        std::max(2.0f, screen.h - kBtnSize - 2.0f)
    );
    UiRect btnRect{btnX, btnY, kBtnSize, kBtnSize};
    bool   btnHov = btnRect.contains(mx, my);

    p.vanillaButton(btnRect, btnHov, panelOpen);
    p.drawPixelMask(
        kCuriosButtonMask.data(),
        kCuriosButtonMask.size(),
        btnRect.x + 2.0f,
        btnRect.y + 2.0f,
        1.0f,
        panelOpen ? UiColor::hex(0x2F6F7E, 1.0f) : UiColor::hex(0x555555, 1.0f),
        panelOpen ? UiColor::hex(0xFFFFFF, 1.0f) : UiColor::hex(0xF0F0F0, 1.0f)
    );

    newLayout.buttonRect = btnRect;
    newLayout.targets.push_back(HitTarget{btnRect, HitKind::TogglePanelBtn});

    if (btnHov && !hasCursor) {
        hasTip     = true;
        tipTitle   = "Curios";
        tipTag     = std::format("{}/{}", equippedCount, totalSlots);
        tipSummary = panelOpen ? "アクセサリスロットを閉じる" : "アクセサリスロットを開く";
    }

    // 2. Vanilla Curios side panel (18x18 slots, left of inventory normally, right while recipe/creative book is open)
    if (panelOpen) {
        constexpr float kSlot    = 18.0f;
        constexpr float kPad     = 7.0f;
        int             maxRows  = std::max(4, cfg.maxVisibleSlots);
        int             cols     = (totalSlots > maxRows) ? 2 : 1;
        int             totalRow = (totalSlots + cols - 1) / cols;
        int             visRows  = std::min(totalRow, maxRows);
        int             maxScr   = std::max(0, totalRow - visRows);
        int             scrRow   = std::clamp(gScrollRow.load(std::memory_order_relaxed), 0, maxScr);
        gScrollRow.store(scrRow, std::memory_order_relaxed);
        bool hasScroll = maxScr > 0;

        float gridW   = static_cast<float>(cols) * kSlot;
        float gridH   = static_cast<float>(visRows) * kSlot;
        float scrollW = hasScroll ? 14.0f : 0.0f;
        float panelW  = kPad * 2.0f + gridW + scrollW;
        float panelH  = kPad * 2.0f + gridH;

        float px = 0.0f;
        if (onRight || anchors.hasRecipeBook) {
            float desiredX = std::floor(anchors.invRect.right() + 2.0f + static_cast<float>(cfg.panelOffsetX));
            if (desiredX + panelW > screen.w - 2.0f) {
                desiredX = std::max(2.0f, screen.w - panelW - 2.0f);
            }
            px = desiredX;
        } else {
            float desiredX = std::floor(anchors.invRect.x - panelW - 2.0f + static_cast<float>(cfg.panelOffsetX));
            if (desiredX < 2.0f) {
                desiredX = std::min(
                    screen.w - panelW - 2.0f,
                    std::floor(anchors.invRect.right() + 2.0f + static_cast<float>(cfg.panelOffsetX))
                );
            }
            px = std::max(2.0f, desiredX);
        }
        float py = std::clamp(
            std::floor(anchors.invRect.y + static_cast<float>(cfg.panelOffsetY)),
            2.0f,
            std::max(2.0f, screen.h - panelH - 2.0f)
        );

        UiRect panel{px, py, panelW, panelH};
        newLayout.panelVisible = true;
        newLayout.panelRect    = panel;
        newLayout.maxScrollRow = maxScr;

        p.vanillaPanel(panel);

        int firstIdx = scrRow * cols;
        int visCount = visRows * cols;

        for (int v = 0; v < visCount; ++v) {
            int idx = firstIdx + v;
            if (idx >= totalSlots) break;

            auto const& slot = model.slots[static_cast<std::size_t>(idx)];
            int         c    = v % cols;
            int         r    = v / cols;
            UiRect      cell{
                panel.x + kPad + static_cast<float>(c) * kSlot,
                panel.y + kPad + static_cast<float>(r) * kSlot,
                kSlot,
                kSlot,
            };

            bool hov = cell.contains(mx, my);
            p.vanillaSlot(cell, hov, false);

            if (slot.occupied) {
                float alpha = slot.enabled ? 1.0f : 0.40f;
                if (!slot.icon.empty()) {
                    p.drawIcon(slot.icon, {cell.x + 1.0f, cell.y + 1.0f, 16.0f, 16.0f}, alpha);
                }
                if (slot.toggleable) {
                    UiRect dot{cell.x + 1.0f, cell.y + 1.0f, 4.0f, 4.0f};
                    p.fillRect(dot, UiColor::hex(0x000000, 0.85f));
                    p.fillRect(
                        {dot.x + 1.0f, dot.y + 1.0f, 2.0f, 2.0f},
                        slot.enabled ? UiColor::hex(0x55FF55, 1.0f) : UiColor::hex(0xFF5555, 1.0f)
                    );
                }
                if (hov && !hasCursor) {
                    hasTip     = true;
                    tipTitle   = slot.name;
                    tipTag     = std::format("[{}]", slot.label);
                    tipSummary = slot.summary;
                    tipMod     = slot.modName;
                    tipHint    = slot.toggleable ? "右クリック: ON/OFF" : "";
                }
            } else {
                auto const& mask = slotSilhouetteFor(slot.slotType);
                p.drawPixelMask(
                    mask.data(),
                    mask.size(),
                    cell.x + 3.0f,
                    cell.y + 3.0f,
                    1.0f,
                    UiColor::hex(0x606060, 1.0f),
                    UiColor::hex(0x747474, 1.0f)
                );
                if (hov && !hasCursor) {
                    hasTip   = true;
                    tipTitle = slot.label;
                }
            }

            newLayout.targets.push_back(HitTarget{
                cell,
                HitKind::CurioSlot,
                slot.slotKey,
                slot.slotType,
                slot.slotIndex,
                slot.occupied,
                slot.toggleable,
            });
        }

        if (hasScroll) {
            UiRect track{panel.x + kPad + gridW + 2.0f, panel.y + kPad, 12.0f, gridH};
            p.vanillaSlot(track, false, false);

            float innerH = track.h - 2.0f;
            float thumbH =
                std::max(15.0f, std::floor(innerH * (static_cast<float>(visRows) / static_cast<float>(totalRow))));
            float  frac   = static_cast<float>(scrRow) / static_cast<float>(maxScr);
            float  thumbY = std::floor(track.y + 1.0f + (innerH - thumbH) * frac);
            UiRect thumb{track.x + 1.0f, thumbY, track.w - 2.0f, thumbH};
            p.vanillaButton(thumb, false, false);
        }
    }

    p.flushAll();
    if (hasTip) {
        drawVanillaTooltip(p, screen, mx, my, tipTitle, tipTag, tipSummary, tipMod, tipHint);
        p.flushAll();
    }

    std::lock_guard lock(gLayoutMutex);
    gLayout = std::move(newLayout);
}

void flushPendingCuriosBeforeForeground(::MinecraftUIRenderContext& ctx) {
    if (!gPendingFrame.active || gPendingFrame.rendered || gPendingFrame.inSharedMesh) return;
    if (gPendingFrame.ctx != &ctx || !gPendingFrame.view) return;
    // Never interleave with pending vanilla batches or active stencil masks
    if (!ctx.mImagesToDraw->empty() || !ctx.mTextToDraw->empty()) return;
    if (ctx.mStencilRef != 0) return;

    gPendingFrame.rendered = true;
    auto prevSavedClip     = ctx.mSavedOriginalClippingRectangle.get();
    ctx.saveCurrentClippingRectangle();
    ctx.setFullClippingRectangle();
    {
        NativePainter painter(ctx);
        auto          screen = painter.screenSize();
        if (!screen.empty()) {
            renderCuriosInventoryUi(painter, *gPendingFrame.view, screen, gPendingFrame.model, gPendingFrame.cfg);
        }
        painter.flushAll();
    }
    ctx.restoreSavedClippingRectangle();
    ctx.mSavedOriginalClippingRectangle.get() = prevSavedClip;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-variable"

LL_TYPE_INSTANCE_HOOK(
    CuriosBeginSharedMeshHook,
    ll::memory::HookPriority::Normal,
    MinecraftUIRenderContext,
    &MinecraftUIRenderContext::$beginSharedMeshBatch,
    void,
    ::ComponentRenderBatch& renderBatch
) {
    RenderHookGuard guard;
    if (gRenderHooksActive.load(std::memory_order_acquire) && gPendingFrame.ctx == this) {
        if (gPendingFrame.active && !gPendingFrame.rendered && !gPendingFrame.inSharedMesh
            && batchContainsOverlayForeground(renderBatch)) {
            flushPendingCuriosBeforeForeground(*this);
        }
        gPendingFrame.inSharedMesh = true;
    }
    origin(renderBatch);
}

LL_TYPE_INSTANCE_HOOK(
    CuriosEndSharedMeshHook,
    ll::memory::HookPriority::Normal,
    MinecraftUIRenderContext,
    &MinecraftUIRenderContext::$endSharedMeshBatch,
    void,
    ::ComponentRenderBatch& renderBatch
) {
    RenderHookGuard guard;
    origin(renderBatch);
    if (gPendingFrame.ctx == this) {
        gPendingFrame.inSharedMesh = false;
    }
}

LL_TYPE_INSTANCE_HOOK(
    CuriosInventoryItemRenderHook,
    ll::memory::HookPriority::Normal,
    InventoryItemRenderer,
    &InventoryItemRenderer::$render,
    void,
    ::MinecraftUIRenderContext& renderContext,
    ::IClientInstance&          client,
    ::UIControl&                owner,
    int                         pass
) {
    RenderHookGuard guard;
    if (gRenderHooksActive.load(std::memory_order_acquire) && gPendingFrame.active && !gPendingFrame.rendered
        && !gPendingFrame.inSharedMesh && gPendingFrame.ctx == &renderContext && isOverlayForegroundControl(&owner)) {
        flushPendingCuriosBeforeForeground(renderContext);
    }
    origin(renderContext, client, owner, pass);
}

#pragma clang diagnostic pop

void renderHudMiniBar(NativePainter& p, UiRect screen, OverlayModel const& model, core::CuriosConfig const& cfg) {
    if (!cfg.showEquippedHud) return;

    std::vector<SyncedSlot const*> active;
    for (auto const& s : model.slots) {
        if (s.occupied && !s.icon.empty()) active.push_back(&s);
    }
    if (active.empty()) return;

    constexpr float kIcon = 14.0f;
    constexpr float kGap  = 2.0f;
    constexpr float kPad  = 3.0f;
    float           barW =
        kPad * 2.0f + static_cast<float>(active.size()) * kIcon + static_cast<float>(active.size() - 1) * kGap;
    float  barH = kIcon + kPad * 2.0f;
    UiRect bar{screen.w - barW - 6.0f, screen.h - barH - 6.0f, barW, barH};

    p.fillRect(bar, UiColor::hex(0x14161B, 0.62f));
    p.outlineRect(bar, UiColor::hex(0x3B404C, 0.70f), 1.0f);

    float ix = bar.x + kPad;
    float iy = bar.y + kPad;
    for (auto const* s : active) {
        p.drawIcon(s->icon, {ix, iy, kIcon, kIcon}, s->enabled ? 1.0f : 0.35f);
        if (s->toggleable) {
            p.fillRect(
                {ix + kIcon - 3.0f, iy + kIcon - 3.0f, 3.0f, 3.0f},
                s->enabled ? UiColor::hex(0x55FF55, 0.95f) : UiColor::hex(0xFF5555, 0.95f)
            );
        }
        ix += kIcon + kGap;
    }

    p.flushAll();
}

void handleMouseInput(ll::event::input::MouseInputEvent& ev) {
    float invScale = gInvGuiScale.load(std::memory_order_relaxed);
    if (invScale <= 0.0f) return;

    float mx = static_cast<float>(ev.x()) * invScale;
    float my = static_cast<float>(ev.y()) * invScale;
    gMouseX.store(mx, std::memory_order_relaxed);
    gMouseY.store(my, std::memory_order_relaxed);

    HitLayout snap;
    {
        std::lock_guard lock(gLayoutMutex);
        if (!gLayout.active) return;
        snap = gLayout;
    }

    int  action = static_cast<int>(ev.actionButtonId());
    bool isDown = (ev.buttonData() == ::MouseAction::DataDown);

    // Outside Curios button/panel: intercept Shift+Left-Click on vanilla inventory accessories to quick-equip.
    if (!snap.containsInteractive(mx, my)) {
        if (action == ::MouseAction::ActionLeft) {
            bool prev = gLeftDown.exchange(isDown, std::memory_order_acq_rel);
            if (!isDown) {
                gDragStartedOutside.store(false, std::memory_order_release);
                if (gSwallowNextLeftUp.exchange(false, std::memory_order_acq_rel)) {
                    ev.cancel();
                }
                return;
            }
            if (isDown && !prev) {
                if (isShiftDown()) {
                    auto hov = InventoryBridge::instance().snapshot();
                    if (!hov.hasCursorItem && hov.hoveredInvSlot >= 0
                        && canQuickShiftEquip(hov.hoveredInvSlot, hov.hoveredItemId)) {
                        ev.cancel();
                        gSwallowNextLeftUp.store(true, std::memory_order_release);
                        gDragStartedOutside.store(false, std::memory_order_release);
                        net::sendActionToServer({
                            {"action",      "equip_inv"       },
                            {"invSlot",     hov.hoveredInvSlot},
                            {"onlyIfEmpty", true              },
                            {"quiet",       true              },
                        });
                        return;
                    }
                }
                gDragStartedOutside.store(true, std::memory_order_release);
            }
        }
        return;
    }

    if (action == ::MouseAction::ActionWheel && snap.panelVisible && snap.panelRect.contains(mx, my)
        && snap.maxScrollRow > 0) {
        int delta = static_cast<int>(ev.buttonData());
        if (delta != 0) {
            int cur  = gScrollRow.load(std::memory_order_relaxed);
            int next = std::clamp(cur + (delta > 0 ? -1 : 1), 0, snap.maxScrollRow);
            gScrollRow.store(next, std::memory_order_relaxed);
            ev.cancel();
        }
        return;
    }

    if (action == ::MouseAction::ActionLeft) {
        bool prev = gLeftDown.exchange(isDown, std::memory_order_acq_rel);
        ev.cancel(); // Also prevents vanilla from interpreting panel clicks as outside-inventory item drops.

        if (!isDown) {
            // Support true press-and-drag from a vanilla slot released directly over a Curios slot,
            // without ever firing on the release of a normal click inside the Curios panel.
            if (gDragStartedOutside.exchange(false, std::memory_order_acq_rel)) {
                auto bridge = InventoryBridge::instance().snapshot();
                if (bridge.hasCursorItem) {
                    for (auto const& t : snap.targets) {
                        if (t.kind != HitKind::CurioSlot || !t.rect.contains(mx, my)) continue;
                        if (t.occupied && bridge.cursorCount > 1) return;
                        if (!canItemEquipInSlotType(bridge.cursorItemId, t.slotType)) return;
                        InventoryBridge::instance().queuePlaceAndEquip(t.slotType, t.slotIndex);
                        return;
                    }
                }
            }
            return;
        }

        gDragStartedOutside.store(false, std::memory_order_release);
        if (prev) return;

        auto bridge = InventoryBridge::instance().snapshot();

        for (auto const& t : snap.targets) {
            if (t.kind == HitKind::TogglePanelBtn && t.rect.contains(mx, my)) {
                bool nextOpen = !gPanelOpen.load(std::memory_order_relaxed);
                gPanelOpen.store(nextOpen, std::memory_order_relaxed);
                if (nextOpen) {
                    net::sendActionToServer({{"action", "request_sync"}});
                }
                return;
            }
        }

        for (auto const& t : snap.targets) {
            if (t.kind != HitKind::CurioSlot || !t.rect.contains(mx, my)) continue;
            if (bridge.hasCursorItem) {
                if (t.occupied && bridge.cursorCount > 1) return;
                if (!canItemEquipInSlotType(bridge.cursorItemId, t.slotType)) return;
                InventoryBridge::instance().queuePlaceAndEquip(t.slotType, t.slotIndex);
                return;
            }
            if (t.occupied) {
                auto now = monotonicMs();
                if (now < gUnequipGuardUntilMs.load(std::memory_order_acquire)) return;
                gUnequipGuardUntilMs.store(now + 300, std::memory_order_release);
                if (isShiftDown()) {
                    net::sendActionToServer({{"action", "unequip"}, {"slot", t.slotKey}, {"quiet", true}});
                } else {
                    net::sendActionToServer({{"action", "unequip_to_cursor"}, {"slot", t.slotKey}});
                }
            }
            return;
        }
        return;
    }

    if (action == ::MouseAction::ActionRight) {
        bool prev = gRightDown.exchange(isDown, std::memory_order_acq_rel);
        ev.cancel();
        if (!isDown || prev) return;

        for (auto const& t : snap.targets) {
            if (t.kind == HitKind::CurioSlot && t.rect.contains(mx, my) && t.occupied && t.toggleable) {
                net::sendActionToServer({{"action", "toggle"}, {"slot", t.slotKey}});
                return;
            }
        }
        return;
    }
}

} // namespace

void updateOverlaySyncState(nlohmann::json const& payload) {
    OverlayModel next;
    next.connected = true;

    if (auto it = payload.find("slots"); it != payload.end() && it->is_array()) {
        for (auto const& entry : *it) {
            if (!entry.is_object()) continue;
            SyncedSlot s;
            s.slotKey    = entry.value("slot", std::string{});
            s.slotType   = entry.value("slotType", std::string{});
            s.slotIndex  = entry.value("slotIndex", 0u);
            s.label      = entry.value("label", std::string{});
            s.itemId     = entry.value("itemId", std::string{});
            s.occupied   = !s.itemId.empty();
            s.name       = entry.value("name", std::string{});
            s.summary    = entry.value("summary", std::string{});
            s.icon       = entry.value("icon", std::string{});
            s.modName    = entry.value("mod", std::string{});
            s.enabled    = entry.value("enabled", true);
            s.toggleable = entry.value("toggle", false);
            next.slots.push_back(std::move(s));
        }
    }

    if (auto it = payload.find("bagItems"); it != payload.end() && it->is_array()) {
        for (auto const& entry : *it) {
            if (!entry.is_object()) continue;
            SyncedBagItem b;
            b.invSlot = entry.value("invSlot", -1);
            b.itemId  = entry.value("itemId", std::string{});
            b.icon    = entry.value("icon", std::string{});
            if (auto cit = entry.find("compatibleSlots"); cit != entry.end() && cit->is_array()) {
                for (auto const& cs : *cit) {
                    if (cs.is_string()) b.compatibleSlots.push_back(cs.get<std::string>());
                }
            }
            if (b.invSlot >= 0 && !b.itemId.empty()) {
                next.bag.push_back(std::move(b));
            }
        }
    }

    std::lock_guard lock(gModelMutex);
    gModel = std::move(next);
    gUnequipGuardUntilMs.store(0, std::memory_order_release);
}

void resetOverlayState() {
    {
        std::lock_guard lock(gModelMutex);
        gModel = {};
    }
    clearHitLayout();
    gScrollRow.store(0, std::memory_order_relaxed);
    gLeftDown.store(false, std::memory_order_relaxed);
    gRightDown.store(false, std::memory_order_relaxed);
    gSwallowNextLeftUp.store(false, std::memory_order_relaxed);
    gDragStartedOutside.store(false, std::memory_order_relaxed);
    gUnequipGuardUntilMs.store(0, std::memory_order_release);
}

void notifyInventoryScreenOpened() {
    net::sendActionToServer({{"action", "request_sync"}});
}

void installCuriosOverlay() {
    auto& bus = ll::event::EventBus::getInstance();

    if (!gRenderHooksInstalled.exchange(true, std::memory_order_acq_rel)) {
        CuriosBeginSharedMeshHook::hook();
        CuriosEndSharedMeshHook::hook();
        CuriosInventoryItemRenderHook::hook();
    }
    gRenderHooksActive.store(true, std::memory_order_release);

    gBeforeRenderListener = bus.emplaceListener<ll::event::render::BeforeUIRenderEvent>([](auto& ev) {
        gPendingFrame = {};

        auto cfg = game::CuriosManager::instance().configSnapshot();
        if (!cfg.enableClientOverlay) return;

        auto ci = ll::service::getClientInstance();
        if (!ci || ci->isPreGame()) return;

        auto& view = ev.screenView();
        if (!view.mHasFocus) return;

        auto& ctx   = ev.uiRenderContext();
        auto  top   = ci->getTopScreenName();
        auto  scene = ctx.mCurrentScene.getScreenName();
        if (!top.empty() && scene != top) return;

        auto screenName = ci->getScreenName();
        if (!isInventoryLikeScreen(screenName) || ci->getMouseGrabbed()) return;

        auto gui = ci->getGuiData();
        gInvGuiScale.store(gui->mInvGuiScale, std::memory_order_relaxed);

        OverlayModel model;
        {
            std::lock_guard lock(gModelMutex);
            if (!gModel.connected) return;
            model = gModel;
        }

        gPendingFrame.active = true;
        gPendingFrame.view   = &view;
        gPendingFrame.ctx    = &ctx;
        gPendingFrame.model  = std::move(model);
        gPendingFrame.cfg    = std::move(cfg);
    });

    gRenderListener = bus.emplaceListener<ll::event::render::AfterUIRenderEvent>([](auto& ev) {
        auto& ctx             = ev.uiRenderContext();
        bool  alreadyRendered = (gPendingFrame.ctx == &ctx && gPendingFrame.rendered);
        gPendingFrame         = {};
        if (alreadyRendered) return;

        auto cfg = game::CuriosManager::instance().configSnapshot();
        if (!cfg.enableClientOverlay) {
            clearHitLayout();
            return;
        }

        auto ci = ll::service::getClientInstance();
        if (!ci || ci->isPreGame()) {
            clearHitLayout();
            return;
        }

        auto& view = ev.screenView();
        if (!view.mHasFocus) return;

        auto top   = ci->getTopScreenName();
        auto scene = ctx.mCurrentScene.getScreenName();
        if (!top.empty() && scene != top) return;

        auto gui = ci->getGuiData();
        gInvGuiScale.store(gui->mInvGuiScale, std::memory_order_relaxed);

        OverlayModel model;
        {
            std::lock_guard lock(gModelMutex);
            if (!gModel.connected) {
                clearHitLayout();
                return;
            }
            model = gModel;
        }

        NativePainter painter(ctx);
        auto          screen = painter.screenSize();
        if (screen.empty()) return;

        auto screenName = ci->getScreenName();
        if (isInventoryLikeScreen(screenName) && !ci->getMouseGrabbed()) {
            renderCuriosInventoryUi(painter, view, screen, model, cfg);
        } else {
            clearHitLayout();
            if (screenName == "hud_screen") {
                renderHudMiniBar(painter, screen, model, cfg);
            }
        }
    });

    gMouseListener = bus.emplaceListener<ll::event::input::MouseInputEvent>([](auto& ev) {
        handleMouseInput(ev);
    });
}

void uninstallCuriosOverlay() {
    auto& bus = ll::event::EventBus::getInstance();
    if (gBeforeRenderListener) {
        bus.removeListener(gBeforeRenderListener);
        gBeforeRenderListener.reset();
    }
    if (gRenderListener) {
        bus.removeListener(gRenderListener);
        gRenderListener.reset();
    }
    if (gMouseListener) {
        bus.removeListener(gMouseListener);
        gMouseListener.reset();
    }

    gRenderHooksActive.store(false, std::memory_order_release);
    if (gRenderHooksInstalled.exchange(false, std::memory_order_acq_rel)) {
        for (int i = 0; i < 200 && gRenderHookInFlight.load(std::memory_order_acquire) > 0; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CuriosInventoryItemRenderHook::unhook();
        CuriosEndSharedMeshHook::unhook();
        CuriosBeginSharedMeshHook::unhook();
    }

    gPendingFrame = {};
    resetOverlayState();
}

} // namespace levicurios::client::ui

#endif // LEVI_CURIOS_CLIENT
