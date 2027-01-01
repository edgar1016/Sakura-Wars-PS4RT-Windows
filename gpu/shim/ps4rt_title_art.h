// SPDX-License-Identifier: GPL-2.0-or-later
// ps4rt: the player's own pictures beside the title screen on ultrawide. The game's painting is
// 16:9; "title-left.png" and "title-right.png" in the folder of ps4rt.ini fill the sides.
//
// Each picture is as high as the screen and continues the painting outwards from the edge of the
// 16:9 picture. It may reach over that edge by a ninth of its height (160 of 1440 pixels), with
// an alpha channel that fades it into the game's picture. No pictures come with the port.
#pragma once

#include <cstdint>

namespace Ps4RtTitleArt {

/// How far the pictures reach over the edge of the 16:9 picture, in parts of their height.
inline constexpr float Overlap = 1.0f / 9.0f;

/// Opacity of the sides from one frame to the next: in with the logo, out when the screen goes.
float Step(float alpha, bool shown, float seconds);

/// Both pictures are loaded and the option is on.
bool Active();
/// Rasterizer: the title's painting / its logo / a full-screen fade was drawn.
void OnPainting();
void OnLogo();
void OnFade();
/// The painting was drawn in the last moments.
bool PaintingShown();

/// Overlay (present thread): loads the pictures (once), whether they are to be drawn, draws them.
void Load();
bool Available();
bool Visible();
void Draw(float width, float height, float seconds);

} // namespace Ps4RtTitleArt
