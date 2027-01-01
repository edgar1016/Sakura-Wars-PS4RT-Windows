// SPDX-License-Identifier: GPL-2.0-or-later
#include "ps4rt_intro.h"

#include <array>
#include <cstdio>
#include <cstring>
#ifndef _WIN32
#include <sys/mman.h>
#else
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "ps4rt_settings.h"

namespace Ps4RtIntro {
namespace Sakura {
namespace {
constexpr std::uintptr_t PageSize = 0x1000;
static_assert((NoticeEnterSlot & ~(PageSize - 1)) == (OpeningUpdateSlot & ~(PageSize - 1)));

// The first bytes of the functions used.
struct Code {
    std::uintptr_t at;
    std::array<std::uint8_t, 16> bytes;
};
constexpr std::array<Code, 6> Codes = {{
    {NoticeEnterCode, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x53, 0x48, 0x81, 0xec, 0x80, 0x00}},
    {NoticeUpdateCode, {0x55, 0x48, 0x89, 0xe5, 0x53, 0x50, 0x8b, 0x4f, 0x28, 0x83, 0xf9, 0x01, 0x74, 0x26, 0x85, 0xc9}},
    {LogoEnterCode, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x53, 0x48, 0x83, 0xec, 0x40, 0x4c}},
    {LogoUpdateCode, {0x48, 0x8b, 0x0d, 0xb9, 0xd0, 0x7c, 0x02, 0x48, 0x85, 0xc9, 0x0f, 0x84, 0x2b, 0x01, 0x00, 0x00}},
    {OpeningUpdateCode, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x56, 0x53, 0x8b, 0x4f, 0x28, 0x48, 0x89, 0xf0, 0x48, 0x89, 0xfb}},
    {SendEventCode, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x81, 0xec}},
}};

using StateFn = std::uint64_t(__attribute__((sysv_abi)) *)(std::uint8_t* state, std::uint8_t* owner);
using SendFn = void(__attribute__((sysv_abi)) *)(std::uint8_t* machine, int event);
StateFn notice_enter = nullptr, logo_enter = nullptr, logo_update = nullptr, opening_update = nullptr;
SendFn send_event = nullptr;
bool logo_skipped = false; // this logo state was entered without its movie
bool opening_seen = false; // the startup's opening was skipped or has played

template <class T>
T Field(const std::uint8_t* p, std::size_t offset) {
    T v;
    std::memcpy(&v, p + offset, sizeof(v));
    return v;
}

std::uint64_t __attribute__((sysv_abi)) NoticeEnter(std::uint8_t* state, std::uint8_t* owner) {
    if (!Ps4RtSettings::Get().skip_intro) return notice_enter(state, owner);
    const int closed = 1; // what its update waits for: 0 = the notice is open
    std::memcpy(state + 0x28, &closed, sizeof(closed));
    return 0;
}

std::uint64_t __attribute__((sysv_abi)) LogoEnter(std::uint8_t* state, std::uint8_t* owner) {
    logo_skipped = Ps4RtSettings::Get().skip_intro;
    if (!logo_skipped) return logo_enter(state, owner);
    // It fades the picture in, then looks for the movie player among the owner's components
    // (+0x28; list at +0x150, count at +0x158). With an owner without any, it only does the first.
    alignas(16) static std::array<std::uint8_t, 0x200> components{}, empty_owner{};
    const std::uint8_t* list = components.data();
    std::memcpy(empty_owner.data() + 0x28, &list, sizeof(list));
    std::memset(state + 0x28, 0, 4); // no movie
    return logo_enter(state, empty_owner.data());
}

std::uint64_t __attribute__((sysv_abi)) LogoUpdate(std::uint8_t* state, std::uint8_t* owner) {
    if (!logo_skipped) return logo_update(state, owner);
    logo_skipped = false;
    send_event(owner + 0x68, 4);
    return 1;
}

