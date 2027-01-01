// SPDX-License-Identifier: MIT
// ps4rt_dlss.dll: NVIDIA DLSS Super Resolution (NGX, Vulkan) behind ps4rt_dlss_bridge.h.
// Built with MSVC by build.ps1 against https://github.com/NVIDIA/DLSS.

#include <cstdio>
#include <cstring>
#include <string>

#include "ps4rt_dlss_bridge.h"

#include <nvsdk_ngx_vk.h>
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_vk.h>
#include <nvsdk_ngx_helpers_dlssg_vk.h>

namespace {

// NGX wants a GUID-like ID for applications without an NVIDIA-assigned number.
constexpr const char* ProjectId = "7c1f4a52-9b0e-4d63-8a27-5e3d10c6b98f";
constexpr const char* EngineVersion = "1.0";

std::wstring dll_directory, data_directory;
const wchar_t* search_paths[1];
Ps4RtDlssLogFn log_callback;
NVSDK_NGX_FeatureCommonInfo common_info{};
VkDevice current_device;
NVSDK_NGX_Parameter* parameters;
NVSDK_NGX_Handle* feature;
NVSDK_NGX_Parameter* frame_parameters;
NVSDK_NGX_Handle* frame_feature;
bool initialized;

void Log(int warning, const char* message) {
    if (log_callback) {
        log_callback(warning, message);
    }
}

bool Check(NVSDK_NGX_Result result, const char* what) {
    if (NVSDK_NGX_SUCCEED(result)) {
        return true;
    }
    char text[160];
    std::snprintf(text, sizeof(text), "%s failed (0x%08x)", what, unsigned(result));
    Log(1, text);
    return false;
}

NVSDK_NGX_FeatureDiscoveryInfo Discovery(NVSDK_NGX_Feature id = NVSDK_NGX_Feature_SuperSampling) {
    NVSDK_NGX_FeatureDiscoveryInfo info{};
    info.SDKVersion = NVSDK_NGX_Version_API;
    info.FeatureID = id;
    info.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
    info.Identifier.v.ProjectDesc = {ProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, EngineVersion};
    info.ApplicationDataPath = data_directory.c_str();
    info.FeatureInfo = &common_info;
    return info;
}

int Configure(const wchar_t* dlls, const wchar_t* data, Ps4RtDlssLogFn log) {
    dll_directory = dlls;
    data_directory = data;
    log_callback = log;
    search_paths[0] = dll_directory.c_str();
    common_info = {};
    common_info.PathListInfo.Path = search_paths;
    common_info.PathListInfo.Length = 1;
    return 1;
}

int InstanceExtensions(uint32_t* count, const VkExtensionProperties** extensions) {
    const auto info = Discovery();
    VkExtensionProperties* found = nullptr;
    *count = 0;
    if (!Check(NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(&info, count, &found),
               "instance extension query")) {
        return 0;
    }
    *extensions = found;
    return 1;
}

int QueryDeviceExtensions(NVSDK_NGX_Feature id, VkInstance instance, VkPhysicalDevice physical,
                          uint32_t* count, const VkExtensionProperties** extensions) {
    const auto info = Discovery(id);
    NVSDK_NGX_FeatureRequirement requirement{};
    // Drivers may not implement this query for Vulkan; Initialize checks availability anyway.
    const bool answered = NVSDK_NGX_SUCCEED(
        NVSDK_NGX_VULKAN_GetFeatureRequirements(instance, physical, &info, &requirement));
    if (answered &&
        requirement.FeatureSupported != NVSDK_NGX_FeatureSupportResult_Supported) {
        char text[96];
        std::snprintf(text, sizeof(text), "not supported here (reason bits 0x%x)",
                      unsigned(requirement.FeatureSupported));
        Log(1, text);
        return 0;
    }
    VkExtensionProperties* found = nullptr;
    *count = 0;
    if (!Check(NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(instance, physical, &info,
                                                                      count, &found),
               "device extension query")) {
        return 0;
    }
    *extensions = found;
    return 1;
}

int DeviceExtensions(VkInstance instance, VkPhysicalDevice physical, uint32_t* count,
                     const VkExtensionProperties** extensions) {
    return QueryDeviceExtensions(NVSDK_NGX_Feature_SuperSampling, instance, physical, count, extensions);
}

int FrameGenExtensions(VkInstance instance, VkPhysicalDevice physical, uint32_t* count,
                       const VkExtensionProperties** extensions) {
    return QueryDeviceExtensions(NVSDK_NGX_Feature_FrameGeneration, instance, physical, count, extensions);
}

void ReleaseFrameGen() {
    if (frame_feature) {
        NVSDK_NGX_VULKAN_ReleaseFeature(frame_feature);
        frame_feature = nullptr;
    }
}

void ReleaseFeature() {
    if (feature) {
        NVSDK_NGX_VULKAN_ReleaseFeature(feature);
        feature = nullptr;
    }
}

void Shutdown() {
    if (!initialized) {
        return;
    }
    ReleaseFeature();
    ReleaseFrameGen();
    if (frame_parameters) {
        NVSDK_NGX_VULKAN_DestroyParameters(frame_parameters);
        frame_parameters = nullptr;
    }
    if (parameters) {
        NVSDK_NGX_VULKAN_DestroyParameters(parameters);
        parameters = nullptr;
    }
    NVSDK_NGX_VULKAN_Shutdown1(current_device);
    initialized = false;
}

int Initialize(VkInstance instance, VkPhysicalDevice physical, VkDevice device,
               PFN_vkGetInstanceProcAddr get_instance_proc,
               PFN_vkGetDeviceProcAddr get_device_proc) {
    if (!Check(NVSDK_NGX_VULKAN_Init_with_ProjectID(
                   ProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, EngineVersion, data_directory.c_str(),
                   instance, physical, device, get_instance_proc, get_device_proc, &common_info),
               "NGX initialization")) {
        return 0;
    }
    current_device = device;
    initialized = true;
    int available = 0;
    if (!Check(NVSDK_NGX_VULKAN_GetCapabilityParameters(&parameters), "capability query") ||
        NVSDK_NGX_FAILED(
            parameters->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available)) ||
        !available) {
        int reason = 0;
        if (parameters) {
            parameters->Get(NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &reason);
        }
        char text[128];
        std::snprintf(text, sizeof(text), "super resolution is not available (0x%08x)",
                      unsigned(reason));
        Log(1, text);
        Shutdown();
        return 0;
    }
    return 1;
}

