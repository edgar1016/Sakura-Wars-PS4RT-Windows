// SPDX-License-Identifier: GPL-2.0-or-later
#include "ps4rt_text.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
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

namespace Ps4RtText {
namespace Sakura {
namespace {
// The first bytes of both functions.
constexpr std::array<std::uint8_t, 20> RenderStart = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41,
                                                      0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48,
                                                      0x83, 0xec, 0x38, 0x41, 0x89, 0xd7};
constexpr std::array<std::uint8_t, 14> BitmapStart = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41,
                                                      0x56, 0x53, 0x50, 0x80, 0x7f, 0x4e, 0x00};
constexpr std::uintptr_t PageSize = 0x1000;
static_assert((RenderSlot & ~(PageSize - 1)) == (BitmapSlot & ~(PageSize - 1)));

using RenderFn = std::uint8_t(__attribute__((sysv_abi)) *)(void*, std::uint32_t, std::int32_t, Metrics*,
                                                           std::uint32_t);
using BitmapFn = std::uint8_t(__attribute__((sysv_abi)) *)(void*, std::uint32_t, std::int32_t, void*);
RenderFn original_render = nullptr;
BitmapFn original_bitmap = nullptr;
std::atomic<float> current_scale{1.0f};

bool Protect(std::uint8_t* page, bool write) {
#ifdef _WIN32
    DWORD previous = 0;
    return VirtualProtect(page, PageSize, write ? PAGE_READWRITE : PAGE_READONLY, &previous) != 0;
#else
    return mprotect(page, PageSize, write ? PROT_READ | PROT_WRITE : PROT_READ) == 0;
#endif
}
std::uint64_t Read(const std::uint8_t* image, std::uintptr_t slot) {
    std::uint64_t v;
    std::memcpy(&v, image + slot, 8);
    return v;
}

// The font sizes the game uses, once each.
void Log(int size, int large) {
    static const bool on = std::getenv("PS4RT_FX_LOG") != nullptr;
    if (!on) return;
    static std::mutex mutex;
    static std::set<std::pair<int, int>> seen;
    std::scoped_lock lock{mutex};
    if (seen.emplace(size, large).second) std::printf("Text: size %d drawn at %d\n", size, large);
}

std::uint8_t __attribute__((sysv_abi)) RenderHook(void* self, std::uint32_t glyph, std::int32_t size,
                                                  Metrics* metrics, std::uint32_t flags) {
    // No metrics: GetBitmap's own request, already at the wanted size.
    const int large_size = metrics && (flags & 1) ? ScaledSize(size, current_scale.load(std::memory_order_relaxed))
                                                  : size;
    const auto ok = original_render(self, glyph, size, metrics, flags);
    if (!ok || large_size == size) return ok;
    Log(size, large_size);
    Metrics large{};
    if (original_render(self, glyph, large_size, &large, flags))
        *metrics = ScaledMetrics(*metrics, large, size, large_size);
    return ok;
}

std::uint8_t __attribute__((sysv_abi)) BitmapHook(void* self, std::uint32_t glyph, std::int32_t size,
                                                  void* bitmap) {
    const int large_size = ScaledSize(size, current_scale.load(std::memory_order_relaxed));
    if (large_size != size && original_bitmap(self, glyph, large_size, bitmap)) return 1;
    return original_bitmap(self, glyph, size, bitmap);
}
} // namespace

int ScaledSize(int size, float scale) {
    if (size <= 0 || size >= LargestSize || !(scale > 1.0f)) return size;
    return std::min(int(std::lround(size * scale)), LargestSize);
}

float ScaleFor(int output_height) {
    const float screen = float(output_height) / 1080.0f;
    return std::min(2.0f * screen, std::max(screen, 3.0f));
}

Metrics ScaledMetrics(const Metrics& original, const Metrics& large, int size, int large_size) {
    const float back = float(size) / float(large_size);
    Metrics m = original;
    m.width = large.width * back;
    m.height = large.height * back;
    m.left = large.left * back;
    m.top = large.top * back;
    return m;
}

Hook HookState(const std::uint8_t* image) {
    if (std::memcmp(image + RenderCode, RenderStart.data(), RenderStart.size()) != 0 ||
        std::memcmp(image + BitmapCode, BitmapStart.data(), BitmapStart.size()) != 0)
        return Hook::Unknown;
    const auto render = Read(image, RenderSlot), bitmap = Read(image, BitmapSlot);
    const auto base = reinterpret_cast<std::uint64_t>(image);
    if (render == base + RenderCode && bitmap == base + BitmapCode) return Hook::Original;
    if (render == reinterpret_cast<std::uint64_t>(&RenderHook) &&
        bitmap == reinterpret_cast<std::uint64_t>(&BitmapHook))
        return Hook::Patched;
    return Hook::Unknown;
}

bool SetHook(std::uint8_t* image, bool on) {
    const Hook state = HookState(image);
    if (state == Hook::Unknown) return false;
    if (on == (state == Hook::Patched)) return true;
    original_render = reinterpret_cast<RenderFn>(image + RenderCode);
    original_bitmap = reinterpret_cast<BitmapFn>(image + BitmapCode);
    auto* page = image + (RenderSlot & ~(PageSize - 1));
    if (!Protect(page, true)) return false;
    const auto store = [&](std::uintptr_t slot, std::uint64_t value) {
        __atomic_store_n(reinterpret_cast<std::uint64_t*>(image + slot), value, __ATOMIC_SEQ_CST);
    };
    store(RenderSlot, on ? reinterpret_cast<std::uint64_t>(&RenderHook)
                         : reinterpret_cast<std::uint64_t>(image + RenderCode));
    store(BitmapSlot, on ? reinterpret_cast<std::uint64_t>(&BitmapHook)
                         : reinterpret_cast<std::uint64_t>(image + BitmapCode));
    Protect(page, false);
    return true;
}

void SetScale(float scale) {
    current_scale.store(scale, std::memory_order_relaxed);
}
} // namespace Sakura

void OnFlip(std::uintptr_t image_base, std::uintptr_t image_size) {
    static const bool hooked = [&] {
        if (!image_base || image_size < Sakura::BitmapSlot + 8) return false;
        const bool ok = Sakura::SetHook(reinterpret_cast<std::uint8_t*>(image_base), true);
        if (ok) std::printf("Text: sharp text available\n");
        return ok;
    }();
    if (!hooked) return;
    float scale = 1.0f;
    if (Ps4RtSettings::Get().effects[Ps4RtEffects::SharpText].load() != 0) {
        int width, height;
        Ps4RtSettings::FsrOutputSize(width, height);
        static const char* const forced = std::getenv("PS4RT_TEXT_SCALE");
        scale = forced ? float(std::atof(forced)) : Sakura::ScaleFor(height);
    }
    Sakura::SetScale(scale);
}

} // namespace Ps4RtText
