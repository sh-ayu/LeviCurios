#include "client/CuriosOverlay.h"

#ifdef LEVI_CURIOS_CLIENT

#include "client/NativePainter.h"
#include "game/CuriosManager.h"
#include "net/Packets.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <format>
#include <mutex>
#include <string>
#include <vector>

#include "ll/api/event/EventBus.h"
#include "ll/api/event/ListenerBase.h"
#include "ll/api/event/input/MouseInputEvent.h"
#include "ll/api/event/render/UIRenderEvent.h"
#include "ll/api/service/Bedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/gui/GuiData.h"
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
    int         invSlot{-1};
    std::string itemId;
    std::string name;
    std::string summary;
    std::string icon;
    std::string modName;
    std::string slotLabel;
};

struct OverlayModel {
    bool                       connected{false};
    std::vector<SyncedSlot>    slots;
    std::vector<SyncedBagItem> bag;
};

enum class HitKind : std::uint8_t {
    None,
    CollapseBtn,
    EquipSlot,
    ToggleBadge,
    BagSlot,
};

struct HitTarget {
    UiRect      rect;
    HitKind     kind{HitKind::None};
    int         index{-1};
    std::string slotKey;
};

struct HitLayout {
    bool                   panelVisible{false};
    UiRect                 panelRect{};
    int                    maxScroll{0};
    std::vector<HitTarget> targets;
};

std::mutex             gModelMutex;
OverlayModel           gModel;
std::mutex             gLayoutMutex;
HitLayout              gLayout;

std::atomic<float>     gInvGuiScale{1.0f};
std::atomic<float>     gMouseX{-1000.0f};
std::atomic<float>     gMouseY{-1000.0f};
std::atomic<bool>      gCollapsed{false};
std::atomic<int>       gScrollOffset{0};
std::atomic<bool>      gLeftDown{false};
std::atomic<bool>      gRightDown{false};

ll::event::ListenerPtr gRenderListener;
ll::event::ListenerPtr gMouseListener;

bool isInventoryLikeScreen(std::string const& screenName) {
    return screenName.find("inventory_screen") != std::string::npos;
}

std::string truncateUtf8ToWidth(NativePainter const& p, std::string const& s, float maxW, float scale) {
    if (p.textWidth(s, scale) <= maxW) return s;
    std::string out;
    std::size_t i = 0;
    while (i < s.size()) {
        unsigned char c   = static_cast<unsigned char>(s[i]);
        std::size_t   len = 1;
        if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        if (i + len > s.size()) break;
        std::string next = out + s.substr(i, len);
        if (p.textWidth(next + "..", scale) > maxW) break;
        out = std::move(next);
        i += len;
    }
    return out + "..";
}