int CreateFeature(VkCommandBuffer command, const Ps4RtDlssFeature* desc) {
    static constexpr NVSDK_NGX_PerfQuality_Value qualities[] = {
        NVSDK_NGX_PerfQuality_Value_DLAA, NVSDK_NGX_PerfQuality_Value_MaxQuality,
        NVSDK_NGX_PerfQuality_Value_Balanced, NVSDK_NGX_PerfQuality_Value_MaxPerf,
        NVSDK_NGX_PerfQuality_Value_UltraPerformance};
    if (!initialized || desc->quality < 0 || desc->quality > 4) {
        return 0;
    }
    ReleaseFeature();
    NVSDK_NGX_DLSS_Create_Params create{};
    create.Feature.InWidth = desc->input_width;
    create.Feature.InHeight = desc->input_height;
    create.Feature.InTargetWidth = desc->output_width;
    create.Feature.InTargetHeight = desc->output_height;
    create.Feature.InPerfQualityValue = qualities[desc->quality];
    create.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
    if (desc->depth_inverted) {
        create.InFeatureCreateFlags |= NVSDK_NGX_DLSS_Feature_Flags_DepthInverted;
    }
    if (desc->hdr) {
        create.InFeatureCreateFlags |=
            NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
    }
    if (!Check(NGX_VULKAN_CREATE_DLSS_EXT1(current_device, command, 1, 1, &feature, parameters,
                                           &create),
               "feature creation")) {
        feature = nullptr;
        return 0;
    }
    return 1;
}

int Evaluate(VkCommandBuffer command, const Ps4RtDlssEvaluate* p) {
    if (!feature) {
        return 0;
    }
    const auto resource = [](const Ps4RtDlssImage& i, bool write) {
        return NVSDK_NGX_Create_ImageView_Resource_VK(i.view, i.image, i.range, i.format, i.width,
                                                      i.height, write);
    };
    auto color = resource(p->color, false);
    auto depth = resource(p->depth, false);
    auto motion = resource(p->motion, false);
    auto output = resource(p->output, true);
    NVSDK_NGX_VK_DLSS_Eval_Params eval{};
    eval.Feature.pInColor = &color;
    eval.Feature.pInOutput = &output;
    eval.pInDepth = &depth;
    eval.pInMotionVectors = &motion;
    eval.InJitterOffsetX = p->jitter_x;
    eval.InJitterOffsetY = p->jitter_y;
    // The scene fills the top left of its targets, which can be a little larger.
    eval.InRenderSubrectDimensions = {p->motion.width, p->motion.height};
    eval.InReset = p->reset;
    eval.InMVScaleX = 1.0f;
    eval.InMVScaleY = 1.0f;
    eval.InPreExposure = 1.0f;
    eval.InExposureScale = 1.0f;
    eval.InFrameTimeDeltaInMsec = p->frame_ms;
    return Check(NGX_VULKAN_EVALUATE_DLSS_EXT(command, feature, parameters, &eval), "evaluation");
}

