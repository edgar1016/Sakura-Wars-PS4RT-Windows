// SPDX-License-Identifier: GPL-2.0-or-later
#include "ps4rt_effects.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <mutex>
#include <string>
#ifndef _WIN32
#include <sys/mman.h>
#else
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifndef PROT_READ
#define PROT_READ 1
#define PROT_WRITE 2
#define PROT_EXEC 4
#endif
#endif
#include "ps4rt_settings.h"

namespace Ps4RtEffects {
namespace Sakura {
namespace {
// The start of 0xdad540: push %rbp; mov %rsp, %rbp; push %r15; push %r14; push %r13; push %r12.
constexpr std::array<std::uint8_t, 12> ApplyCode = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57,
                                                    0x41, 0x56, 0x41, 0x55, 0x41, 0x54};
constexpr std::uintptr_t PageSize = 0x1000;

bool Protect(std::uint8_t* page, int prot) {
#ifdef _WIN32
    DWORD access = PAGE_NOACCESS;
    const bool write = prot & PROT_WRITE;
    const bool exec = prot & PROT_EXEC;
    if (exec && write) access = PAGE_EXECUTE_READWRITE;
    else if (exec) access = PAGE_EXECUTE_READ;
    else if (write) access = PAGE_READWRITE;
    else if (prot & PROT_READ) access = PAGE_READONLY;
    DWORD previous = 0;
    return VirtualProtect(page, PageSize, access, &previous) != 0;
#else
    return mprotect(page, PageSize, prot) == 0;
#endif
}
std::uint64_t ReadSlot(const std::uint8_t* image) {
    std::uint64_t v;
    std::memcpy(&v, image + Slot, 8);
    return v;
}
// The slot is 8-byte aligned: one store swaps it for every reader.
bool WriteSlot(std::uint8_t* image, std::uint64_t value) {
    auto* page = image + (Slot & ~(PageSize - 1));
    if (!Protect(page, PROT_READ | PROT_WRITE)) return false;
    __atomic_store_n(reinterpret_cast<std::uint64_t*>(image + Slot), value, __ATOMIC_SEQ_CST);
    Protect(page, PROT_READ);
    return true;
}

void Put(std::uint8_t* p, Changes& c, std::uint16_t offset, std::uint8_t size, std::uint32_t value) {
    std::uint32_t old = 0;
    std::memcpy(&old, p + offset, size);
    if (old == value || c.count == c.list.size()) return;
    c.list[c.count++] = {offset, size, old};
    std::memcpy(p + offset, &value, size);
}
std::uint32_t Word(const std::uint8_t* p, std::size_t offset) {
    std::uint32_t v;
    std::memcpy(&v, p + offset, 4);
    return v;
}
float Float(const std::uint8_t* p, std::size_t offset) {
    return std::bit_cast<float>(Word(p, offset));
}
} // namespace

void Override(std::uint8_t* p, const Wanted& w, Changes& c) {
    const auto byte = [&](std::uint16_t offset, int value) { Put(p, c, offset, 1, std::uint32_t(value)); };
    const auto word = [&](std::uint16_t offset, std::uint32_t value) { Put(p, c, offset, 4, value); };
    const auto off = [&](Option option, std::initializer_list<std::uint16_t> switches) {
        if (w.options[option] == 1)
            for (const auto offset : switches) byte(offset, 0);
    };
    if (w.preset >= High) {
        byte(0x670, 0); // contact shadows
        byte(0x2b0, 0); // bloom
    }
    if (w.preset >= Medium) {
        byte(0x8b0, 2); // FXAA
        byte(0x400, 2); // depth of field at quarter resolution
        byte(0xd20, 0); // character screen-space shadow
    }
    if (w.preset >= Lowest) {
        byte(0x8b0, 0);
        byte(0x3d0, 0);
        // With an upscaler the game's edge switch stays: the rasterizer drops the composite.
        if (!w.upscaler) byte(0x900, 0);
    }
    if (w.aa >= 0 && w.aa <= 3) byte(0x8b0, w.aa);
    if (w.outlines == 3)
        for (std::uint16_t i = 0x901; i <= 0x904; ++i) byte(i, 0);
    if (w.outlines == 4)
        for (std::uint16_t i = 0x949; i <= 0x94d; ++i) byte(i, 0);

    if (const int reflections = w.options[Reflections]) {
        // The shared size, then the two reflections' own (used when +0xec1 is set).
        for (const std::uint16_t block : {std::uint16_t(0xec4), std::uint16_t(0xf04), std::uint16_t(0xf84)}) {
            byte(block, 0);
            word(std::uint16_t(block + 4), reflections == 2 ? 1920 : 1440);
            word(std::uint16_t(block + 8), reflections == 2 ? 1080 : 900);
        }
    }
    off(ScreenReflections, {0x254});
    if (w.options[ScreenReflections] == 2 && p[0x254]) {
        const float steps = Float(p, 0x258);
        if (steps >= 1.0f && steps < 64.0f) word(0x258, std::bit_cast<std::uint32_t>(std::min(steps * 2.0f, 64.0f)));
    }
    off(AmbientOcclusion, {0x5e0});
    if (w.options[AmbientOcclusion] == 2) byte(0x5e1, 0);
    off(ContactShadows, {0x670});
    off(CharacterShadows, {0xd20});
    off(DepthOfField, {0x3d0});
    if (w.options[DepthOfField] == 2) byte(0x400, 0); // full
    if (w.options[DepthOfField] == 3) byte(0x400, 1); // half
    off(MotionBlur, {0x640});
    off(Bloom, {0x2b0});
    off(SoftGlow, {0xa60});
    off(LightShafts, {0x740, 0x780});
    off(VolumetricFog, {0xa90, 0xb10});
    off(HeatHaze, {0x830});
    off(ChromaticAberration, {0xa6c});
    off(Vignette, {0xe40});
}

void Restore(std::uint8_t* p, const Changes& c) {
    for (std::size_t i = c.count; i-- > 0;) std::memcpy(p + c.list[i].offset, &c.list[i].original, c.list[i].size);
}

namespace {
using ApplyFn = std::uint64_t(__attribute__((sysv_abi)) *)(void*, std::uint8_t*, void*, void*, void*, void*);
ApplyFn original_apply = nullptr;
std::mutex wanted_mutex;
Wanted current_wanted;

// The effects the game itself asks for, when they change.
void Log(const std::uint8_t* p) {
    static const bool on = std::getenv("PS4RT_FX_LOG") != nullptr;
    if (!on) return;
    static std::string last;
    char text[640];
    std::snprintf(text, sizeof(text),
                  "ssr %d (steps %.0f rough %.2f hiz %.0f) planar %d %ux%u arukas on %d/%d sep %d def %d %ux%u "
                  "own %d %ux%u edge %d chara %d | ao %d size %d | dof %d rt %d n %u | shadow %d f%d %ux%u blur %u "
                  "casc %u | blur %d | capsule %d | shafts %d/%d | haze %d | aa %d smaa %d | edge %d bg %d%d%d%d "
                  "chara %d%d%d%d%d | glow %d ca %d fog %d/%d css %d %.2f vig %d bloom %d q%u",
                  p[0x254], Float(p, 0x258), Float(p, 0x270), Float(p, 0x274), p[0x280], Word(p, 0x2a0),
                  Word(p, 0x2a4), p[0xed0], p[0xf50], p[0xec1], p[0xec4], Word(p, 0xec8), Word(p, 0xecc), p[0xf04],
                  Word(p, 0xf08), Word(p, 0xf0c), p[0xf01], p[0xf00], p[0x5e0], p[0x5e1], p[0x3d0], p[0x400],
                  Word(p, 0x3f0), p[0x431], p[0x432], Word(p, 0x488), Word(p, 0x48c), Word(p, 0x490),
                  Word(p, 0x458), p[0x640], p[0x670], p[0x740], p[0x780], p[0x830], p[0x8b0], p[0x9c0], p[0x900],
                  p[0x901], p[0x902], p[0x903], p[0x904], p[0x949], p[0x94a], p[0x94b], p[0x94c], p[0x94d],
                  p[0xa60], p[0xa6c], p[0xa90], p[0xb10], p[0xd20], Float(p, 0xda4), p[0xe40], p[0x2b0],
                  Word(p, 0x2dc));
    if (last == text) return;
    last = text;
    std::printf("FX: %s\n", text);
}

// In the vtable slot: called by the game instead of 0xdad540, with its arguments.
std::uint64_t __attribute__((sysv_abi)) ApplyHook(void* self, std::uint8_t* parameter, void* a, void* b,
                                                  void* c, void* d) {
    Log(parameter);
    Wanted wanted;
    {
        std::scoped_lock lock{wanted_mutex};
        wanted = current_wanted;
    }
    Changes changes;
    Override(parameter, wanted, changes);
    const auto result = original_apply(self, parameter, a, b, c, d);
    Restore(parameter, changes);
    return result;
}
} // namespace

Hook HookState(const std::uint8_t* image) {
    if (std::memcmp(image + Apply, ApplyCode.data(), ApplyCode.size()) != 0) return Hook::Unknown;
    const auto slot = ReadSlot(image);
    if (slot == reinterpret_cast<std::uint64_t>(image) + Apply) return Hook::Original;
    if (slot == reinterpret_cast<std::uint64_t>(&ApplyHook)) return Hook::Patched;
    return Hook::Unknown;
}

bool SetHook(std::uint8_t* image, bool on) {
    const Hook state = HookState(image);
    if (state == Hook::Unknown) return false;
    if (on == (state == Hook::Patched)) return true;
    original_apply = reinterpret_cast<ApplyFn>(image + Apply);
    return WriteSlot(image, on ? reinterpret_cast<std::uint64_t>(&ApplyHook)
                               : reinterpret_cast<std::uint64_t>(image + Apply));
}
} // namespace Sakura