std::vector<std::string> wrapUtf8(NativePainter const& p, std::string const& s, float maxW, float scale) {
    std::vector<std::string> lines;
    std::string              cur;
    std::size_t              i = 0;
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

void drawTooltip(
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
    constexpr float kPadX    = 6.0f;
    constexpr float kPadY    = 5.0f;
    constexpr float kMaxBody = 175.0f;
    constexpr float kScaleT  = 1.0f;
    constexpr float kScaleB  = 0.85f;

    auto bodyLines = wrapUtf8(p, summary, kMaxBody, kScaleB);

    float titleW = p.textWidth(title, kScaleT) + (tag.empty() ? 0.0f : (8.0f + p.textWidth(tag, kScaleB)));
    float boxW   = std::max(titleW, p.textWidth(hint, kScaleB));
    if (!modName.empty()) {
        boxW = std::max(boxW, p.textWidth(modName, kScaleB));
    }
    for (auto const& l : bodyLines) {
        boxW = std::max(boxW, p.textWidth(l, kScaleB));
    }
    boxW = std::clamp(boxW + kPadX * 2.0f, 96.0f, kMaxBody + kPadX * 2.0f);

    float titleH = p.lineHeight(kScaleT) + 2.0f;
    float bodyH  = static_cast<float>(bodyLines.size()) * (p.lineHeight(kScaleB) + 1.0f);
    float modH   = modName.empty() ? 0.0f : (p.lineHeight(kScaleB) + 2.0f);
    float hintH  = hint.empty() ? 0.0f : (p.lineHeight(kScaleB) + 3.0f);
    float boxH   = kPadY * 2.0f + titleH + bodyH + modH + hintH + 2.0f;

    float tx = mx + 12.0f;
    float ty = my - 6.0f;
    if (tx + boxW > screen.w - 4.0f) tx = mx - boxW - 10.0f;
    if (tx < 4.0f) tx = 4.0f;
    if (ty + boxH > screen.h - 4.0f) ty = screen.h - boxH - 4.0f;
    if (ty < 4.0f) ty = 4.0f;

    UiRect box{tx, ty, boxW, boxH};
    p.fillRect(box, UiColor::hex(0x0E0814, 0.96f));
    p.outlineRect(box, UiColor::hex(0x050308, 1.0f), 1.0f);
    p.outlineRect({box.x + 1.0f, box.y + 1.0f, box.w - 2.0f, box.h - 2.0f}, UiColor::hex(0x524170, 0.92f), 1.0f);

    float cy = box.y + kPadY;
    p.drawText(title, box.x + kPadX, cy, UiColor::hex(0xFFFFFF), kScaleT, true);
    if (!tag.empty()) {
        p.drawText(tag, box.right() - kPadX, cy + 1.0f, UiColor::hex(0xE2C275), kScaleB, true, Align::Right);
    }
    cy += titleH + 1.0f;

    for (auto const& l : bodyLines) {
        p.drawText(l, box.x + kPadX, cy, UiColor::hex(0xC8CDD6), kScaleB, true);
        cy += p.lineHeight(kScaleB) + 1.0f;
    }

    if (!modName.empty()) {
        cy += 1.0f;
        p.drawText(modName, box.x + kPadX, cy, UiColor::hex(0x7DA6D6), kScaleB, true);
        cy += p.lineHeight(kScaleB) + 1.0f;
    }

    if (!hint.empty()) {
        cy += 2.0f;
        p.drawText(hint, box.x + kPadX, cy, UiColor::hex(0x8891A0), kScaleB, true);
    }
}

void clearHitLayout() {
    std::lock_guard lock(gLayoutMutex);
    gLayout.panelVisible = false;
    gLayout.maxScroll    = 0;
    gLayout.targets.clear();
}

void renderInventoryPanel(
    NativePainter&            p,
    UiRect                    screen,
    OverlayModel const&       model,
    core::CuriosConfig const& cfg
) {
    if (model.slots.empty()) {
        clearHitLayout();
        return;
    }

    float mx        = gMouseX.load(std::memory_order_relaxed);
    float my        = gMouseY.load(std::memory_order_relaxed);
    bool  collapsed = gCollapsed.load(std::memory_order_relaxed);
    bool  onRight   = (cfg.panelSide == "right");

    HitLayout newLayout;
    newLayout.panelVisible = true;

    constexpr float kPanelW  = 152.0f;
    constexpr float kPad     = 6.0f;
    constexpr float kHeaderH = 18.0f;
    constexpr float kRowH    = 20.0f;
    constexpr float kRowGap  = 2.0f;

    int equippedCount = 0;
    for (auto const& s : model.slots) {
        if (s.occupied) ++equippedCount;
    }
    int totalSlots = static_cast<int>(model.slots.size());

    if (collapsed) {
        float w  = 72.0f;
        float h  = 20.0f;
        float px = onRight ? std::min(screen.w - w - 6.0f, std::floor(screen.w * 0.5f + 104.0f))
                           : std::max(6.0f, std::floor(screen.w * 0.5f - 104.0f - w));
        float py = std::max(8.0f, std::floor(screen.h * 0.5f - 84.0f));
        UiRect r{px, py, w, h};
        bool   hov = r.contains(mx, my);

        p.bevelPanel(
            r,
            hov ? UiColor::hex(0x282B33, 0.96f) : UiColor::hex(0x1E2026, 0.94f),
            UiColor::hex(0x4E535E, 0.90f),
            UiColor::hex(0x101216, 0.95f),
            hov ? UiColor::hex(0xE2C275, 0.95f) : UiColor::hex(0x090A0D, 1.0f)
        );
        p.drawText(
            std::format("Curios {}/{}", equippedCount, totalSlots),
            r.x + r.w * 0.5f,
            r.y + 6.0f,
            UiColor::hex(0xE2C275),
            0.85f,
            true,
            Align::Center
        );

        newLayout.panelRect = r;
        newLayout.targets.push_back({r, HitKind::CollapseBtn, 0, {}});
        std::lock_guard lock(gLayoutMutex);
        gLayout = std::move(newLayout);
        return;
    }

    int visibleSlots = std::min(totalSlots, std::max(4, cfg.maxVisibleSlots));
    int maxScroll    = std::max(0, totalSlots - visibleSlots);
    int scrollOffset = std::clamp(gScrollOffset.load(std::memory_order_relaxed), 0, maxScroll);
    gScrollOffset.store(scrollOffset, std::memory_order_relaxed);
    newLayout.maxScroll = maxScroll;

    bool hasScroll = maxScroll > 0;
    int  bagCount  = static_cast<int>(std::min<std::size_t>(model.bag.size(), 10));
    int  bagRows   = bagCount > 0 ? ((bagCount + 4) / 5) : 0;

    float slotsH = static_cast<float>(visibleSlots) * kRowH
                 + static_cast<float>(visibleSlots > 0 ? visibleSlots - 1 : 0) * kRowGap;
    float bagH   = bagRows > 0 ? (15.0f + static_cast<float>(bagRows) * 22.0f) : 0.0f;
    float panelH = kPad + kHeaderH + 4.0f + slotsH + (bagH > 0.0f ? (6.0f + bagH) : 0.0f) + kPad;

    float px = onRight ? std::min(screen.w - kPanelW - 6.0f, std::floor(screen.w * 0.5f + 104.0f))
                       : std::max(6.0f, std::floor(screen.w * 0.5f - 104.0f - kPanelW));
    float py = std::max(6.0f, std::floor((screen.h - panelH) * 0.5f));
    if (py + panelH > screen.h - 6.0f) py = std::max(4.0f, screen.h - panelH - 4.0f);

    UiRect panel{px, py, kPanelW, panelH};
    newLayout.panelRect = panel;

    p.bevelPanel(
        panel,
        UiColor::hex(0x1E2026, 0.94f),
        UiColor::hex(0x4E535E, 0.85f),
        UiColor::hex(0x101216, 0.95f),
        UiColor::hex(0x090A0D, 1.0f)
    );

    // Header
    float hx = panel.x + kPad;
    float hy = panel.y + kPad;
    p.drawText("CURIOS", hx, hy + 2.0f, UiColor::hex(0xE2C275), 0.95f, true);

    UiRect collapseBtn{panel.right() - kPad - 13.0f, hy + 1.0f, 13.0f, 13.0f};
    bool   collapseHov = collapseBtn.contains(mx, my);
    p.fillRect(collapseBtn, collapseHov ? UiColor::hex(0x363B47, 0.95f) : UiColor::hex(0x15171C, 0.9f));
    p.outlineRect(collapseBtn, collapseHov ? UiColor::hex(0xE2C275, 0.9f) : UiColor::hex(0x3B404C, 0.8f), 1.0f);
    p.drawText("-", collapseBtn.x + 6.5f, collapseBtn.y + 2.0f, UiColor::hex(0xD8DCE4), 0.9f, false, Align::Center);
    newLayout.targets.push_back({collapseBtn, HitKind::CollapseBtn, 0, {}});

    p.drawText(
        std::format("{}/{}", equippedCount, totalSlots),
        collapseBtn.x - 4.0f,
        hy + 3.0f,
        UiColor::hex(0x9EA4B0),
        0.82f,
        true,
        Align::Right
    );

    float cy = hy + kHeaderH;
    p.fillRect({panel.x + kPad, cy, panel.w - kPad * 2.0f, 1.0f}, UiColor::hex(0x323640, 0.95f));
    cy += 4.0f;

    float slotsTopY = cy;
    float rowWidth  = panel.w - kPad * 2.0f - (hasScroll ? 6.0f : 0.0f);

    bool        hasTip = false;
    std::string tipTitle, tipTag, tipSummary, tipMod, tipHint;

    for (int v = 0; v < visibleSlots; ++v) {
        int         idx  = scrollOffset + v;
        auto const& slot = model.slots[static_cast<std::size_t>(idx)];
        UiRect      row{panel.x + kPad, cy, rowWidth, kRowH};
        UiRect      iconBox{row.x, row.y, 20.0f, 20.0f};

        bool rowHov = row.contains(mx, my);
        if (rowHov) {
            p.fillRect(row, UiColor::hex(0xFFFFFF, 0.06f));
        }

        p.recessedSlot(iconBox, rowHov, slot.occupied && slot.enabled);

        if (slot.occupied) {
            float alpha = slot.enabled ? 1.0f : 0.38f;
            if (!slot.icon.empty()) {
                p.drawIcon(slot.icon, {iconBox.x + 2.0f, iconBox.y + 2.0f, 16.0f, 16.0f}, alpha);
            }

            float textMaxW = row.w - 25.0f;
            if (slot.toggleable) {
                UiRect badge{row.right() - 24.0f, row.y + 4.0f, 22.0f, 12.0f};
                bool   badgeHov = badge.contains(mx, my);
                p.fillRect(
                    badge,
                    slot.enabled ? UiColor::hex(0x1E3A28, badgeHov ? 1.0f : 0.90f)
                                 : UiColor::hex(0x3E1E22, badgeHov ? 1.0f : 0.90f)
                );
                p.outlineRect(
                    badge,
                    slot.enabled ? UiColor::hex(0x5CD67A, 0.9f) : UiColor::hex(0xC95A5A, 0.9f),
                    1.0f
                );
                p.drawText(
                    slot.enabled ? "ON" : "OFF",
                    badge.x + badge.w * 0.5f,
                    badge.y + 2.0f,
                    slot.enabled ? UiColor::hex(0x9EF2B2) : UiColor::hex(0xF0A3A3),
                    0.75f,
                    false,
                    Align::Center
                );
                newLayout.targets.push_back({badge, HitKind::ToggleBadge, idx, slot.slotKey});
                textMaxW -= 26.0f;
            }

            std::string shown = truncateUtf8ToWidth(p, slot.name, textMaxW, 0.85f);
            p.drawText(
                shown,
                iconBox.right() + 5.0f,
                row.y + 6.0f,
                slot.enabled ? UiColor::hex(0xF2F4F8) : UiColor::hex(0x8A909C),
                0.85f,
                true
            );

            newLayout.targets.push_back({row, HitKind::EquipSlot, idx, slot.slotKey});

            if (rowHov) {
                hasTip     = true;
                tipTitle   = slot.name;
                tipTag     = std::format("[{}]", slot.label);
                tipSummary = slot.summary;
                tipMod     = slot.modName;
                tipHint    = slot.toggleable ? "左クリック: 外す  /  右クリック: ON/OFF" : "左クリック: 外す";
            }
        } else {
            p.drawText(
                std::format("[{}] 空き", slot.label),
                iconBox.right() + 5.0f,
                row.y + 6.0f,
                UiColor::hex(0x69707D),
                0.82f,
                false
            );
        }

        cy += kRowH + kRowGap;
    }

    // Minimal vertical scrollbar when active slots exceed maxVisibleSlots
    if (hasScroll) {
        UiRect track{panel.right() - kPad - 3.0f, slotsTopY, 3.0f, slotsH};
        p.fillRect(track, UiColor::hex(0x111318, 0.9f));
        float ratio  = static_cast<float>(visibleSlots) / static_cast<float>(totalSlots);
        float thumbH = std::max(14.0f, track.h * ratio);
        float frac   = static_cast<float>(scrollOffset) / static_cast<float>(maxScroll);
        float thumbY = track.y + (track.h - thumbH) * frac;
        p.fillRect({track.x, thumbY, track.w, thumbH}, UiColor::hex(0xE2C275, 0.78f));
    }

    if (bagCount > 0) {
        cy += 3.0f;
        p.fillRect({panel.x + kPad, cy, panel.w - kPad * 2.0f, 1.0f}, UiColor::hex(0x323640, 0.95f));
        cy += 4.0f;
        p.drawText("所持中 (クリックで装備)", panel.x + kPad, cy, UiColor::hex(0x9EA4B0), 0.78f, true);
        cy += 11.0f;

        constexpr int   kCols  = 5;
        constexpr float kCell  = 20.0f;
        constexpr float kGap   = 4.0f;
        float           gridW  = static_cast<float>(kCols) * kCell + static_cast<float>(kCols - 1) * kGap;
        float           startX = panel.x + std::floor((panel.w - gridW) * 0.5f);

        for (int b = 0; b < bagCount; ++b) {
            auto const& item = model.bag[static_cast<std::size_t>(b)];
            int         col  = b % kCols;
            int         row  = b / kCols;
            UiRect      cell{
                startX + static_cast<float>(col) * (kCell + kGap),
                cy + static_cast<float>(row) * (kCell + 2.0f),
                kCell,
                kCell,
            };
            bool hov = cell.contains(mx, my);
            p.recessedSlot(cell, hov, false);
            if (!item.icon.empty()) {
                p.drawIcon(item.icon, {cell.x + 2.0f, cell.y + 2.0f, 16.0f, 16.0f}, 1.0f);
            }

            newLayout.targets.push_back({cell, HitKind::BagSlot, item.invSlot, {}});

            if (hov) {
                hasTip     = true;
                tipTitle   = item.name;
                tipTag     = std::format("[{}]", item.slotLabel);
                tipSummary = item.summary;
                tipMod     = item.modName;
                tipHint    = "左クリック: 装備する";
            }
        }
    }

    p.flushAll();
    if (hasTip) {
        drawTooltip(p, screen, mx, my, tipTitle, tipTag, tipSummary, tipMod, tipHint);
        p.flushAll();
    }

    std::lock_guard lock(gLayoutMutex);
    gLayout = std::move(newLayout);
}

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
                s->enabled ? UiColor::hex(0x5CD67A, 0.95f) : UiColor::hex(0xC95A5A, 0.95f)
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
        if (!gLayout.panelVisible) return;
        snap = gLayout;
    }

    if (!snap.panelRect.contains(mx, my)) return;

    int action = static_cast<int>(ev.actionButtonId());
    if (action == ::MouseAction::ActionWheel && snap.maxScroll > 0) {
        int delta = static_cast<int>(ev.buttonData());
        if (delta != 0) {
            int cur  = gScrollOffset.load(std::memory_order_relaxed);
            int next = std::clamp(cur + (delta > 0 ? -1 : 1), 0, snap.maxScroll);
            gScrollOffset.store(next, std::memory_order_relaxed);
            ev.cancel();
        }
        return;
    }

    bool isDown = (ev.buttonData() == ::MouseAction::DataDown);

    if (action == ::MouseAction::ActionLeft) {
        bool prev = gLeftDown.exchange(isDown, std::memory_order_acq_rel);
        ev.cancel();
        if (!isDown || prev) return;

        for (auto const& t : snap.targets) {
            if (!t.rect.contains(mx, my)) continue;
            if (t.kind == HitKind::CollapseBtn) {
                gCollapsed.store(!gCollapsed.load(std::memory_order_relaxed), std::memory_order_relaxed);
                return;
            }
            if (t.kind == HitKind::ToggleBadge) {
                net::sendActionToServer({{"action", "toggle"}, {"slot", t.slotKey}});
                return;
            }
        }
        for (auto const& t : snap.targets) {
            if (!t.rect.contains(mx, my)) continue;
            if (t.kind == HitKind::EquipSlot) {
                net::sendActionToServer({{"action", "unequip"}, {"slot", t.slotKey}});
                return;
            }
            if (t.kind == HitKind::BagSlot) {
                net::sendActionToServer({{"action", "equip_inv"}, {"invSlot", t.index}});
                return;
            }
        }
        return;
    }

    if (action == ::MouseAction::ActionRight) {
        bool prev = gRightDown.exchange(isDown, std::memory_order_acq_rel);
        ev.cancel();
        if (!isDown || prev) return;

        for (auto const& t : snap.targets) {
            if (!t.rect.contains(mx, my)) continue;
            if (t.kind == HitKind::EquipSlot || t.kind == HitKind::ToggleBadge) {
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
            b.invSlot   = entry.value("invSlot", -1);
            b.itemId    = entry.value("itemId", std::string{});
            b.name      = entry.value("name", std::string{});
            b.summary   = entry.value("summary", std::string{});
            b.icon      = entry.value("icon", std::string{});
            b.modName   = entry.value("mod", std::string{});
            b.slotLabel = entry.value("slotLabel", std::string{});
            if (b.invSlot >= 0 && !b.itemId.empty()) {
                next.bag.push_back(std::move(b));
            }
        }
    }

    std::lock_guard lock(gModelMutex);
    gModel = std::move(next);
}

void resetOverlayState() {
    {
        std::lock_guard lock(gModelMutex);
        gModel = {};
    }
    clearHitLayout();
    gScrollOffset.store(0, std::memory_order_relaxed);
    gLeftDown.store(false, std::memory_order_relaxed);
    gRightDown.store(false, std::memory_order_relaxed);
}

void notifyInventoryScreenOpened() {
    net::sendActionToServer({{"action", "request_sync"}});
}

void installCuriosOverlay() {
    auto& bus = ll::event::EventBus::getInstance();

    gRenderListener = bus.emplaceListener<ll::event::render::AfterUIRenderEvent>([](auto& ev) {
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

        auto& ctx   = ev.uiRenderContext();
        auto  top   = ci->getTopScreenName();
        auto  scene = ctx.mCurrentScene.getScreenName();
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
            renderInventoryPanel(painter, screen, model, cfg);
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
    if (gRenderListener) {
        bus.removeListener(gRenderListener);
        gRenderListener.reset();
    }
    if (gMouseListener) {
        bus.removeListener(gMouseListener);
        gMouseListener.reset();
    }
    resetOverlayState();
}

} // namespace levicurios::client::ui

#endif // LEVI_CURIOS_CLIENT
