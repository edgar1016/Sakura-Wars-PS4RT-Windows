// SPDX-License-Identifier: GPL-2.0-or-later
// Settings persistence and safe provider transitions, without game files or Vulkan.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <unistd.h>
#include "ps4rt_graphics.h"
#include "ps4rt_settings.h"

int main() {
    using namespace Ps4RtSettings;
    namespace G = Ps4RtGraphics;
    char path[] = "/tmp/ps4rt-scene-settings-XXXXXX";
    const int fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    setenv("PS4RT_CONFIG", path, 1);
    for (const char* key : {"PS4RT_UPSCALER", "PS4RT_OUTPUT_RES", "PS4RT_RCAS",
                            "PS4RT_OBJECT_MOTION", "PS4RT_JITTER", "PS4RT_FSR_SHARPNESS",
                            "PS4RT_ANISOTROPY", "PS4RT_FRAMERATE", "PS4RT_GRAPHICS_PRESET",
                            "PS4RT_FULLSCREEN"}) unsetenv(key);
    // Frame Generation: half the display's rate for the game, off when that is too slow.
    assert(G::FrameGenLimit(240, 240, 240) == 112 && G::FrameGenLimit(240, 90, 90) == 90);
    assert(G::FrameGenLimit(120, 120, 120) == 58 && G::FrameGenLimit(60, 240, 240) == 0);
    assert(G::FrameGenLimit(120, 0, 60) == 60 && G::FrameGenLimit(100, 0, 60) == 0);
    assert(G::FrameGenLimit(60, 0, 30) == 30);
    // This launch's Internal resolution (ps4rt_launch.py from the ini; fixed for the run).
    setenv("PS4RT_INTERNAL_RES", "1280x720", 1);
    auto& s = Get();
    Load();
    // First launch (empty ps4rt.ini): 1080p internal, borderless, FSR off, no FPS counter, the
    // game's own anisotropic filtering, 30 FPS, native outlines, the Max preset, no sharpening.
    // (English is the launcher's default console language: tests/test_game_language.py.)
    assert(s.render_resolution == 0 && G::ResolutionWidths[0] == 1920 && G::ResolutionHeights[0] == 1080);
    assert(s.display_mode == G::Borderless);
    assert(s.upscaler == UpscalerOff && s.output_res == OutputNative);
    assert(!s.show_fps);
    assert(s.anisotropy == 0 && s.startup_anisotropy == 0);
    assert(s.framerate == 30);
    assert(s.outlines == 0);
    assert(s.graphics_preset == 0);
    assert(!s.sharpen && s.sharpness == 0.0f && !s.rcas);
    assert(s.native_scene && s.CompactGraphicsMenu());
    assert(s.upscaler == UpscalerOff && s.output_res == OutputDefault);
    assert(!s.object_motion && !s.jitter && !s.rcas && s.temporal_problem);
    assert(!s.fsr_jitter); // Camera jitter defaults off (CUSA16429 fine-shading flicker)
    // Outputs only persist when larger than the internal resolution (same aspect): use 720p
    // (Resolutions index 1) so 1080p, 1440p and 4K outputs are all valid.
    s.render_resolution = 1;
    for (int provider : {UpscalerOff, UpscalerFsr3, UpscalerFsr4, UpscalerDlss}) {
        for (int output : {1, 2, 3}) {
            const bool fsr_jitter = output == 2; // both saved states
            s.fsr_jitter = fsr_jitter;
            s.sharpen = true;
            s.sharpness = 0.42f;
            s.anisotropy = 16;
            s.framerate = 60;
            s.output_res = output;
            SetSceneUpscaler(provider, false);
            Save();
            Load();
            assert(s.upscaler == provider && s.startup_upscaler == provider);
            assert(s.output_res == output && s.startup_output_res == output);
            assert(s.render_resolution == 1 && s.startup_render_resolution == 1);
            assert(s.sharpness > 0.419f && s.sharpness < 0.421f);
            assert(s.anisotropy == 16 && s.startup_anisotropy == 16);
            assert(s.framerate == 60);
            assert(!s.object_motion && !s.fsr1 && !s.spatial_aa);
            assert(s.fsr_jitter == fsr_jitter);
            // DLSS cannot anti-alias without jitter: it ignores the FSR choice.
            assert(s.jitter == (provider == UpscalerDlss || (provider != UpscalerOff && fsr_jitter)));
            assert(s.rcas == (provider == UpscalerOff));
        }
    }
    // DLSS missing: FSR 3.1 takes over with FSR's own jitter choice.
    s.fsr_jitter = false;
    SetSceneUpscaler(UpscalerDlss, false);
    ConfigureDlssSupport(false, "not installed");
    assert(s.upscaler == UpscalerFsr3 && !s.jitter && !s.dlss_supported && s.dlss_problem);
    setenv("PS4RT_UPSCALER", "off", 1);
    setenv("PS4RT_OUTPUT_RES", "1920x1080", 1);
    Load();
    assert(s.upscaler == UpscalerOff && s.output_res == 1 && !s.jitter);
    unsetenv("PS4RT_UPSCALER");
    unsetenv("PS4RT_OUTPUT_RES");
    Load();
    assert(!s.object_motion && s.temporal_problem);

    // FSR output choices follow the internal resolution (the Code Fairy rules): larger in both
    // dimensions and the same aspect; Native (AA only) always.
    for (int r = 0; r < int(Ps4RtGraphics::Resolutions.size()); ++r)
        assert(OutputAllowed(Ps4RtGraphics::ResolutionWidths[r], Ps4RtGraphics::ResolutionHeights[r], OutputNative));
    assert(OutputAllowed(1280, 720, 1) && OutputAllowed(1280, 720, 3) && !OutputAllowed(1280, 720, 4));
    // At most FSR's 3x: 1024x576 to 4K (3.75x) is not offered; 720p to 4K is exactly 3x.
    assert(OutputAllowed(1024, 576, 1) && OutputAllowed(1024, 576, 2) && !OutputAllowed(1024, 576, 3));
    assert(!OutputAllowed(1920, 1080, 1) && OutputAllowed(1920, 1080, 2) && OutputAllowed(1920, 1080, 3));
    for (int o = 1; o < OutputCount; ++o) assert(!OutputAllowed(3840, 2160, o)); // 4K: AA only
    assert(OutputAllowed(2560, 1080, 4) && !OutputAllowed(2560, 1080, 2) && !OutputAllowed(2560, 1080, 6));
    assert(OutputAllowed(3840, 1080, 6) && !OutputAllowed(3840, 1080, 5));
    assert(!OutputAllowed(5120, 1440, 6) && !OutputAllowed(1920, 1080, -1) && !OutputAllowed(1920, 1080, OutputCount));
    // A saved output that does not fit the saved internal resolution becomes Native.
    s.render_resolution = Ps4RtGraphics::ParseResolution("2160p");
    s.output_res = 2;
    Save();
    Load();
    assert(s.output_res == OutputNative && s.render_resolution == 4);
    s.render_resolution = Ps4RtGraphics::ParseResolution("2560x1080");
    s.output_res = 4;
    Save();
    Load();
    assert(s.output_res == 4 && s.render_resolution == 5);
    // This launch renders 1280x720, its display buffer the same size; the FSR output
    // is the choice fitted to the scene aspect, or the scene size for Native or a choice that
    // does not fit this launch's internal resolution.
    int w = 0, h = 0;
    SceneSize(w, h);
    assert(w == 1280 && h == 720);
    GameDisplaySize(w, h);
    assert(w == 1280 && h == 720);
    s.output_res = 2;
    FsrOutputSize(w, h);
    assert(w == 2560 && h == 1440);
    s.output_res = OutputNative;
    FsrOutputSize(w, h);
    assert(w == 1280 && h == 720);
    s.output_res = 4; // 3440x1440 is not 16:9
    FsrOutputSize(w, h);
    assert(w == 1280 && h == 720);
    unsetenv("PS4RT_INTERNAL_RES");

    // Game language (ps4rt_launch.py protocol): the env carries the active console language;
    // ps4rt.ini only ever carries a pending change, never read back by Load().
    const auto ini_language = [&] {
        FILE* file = std::fopen(path, "r");
        assert(file);
        char line[256];
        int value = -99;
        while (std::fgets(line, sizeof(line), file)) std::sscanf(line, "language=%d", &value);
        std::fclose(file);
        return value;
    };
    unsetenv("PS4RT_LANGUAGE_CHOICES");
    setenv("PS4RT_LANGUAGE", "3", 1);
    Load();
    assert(s.language == -1 && s.startup_language == -1); // no choices offered: no row
    Save();
    assert(ini_language() == -1);
    setenv("PS4RT_LANGUAGE_CHOICES", "1=English|3=Spanish|0=Japanese", 1);
    Load();
    assert(s.language == 3 && s.startup_language == 3);
    Save();
    assert(ini_language() == -1); // unchanged: no pending choice
    s.language = 0;               // the menu picks Japanese
    Save();
    assert(ini_language() == 0);
    Load(); // a stale pending value never becomes the current language
    assert(s.language == 3 && s.startup_language == 3);
    s.language = 1;
    s.language = 3; // picked, then picked back: nothing pending
    Save();
    assert(ini_language() == -1);
    for (const char* bad : {"", "x", "3x", "-1", "31"}) {
        setenv("PS4RT_LANGUAGE", bad, 1);
        Load();
        assert(s.language == -1 && s.startup_language == -1);
    }
    unsetenv("PS4RT_LANGUAGE");
    unsetenv("PS4RT_LANGUAGE_CHOICES");
    assert(Get().title_art && !Get().frame_gen && !Get().menus_16x9 && !Get().skip_intro);
    Get().frame_gen = Get().menus_16x9 = Get().skip_intro = true;
    Save();
    Get().frame_gen = Get().menus_16x9 = Get().skip_intro = false;
    Load();
    assert(Get().frame_gen && Get().menus_16x9 && Get().skip_intro);
    Get().frame_gen = Get().menus_16x9 = Get().skip_intro = false;
    assert(!Get().hdr && Get().hdr_brightness == 0 && Get().hdr_highlights == 0);
    Get().hdr = true;
    Get().hdr_brightness = 250;
    Get().hdr_highlights = 2;
    Save();
    Get().hdr = false;
    Get().hdr_brightness = Get().hdr_highlights = 0;
    Load();
    assert(Get().hdr && Get().hdr_brightness == 250 && Get().hdr_highlights == 2);
    Get().hdr = false;
    Get().hdr_brightness = Get().hdr_highlights = 0;
    {
        using Ps4RtGraphics::HdrLight;
        const auto same = HdrLight(0, 0, 240.0f, 1000.0f);
        assert(same.white == 240.0f && same.peak == 240.0f); // as Windows, nothing raised
        assert(HdrLight(0, 0, 0.0f, 0.0f).white == 203.0f);  // display says nothing
        assert(HdrLight(200, 2, 240.0f, 1000.0f).peak == 500.0f);
        assert(HdrLight(200, 2, 240.0f, 450.0f).peak == 450.0f); // within the display
        assert(HdrLight(400, 1, 240.0f, 300.0f).peak == 400.0f); // never below white
    }
    Save();
    unlink(path);
    std::puts("PASS: native-scene settings persistence, native-port defaults, resolution choices and the pending game-language protocol");
}
