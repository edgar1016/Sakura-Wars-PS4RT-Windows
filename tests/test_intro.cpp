// SPDX-License-Identifier: GPL-2.0-or-later
// Skip intro (ps4rt_intro.h): the hook on the game's real code, given as the argument.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ps4rt_intro.h"

using namespace Ps4RtIntro::Sakura;

int main(int argc, char** argv) {
    constexpr std::size_t size = 0x1700000;
    auto* image = static_cast<std::uint8_t*>(
#ifdef _WIN32
        _aligned_malloc(size, 0x1000)
#else
        std::aligned_alloc(0x1000, size)
#endif
    );
    std::memset(image, 0, size);
    assert(HookState(image) == Hook::Unknown && !SetHook(image, true)); // another game: untouched
    if (argc > 1) {
        std::FILE* f = std::fopen(argv[1], "rb");
        assert(f && std::fread(image, 1, NoticeEnterSlot, f) > SendEventCode + 64);
        std::fclose(f);
        assert(HookState(image) == Hook::Unknown && !SetHook(image, true)); // slots not set up
        const auto slot = [&](std::uintptr_t at, std::uintptr_t code) {
            const auto v = reinterpret_cast<std::uint64_t>(image) + code;
            std::memcpy(image + at, &v, 8);
        };
        slot(NoticeEnterSlot, NoticeEnterCode);
        slot(LogoEnterSlot, LogoEnterCode);
        slot(LogoUpdateSlot, LogoUpdateCode);
        slot(OpeningUpdateSlot, OpeningUpdateCode);
        assert(HookState(image) == Hook::Original);
        assert(SetHook(image, true) && HookState(image) == Hook::Patched && SetHook(image, true));
        assert(SetHook(image, false) && HookState(image) == Hook::Original);
        std::printf("hook on the game's code OK\n");
    }
    std::printf("intro-test OK\n");
}
