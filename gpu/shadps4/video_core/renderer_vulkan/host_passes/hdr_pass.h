// SPDX-License-Identifier: GPL-2.0-or-later
// ps4rt: HDR output. The presenter composes the picture and the menu in SDR as always, into this
// pass's image; the pass then draws it into the HDR10 swapchain image (hdr_output.frag).
#pragma once

#include "video_core/renderer_vulkan/vk_common.h"
#include "video_core/texture_cache/image.h"

namespace Vulkan::HostPasses {

class HdrPass {
public:
    struct Settings {
        float white = 203.0f; ///< nits of SDR white
        float peak = 0.0f;    ///< nits highlights may reach; at most `white`: unchanged
    };

    /// The SDR image to compose into. Created or resized here: call it only when `Fits` or when
    /// the GPU no longer uses the previous one.
    bool Fits(vk::Extent2D size) const { return view && size == extent; }
    void Prepare(vk::Device device, VmaAllocator allocator, vk::Extent2D size, vk::Format format,
                 vk::Format output_format);
    vk::Image Image() const { return vk::Image(image); }
    vk::ImageView View() const { return *view; }

    /// The image must be in ShaderReadOnlyOptimal, the output in ColorAttachmentOptimal.
    void Render(vk::CommandBuffer cmdbuf, vk::ImageView output, Settings settings);

private:
    void CreatePipeline(vk::Device device, vk::Format output_format);

    VideoCore::UniqueImage image;
    vk::UniqueImageView view;
    vk::Extent2D extent{};
    vk::UniqueSampler sampler;
    vk::UniqueDescriptorSetLayout set_layout;
    vk::UniquePipelineLayout layout;
    vk::UniquePipeline pipeline;
};

} // namespace Vulkan::HostPasses