int FrameGenAvailable() {
    int available = 0;
    if (!initialized ||
        (!frame_parameters &&
         !Check(NVSDK_NGX_VULKAN_GetCapabilityParameters(&frame_parameters), "capability query"))) {
        return 0;
    }
    if (NVSDK_NGX_FAILED(frame_parameters->Get(NVSDK_NGX_Parameter_FrameGeneration_Available, &available)) ||
        !available) {
        int reason = 0;
        frame_parameters->Get(NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult, &reason);
        char text[128];
        std::snprintf(text, sizeof(text), "frame generation is not available (0x%08x)", unsigned(reason));
        Log(1, text);
        return 0;
    }
    return 1;
}

int CreateFrameGen(VkCommandBuffer command, const Ps4RtDlssFrameGenFeature* desc) {
    if (!frame_parameters) {
        return 0;
    }
    ReleaseFrameGen();
    NVSDK_NGX_DLSSG_Create_Params create{};
    create.Width = desc->width;
    create.Height = desc->height;
    create.NativeBackbufferFormat = unsigned(desc->format);
    if (!Check(NGX_VK_CREATE_DLSSG(command, 1, 1, &frame_feature, frame_parameters, &create),
               "frame generation creation")) {
        frame_feature = nullptr;
        return 0;
    }
    return 1;
}

int EvaluateFrameGen(VkCommandBuffer command, const Ps4RtDlssFrameGenEvaluate* p) {
    if (!frame_feature) {
        return 0;
    }
    const auto resource = [](const Ps4RtDlssImage& i, bool write) {
        return NVSDK_NGX_Create_ImageView_Resource_VK(i.view, i.image, i.range, i.format, i.width,
                                                      i.height, write);
    };
    auto picture = resource(p->picture, false);
    auto depth = resource(p->depth, false);
    auto motion = resource(p->motion, false);
    auto scene = resource(p->scene, false);
    auto output = resource(p->output, true);
    NVSDK_NGX_VK_DLSSG_Eval_Params eval{};
    eval.pBackbuffer = &picture;
    eval.pDepth = &depth;
    eval.pMVecs = &motion;
    eval.pHudless = p->scene.image ? &scene : nullptr;
    eval.pOutputInterpFrame = &output;
    NVSDK_NGX_DLSSG_Opt_Eval_Params o{};
    o.multiFrameCount = o.multiFrameIndex = 1;
    std::memcpy(o.cameraViewToClip, p->view_to_clip, 64);
    std::memcpy(o.clipToCameraView, p->clip_to_view, 64);
    std::memcpy(o.clipToPrevClip, p->clip_to_previous, 64);
    std::memcpy(o.prevClipToClip, p->previous_to_clip, 64);
    for (int i = 0; i < 4; ++i) {
        o.clipToLensClip[i][i] = 1.0f;
    }
    o.jitterOffset[0] = p->jitter_x;
    o.jitterOffset[1] = p->jitter_y;
    o.mvecScale[0] = o.mvecScale[1] = 1.0f;
    std::memcpy(o.cameraPos, p->position, 12);
    std::memcpy(o.cameraUp, p->up, 12);
    std::memcpy(o.cameraRight, p->right, 12);
    std::memcpy(o.cameraFwd, p->forward, 12);
    o.cameraNear = p->near_plane;
    o.cameraFar = p->far_plane;
    o.cameraFOV = p->vertical_fov;
    o.cameraAspectRatio = p->aspect;
    o.depthInverted = p->depth_inverted != 0;
    o.cameraMotionIncluded = true;
    o.reset = p->reset != 0;
    o.motionVectorsInvalidValue = 3.4e38f;
    o.minRelativeLinearDepthObjectSeparation = 40.0f;
    // The scene fills the top left of the depth target, which can be a little larger.
    o.depthSubrectSize = {p->motion.width, p->motion.height};
    o.mvecsSubrectSize = {p->motion.width, p->motion.height};
    return Check(NGX_VK_EVALUATE_DLSSG(command, frame_feature, frame_parameters, &eval, &o),
                 "frame generation");
}

constexpr Ps4RtDlssApi api{PS4RT_DLSS_BRIDGE_ABI, Configure, InstanceExtensions, DeviceExtensions,
                           Initialize,            CreateFeature, Evaluate,        ReleaseFeature,
                           Shutdown,              FrameGenExtensions, FrameGenAvailable,
                           CreateFrameGen,        EvaluateFrameGen, ReleaseFrameGen};

} // namespace

extern "C" __declspec(dllexport) const Ps4RtDlssApi* Ps4RtDlssGetApi() {
    return &api;
}
