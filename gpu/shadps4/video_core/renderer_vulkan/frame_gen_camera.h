// SPDX-License-Identifier: GPL-2.0-or-later
// ps4rt: the camera as DLSS Frame Generation wants it: row-major 4x4 matrices for row vectors
// (clip = view * M), without jitter. Our cameras are 3x4 rows for column vectors, +Z forward, with
// depth = zs + zo / z and w = z.
#pragma once

#include <array>
#include <cmath>

namespace Vulkan::FrameGenCamera {
using Matrix = std::array<float, 16>;
using Affine = std::array<float, 12>;

struct Camera {
    Affine view{}, inverse_view{};
    std::array<float, 4> proj{}; ///< x scale, y scale, z scale, z offset
};

inline Matrix Multiply(const Matrix& a, const Matrix& b) {
    Matrix out{};
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) {
            double v = 0;
            for (int k = 0; k < 4; ++k) v += double(a[r * 4 + k]) * b[k * 4 + c];
            out[r * 4 + c] = float(v);
        }
    return out;
}
inline Matrix RowVector(const Affine& m) {
    return {m[0], m[4], m[8], 0, m[1], m[5], m[9], 0, m[2], m[6], m[10], 0, m[3], m[7], m[11], 1};
}
inline Matrix ViewToClip(const std::array<float, 4>& p) {
    return {p[0], 0, 0, 0, 0, p[1], 0, 0, 0, 0, p[2], 1, 0, 0, p[3], 0};
}
inline Matrix ClipToView(const std::array<float, 4>& p) {
    return {1 / p[0], 0, 0, 0, 0, 1 / p[1], 0, 0, 0, 0, 0, 1 / p[3], 0, 0, 1, -p[2] / p[3]};
}
/// Clip space of `from` to clip space of `to`.
inline Matrix ClipToClip(const Camera& from, const Camera& to) {
    return Multiply(Multiply(ClipToView(from.proj), Multiply(RowVector(from.inverse_view), RowVector(to.view))),
                    ViewToClip(to.proj));
}
/// The view jumped: a shot change, whose two frames must not be blended. `frame_ms`: their time
/// apart. Distances are the game's (about metres).
inline bool Cut(const Camera& a, const Camera& b, float frame_ms) {
    const float facing = a.view[8] * b.view[8] + a.view[9] * b.view[9] + a.view[10] * b.view[10];
    float moved = 0;
    for (int r = 0; r < 3; ++r) moved += std::pow(a.inverse_view[r * 4 + 3] - b.inverse_view[r * 4 + 3], 2.0f);
    const float seconds = std::fmax(frame_ms, 4.0f) / 1000.0f;
    // Above 600 degrees or 60 units a second, and a visible step.
    const float angle = std::acos(std::fmin(1.0f, std::fmax(-1.0f, facing)));
    return (angle > 0.10f && angle > 10.5f * seconds) ||
           (moved > 0.25f && std::sqrt(moved) > 60.0f * seconds) ||
           std::fabs(a.proj[1] / b.proj[1] - 1.0f) > 0.15f;
}
} // namespace Vulkan::FrameGenCamera
