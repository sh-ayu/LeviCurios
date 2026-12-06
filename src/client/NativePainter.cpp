#include "client/NativePainter.h"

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

RectangleArea toArea(UiRect r) noexcept {
    float x0 = std::floor(r.x);
    float y0 = std::floor(r.y);
    float x1 = std::floor(r.x + r.w);
    float y1 = std::floor(r.y + r.h);
    return RectangleArea{x0, x1, y0, y1};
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
    auto sz  = gui->mScreenSizeData->clientUIScreenSize;
    return {0.0f, 0.0f, sz->x, sz->y};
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
        RectangleArea    area{std::floor(x0), std::floor(x0 + w), std::floor(t.y), std::floor(t.y + lineHeight(t.scale) + 2.0f)};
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
