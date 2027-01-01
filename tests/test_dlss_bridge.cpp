// SPDX-License-Identifier: GPL-2.0-or-later
// Runs DLSS through ps4rt_dlss.dll on this machine's GPU, without game files. A still scene of
// thin dark lines is point-sampled under the renderer's jitter (temporal upscaler, viewport
// shift) and the result compared with a supersampled reference. Usage:
//   test_dlss_bridge <directory with ps4rt_dlss.dll and nvngx_dlss.dll> <writable directory>
// Exit code 77: DLSS is not available here (skipped).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <windows.h>
#include "dlss_bridge/ps4rt_dlss_bridge.h"

#define VK(x) do { if (VkResult r_ = (x); r_ != VK_SUCCESS) { \
    std::printf("%s: %d (line %d)\n", #x, int(r_), __LINE__); std::exit(1); } } while (0)

static VkPhysicalDevice physical;
static VkDevice device;
static VkCommandBuffer cmd;
static VkQueue queue;

static VkDeviceMemory Allocate(VkMemoryRequirements need, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(physical, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
        if ((need.memoryTypeBits >> i & 1) && (mp.memoryTypes[i].propertyFlags & want) == want) {
            VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, need.size, i};
            VkDeviceMemory memory;
            VK(vkAllocateMemory(device, &info, nullptr, &memory));
            return memory;
        }
    }
    std::exit(1);
}
static Ps4RtDlssImage Image(uint32_t w, uint32_t h, VkFormat format, VkImageUsageFlags usage) {
    const bool depth = format == VK_FORMAT_D32_SFLOAT;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D; info.format = format; info.extent = {w, h, 1};
    info.mipLevels = info.arrayLayers = 1; info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.usage = usage;
    Ps4RtDlssImage out{};
    VK(vkCreateImage(device, &info, nullptr, &out.image));
    VkMemoryRequirements need;
    vkGetImageMemoryRequirements(device, out.image, &need);
    VK(vkBindImageMemory(device, out.image, Allocate(need, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT), 0));
    out.range = {VkImageAspectFlags(depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1};
    out.format = format; out.width = w; out.height = h;
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = out.image; view.viewType = VK_IMAGE_VIEW_TYPE_2D; view.format = format;
    view.subresourceRange = out.range;
    VK(vkCreateImageView(device, &view, nullptr, &out.view));
    return out;
}
static VkBuffer Buffer(VkDeviceSize size, void** map) {
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size;
    info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer buffer;
    VK(vkCreateBuffer(device, &info, nullptr, &buffer));
    VkMemoryRequirements need;
    vkGetBufferMemoryRequirements(device, buffer, &need);
    auto memory = Allocate(need, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK(vkBindBufferMemory(device, buffer, memory, 0));
    VK(vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, map));
    return buffer;
}
static void Barrier(const Ps4RtDlssImage& image, VkImageLayout from, VkImageLayout to) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = from; b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image.image; b.subresourceRange = image.range;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &b);
}
static void Begin() {
    VkCommandBufferBeginInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(cmd, &info));
}
static void Submit() {
    VK(vkEndCommandBuffer(cmd));
    VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    info.commandBufferCount = 1; info.pCommandBuffers = &cmd;
    VK(vkQueueSubmit(queue, 1, &info, VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(queue));
}
// Dark lines about a pixel wide at several slopes on a light ground (u, v in 0..1).
static float Scene(float u, float v) {
    for (int i = 0; i < 9; ++i) {
        const float a = 0.15f + i * 0.33f, c = std::cos(a), s = std::sin(a);
        const float d = (u - 0.5f) * 1.7778f * s - (v - 0.5f) * c - (i - 4) * 0.045f;
        if (std::fabs(d) < 0.0010f) return 0.05f;
    }
    return 0.85f;
}
static float Halton(int i, int b) {
    float f = 1, r = 0;
    for (; i > 0; i /= b) { f /= b; r += f * (i % b); }
    return r;
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const std::wstring dir(argv[1], argv[1] + std::strlen(argv[1]));
    const std::wstring data(argv[2], argv[2] + std::strlen(argv[2]));
    HMODULE module = LoadLibraryW((dir + L"/ps4rt_dlss.dll").c_str());
    if (!module) { std::printf("ps4rt_dlss.dll not found\n"); return 77; }
    const auto* api = reinterpret_cast<Ps4RtDlssGetApiFn>(GetProcAddress(module, "Ps4RtDlssGetApi"))();
    if (api->abi != PS4RT_DLSS_BRIDGE_ABI) return 1;
    api->Configure(dir.c_str(), data.c_str(), [](int, const char* m) { std::printf("bridge: %s\n", m); });

    uint32_t n = 0;
    const VkExtensionProperties* ext = nullptr;
    if (!api->InstanceExtensions(&n, &ext)) return 77;
    std::vector<const char*> names;
    for (uint32_t i = 0; i < n; ++i) { names.push_back(ext[i].extensionName); std::printf("instance ext %s\n", ext[i].extensionName); }
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ii.pApplicationInfo = &app; ii.enabledExtensionCount = n; ii.ppEnabledExtensionNames = names.data();
    VkInstance instance;
    VK(vkCreateInstance(&ii, nullptr, &instance));
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> all(count);
    vkEnumeratePhysicalDevices(instance, &count, all.data());
    for (auto p : all) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(p, &props);
        if (props.vendorID == 0x10de) { physical = p; std::printf("GPU: %s\n", props.deviceName); break; }
    }
    if (!physical || !api->DeviceExtensions(instance, physical, &n, &ext)) return 77;
    names.clear();
    for (uint32_t i = 0; i < n; ++i) { names.push_back(ext[i].extensionName); std::printf("device ext %s\n", ext[i].extensionName); }
    const float priority = 1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, 0, 1, &priority};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    f12.bufferDeviceAddress = VK_TRUE;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f12};
    di.queueCreateInfoCount = 1; di.pQueueCreateInfos = &qi;
    di.enabledExtensionCount = n; di.ppEnabledExtensionNames = names.data();
    VK(vkCreateDevice(physical, &di, nullptr, &device));
    vkGetDeviceQueue(device, 0, 0, &queue);
    if (!api->Initialize(instance, physical, device, vkGetInstanceProcAddr, vkGetDeviceProcAddr)) return 1;
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, 0};
    VkCommandPool pool;
    VK(vkCreateCommandPool(device, &pi, nullptr, &pool));
    VkCommandBufferAllocateInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VK(vkAllocateCommandBuffers(device, &ci, &cmd));

    // The game's sizes: 1080p scene; Native output (DLAA), 1440p and 4K.
    const uint32_t w = 1920, h = 1080;
    const auto in = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    auto color = Image(w, h, VK_FORMAT_R8G8B8A8_UNORM, in);
    auto depth = Image(w, h, VK_FORMAT_D32_SFLOAT, in | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
    auto motion = Image(w, h, VK_FORMAT_R16G16_SFLOAT, in);
    void *up, *down;
    VkBuffer upload = Buffer(w * h * 4, &up), readback = Buffer(3840 * 2160 * 8, &down);
    int failures = 0;
    struct Size { uint32_t w, h; int quality; };
    for (const Size out : {Size{1920, 1080, 0}, Size{2560, 1440, 1}, Size{3840, 2160, 3}}) {
        auto output = Image(out.w, out.h, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        // Reference: 8x8 samples per output pixel, in a centred window.
        const uint32_t ww = 480, wh = 270, x0 = (out.w - ww) / 2, y0 = (out.h - wh) / 2;
        std::vector<float> reference(ww * wh);
        for (uint32_t y = 0; y < wh; ++y) for (uint32_t x = 0; x < ww; ++x) {
            float sum = 0;
            for (int k = 0; k < 64; ++k) sum += Scene((x0 + x + (k % 8 + .5f) / 8) / out.w, (y0 + y + (k / 8 + .5f) / 8) / out.h);
            reference[y * ww + x] = sum / 64;
        }
        double error[3]{};
        const char* labels[3] = {"jitter", "no jitter", "jitter sign flipped"};
        for (int mode = 0; mode < 3; ++mode) {
            const Ps4RtDlssFeature feature{w, h, out.w, out.h, out.quality, 1, 0};
            for (int frame = 0; frame < 48; ++frame) {
                const int phase = frame % 32 + 1;
                const float jx = mode == 1 ? 0 : Halton(phase, 2) - .5f, jy = mode == 1 ? 0 : Halton(phase, 3) - .5f;
                auto* px = static_cast<uint32_t*>(up);
                // Viewport shifted by +jitter: a pixel centre sees the scene at centre - jitter.
                for (uint32_t y = 0; y < h; ++y) for (uint32_t x = 0; x < w; ++x) {
                    // Only the part around the window needs drawing.
                    const bool near_window = x > w / 2 - 300 && x < w / 2 + 300 && y > h / 2 - 180 && y < h / 2 + 180;
                    const uint32_t g = uint32_t((near_window ? Scene((x + .5f - jx) / w, (y + .5f - jy) / h) : .85f) * 255 + .5f);
                    px[y * w + x] = g * 0x010101u | 0xff000000u;
                }
                Begin();
                if (!frame && !api->CreateFeature(cmd, &feature)) return 1;
                for (const auto* i : {&color, &depth, &motion}) Barrier(*i, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                Barrier(output, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
                VkBufferImageCopy copy{};
                copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; copy.imageExtent = {w, h, 1};
                vkCmdCopyBufferToImage(cmd, upload, color.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
                const VkClearColorValue zero{};
                const VkClearDepthStencilValue mid{0.5f, 0};
                vkCmdClearColorImage(cmd, motion.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &motion.range);
                vkCmdClearDepthStencilImage(cmd, depth.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &mid, 1, &depth.range);
                for (const auto* i : {&color, &depth, &motion}) Barrier(*i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                const float sign = mode == 2 ? -1.f : 1.f;
                const Ps4RtDlssEvaluate eval{color, depth, motion, output, sign * jx, sign * jy, frame == 0, 16.6f};
                if (!api->Evaluate(cmd, &eval)) return 1;
                if (frame == 47) {
                    Barrier(output, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
                    copy.imageOffset = {int32_t(x0), int32_t(y0), 0}; copy.imageExtent = {ww, wh, 1};
                    vkCmdCopyImageToBuffer(cmd, output.image, VK_IMAGE_LAYOUT_GENERAL, readback, 1, &copy);
                }
                Submit();
            }
            const auto* half = static_cast<const uint16_t*>(down);
            for (uint32_t i = 0; i < ww * wh; ++i) {
                const uint16_t v = half[i * 4];
                const float value = v & 0x7c00 ? std::ldexp(float((v & 0x3ff) | 0x400), int(v >> 10 & 31) - 25) : 0;
                error[mode] += double(value - reference[i]) * (value - reference[i]);
            }
            error[mode] = std::sqrt(error[mode] / (ww * wh));
            std::printf("%ux%u -> %ux%u %-20s RMS error %.4f\n", w, h, out.w, out.h, labels[mode], error[mode]);
        }
        if (!(error[0] < error[1] && error[0] < error[2])) { std::printf("FAIL: jitter as the renderer gives it is not the best\n"); ++failures; }
    }
    api->Shutdown();
    std::printf(failures ? "FAILED\n" : "OK\n");
    return failures;
}