std::uint64_t __attribute__((sysv_abi)) OpeningUpdate(std::uint8_t* state, std::uint8_t* owner) {
    if (opening_seen) return opening_update(state, owner);
    const int phase = Field<int>(state, 0x28); // 0 or 1000: not started, one of two movies
    if (!Ps4RtSettings::Get().skip_intro || (phase != 0 && phase != 1000)) {
        if (phase != 0 && phase != 1000) opening_seen = true;
        return opening_update(state, owner);
    }
    // The game's own wait before the movie: nothing is loading any more.
    const auto* loading = Field<const std::uint8_t*>(owner, 0x50);
    if (Field<std::uint64_t>(loading, 0x80) || Field<std::uint64_t>(loading, 0xc0)) return 0;
    opening_seen = true;
    send_event(owner + 0x68, 9);
    std::printf("Intro: skipped\n");
    return 0;
}

struct Slot {
    std::uintptr_t at, code;
    StateFn hook;
};
constexpr std::array<Slot, 4> Slots = {{{NoticeEnterSlot, NoticeEnterCode, &NoticeEnter},
                                        {LogoEnterSlot, LogoEnterCode, &LogoEnter},
                                        {LogoUpdateSlot, LogoUpdateCode, &LogoUpdate},
                                        {OpeningUpdateSlot, OpeningUpdateCode, &OpeningUpdate}}};

bool Protect(std::uint8_t* page, bool write) {
#ifdef _WIN32
    DWORD previous = 0;
    return VirtualProtect(page, PageSize, write ? PAGE_READWRITE : PAGE_READONLY, &previous) != 0;
#else
    return mprotect(page, PageSize, write ? PROT_READ | PROT_WRITE : PROT_READ) == 0;
#endif
}
} // namespace

Hook HookState(const std::uint8_t* image) {
    for (const auto& code : Codes)
        if (std::memcmp(image + code.at, code.bytes.data(), code.bytes.size()) != 0) return Hook::Unknown;
    std::size_t original = 0, patched = 0;
    for (const auto& slot : Slots) {
        const auto value = Field<std::uint64_t>(image, slot.at);
        original += value == reinterpret_cast<std::uint64_t>(image) + slot.code;
        patched += value == reinterpret_cast<std::uint64_t>(slot.hook);
    }
    return original == Slots.size() ? Hook::Original : patched == Slots.size() ? Hook::Patched : Hook::Unknown;
}

bool SetHook(std::uint8_t* image, bool on) {
    const Hook state = HookState(image);
    if (state == Hook::Unknown) return false;
    if (on == (state == Hook::Patched)) return true;
    notice_enter = reinterpret_cast<StateFn>(image + NoticeEnterCode);
    logo_enter = reinterpret_cast<StateFn>(image + LogoEnterCode);
    logo_update = reinterpret_cast<StateFn>(image + LogoUpdateCode);
    opening_update = reinterpret_cast<StateFn>(image + OpeningUpdateCode);
    send_event = reinterpret_cast<SendFn>(image + SendEventCode);
    auto* page = image + (NoticeEnterSlot & ~(PageSize - 1));
    if (!Protect(page, true)) return false;
    for (const auto& slot : Slots)
        __atomic_store_n(reinterpret_cast<std::uint64_t*>(image + slot.at),
                         on ? reinterpret_cast<std::uint64_t>(slot.hook)
                            : reinterpret_cast<std::uint64_t>(image + slot.code),
                         __ATOMIC_SEQ_CST);
    Protect(page, false);
    return true;
}
} // namespace Sakura

void OnFlip(std::uintptr_t image_base, std::uintptr_t image_size) {
    static const bool hooked = [&] {
        if (!image_base || image_size < Sakura::OpeningUpdateSlot + 8) return false;
        const bool ok = Sakura::SetHook(reinterpret_cast<std::uint8_t*>(image_base), true);
        if (ok) std::printf("Intro: skipping available\n");
        return ok;
    }();
    (void)hooked;
}

} // namespace Ps4RtIntro
