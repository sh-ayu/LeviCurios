#include "client/NativePainter.h"

#include "mod/LLCompat.h"

using llcompat::raw;

#ifdef LEVI_CURIOS_CLIENT

#include <algorithm>
#include <cmath>

#include "mc/client/game/IClientInstance.h"
#include "mc/client/gui/CaretMeasureData.h"
#include "mc/client/gui/Font.h"
#include "mc/client/gui/FontHandle.h"
#include "mc/client/gui/GuiData.h"
#include "mc/client/gui/TextAlignment.h"
#include "mc/client/gui/TextMeasureData.h"
#include "mc/client/renderer/screen/MinecraftUIRenderContext.h"
#include "mc/deps/core/file/PathView.h"
#include "mc/deps/core/math/Color.h"
#include "mc/deps/core/resource/ResourceLocation.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/deps/input/RectangleArea.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTextureData.h"

namespace levicurios::client::ui {

namespace {

mce::Color toMce(UiColor c) noexcept { return mce::Color{c.r, c.g, c.b, c.a}; }

RectangleArea makeArea(float x0, float x1, float y0, float y1) noexcept {
    RectangleArea area;
    area._x0 = x0;
    area._x1 = x1;
    area._y0 = y0;
    area._y1 = y1;
    return area;
}

RectangleArea toArea(UiRect r) noexcept {
    float x0 = std::floor(r.x);
    float y0 = std::floor(r.y);
    float x1 = std::floor(r.x + r.w);
    float y1 = std::floor(r.y + r.h);
    return makeArea(x0, x1, y0, y1);
}

HashedString const& fillMat() {
    static HashedString const m{"ui_fillColor"};
    return m;
}

HashedString const& imageMat() {
    static HashedString const m{"ui_flush"};
    return m;
}

Font& uiFont(::MinecraftUIRenderContext& ctx) {
    auto handle = ctx.mClient.getFontHandle();
    return *handle.mDefaultFont;
}

bool sameColor(UiColor a, UiColor b) noexcept {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

} // namespace

NativePainter::NativePainter(::MinecraftUIRenderContext& ctx) : mCtx(ctx) {}

NativePainter::~NativePainter() {
    try {
        flushAll();
    } catch (...) {
    }
}

UiRect NativePainter::screenSize() const {
    auto gui = mCtx.mClient.getGuiData();
    auto sz  = raw(gui->mScreenSizeData).clientUIScreenSize;
    return {0.0f, 0.0f, raw(sz).x, raw(sz).y};
}

float NativePainter::textWidth(std::string_view text, float scale) const {
    if (text.empty()) return 0.0f;
    return static_cast<float>(mCtx.getLineLength(uiFont(mCtx), std::string(text), scale, false));
}

void NativePainter::ensureBatch(BatchKind kind, UiColor tint, float alpha) {
    if (mBatch == kind) {
        if (kind != BatchKind::Image || (sameColor(mBatchTint, tint) && mBatchAlpha == alpha)) {
            return;
        }
    }
    flushImages();
    mBatch      = kind;
    mBatchTint  = tint;
    mBatchAlpha = alpha;
}

void NativePainter::fillRect(UiRect r, UiColor c) {
    if (r.empty() || c.a <= 0.0f) return;
    ensureBatch(BatchKind::Fill);
    mCtx.fillRectangle(toArea(r), toMce(c), c.a);
}

void NativePainter::outlineRect(UiRect r, UiColor c, float thickness) {
    if (r.empty() || thickness <= 0.0f) return;
    fillRect({r.x, r.y, r.w, thickness}, c);
    fillRect({r.x, r.bottom() - thickness, r.w, thickness}, c);
    fillRect({r.x, r.y + thickness, thickness, r.h - 2.0f * thickness}, c);
    fillRect({r.right() - thickness, r.y + thickness, thickness, r.h - 2.0f * thickness}, c);
}

void NativePainter::bevelPanel(UiRect r, UiColor bg, UiColor hi, UiColor lo, UiColor border) {
    fillRect(r, bg);
    outlineRect(r, border, 1.0f);
    UiRect inner{r.x + 1.0f, r.y + 1.0f, r.w - 2.0f, r.h - 2.0f};
    if (inner.w > 2.0f && inner.h > 2.0f) {
        fillRect({inner.x, inner.y, inner.w, 1.0f}, hi);
        fillRect({inner.x, inner.y + 1.0f, 1.0f, inner.h - 1.0f}, hi);
        fillRect({inner.x + 1.0f, inner.bottom() - 1.0f, inner.w - 1.0f, 1.0f}, lo);
        fillRect({inner.right() - 1.0f, inner.y + 1.0f, 1.0f, inner.h - 2.0f}, lo);
    }
}

void NativePainter::recessedSlot(UiRect r, bool hovered, bool activeAccent) {
    fillRect(r, UiColor::hex(0x131519, 0.96f));
    fillRect({r.x, r.y, r.w, 1.0f}, UiColor::hex(0x090A0D, 1.0f));
    fillRect({r.x, r.y + 1.0f, 1.0f, r.h - 1.0f}, UiColor::hex(0x090A0D, 1.0f));
    fillRect({r.x + 1.0f, r.bottom() - 1.0f, r.w - 1.0f, 1.0f}, UiColor::hex(0x3B404C, 0.95f));
    fillRect({r.right() - 1.0f, r.y + 1.0f, 1.0f, r.h - 2.0f}, UiColor::hex(0x3B404C, 0.95f));

    if (hovered) {
        fillRect({r.x + 1.0f, r.y + 1.0f, r.w - 2.0f, r.h - 2.0f}, UiColor::hex(0xFFFFFF, 0.14f));
        outlineRect(r, UiColor::hex(0xE2C275, 0.95f), 1.0f);
    } else if (activeAccent) {
        outlineRect(r, UiColor::hex(0xE2C275, 0.45f), 1.0f);
    }
}

void NativePainter::vanillaPanel(UiRect r) {
    if (r.w < 8.0f || r.h < 8.0f) return;
    float x = std::floor(r.x);
    float y = std::floor(r.y);
    float w = std::floor(r.w);
    float h = std::floor(r.h);

    auto const kBlack = UiColor::hex(0x000000, 1.0f);
    auto const kWhite = UiColor::hex(0xFFFFFF, 1.0f);
    auto const kBody  = UiColor::hex(0xC6C6C6, 1.0f);
    auto const kDark  = UiColor::hex(0x555555, 1.0f);

    // Classic Minecraft rounded-corner 1px black outer border
    fillRect({x + 2.0f, y, w - 4.0f, 1.0f}, kBlack);
    fillRect({x + 2.0f, y + h - 1.0f, w - 4.0f, 1.0f}, kBlack);
    fillRect({x, y + 2.0f, 1.0f, h - 4.0f}, kBlack);
    fillRect({x + w - 1.0f, y + 2.0f, 1.0f, h - 4.0f}, kBlack);
    // 4 inner corner black pixels
    fillRect({x + 1.0f, y + 1.0f, 1.0f, 1.0f}, kBlack);
    fillRect({x + w - 2.0f, y + 1.0f, 1.0f, 1.0f}, kBlack);
    fillRect({x + 1.0f, y + h - 2.0f, 1.0f, 1.0f}, kBlack);
    fillRect({x + w - 2.0f, y + h - 2.0f, 1.0f, 1.0f}, kBlack);

    // Main #C6C6C6 fill (inside outer border)
    fillRect({x + 1.0f, y + 2.0f, w - 2.0f, h - 4.0f}, kBody);
    fillRect({x + 2.0f, y + 1.0f, w - 4.0f, h - 2.0f}, kBody);

    // Top-left 2px #FFFFFF bevel highlight
    fillRect({x + 2.0f, y + 1.0f, w - 5.0f, 2.0f}, kWhite);
    fillRect({x + 1.0f, y + 2.0f, 2.0f, h - 5.0f}, kWhite);
    fillRect({x + 3.0f, y + 3.0f, 1.0f, 1.0f}, kWhite);

    // Bottom-right 2px #555555 bevel shadow
    fillRect({x + 3.0f, y + h - 3.0f, w - 5.0f, 2.0f}, kDark);
    fillRect({x + w - 3.0f, y + 3.0f, 2.0f, h - 5.0f}, kDark);
    fillRect({x + w - 4.0f, y + h - 4.0f, 1.0f, 1.0f}, kDark);

    // Neutral #C6C6C6 bevel transition pixels at top-right and bottom-left corners
    fillRect({x + w - 3.0f, y + 1.0f, 1.0f, 2.0f}, kBody);
    fillRect({x + w - 2.0f, y + 2.0f, 1.0f, 1.0f}, kBody);
    fillRect({x + 1.0f, y + h - 3.0f, 2.0f, 1.0f}, kBody);
    fillRect({x + 2.0f, y + h - 2.0f, 1.0f, 1.0f}, kBody);
}

void NativePainter::vanillaSlot(UiRect r, bool hovered, bool selected) {
    float x = std::floor(r.x);
    float y = std::floor(r.y);
    float w = std::floor(r.w);
    float h = std::floor(r.h);

    // Classic Minecraft 18x18 recessed inventory slot (#8B8B8B with #373737 top-left and #FFFFFF bottom-right)
    fillRect({x, y, w, h}, UiColor::hex(0x8B8B8B, 1.0f));
    fillRect({x, y, w - 1.0f, 1.0f}, UiColor::hex(0x373737, 1.0f));
    fillRect({x, y + 1.0f, 1.0f, h - 2.0f}, UiColor::hex(0x373737, 1.0f));
    fillRect({x + 1.0f, y + h - 1.0f, w - 1.0f, 1.0f}, UiColor::hex(0xFFFFFF, 1.0f));
    fillRect({x + w - 1.0f, y + 1.0f, 1.0f, h - 2.0f}, UiColor::hex(0xFFFFFF, 1.0f));

    if (selected) {
        outlineRect({x, y, w, h}, UiColor::hex(0xFFFFFF, 0.92f), 1.0f);
    }
    if (hovered) {
        fillRect({x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f}, UiColor::hex(0xFFFFFF, 0.42f));
    }
}

void NativePainter::vanillaButton(UiRect r, bool hovered, bool active) {
    float x = std::floor(r.x);
    float y = std::floor(r.y);
    float w = std::floor(r.w);
    float h = std::floor(r.h);

    auto const kBorder = hovered ? UiColor::hex(0xFFFFFF, 1.0f) : UiColor::hex(0x000000, 1.0f);
    auto const kFill   = active  ? UiColor::hex(0xA6A6A6, 1.0f)
                       : hovered ? UiColor::hex(0xD2D2D2, 1.0f)
                                 : UiColor::hex(0xC6C6C6, 1.0f);
    auto const kHi     = active ? UiColor::hex(0x555555, 1.0f) : UiColor::hex(0xFFFFFF, 1.0f);
    auto const kLo     = active ? UiColor::hex(0xFFFFFF, 1.0f) : UiColor::hex(0x555555, 1.0f);

    fillRect({x, y, w, h}, kFill);
    outlineRect({x, y, w, h}, kBorder, 1.0f);
    if (w > 4.0f && h > 4.0f) {
        fillRect({x + 1.0f, y + 1.0f, w - 2.0f, 1.0f}, kHi);
        fillRect({x + 1.0f, y + 2.0f, 1.0f, h - 3.0f}, kHi);
        fillRect({x + 2.0f, y + h - 2.0f, w - 3.0f, 1.0f}, kLo);
        fillRect({x + w - 2.0f, y + 2.0f, 1.0f, h - 4.0f}, kLo);
    }
}

void NativePainter::drawPixelMask(
    std::string_view const* rows,
    std::size_t             rowCount,
    float                   x,
    float                   y,
    float                   pixelSize,
    UiColor                 primary,
    UiColor                 accent
) {
    if (!rows || rowCount == 0 || pixelSize <= 0.0f) return;
    float bx = std::floor(x);
    float by = std::floor(y);
    for (std::size_t r = 0; r < rowCount; ++r) {
        auto        row = rows[r];
        std::size_t c   = 0;
        while (c < row.size()) {
            char ch = row[c];
            if (ch != '#' && ch != '+') {
                ++c;
                continue;
            }
            std::size_t start = c;
            while (c < row.size() && row[c] == ch) ++c;
            UiColor col = (ch == '+') ? accent : primary;
            fillRect(
                {bx + static_cast<float>(start) * pixelSize,
                 by + static_cast<float>(r) * pixelSize,
                 static_cast<float>(c - start) * pixelSize,
                 pixelSize},
                col
            );
        }
    }
}

void NativePainter::drawIcon(std::string const& texturePath, UiRect r, float alpha, UiColor tint) {
    if (r.empty() || texturePath.empty() || alpha <= 0.0f) return;
    auto it = mTextures.find(texturePath);
    if (it == mTextures.end()) {
        it = mTextures
                 .emplace(texturePath, mCtx.getTexture(::ResourceLocation(::Core::PathView(texturePath)), false))
                 .first;
    }
    auto const* data = it->second.mClientTexture.get();
    if (!data) return;

    ensureBatch(BatchKind::Image, tint, alpha);
    mCtx.drawImage(
        data->mClientTexture,
        {std::floor(r.x), std::floor(r.y)},
        {std::floor(r.w), std::floor(r.h)},
        {0.0f, 0.0f},
        {1.0f, 1.0f},
        false
    );
}

void NativePainter::drawText(
    std::string_view text,
    float            x,
    float            y,
    UiColor          color,
    float            scale,
    bool             shadow,
    Align            align,
    float            maxW
) {
    if (text.empty()) return;
    mTexts.push_back(PendingText{std::string(text), x, y, color, scale, shadow, align, maxW});
}

void NativePainter::flushImages() {
    if (mBatch == BatchKind::None) return;
    static mce::Color const kWhite{1.0f, 1.0f, 1.0f, 1.0f};
    if (mBatch == BatchKind::Fill) {
        mCtx.flushImages(kWhite, 1.0f, fillMat());
    } else if (mBatch == BatchKind::Image) {
        mCtx.flushImages(toMce(mBatchTint), mBatchAlpha, imageMat());
    }
    mBatch = BatchKind::None;
}

void NativePainter::flushText() {
    if (mTexts.empty()) return;
    flushImages();
    auto& font = uiFont(mCtx);
    for (auto const& t : mTexts) {
        float w  = t.maxW > 0.0f ? t.maxW : (textWidth(t.text, t.scale) + 2.0f);
        float x0 = t.x;
        auto  al = ::ui::TextAlignment::Left;
        if (t.align == Align::Center) {
            al = ::ui::TextAlignment::Center;
            if (t.maxW <= 0.0f) x0 -= w * 0.5f;
        } else if (t.align == Align::Right) {
            al = ::ui::TextAlignment::Right;
            if (t.maxW <= 0.0f) x0 -= w;
        }
        RectangleArea    area = makeArea(std::floor(x0), std::floor(x0 + w), std::floor(t.y), std::floor(t.y + lineHeight(t.scale) + 2.0f));
        TextMeasureData  measure{t.scale, 0.0f, t.shadow, false, false, al};
        CaretMeasureData caret{-1, false};
        mCtx.drawText(font, area, t.text, toMce(t.color), t.color.a, al, measure, caret);
    }
    mCtx.flushText(0.0f, std::nullopt);
    mTexts.clear();
}

void NativePainter::flushAll() {
    flushImages();
    flushText();
}

} // namespace levicurios::client::ui

#endif // LEVI_CURIOS_CLIENT
