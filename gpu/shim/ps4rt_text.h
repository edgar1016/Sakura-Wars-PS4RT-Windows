// SPDX-License-Identifier: GPL-2.0-or-later
// ps4rt: "Sharp text" (Effects page): the game's letters drawn from their outlines for the
// output resolution, instead of at the size they have at 1080p and then stretched.
#pragma once

#include <cstdint>

namespace Ps4RtText {

/// CUSA16429 draws its fonts with FreeType through a glyph source object (vtable 0x1858f98):
///   +0x30 (0xec8e90)  Render(self, glyph, pixel size, Metrics*, flags): draws one letter
///   +0x38 (0xec90f0)  GetBitmap(self, glyph, pixel size, Bitmap*): hands the drawn letter over,
///                     drawing it first when it is not the last one drawn
/// The glyph cache (0xeb1e30) keeps the metrics (pixels at the font's size, used for layout and
/// the letter's rectangle) apart from the bitmap, for which it takes room in 512 x 512 atlas pages
/// by the bitmap's own size, adding pages when they are full. So a larger bitmap with the metrics
/// brought back to the font's size changes neither the layout nor where a letter is.
namespace Sakura {
inline constexpr std::uintptr_t RenderSlot = 0x1858fc8, BitmapSlot = 0x1858fd0;
inline constexpr std::uintptr_t RenderCode = 0xec8e90, BitmapCode = 0xec90f0;
/// No letter is drawn larger than this: it has to fit in an atlas page.
inline constexpr int LargestSize = 256;

struct Metrics {
    std::uint32_t unknown;
    float width, height, left, top; ///< the letter's rectangle; `top` from the line's top
    float advance_x, advance_y;
};

/// The size to draw a letter of `size` at.
int ScaledSize(int size, float scale);
/// How much larger than for 1080p letters are drawn: twice their size on screen, the crispest
/// (the GPU averages two by two), less above 1620 lines to keep the atlas small.
float ScaleFor(int output_height);
/// `large`, measured at `large_size`, brought back to `size`. The advances stay `original`'s, so
/// lines keep their exact length.
Metrics ScaledMetrics(const Metrics& original, const Metrics& large, int size, int large_size);

enum class Hook { Original, Patched, Unknown };
Hook HookState(const std::uint8_t* image);
bool SetHook(std::uint8_t* image, bool on);
/// What the hook enlarges letters by; 1 is the game's own size.
void SetScale(float scale);
} // namespace Sakura

/// Every flip, on the game's thread (video_out.cpp).
void OnFlip(std::uintptr_t image_base, std::uintptr_t image_size);

} // namespace Ps4RtText
