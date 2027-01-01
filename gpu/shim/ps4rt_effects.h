// SPDX-License-Identifier: GPL-2.0-or-later
// ps4rt: graphics presets (menu "Graphics preset": Max, High, Medium, Lowest) that turn the
// game's costlier post effects down or off, a per-game hook for slow GPUs such as the Steam
// Deck. Games without a hook keep their effects; the menu hides the option.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "ps4rt_effect_options.h"

namespace Ps4RtEffects {

/// Ps4RtSettings::Values::graphics_preset.
enum Preset { Max = 0, High = 1, Medium = 2, Lowest = 3 };

/// CUSA16429: the scene's NeedleFxParameter (blended from the area presets every frame) is
/// applied to the renderer by 0xdad540, called through a vtable slot (0x183a868, read-only
/// data). The hook points that slot at a host function (System V ABI, as imports) that writes the
/// wanted values into the parameter, calls 0xdad540 and puts the game's values back, so the
/// game's own parameter never changes and every option applies both ways on the next frame.
/// Blocks used (offset of their enable switch): planar reflections +0xec0, rlr (screen-space
/// reflections) +0x254, bloom +0x2b0, dof +0x3d0 and its rtScale +0x400 (RTSIZE_FULL 0, HALF 1,
/// QUARTER 2; battles use half), ssao +0x5e0, blur +0x640, occlusionCapsule +0x670 (contact
/// shadows), ssGodray +0x740, godray +0x780, heatHaze +0x830, antialiasing +0x8b0 (AATYPE_NONE 0,
/// TAA 1, FXAA 2, SMAA 3), edge +0x900 (outlines pass), diffusionFilter +0xa60,
/// chromaticAberration +0xa6c, volumetric fog +0xa90 and +0xb10, character screen-space shadow
/// +0xd20, vignette +0xe40.
/// Planar reflections: 0xd95110 gives their size as scene width / 1920 x W by scene height / 1080
/// x H, with W x H = 960 x 720 while enableDefaultResolution is set; they are drawn into part of
/// a scene-size target, so 1920 x 1080 is the most that fits.
/// Measured on a Radeon 610M in free roam (GPU bound, native 15.8 fps): contact shadows off
/// +0.8, bloom off +0.2, FXAA +1.1, AA off +1.6, outlines off +1.8; Medium 17.9, Lowest 21.4.
/// Battle (about 12 fps with the free roam set off): depth of field off +1.5 to +3, at quarter
/// resolution +0.4; shadow cascades, shadow map size, heat haze, light scattering, chromatic
/// aberration and post ambient no measurable gain.
/// Cutscene close-ups (about 41 ms per frame in free roam, 54 to 72 in a cutscene): the
/// character screen-space shadow (pixel shader 9f8dc46c, depth and G-buffer to an R32Uint mask,
/// two filter passes, composited) costs 6 to 13 ms; off +3 to 5 fps, no visible change there.
/// The light field (+0x610) is left alone: off turns foliage black for no gain.
/// Lowest with an upscaler (FSR, TAA, DLSS) keeps the game's edge switch: the outlines pass's
/// composite (PostEdge, sakura_scene.h) is where the upscaler takes the scene colour, depth and
/// camera, and without it FSR never runs. The rasterizer leaves out that draw instead
/// (OutlinePassHidden), so the picture is Lowest's either way.
namespace Sakura {
inline constexpr std::uintptr_t Slot = 0x183a868;
inline constexpr std::uintptr_t Apply = 0xdad540;
inline constexpr std::size_t ParameterSize = 0x1020;

/// What the menu asks for.
struct Wanted {
    int preset = Max;
    bool upscaler = false;           ///< one is selected: Lowest keeps the edge switch
    int aa = -1;                     ///< anti-aliasing type to force, -1 the preset's
    int outlines = 0;                ///< 3 characters only, 4 scenery only; others: not here
    std::array<int, OptionCount> options{};
};
/// One changed field and the game's value, for putting it back.
struct Change {
    std::uint16_t offset;
    std::uint8_t size; ///< 1 or 4
    std::uint32_t original;
};
struct Changes {
    std::array<Change, 48> list;
    std::size_t count = 0;
};
/// Writes the wanted values into a parameter block, remembering what it replaced.
void Override(std::uint8_t* parameter, const Wanted& wanted, Changes& changes);
void Restore(std::uint8_t* parameter, const Changes& changes);

enum class Hook { Original, Patched, Unknown };
Hook HookState(const std::uint8_t* image);
/// Points the slot at the host function or back. False (nothing written) when the bytes are not
/// the expected ones.
bool SetHook(std::uint8_t* image, bool on);
} // namespace Sakura

/// True while Lowest is applied: the rasterizer leaves out the outlines pass's composite draw
/// (still issued by the game when an upscaler is selected, for the upscaler's inputs).
bool OutlinePassHidden();

/// Per flip, on the game's thread: detects the hook once (enables the menu options) and passes
/// changed settings to it. PS4RT_FX_LOG=1 prints the effects the game uses when they change.
void OnFlip(std::uintptr_t image_base, std::uintptr_t image_size);

} // namespace Ps4RtEffects
