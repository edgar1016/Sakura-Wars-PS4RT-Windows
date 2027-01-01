// SPDX-License-Identifier: GPL-2.0-or-later
// ps4rt: the game's own graphics effects as menu options (Insert menu, Effects tab). One table
// for the menu (ps4rt_overlay.cpp), ps4rt.ini ("fx_<key>=", ps4rt_settings.cpp) and the game hook
// (ps4rt_effects.cpp). Value 0 always keeps what the game and the graphics preset chose.
#pragma once

#include <array>

namespace Ps4RtEffects {

enum Option : int {
    Reflections, ScreenReflections, AmbientOcclusion, ContactShadows, CharacterShadows, DepthOfField,
    MotionBlur, Bloom, SoftGlow, LightShafts, VolumetricFog, HeatHaze, ChromaticAberration, Vignette, SharpText, MenuBlur,
    OptionCount
};

struct OptionInfo {
    const char* key;
    const char* label;
    std::array<const char*, 4> choices;
    int count;
    const char* help;
};

inline constexpr std::array<OptionInfo, OptionCount> Options = {{
    {"reflections", "Reflection resolution", {"Original", "High", "Full"}, 3,
     "Mirror-like floors and water. The game draws them at half the width and two thirds of the "
     "height of the picture, which shows as jagged edges, most of all in cutscenes. Full draws them "
     "at the internal resolution and costs the most where such a surface is in view. Applies live."},
    {"ssr", "Screen-space reflections", {"Original", "Off", "High"}, 3,
     "The softer reflections on polished surfaces. High searches with twice the steps. Applies live."},
    {"ao", "Ambient occlusion", {"Original", "Off", "Full resolution"}, 3,
     "Soft shading in corners and creases. Full resolution is the cleanest. Applies live."},
    {"contact_shadows", "Contact shadows", {"Original", "Off"}, 2,
     "The soft shadows under characters. Applies live."},
    {"character_shadows", "Character close-up shadows", {"Original", "Off"}, 2,
     "Fine shadows of hair and clothes on characters, mostly seen in cutscenes. Applies live."},
    {"dof", "Depth of field", {"Original", "Off", "Full resolution", "Half resolution"}, 4,
     "The blur in front of and behind the focus. Half resolution makes the blur itself softer but "
     "is only slightly faster, as most of its cost is elsewhere. Off is the setting that wins frame "
     "rate; it also removes some battle effects such as sword trails. Applies live."},
    {"motion_blur", "Motion blur", {"Original", "Off"}, 2, "Blur while the camera moves. Applies live."},
    {"bloom", "Bloom", {"Original", "Off"}, 2, "The glow around bright lights. Applies live."},
    {"soft_glow", "Soft glow", {"Original", "Off"}, 2,
     "A haze over the whole picture in some scenes. Off is sharper. Applies live."},
    {"light_shafts", "Light shafts", {"Original", "Off"}, 2, "Visible rays of light. Applies live."},
    {"fog", "Volumetric fog", {"Original", "Off"}, 2,
     "Fog lit by the scene's lights. Plain distance fog stays. Applies live."},
    {"heat_haze", "Heat haze", {"Original", "Off"}, 2, "Shimmering air. Applies live."},
    {"chromatic_aberration", "Chromatic aberration", {"Original", "Off"}, 2,
     "Colour fringes towards the edges of the picture. Applies live."},
    {"vignette", "Vignette", {"Original", "Off"}, 2, "Darkened or tinted edges. Applies live."},
    {"sharp_text", "Text", {"Original", "Sharp"}, 2,
     "Dialogue and subtitles. The game draws letters for 1080p and stretches them to larger sizes, "
     "which looks soft. Sharp draws them for the output resolution; where they are does not change. "
     "Letters already shown keep their look until the game draws them anew or restarts."},
    {"menu_blur", "Menu background blur", {"Original", "Off"}, 2,
     "The blurred picture of the game behind the pause menu. It only covers the 16:9 middle of the "
     "screen, which shows on ultrawide. Off keeps the background sharp. Applies live."},
}};

} // namespace Ps4RtEffects
