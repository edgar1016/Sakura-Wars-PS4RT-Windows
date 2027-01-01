// SPDX-License-Identifier: GPL-2.0-or-later
#include "ps4rt_title_art.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>

#include "imgui.h"
#include "imgui_internal.h" // RegisterUserTexture
#include "ps4rt_png.h"
#include "ps4rt_settings.h"

namespace Ps4RtTitleArt {
namespace {
constexpr std::int64_t Recent = 150; // ms: several frames even at 30 FPS

std::array<ImTextureData*, 2> sides{}; // left, right
std::atomic<bool> available{false};
std::atomic<std::int64_t> painting{-1'000'000}, logo{-1'000'000}, fade{-1'000'000};
float alpha = 0.0f;

std::int64_t Now() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
bool IsRecent(const std::atomic<std::int64_t>& time) {
    return Now() - time.load(std::memory_order_relaxed) < Recent;
}
bool Shown() {
    return Active() && IsRecent(painting) && IsRecent(logo) && !IsRecent(fade);
}
} // namespace

float Step(float value, bool shown, float seconds) {
    return std::clamp(value + (shown ? seconds / 1.2f : -seconds / 0.25f), 0.0f, 1.0f);
}

bool Available() { return available; }
bool Active() { return available && Ps4RtSettings::Get().title_art; }
void OnPainting() { painting.store(Now(), std::memory_order_relaxed); }
void OnLogo() { logo.store(Now(), std::memory_order_relaxed); }
void OnFade() { fade.store(Now(), std::memory_order_relaxed); }
bool PaintingShown() { return IsRecent(painting); }

void Load() {
    std::string folder = Ps4RtSettings::ConfigPath();
    const auto slash = folder.find_last_of("/\\");
    folder = slash == std::string::npos ? std::string() : folder.substr(0, slash + 1);
    std::array<Ps4RtPng::Image, 2> images;
    const std::array<const char*, 2> names{"title-left.png", "title-right.png"};
    for (int i = 0; i < 2; ++i) {
        const std::string path = folder + names[i];
        std::FILE* file = std::fopen(path.c_str(), "rb");
        if (!file) return; // none: nothing to say
        std::fclose(file);
        if (!Ps4RtPng::LoadRgba(path.c_str(), images[i])) return;
    }
    for (int i = 0; i < 2; ++i) {
        sides[i] = IM_NEW(ImTextureData)();
        sides[i]->Create(ImTextureFormat_RGBA32, images[i].width, images[i].height);
        std::memcpy(sides[i]->GetPixels(), images[i].rgba.data(), images[i].rgba.size());
        ImGui::RegisterUserTexture(sides[i]);
    }
    available = true;
    std::printf("Title: side pictures %dx%d and %dx%d\n", images[0].width, images[0].height,
                images[1].width, images[1].height);
}

bool Visible() { return available && (alpha > 0.0f || Shown()); }

void Draw(float width, float height, float seconds) {
    if (!available) return;
    alpha = Step(alpha, Shown(), std::min(seconds, 0.1f));
    if (alpha <= 0.0f) return;
    // The game's picture as the presenter fits it into the window.
    int game_w, game_h;
    Ps4RtSettings::SceneSize(game_w, game_h);
    const float fit = std::min(width / float(game_w), height / float(game_h));
    const float picture_w = float(game_w) * fit, picture_h = float(game_h) * fit;
    const float side = (picture_w - picture_h * 16.0f / 9.0f) * 0.5f;
    if (side < 1.0f) return; // not ultrawide
    const float left = (width - picture_w) * 0.5f, top = (height - picture_h) * 0.5f;
    const float over = picture_h * Overlap;
    const ImU32 tint = ImGui::GetColorU32(ImVec4(1, 1, 1, alpha * alpha * (3.0f - 2.0f * alpha)));
    auto* draw = ImGui::GetBackgroundDrawList();
    for (int i = 0; i < 2; ++i) {
        // Of a picture wider than the side, the part next to the game's picture.
        const float image_w = picture_h * float(sides[i]->Width) / float(sides[i]->Height);
        const float shown = std::min(image_w, side + over), part = shown / image_w;
        const float x = i == 0 ? left + side + over - shown : left + picture_w - side - over;
        draw->AddImage(sides[i]->GetTexRef(), ImVec2(x, top), ImVec2(x + shown, top + picture_h),
                       ImVec2(i == 0 ? 1.0f - part : 0.0f, 0.0f), ImVec2(i == 0 ? 1.0f : part, 1.0f), tint);
    }
}

} // namespace Ps4RtTitleArt
