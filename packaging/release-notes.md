Fork of [DiamondDogz's Windows port](https://github.com/DiamondDogz/Sakura-Wars-PS4RT-Windows) 1.2.1 of [Sakura Wars PS4RT](https://github.com/HekamiAeon/Sakura-Wars-PS4RT), with the Kagekidan launcher. Unofficial, not affiliated with SEGA. The game is not included.

**New in dlss.2**: DLSS no longer has to be built from source. The connecting file, `ps4rt_dlss.dll`, is now included, so only the two NVIDIA files are missing. Nothing else changed since dlss.1.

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
- Not every battle and area has been played at high frame rates. If something misbehaves, set the frame rate to 30 or 60.
- With Frame Generation, moving characters can show faint smears.
- Depth of field is expensive at high resolutions. Turning it off in the Effects tab gives a large boost.

**Install**: unzip and open `Kagekidan.exe` (details in `INSTALL.md`). Coming from an older version, copy its `out/CUSA16429/` folder to keep saves, trophies and settings.

Source: branch `dlss-framegen`, at this release's tag.

SHA-256 of `Kagekidan-windows-@VERSION@.zip`: `@SHA256@`
