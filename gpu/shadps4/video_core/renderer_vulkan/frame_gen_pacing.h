// SPDX-License-Identifier: GPL-2.0-or-later
// ps4rt: when to show a generated picture and the real one after it, at even distances.
#pragma once

#include <algorithm>
#include <chrono>

namespace Vulkan::FrameGenPacing {
using Time = std::chrono::steady_clock::time_point;
using Span = std::chrono::nanoseconds;

struct Plan {
    Time generated; ///< when to show the generated picture
    Span gap;       ///< from then to the real one
};

/// `ready`: when the GPU finished both pictures (or when this was first looked at); `last_real`:
/// when the previous real one was shown; `interval`: the game's smoothed time between frames.
///
/// A finished frame waits about `Buffer`, which hides uneven frame times. One that would wait
/// longer is shown sooner: otherwise the cost of showing pictures adds up, frames queue, the game
/// waits for them, `interval` grows and the frame rate sinks by itself (93 to 50 fps, measured).
inline Plan Next(Time ready, Time last_real, Span interval) {
    constexpr Span Buffer = std::chrono::microseconds(1000);
    const Span half = interval / 2;
    const Time even = last_real + half;
    const Span excess = std::max(even - ready - Buffer, Span{0});
    // Half the excess goes now, shared by both distances so that they stay alike.
    const Span cut = std::min(excess / 4, half / 2);
    return {std::max(ready, even - cut), half - cut};
}
} // namespace Vulkan::FrameGenPacing
