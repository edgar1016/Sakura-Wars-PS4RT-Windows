// SPDX-License-Identifier: GPL-2.0-or-later
// Sharp text (ps4rt_text.h): sizes, metrics brought back to the font's size. With the game's code
// as an argument, also the hook on its real bytes.
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ps4rt_text.h"

using namespace Ps4RtText::Sakura;

int main(int argc, char** argv) {
    assert(ScaledSize(32, 1.0f) == 32 && ScaledSize(32, 0.5f) == 32 && ScaledSize(0, 2.0f) == 0);
    assert(ScaledSize(30, 4.0f / 3.0f) == 40 && ScaledSize(32, 4.0f / 3.0f) == 43);
    assert(ScaledSize(128, 2.0f) == 256 && ScaledSize(200, 2.0f) == 256 &&
           ScaledSize(300, 2.0f) == 300); // has to fit in a page
    assert(ScaleFor(1080) == 2.0f && ScaleFor(1620) == 3.0f && ScaleFor(2160) == 3.0f && ScaleFor(4320) == 4.0f);
    const Metrics original{7, 20, 24, 2, 5, 28, 0}, large{9, 28, 32, 2, 7, 38, 1};
    for (int size = 8; size < 200; ++size) {
        const int big = ScaledSize(size, 4.0f / 3.0f);
        const Metrics m = ScaledMetrics(original, large, size, big);
        const float back = float(size) / float(big);
        assert(m.unknown == 7 && m.advance_x == 28 && m.advance_y == 0); // the layout stays
        assert(std::abs(m.width - 28 * back) < 1e-4f && std::abs(m.height - 32 * back) < 1e-4f);
        assert(std::abs(m.left - 2 * back) < 1e-4f && std::abs(m.top - 7 * back) < 1e-4f);
    }
    if (argc > 1) {
        constexpr std::size_t size = 0x1900000;
        auto* image = static_cast<std::uint8_t*>(
#ifdef _WIN32
            _aligned_malloc(size, 0x1000)
#else
            std::aligned_alloc(0x1000, size)
#endif
        );
        std::memset(image, 0, size);
        std::FILE* f = std::fopen(argv[1], "rb");
        assert(f && std::fread(image, 1, RenderSlot, f) > BitmapCode + 64);
        std::fclose(f);
        assert(HookState(image) == Hook::Unknown && !SetHook(image, true)); // slots not set up
        const auto slot = [&](std::uintptr_t at, std::uintptr_t code) {
            const auto v = reinterpret_cast<std::uint64_t>(image) + code;
            std::memcpy(image + at, &v, 8);
        };
        slot(RenderSlot, RenderCode);
        slot(BitmapSlot, BitmapCode);
        assert(HookState(image) == Hook::Original);
        assert(SetHook(image, true) && HookState(image) == Hook::Patched && SetHook(image, true));
        assert(SetHook(image, false) && HookState(image) == Hook::Original);
        std::printf("hook on the game's code OK\n");
    }
    std::printf("text-test OK\n");
}
