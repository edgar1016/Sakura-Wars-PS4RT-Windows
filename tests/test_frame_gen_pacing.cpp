// SPDX-License-Identifier: GPL-2.0-or-later
// Simulates the presenter with frame_gen_pacing.h: the game must keep its natural frame rate
// whatever showing a picture costs, and the pictures must come at even distances.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <deque>
#include <random>
#include "video_core/renderer_vulkan/frame_gen_pacing.h"
using namespace Vulkan::FrameGenPacing;

struct Result { double fps, spread, wait; };
// `old_factor` > 0: the schedule before (last real + factor * half, then half).
static Result Run(double natural_ms, double jitter_ms, double cost_ms, double old_factor = 0) {
    std::mt19937 random(7);
    std::normal_distribution<double> noise(0, jitter_ms);
    const auto span = [](double ms) { return Span(long(ms * 1e6)); };
    const auto ms = [](Span s) { return s.count() * 1e-6; };
    Time gpu{}, real{}, previous_start{}, free_at{}, start_time{};
    Span interval = span(natural_ms);
    std::deque<Time> in_use; // three frame images: the game waits for the oldest
    double sum = 0, squares = 0, waited = 0;
    int count = 0;
    const int frames = 6000;
    for (int i = 0; i < frames; ++i) {
        Time start = gpu;
        while (in_use.size() >= 3) { start = std::max(start, in_use.front()); in_use.pop_front(); }
        gpu = start + span(std::max(1.0, natural_ms + noise(random)));
        interval = (interval * 7 + (gpu - previous_start)) / 8;
        if (!i) interval = span(natural_ms);
        previous_start = gpu;
        const Time ready = std::max(gpu, free_at);
        const Time last = real;
        Plan plan = Next(ready, last, interval);
        if (old_factor > 0) plan = {std::max(ready, last + Span(long(interval.count() / 2 * old_factor))), interval / 2};
        const Time generated = plan.generated + span(cost_ms / 2);
        real = generated + plan.gap + span(cost_ms / 2);
        free_at = real;
        in_use.push_back(real);
        if (i == 1000) start_time = real;
        if (i > 1000) {
            for (double d : {ms(generated - last), ms(real - generated)}) { sum += d; squares += d * d; ++count; }
            waited += ms(generated - gpu);
        }
    }
    const double mean = sum / count;
    return {1000.0 * (frames - 1001) / ms(real - start_time), std::sqrt(squares / count - mean * mean), waited / (frames - 1001)};
}

int main() {
    const auto old = Run(10.7, 0.8, 0.6, 0.95);
    std::printf("previous schedule at 93 fps: %.1f fps\n", old.fps);
    assert(old.fps < 75); // the simulation shows the measured sinking
    for (double natural : {8.93, 10.7, 13.0, 20.0})
        for (double jitter : {0.3, 0.8, 1.5})
            for (double cost : {0.0, 0.6, 1.2}) {
                const auto r = Run(natural, jitter, cost);
                std::printf("%5.1f fps, jitter %.1f, cost %.1f: %5.1f fps, spread %.2f ms, wait %.2f ms\n",
                            1000 / natural, jitter, cost, r.fps, r.spread, r.wait);
                assert(r.fps > 0.99 * 1000 / natural);
                assert(r.spread < 0.35 + jitter * 0.75 && r.wait < 1.5 + 2 * jitter + 2 * cost);
            }
    std::puts("OK");
}
