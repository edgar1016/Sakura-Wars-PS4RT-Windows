// SPDX-License-Identifier: GPL-2.0-or-later
// ps4rt: "Skip intro" (ps4rt.ini "skip_intro="): the autosave notice, the SEGA logo and the
// opening movie at startup.
#pragma once

#include <cstdint>

namespace Ps4RtIntro {

/// CUSA16429's startup is a state machine; each state has a vtable with its enter and update
/// functions. StateAutoSaveMsg (vtable 0x1662100) opens the notice and goes on once it is closed;
/// it is entered as if that had happened. StateLogo (vtable 0x1662200) plays the SEGA logo movie and then sends event 4;
/// StateOpening (0x1662280) plays the opening movie and then sends event 9 (to the title). The
/// hook sends the same events at once. The opening is only skipped the first time: the title
/// screen plays it again when it is left alone.
namespace Sakura {
inline constexpr std::uintptr_t NoticeEnterSlot = 0x1662148, LogoEnterSlot = 0x1662248, LogoUpdateSlot = 0x1662258,
                                OpeningUpdateSlot = 0x16622d8;
inline constexpr std::uintptr_t NoticeEnterCode = 0x4d6980, NoticeUpdateCode = 0x4d6b70,
                                LogoEnterCode = 0x4d6ee0, LogoUpdateCode = 0x4d70f0,
                                OpeningUpdateCode = 0x4d7690, SendEventCode = 0xec4200;

enum class Hook { Unknown, Original, Patched };
Hook HookState(const std::uint8_t* image);
bool SetHook(std::uint8_t* image, bool on);
} // namespace Sakura

/// On the game's thread, between its frames.
void OnFlip(std::uintptr_t image_base, std::uintptr_t image_size);

} // namespace Ps4RtIntro