namespace {
std::atomic<bool> outline_pass_hidden{false};
} // namespace

bool OutlinePassHidden() {
    return outline_pass_hidden.load(std::memory_order_relaxed);
}

void OnFlip(std::uintptr_t image_base, std::uintptr_t image_size) {
    auto& s = Ps4RtSettings::Get();
    static const bool sakura = [&] {
        if (!image_base || image_size < Sakura::Slot + 8 ||
            Sakura::HookState(reinterpret_cast<const std::uint8_t*>(image_base)) ==
                Sakura::Hook::Unknown)
            return false;
        s.graphics_preset_available = true;
        std::printf("Effects: graphics options available\n");
        return true;
    }();
    if (!sakura) return;
    using Ps4RtSettings::UpscalerOff;
    Sakura::Wanted want;
    want.preset = std::clamp(s.graphics_preset.load(), int(Max), int(Lowest));
    want.upscaler = s.upscaler.load() != UpscalerOff;
    // The game's TAA would accumulate over an upscaler's jittered history: never both.
    want.aa = s.game_aa.load();
    if (want.aa == 1 && want.upscaler) want.aa = -1;
    want.outlines = s.outlines.load();
    for (int i = 0; i < OptionCount; ++i) want.options[i] = s.effects[i].load();
    {
        std::scoped_lock lock{Sakura::wanted_mutex};
        Sakura::current_wanted = want;
    }
    static const bool hooked = [&] {
        const bool ok = Sakura::SetHook(reinterpret_cast<std::uint8_t*>(image_base), true);
        std::printf("Effects: graphics options %s\n", ok ? "on" : "not applied (unexpected code bytes)");
        return ok;
    }();
    outline_pass_hidden.store(hooked && want.preset == Lowest, std::memory_order_relaxed);
}

} // namespace Ps4RtEffects
