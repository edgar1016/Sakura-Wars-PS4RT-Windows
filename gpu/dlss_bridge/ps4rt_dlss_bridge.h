// SPDX-License-Identifier: MIT
// ps4rt: C interface between ps4rt.exe (Clang/MinGW, GPL) and ps4rt_dlss.dll, the optional DLL
// that links NVIDIA's NGX SDK (MSVC only). No NVIDIA type crosses it. Functions return 1 on
// success, 0 on failure (the reason goes to the log callback).
#pragma once

#include <stdint.h>
#include <wchar.h>
#include <vulkan/vulkan.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PS4RT_DLSS_BRIDGE_ABI 2u

typedef void (*Ps4RtDlssLogFn)(int warning, const char* message);

typedef struct Ps4RtDlssImage {
    VkImage image;
    VkImageView view;
    VkImageSubresourceRange range;
    VkFormat format;
    uint32_t width, height;
} Ps4RtDlssImage;

typedef struct Ps4RtDlssFeature {
    uint32_t input_width, input_height, output_width, output_height;
    int quality; // 0 DLAA, 1 Quality, 2 Balanced, 3 Performance, 4 Ultra Performance
    int depth_inverted;
    int hdr; // linear HDR colour; otherwise display-range colour
} Ps4RtDlssFeature;

typedef struct Ps4RtDlssEvaluate {
    // color, depth, motion: SHADER_READ_ONLY_OPTIMAL. output: GENERAL.
    // motion: render pixels, from the current to the previous position, without jitter.
    Ps4RtDlssImage color, depth, motion, output;
    float jitter_x, jitter_y; // shift of the image in render pixels (x right, y down)
    int reset;
    float frame_ms;
} Ps4RtDlssEvaluate;

// Frame Generation (nvngx_dlssg.dll): one frame between the last two. Matrices: row-major for row
// vectors, without jitter.
typedef struct Ps4RtDlssFrameGenFeature {
    uint32_t width, height; // of the finished picture
    VkFormat format;
} Ps4RtDlssFrameGenFeature;

typedef struct Ps4RtDlssFrameGenEvaluate {
    // picture, depth, motion: SHADER_READ_ONLY_OPTIMAL. output: GENERAL, like picture.
    // motion: its own pixels, from the current to the previous position, without jitter.
    Ps4RtDlssImage picture, depth, motion, output;
    Ps4RtDlssImage scene; // the picture before its 2D interface; image 0 when there is none
    float view_to_clip[16], clip_to_view[16], clip_to_previous[16], previous_to_clip[16];
    float position[3], up[3], right[3], forward[3];
    float near_plane, far_plane, vertical_fov, aspect;
    float jitter_x, jitter_y;
    int depth_inverted;
    int reset;
} Ps4RtDlssFrameGenEvaluate;

typedef struct Ps4RtDlssApi {
    uint32_t abi;
    // dll_directory holds nvngx_dlss.dll; data_directory (writable) gets NGX's logs.
    int (*Configure)(const wchar_t* dll_directory, const wchar_t* data_directory,
                     Ps4RtDlssLogFn log);
    int (*InstanceExtensions)(uint32_t* count, const VkExtensionProperties** extensions);
    int (*DeviceExtensions)(VkInstance instance, VkPhysicalDevice physical, uint32_t* count,
                            const VkExtensionProperties** extensions);
    int (*Initialize)(VkInstance instance, VkPhysicalDevice physical, VkDevice device,
                      PFN_vkGetInstanceProcAddr get_instance_proc,
                      PFN_vkGetDeviceProcAddr get_device_proc);
    int (*CreateFeature)(VkCommandBuffer command, const Ps4RtDlssFeature* feature);
    int (*Evaluate)(VkCommandBuffer command, const Ps4RtDlssEvaluate* parameters);
    void (*ReleaseFeature)(void);
    void (*Shutdown)(void);
    // The same order: extensions before the device exists, then (after Initialize) availability.
    int (*FrameGenExtensions)(VkInstance instance, VkPhysicalDevice physical, uint32_t* count,
                              const VkExtensionProperties** extensions);
    int (*FrameGenAvailable)(void);
    int (*CreateFrameGen)(VkCommandBuffer command, const Ps4RtDlssFrameGenFeature* feature);
    int (*EvaluateFrameGen)(VkCommandBuffer command, const Ps4RtDlssFrameGenEvaluate* parameters);
    void (*ReleaseFrameGen)(void);
} Ps4RtDlssApi;

// Exported by ps4rt_dlss.dll as "Ps4RtDlssGetApi".
typedef const Ps4RtDlssApi* (*Ps4RtDlssGetApiFn)(void);

#ifdef __cplusplus
}
#endif
