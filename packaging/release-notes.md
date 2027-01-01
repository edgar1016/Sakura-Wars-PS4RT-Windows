Fork of [DiamondDogz's Windows port](https://github.com/DiamondDogz/Sakura-Wars-PS4RT-Windows) 1.2.1 of [Sakura Wars PS4RT](https://github.com/HekamiAeon/Sakura-Wars-PS4RT), with the Kagekidan launcher. Unofficial, not affiliated with SEGA. The game is not included.

**New in dlss.4**
- **HDR output** (in-game menu, Insert; shown while HDR is on in Windows; off unless you turn it on). Windows brightens SDR games near black while HDR is on, which makes noise in dark videos visible, most of all on OLED screens. With this option the dark tones match SDR. Brightness can be set, and highlights can optionally be raised. The game itself is not made in HDR: this is its SDR picture, shown correctly.
- The terminal window closes together with the game. It stays open only after an error.

**New in dlss.3** (these options are in the in-game menu, Insert, and start switched off; the title pictures show as soon as they are in place)
- **Skip intro**: straight to the title screen, without the autosave notice, the logos and the opening movie.
- **Ultrawide: keep menus at 16:9** instead of stretching the title screen and other 2D pictures.
- **Ultrawide: pictures beside the title screen**, from the optional `title-side-pictures.zip` below or your own.
- **Sharp text**: dialogue and subtitles drawn for the output resolution instead of 1080p (Effects tab, "Text").
- **Pause menu without the background blur** (Effects tab).
- **Half-resolution depth of field** (Effects tab). It gains little speed; Off is the setting that does.
- **Faster start with DLC**: installed DLC is no longer extracted again on every Play.

**Title side pictures (optional)**: put the two PNG files from `title-side-pictures.zip` into `out/CUSA16429`, next to `ps4rt.ini`, and start the game. They show on ultrawide screens, and were made for and tested at 32:9. They are fan art: an AI-made extension of SEGA's title picture, not official, and not covered by this project's licence. Rights to the original art belong to SEGA.

**New since 1.2.1**
- **Variable frame rate (VRR)**: up to 90, 120 or 240 FPS at normal game speed, next to the original 30 and 60.
- **DLSS and DLAA** for GeForce RTX cards, and **DLSS Frame Generation** (experimental) for cards that support it. **You need to add two files from NVIDIA**: see "DLSS" in `INSTALL.md`.
- **Effects tab** in the in-game menu (Insert): 14 effects set one by one, such as reflection resolution, ambient occlusion, depth of field, motion blur and bloom.
- More output sizes and the new frame rates in the launcher.

**Fixed**
- Cutscenes: DLSS, FSR and TAA switched themselves off there, which left jagged edges. They now stay on. Checked in the game with DLSS; FSR and TAA share the same fix but were not checked in cutscenes.
- The launcher no longer overwrites settings made in the in-game menu.

**Good to know**
- Tested on one PC: Windows 11, GeForce RTX 5080, Ryzen 7 9800X3D, 5120x1440 at 240 Hz. AMD and Intel cards are not tested.
- The new options in dlss.3 and dlss.4 were not tried in battles, nor on 21:9 screens. HDR output was tested on one OLED monitor.
- With HDR output on, screenshots taken with Windows tools can look too bright.
- Not every battle and area has been played at high frame rates. If something misbehaves, set the frame rate to 30 or 60.
- With Frame Generation, moving characters can show faint smears.
- Depth of field is expensive at high resolutions. Turning it off in the Effects tab gives a large boost.

**Install**: unzip and open `Kagekidan.exe` (details in `INSTALL.md`). Coming from an older version, copy its `out/CUSA16429/` folder to keep saves, trophies and settings.

Source: branch `dlss-framegen`, at this release's tag.

SHA-256 of `Kagekidan-windows-@VERSION@.zip`: `@SHA256@`
