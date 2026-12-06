#pragma once

#ifdef LEVI_CURIOS_CLIENT

#include <array>
#include <string_view>

namespace levicurios::client::ui {

using SlotMask12 = std::array<std::string_view, 12>;
using ButtonMask10 = std::array<std::string_view, 10>;

// 10x10 Curios toggle button icon (classic diamond-sparkle / ring motif)
inline constexpr ButtonMask10 kCuriosButtonMask = {
    "....++....",
    "...+##+...",
    "..+#..#+..",
    ".+#.++.#+.",
    "+#.+##.#.+",
    "+#.+##.#.+",
    ".+#.++.#+.",
    "..+#..#+..",
    "...+##+...",
    "....++....",
};

// 12x12 empty-slot silhouette masks faithful to Curios API empty slot textures
inline constexpr SlotMask12 kMaskHead = {
    "............",
    "...######...",
    "..########..",
    ".##########.",
    ".###....###.",
    ".##..##..##.",
    ".##......##.",
    ".##......##.",
    "..##....##..",
    "............",
    "............",
    "............",
};

inline constexpr SlotMask12 kMaskNecklace = {
    "............",
    "..##....##..",
    ".##......##.",
    ".##......##.",
    "..##....##..",
    "...##..##...",
    "....####....",
    "....####....",
    ".....##.....",
    ".....##.....",
    "............",
    "............",
};

inline constexpr SlotMask12 kMaskBack = {
    "............",
    "..########..",
    "..########..",
    ".##########.",
    ".###.##.###.",
    ".##..##..##.",
    ".##..##..##.",
    ".##......##.",
    ".##......##.",
    ".###....###.",
    "..##....##..",
    "............",
};

inline constexpr SlotMask12 kMaskBody = {
    "............",
    ".###....###.",
    ".##########.",
    ".##########.",
    "..########..",
    "..########..",
    "..########..",
    "..########..",
    "..########..",
    "..########..",
    "............",
    "............",
};

inline constexpr SlotMask12 kMaskBelt = {
    "............",
    "............",
    "............",
    "....####....",
    ".##########.",
    ".###+##+###.",
    ".###+##+###.",
    ".##########.",
    "....####....",
    "............",
    "............",
    "............",
};

inline constexpr SlotMask12 kMaskHands = {
    "............",
    "....#.#.....",
    "...##.##.#..",
    "..########..",
    "..########..",
    ".#########..",
    ".########...",
    "..#######...",
    "..######....",
    "...#####....",
    "............",
    "............",
};

inline constexpr SlotMask12 kMaskRing = {
    "............",
    "....++++....",
    "...+#++#+...",
    "....####....",
    "..###..###..",
    ".##......##.",
    ".##......##.",
    ".##......##.",
    "..###..###..",
    "....####....",
    "............",
    "............",
};

inline constexpr SlotMask12 kMaskFeet = {
    "............",
    "............",
    "..###..###..",
    "..###..###..",
    "..###..###..",
    "..###..###..",
    ".####..####.",
    ".####..####.",
    ".####..####.",
    "............",
    "............",
    "............",
};

inline constexpr SlotMask12 kMaskCharm = {
    "............",
    ".....##.....",
    "....####....",
    "..##.##.##..",
    ".####++####.",
    "..##+##+##..",
    ".####++####.",
    "..##.##.##..",
    "....####....",
    ".....##.....",
    "............",
    "............",
};

inline constexpr SlotMask12 kMaskCurio = {
    "............",
    ".....##.....",
    ".....##.....",
    "....####....",
    "...##++##...",
    ".####++####.",
    ".####++####.",
    "...##++##...",
    "....####....",
    ".....##.....",
    ".....##.....",
    "............",
};

inline SlotMask12 const& slotSilhouetteFor(std::string_view slotType) noexcept {
    if (slotType == "head") return kMaskHead;
    if (slotType == "necklace") return kMaskNecklace;
    if (slotType == "back") return kMaskBack;
    if (slotType == "body") return kMaskBody;
    if (slotType == "belt") return kMaskBelt;
    if (slotType == "hands") return kMaskHands;
    if (slotType == "ring") return kMaskRing;
    if (slotType == "feet") return kMaskFeet;
    if (slotType == "charm") return kMaskCharm;
    return kMaskCurio;
}

} // namespace levicurios::client::ui

#endif // LEVI_CURIOS_CLIENT
