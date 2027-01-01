// SPDX-License-Identifier: GPL-2.0-or-later
// Runs DLSS Frame Generation through ps4rt_dlss.dll on this machine's GPU, without game files. A
// camera slides past a flat picture; the generated frame must be the picture half way, with the
// depth, motion and matrices as the renderer makes them (frame_gen_camera.h). Usage and exit
// codes: test_dlss_bridge.cpp, with nvngx_dlssg.dll in the directory too.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <windows.h>
#include "dlss_bridge/ps4rt_dlss_bridge.h"
#include "shadps4/video_core/renderer_vulkan/frame_gen_camera.h"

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

// A smooth, unrepeating pattern (world units) with hard-edged discs on it.
static float Scene(float x, float y) {
    float v = .5f + .13f * std::sin(x * 9.1f + 1.3f * std::sin(y * 5.3f)) + .12f * std::sin(y * 12.7f + 2 * std::sin(x * 3.7f));
    const float cx = std::floor(x * 2), cy = std::floor(y * 2), h = std::fabs(std::sin(cx * 12.9f + cy * 78.2f)) ;
    const float dx = x * 2 - cx - .3f - .4f * h, dy = y * 2 - cy - .5f;
    if (dx * dx + dy * dy < .03f * (1 + h)) v = h > .5f ? .95f : .05f;
    return v;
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
    std::vector<std::string> wanted;
    for (int pass = 0; pass < 2; ++pass) {
        if (pass && !api->FrameGenExtensions(instance, physical, &n, &ext)) return 77;
        for (uint32_t i = 0; i < n; ++i) {
            std::printf("device ext %s%s\n", ext[i].extensionName, pass ? " (frame generation)" : "");
            if (std::find(wanted.begin(), wanted.end(), ext[i].extensionName) == wanted.end()) wanted.push_back(ext[i].extensionName);
        }
    }
    names.clear();
    for (const auto& e : wanted) names.push_back(e.c_str());
    n = uint32_t(names.size());
    const float priority = 1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, 0, 1, &priority};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    f12.bufferDeviceAddress = VK_TRUE;
    f12.timelineSemaphore = VK_TRUE;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f12};
    di.queueCreateInfoCount = 1; di.pQueueCreateInfos = &qi;
    di.enabledExtensionCount = n; di.ppEnabledExtensionNames = names.data();
    VK(vkCreateDevice(physical, &di, nullptr, &device));
    vkGetDeviceQueue(device, 0, 0, &queue);
    if (!api->Initialize(instance, physical, device, vkGetInstanceProcAddr, vkGetDeviceProcAddr)) return 1;
    if (!api->FrameGenAvailable()) return 77;
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, 0};
    VkCommandPool pool;
    VK(vkCreateCommandPool(device, &pi, nullptr, &pool));
    VkCommandBufferAllocateInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VK(vkAllocateCommandBuffers(device, &ci, &cmd));


    namespace F = Vulkan::FrameGenCamera;
    const uint32_t w = 3840, h = 1080, W = 5120, H = 1440; // scene and picture
    const float z = 10, ys = 1.7f, xs = ys * h / w, near_plane = argc > 3 ? .0001f : .2f, far_plane = argc > 3 ? 400 : 1000; // or a cutscene's
    const float zs = -near_plane / (far_plane - near_plane), zo = -zs * far_plane; // reversed depth
    const float step = .16f; // world units a frame: about 21 picture pixels
    const auto camera = [&](float frame) {
        F::Camera c;
        c.view = {1, 0, 0, -step * frame, 0, 1, 0, 0, 0, 0, 1, 0};
        c.inverse_view = {1, 0, 0, step * frame, 0, 1, 0, 0, 0, 0, 1, 0};
        c.proj = {xs, ys, zs, zo};
        return c;
    };
    const auto in = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    auto picture = Image(W, H, VK_FORMAT_B8G8R8A8_UNORM, in);
    auto output = Image(W, H, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    auto depth = Image(w, h, VK_FORMAT_D32_SFLOAT, in | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
    auto motion = Image(w, h, VK_FORMAT_R16G16_SFLOAT, in);
    void *up, *down;
    VkBuffer upload = Buffer(W * H * 4, &up), readback = Buffer(W * H * 4, &down);
    VkQueryPoolCreateInfo query{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    query.queryType = VK_QUERY_TYPE_TIMESTAMP; query.queryCount = 2;
    VkQueryPool times;
    VK(vkCreateQueryPool(device, &query, nullptr, &times));
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(physical, &props);
    const auto value = [&](float frame, uint32_t x, uint32_t y) {
        return Scene(((x + .5f) / W * 2 - 1) * z / xs + step * frame, (1 - (y + .5f) / H * 2) * z / ys);
    };
    Begin();
    const Ps4RtDlssFrameGenFeature feature{W, H, VK_FORMAT_B8G8R8A8_UNORM};
    if (!api->CreateFrameGen(cmd, &feature)) return 1;
    Submit();
    const int frames = 8;
    double half = 0, previous = 0, current = 0, ms = 0;
    for (int frame = 0; frame < frames; ++frame) {
        auto* px = static_cast<uint32_t*>(up);
        for (uint32_t y = 0; y < H; ++y) for (uint32_t x = 0; x < W; ++x)
            px[y * W + x] = uint32_t(value(frame, x, y) * 255 + .5f) * 0x010101u | 0xff000000u;
        Begin();
        vkCmdResetQueryPool(cmd, times, 0, 2);
        for (const auto* i : {&picture, &depth, &motion}) Barrier(*i, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        Barrier(output, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; copy.imageExtent = {W, H, 1};
        vkCmdCopyBufferToImage(cmd, upload, picture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        // The motion shader's: previous position - current position, in scene pixels.
        const VkClearColorValue moved{{step * xs / z * .5f * w, 0, 0, 0}};
        const VkClearDepthStencilValue plane{zs + zo / z, 0};
        vkCmdClearColorImage(cmd, motion.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &moved, 1, &motion.range);
        vkCmdClearDepthStencilImage(cmd, depth.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &plane, 1, &depth.range);
        for (const auto* i : {&picture, &depth, &motion}) Barrier(*i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        Ps4RtDlssFrameGenEvaluate e{};
        e.picture = picture; e.depth = depth; e.motion = motion; e.output = output;
        const auto now = camera(frame), before = camera(frame - 1);
        const auto put = [](float* to, const F::Matrix& m) { std::copy(m.begin(), m.end(), to); };
        put(e.view_to_clip, F::ViewToClip(now.proj)); put(e.clip_to_view, F::ClipToView(now.proj));
        put(e.clip_to_previous, F::ClipToClip(now, before)); put(e.previous_to_clip, F::ClipToClip(before, now));
        e.position[0] = step * frame; e.up[1] = e.right[0] = e.forward[2] = 1;
        e.near_plane = near_plane; e.far_plane = far_plane; e.vertical_fov = 2 * std::atan(1 / ys); e.aspect = float(W) / H;
        e.depth_inverted = 1; e.reset = frame == 0;
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, times, 0);
        if (!api->EvaluateFrameGen(cmd, &e)) return 1;
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, times, 1);
        Barrier(output, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
        vkCmdCopyImageToBuffer(cmd, output.image, VK_IMAGE_LAYOUT_GENERAL, readback, 1, &copy);
        Submit();
        if (frame < 3) continue;
        uint64_t t[2];
        VK(vkGetQueryPoolResults(device, times, 0, 2, 16, t, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
        ms += (t[1] - t[0]) * props.limits.timestampPeriod * 1e-6;
        const auto* made = static_cast<const uint32_t*>(down);
        for (uint32_t y = 100; y < H - 100; y += 3) for (uint32_t x = 200; x < W - 200; x += 3) {
            const double v = (made[y * W + x] & 255) / 255.0;
            half += std::pow(v - value(frame - .5f, x, y), 2);
            previous += std::pow(v - value(frame - 1.f, x, y), 2);
            current += std::pow(v - value(frame, x, y), 2);
        }
    }
    const double n_px = double(frames - 3) * ((H - 200 + 2) / 3) * ((W - 400 + 2) / 3);
    half = std::sqrt(half / n_px); previous = std::sqrt(previous / n_px); current = std::sqrt(current / n_px);
    std::printf("generated frame RMS error: half way %.4f, previous frame %.4f, current frame %.4f; %.2f ms GPU\n",
                half, previous, current, ms / (frames - 3));
    api->Shutdown();
    const bool ok = half < .25 * previous && half < .25 * current;
    std::printf(ok ? "OK\n" : "FAILED\n");
    return !ok;
}
