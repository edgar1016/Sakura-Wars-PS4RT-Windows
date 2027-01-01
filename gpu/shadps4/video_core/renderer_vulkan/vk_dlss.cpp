// SPDX-FileCopyrightText: Copyright 2026 IFreemz, gow3 contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string_view>

#include "video_core/renderer_vulkan/vk_dlss.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "dlss_bridge/ps4rt_dlss_bridge.h"
#endif

namespace Vulkan {

int Dlss::QualityForScale(float scale) {
    // DLAA only for equal sizes: any real upscale needs at least the Quality mode.
    return scale >= 2.9f ? 4 : scale >= 1.95f ? 3 : scale >= 1.65f ? 2 : scale > 1.01f ? 1 : 0;
}

#ifdef _WIN32
namespace {
constexpr wchar_t BridgeName[] = L"ps4rt_dlss.dll";
constexpr wchar_t NgxName[] = L"nvngx_dlss.dll";

std::filesystem::path ExecutableDirectory() {
    std::wstring path(MAX_PATH, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    path.resize(length);
    return std::filesystem::path{path}.parent_path();
}

void BridgeLog(int warning, const char* message) {
    std::printf("DLSS: %s%s\n", warning ? "warning: " : "", message);
}

bool CollectExtensions(const VkExtensionProperties* required, u32 count,
                       const std::vector<vk::ExtensionProperties>& available,
                       std::vector<std::string>& storage, std::vector<const char*>& enabled) {
    storage.clear();
    for (u32 i = 0; i < count; ++i) {
        const auto& request = required[i];
        const auto match = std::ranges::find_if(available, [&](const auto& extension) {
            return std::strcmp(extension.extensionName.data(), request.extensionName) == 0 &&
                   extension.specVersion >= request.specVersion;
        });
        if (match == available.end()) {
            std::printf("DLSS: missing Vulkan extension %s\n", request.extensionName);
            return false;
        }
        storage.emplace_back(request.extensionName);
    }
    for (const auto& name : storage) {
        if (std::ranges::none_of(enabled, [&](const char* current) { return name == current; })) {
            enabled.push_back(name.c_str());
        }
    }
    return true;
}
} // namespace

namespace {
Ps4RtDlssImage BridgeImage(const Dlss::Resource& r) {
    const vk::ImageSubresourceRange range{r.aspect, 0, 1, 0, 1};
    return {r.image,  r.view,  static_cast<VkImageSubresourceRange>(range),
            static_cast<VkFormat>(r.format), r.width, r.height};
}
} // namespace

struct Dlss::Impl {
    HMODULE module{};
    const Ps4RtDlssApi* api{};
    std::vector<std::string> instance_extensions, device_extensions, frame_gen_extensions;
    std::optional<FeatureDesc> feature;
    std::optional<FrameGenDesc> frame_gen;
    bool frame_gen_ready{}, frame_gen_available{};
    std::string problem;
    bool eligible{true}, instance_ready{}, device_ready{}, initialized{}, available{};

