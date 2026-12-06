#pragma once

#ifdef LEVI_CURIOS_CLIENT

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "mc/deps/minecraft_renderer/renderer/TexturePtr.h"

class MinecraftUIRenderContext;

namespace levicurios::client::ui {

struct UiRect {
    float x{0.0f};
    float y{0.0f};
    float w{0.0f};
    float h{0.0f};

    [[nodiscard]] float right() const noexcept { return x + w; }
    [[nodiscard]] float bottom() const noexcept { return y + h; }
    [[nodiscard]] bool  empty() const noexcept { return w <= 0.0f || h <= 0.0f; }
    [[nodiscard]] bool  contains(float px, float py) const noexcept {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

struct UiColor {
    float r{1.0f};
    float g{1.0f};
    float b{1.0f};
    float a{1.0f};

    static constexpr UiColor hex(std::uint32_t rgb, float alpha = 1.0f) noexcept {
        return {
            static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f,
            static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f,
            static_cast<float>(rgb & 0xFFu) / 255.0f,
            alpha,
        };
    }
};

enum class Align : std::uint8_t { Left, Center, Right };

class NativePainter {
public:
    explicit NativePainter(::MinecraftUIRenderContext& ctx);
    ~NativePainter();

    NativePainter(NativePainter const&)            = delete;
    NativePainter& operator=(NativePainter const&) = delete;

    [[nodiscard]] UiRect screenSize() const;
    [[nodiscard]] float  textWidth(std::string_view text, float scale = 1.0f) const;
    [[nodiscard]] float  lineHeight(float scale = 1.0f) const noexcept { return 10.0f * scale; }

    void fillRect(UiRect r, UiColor c);
    void outlineRect(UiRect r, UiColor c, float thickness = 1.0f);
    void bevelPanel(UiRect r, UiColor bg, UiColor hi, UiColor lo, UiColor border);
    void recessedSlot(UiRect r, bool hovered, bool activeAccent = false);

    // Vanilla Minecraft classic GUI primitives (faithful to Curios API)
    void vanillaPanel(UiRect r);
    void vanillaSlot(UiRect r, bool hovered = false, bool selected = false);
    void vanillaButton(UiRect r, bool hovered = false, bool active = false);
    void drawPixelMask(
        std::string_view const* rows,
        std::size_t             rowCount,
        float                   x,
        float                   y,
        float                   pixelSize,
        UiColor                 primary,
        UiColor                 accent
    );

    void drawIcon(std::string const& texturePath, UiRect r, float alpha = 1.0f, UiColor tint = UiColor::hex(0xFFFFFF));
    void drawText(
        std::string_view text,
        float            x,
        float            y,
        UiColor          color  = UiColor::hex(0xF0F2F5),
        float            scale  = 1.0f,
        bool             shadow = true,
        Align            align  = Align::Left,
        float            maxW   = 0.0f
    );

    void flushImages();
    void flushText();
    void flushAll();

private:
    struct PendingText {
        std::string text;
        float       x;
        float       y;
        UiColor     color;
        float       scale;
        bool        shadow;
        Align       align;
        float       maxW;
    };

    enum class BatchKind : std::uint8_t { None, Fill, Image };

    void ensureBatch(BatchKind kind, UiColor tint = UiColor::hex(0xFFFFFF), float alpha = 1.0f);

    ::MinecraftUIRenderContext&                      mCtx;
    BatchKind                                        mBatch{BatchKind::None};
    UiColor                                          mBatchTint{UiColor::hex(0xFFFFFF)};
    float                                            mBatchAlpha{1.0f};
    std::unordered_map<std::string, mce::TexturePtr> mTextures;
    std::vector<PendingText>                         mTexts;
};

} // namespace levicurios::client::ui

#endif // LEVI_CURIOS_CLIENT
