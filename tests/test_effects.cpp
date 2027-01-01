// SPDX-License-Identifier: GPL-2.0-or-later
// The graphics options' game hook (ps4rt_effects.h): overrides are written, and undone exactly.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "ps4rt_effects.h"
#include "ps4rt_settings.h"

using namespace Ps4RtEffects;
using namespace Ps4RtEffects::Sakura;

int main() {
    std::vector<std::uint8_t> game(ParameterSize, 1);
    const float steps = 16.0f;
    std::memcpy(game.data() + 0x258, &steps, 4);
    const auto word = [](const std::vector<std::uint8_t>& p, int at) {
        std::uint32_t v;
        std::memcpy(&v, p.data() + at, 4);
        return v;
    };
    {   // nothing wanted: nothing written
        auto p = game;
        Changes c;
        Override(p.data(), {}, c);
        assert(c.count == 0 && p == game);
    }
    // every choice of every option, with every preset, anti-aliasing and outline choice
    for (int preset = Max; preset <= Lowest; ++preset)
        for (int aa = -1; aa <= 3; ++aa)
            for (int outlines : {0, 2, 3, 4})
                for (int option = 0; option < OptionCount; ++option)
                    for (int value = 0; value < Options[option].count; ++value) {
                        Wanted w{preset, true, aa, outlines, {}};
                        for (auto& o : w.options) o = 1; // the rest off: the most changes at once
                        w.options[option] = value;
                        auto p = game;
                        Changes c;
                        Override(p.data(), w, c);
                        assert(c.count < c.list.size());
                        if (aa >= 0) assert(p[0x8b0] == aa);
                        assert(p[0x900] == 1); // the upscaler takes its inputs there
                        assert(p[0x610] == 1); // the light field stays
                        Restore(p.data(), c);
                        assert(p == game);
                    }
    {   // full-size reflections, more steps, full-size ambient occlusion
        auto p = game;
        Wanted w;
        w.options[Reflections] = 2;
        w.options[ScreenReflections] = 2;
        w.options[AmbientOcclusion] = 2;
        Changes c;
        Override(p.data(), w, c);
        for (int block : {0xec4, 0xf04, 0xf84})
            assert(p[block] == 0 && word(p, block + 4) == 1920 && word(p, block + 8) == 1080);
        float s;
        std::memcpy(&s, p.data() + 0x258, 4);
        assert(s == 32.0f && p[0x5e1] == 0 && p[0x5e0] == 1);
    }
    for (const int wanted : {2, 3}) { // depth of field: full and half resolution, whatever the game had
        for (const std::uint8_t had : {0, 1, 2}) {
            auto p = game;
            p[0x400] = had;
            const auto before = p;
            Wanted w;
            w.options[DepthOfField] = wanted;
            Changes c;
            Override(p.data(), w, c);
            assert(p[0x400] == wanted - 2 && p[0x3d0] == before[0x3d0]);
            Restore(p.data(), c);
            assert(p == before);
        }
    }
    std::printf("effects-test OK\n");
}