    void Disable(std::string_view reason) {
        eligible = available = false;
        problem = reason;
        std::printf("DLSS: unavailable (%.*s)\n", int(reason.size()), reason.data());
    }
};

Dlss* Dlss::Get() {
    static Dlss* const dlss = []() -> Dlss* {
        const char* setting = std::getenv("PS4RT_DLSS");
        if (setting && setting[0] == '0') {
            return nullptr;
        }
        const auto directory = ExecutableDirectory();
        if (!std::filesystem::is_regular_file(directory / BridgeName) ||
            !std::filesystem::is_regular_file(directory / NgxName)) {
            return nullptr;
        }
        // Never destroyed: ~Instance shuts NGX down while the device still exists.
        return new Dlss;
    }();
    return dlss;
}

Dlss::Dlss() : impl{std::make_unique<Impl>()} {
    const auto directory = ExecutableDirectory();
    impl->module = LoadLibraryW((directory / BridgeName).c_str());
    const auto get_api =
        impl->module ? reinterpret_cast<Ps4RtDlssGetApiFn>(GetProcAddress(impl->module, "Ps4RtDlssGetApi"))
                     : nullptr;
    impl->api = get_api ? get_api() : nullptr;
    if (!impl->api || impl->api->abi != PS4RT_DLSS_BRIDGE_ABI) {
        impl->Disable("ps4rt_dlss.dll is missing or from another version");
        return;
    }
    // NGX writes its logs and model updates here: beside the saves and shader caches.
    std::filesystem::path data = directory / "dlss";
    if (const char* user = std::getenv("PS4RT_GPU_USER_DIR"); user && user[0]) {
        data = std::filesystem::path{user} / "dlss";
    }
    std::error_code error;
    data = std::filesystem::absolute(data, error); // NGX rejects relative paths
    std::filesystem::create_directories(data, error);
    if (!impl->api->Configure(directory.c_str(), data.c_str(), BridgeLog)) {
        impl->Disable("bridge configuration failed");
    }
}

Dlss::~Dlss() {
    Shutdown();
}

void Dlss::AppendInstanceExtensions(std::vector<const char*>& enabled) {
    if (!impl->eligible) {
        return;
    }
    u32 count{};
    const VkExtensionProperties* required{};
    if (!impl->api->InstanceExtensions(&count, &required)) {
        return impl->Disable("instance extension query failed");
    }
    const auto [result, extensions] = vk::enumerateInstanceExtensionProperties();
    if (result != vk::Result::eSuccess ||
        !CollectExtensions(required, count, extensions, impl->instance_extensions, enabled)) {
        return impl->Disable("required Vulkan instance extensions are missing");
    }
    impl->instance_ready = true;
}

void Dlss::AppendDeviceExtensions(vk::Instance instance, vk::PhysicalDevice physical,
                                  std::vector<const char*>& enabled) {
    if (!impl->eligible || !impl->instance_ready) {
        return;
    }
    const auto properties = physical.getProperties();
    if (properties.vendorID != 0x10de) {
        return impl->Disable("not an NVIDIA GPU");
    }
    u32 count{};
    const VkExtensionProperties* required{};
    if (!impl->api->DeviceExtensions(instance, physical, &count, &required)) {
        return impl->Disable("this GPU or driver does not support DLSS (GeForce RTX needed)");
    }
    const auto [result, extensions] = physical.enumerateDeviceExtensionProperties();
    if (result != vk::Result::eSuccess ||
        !CollectExtensions(required, count, extensions, impl->device_extensions, enabled)) {
        return impl->Disable("required Vulkan device extensions are missing");
    }
    impl->device_ready = true;
    if (impl->api->FrameGenExtensions(instance, physical, &count, &required)) {
        impl->frame_gen_ready =
            CollectExtensions(required, count, extensions, impl->frame_gen_extensions, enabled);
    }
}

void Dlss::Initialize(vk::Instance instance, vk::PhysicalDevice physical, vk::Device device) {
    if (!impl->eligible || !impl->device_ready || impl->initialized) {
        return;
    }
    impl->initialized = true;
    if (!impl->api->Initialize(instance, physical, device,
                               VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr,
                               VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr)) {
        return impl->Disable("NVIDIA NGX initialization failed (update the GPU driver)");
    }
    impl->available = true;
    impl->frame_gen_available = impl->frame_gen_ready && impl->api->FrameGenAvailable();
    std::printf("DLSS: ready, frame generation %s\n",
                impl->frame_gen_available ? "available" : "unavailable");
}

bool Dlss::Available() const {
    return impl->available;
}

std::string Dlss::Problem() const {
    return impl->problem;
}

bool Dlss::HasFeature(const FeatureDesc& desc) const {
    return impl->feature && *impl->feature == desc;
}

bool Dlss::CreateFeature(vk::CommandBuffer command, const FeatureDesc& desc) {
    if (!impl->available) {
        return false;
    }
    impl->feature.reset();
    const Ps4RtDlssFeature feature{desc.input_width,  desc.input_height, desc.output_width,
                                desc.output_height, desc.quality,      desc.depth_inverted ? 1 : 0,
                                desc.hdr ? 1 : 0};
    if (!impl->api->CreateFeature(command, &feature)) {
        return false;
    }
    impl->feature = desc;
    return true;
}

bool Dlss::Evaluate(vk::CommandBuffer command, const Frame& frame) {
    if (!impl->available || !impl->feature) {
        return false;
    }
    const auto& image = BridgeImage;
    const Ps4RtDlssEvaluate parameters{image(frame.color),  image(frame.depth), image(frame.motion),
                                    image(frame.output), frame.jitter_x,     frame.jitter_y,
                                    frame.reset ? 1 : 0, frame.frame_ms};
    return impl->api->Evaluate(command, &parameters) != 0;
}

void Dlss::ReleaseFeature() {
    impl->feature.reset();
    if (impl->api) {
        impl->api->ReleaseFeature();
    }
}

bool Dlss::FrameGenAvailable() const {
    return impl->available && impl->frame_gen_available;
}

bool Dlss::HasFrameGen(const FrameGenDesc& desc) const {
    return impl->frame_gen && *impl->frame_gen == desc;
}

bool Dlss::CreateFrameGen(vk::CommandBuffer command, const FrameGenDesc& desc) {
    impl->frame_gen.reset();
    const Ps4RtDlssFrameGenFeature feature{desc.width, desc.height,
                                           static_cast<VkFormat>(desc.format)};
    if (!FrameGenAvailable() || !impl->api->CreateFrameGen(command, &feature)) {
        return false;
    }
    impl->frame_gen = desc;
    return true;
}

bool Dlss::EvaluateFrameGen(vk::CommandBuffer command, const FrameGenInput& input) {
    if (!impl->frame_gen) {
        return false;
    }
    Ps4RtDlssFrameGenEvaluate e{};
    e.picture = BridgeImage(input.picture);
    e.depth = BridgeImage(input.depth);
    e.motion = BridgeImage(input.motion);
    e.output = BridgeImage(input.output);
    const auto put = [](float* to, const FrameGenCamera::Matrix& m) { std::ranges::copy(m, to); };
    const auto& now = input.now;
    put(e.view_to_clip, FrameGenCamera::ViewToClip(now.proj));
    put(e.clip_to_view, FrameGenCamera::ClipToView(now.proj));
    put(e.clip_to_previous, FrameGenCamera::ClipToClip(now, input.before));
    put(e.previous_to_clip, FrameGenCamera::ClipToClip(input.before, now));
    for (int i = 0; i < 3; ++i) {
        e.position[i] = now.inverse_view[i * 4 + 3];
        e.right[i] = now.view[i];
        e.up[i] = now.view[4 + i];
        e.forward[i] = now.view[8 + i];
    }
    e.near_plane = input.near_plane;
    e.far_plane = input.far_plane;
    e.vertical_fov = input.vertical_fov;
    e.aspect = float(input.picture.width) / float(input.picture.height);
    e.jitter_x = input.jitter_x;
    e.jitter_y = input.jitter_y;
    e.depth_inverted = input.depth_inverted;
    e.reset = input.reset;
    return impl->api->EvaluateFrameGen(command, &e) != 0;
}

void Dlss::ReleaseFrameGen() {
    if (impl->frame_gen) {
        impl->api->ReleaseFrameGen();
    }
    impl->frame_gen.reset();
}

void Dlss::Shutdown() {
    impl->available = false;
    impl->feature.reset();
    impl->frame_gen.reset();
    if (impl->api && impl->initialized) {
        impl->api->Shutdown();
        impl->initialized = false;
    }
}

#else

struct Dlss::Impl {};
Dlss::Dlss() = default;
Dlss::~Dlss() = default;
Dlss* Dlss::Get() {
    return nullptr;
}
void Dlss::AppendInstanceExtensions(std::vector<const char*>&) {}
void Dlss::AppendDeviceExtensions(vk::Instance, vk::PhysicalDevice, std::vector<const char*>&) {}
void Dlss::Initialize(vk::Instance, vk::PhysicalDevice, vk::Device) {}
void Dlss::Shutdown() {}
bool Dlss::Available() const {
    return false;
}
std::string Dlss::Problem() const {
    return {};
}
bool Dlss::HasFeature(const FeatureDesc&) const {
    return false;
}
bool Dlss::CreateFeature(vk::CommandBuffer, const FeatureDesc&) {
    return false;
}
bool Dlss::Evaluate(vk::CommandBuffer, const Frame&) {
    return false;
}
void Dlss::ReleaseFeature() {}
bool Dlss::FrameGenAvailable() const {
    return false;
}
bool Dlss::HasFrameGen(const FrameGenDesc&) const {
    return false;
}
bool Dlss::CreateFrameGen(vk::CommandBuffer, const FrameGenDesc&) {
    return false;
}
bool Dlss::EvaluateFrameGen(vk::CommandBuffer, const FrameGenInput&) {
    return false;
}
void Dlss::ReleaseFrameGen() {}

#endif

} // namespace Vulkan
