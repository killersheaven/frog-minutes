# Frog Minutes v0.2.0-alpha — KLRS-014

RECOMPILED BY KILLERS' HEAVEN, 2026

Alpha **local-build kit**, not a prebuilt game executable. It includes host runtime source, original launcher design resources, and the build tools. The player supplies their own original Android 1.0.2 APK. No original APK, extracted game assets, generated game functions, saves, or translated game executable are included. iOS IPA is not supported by this alpha.

The local build tool verifies the supported APK, generates the necessary code in the chosen private output directory, and composes the icon with the original frog image from that same local copy. Do not redistribute the locally generated game code, source outputs, or original game artwork.

Original 16:9 graphics and sprites are default. Options include a native 4:3 game/HUD surface, Fit or Fill, optional 2x sprites, desktop mouse sensitivity, and a choice of local game file/folder. Launcher splash follows the display on first use or saved aspect on subsequent startup.

## Common prerequisites

Python with the packages in requirements.txt, CMake 3.24+ and Ninja, the platform compiler/SDK, and SDL3 3.4.14. Supply the official source checkout (release-3.4.14, commit 147a8ee32dbf9ac02f3794964490687b6bbda1bc) or a matching installed SDK. The build tool does not download dependencies automatically.

Official SDL3 release: https://github.com/libsdl-org/SDL/releases/tag/release-3.4.14

Install the Python dependencies in your own virtual environment before building:
    python -m pip install -r requirements.txt

Use an empty output folder outside this kit. To test local preparation without compiling, append --prepare-only (use a new output folder for the subsequent full build).

## Controls

- Keyboard: WASD or the arrow keys move the cursor, Space taps, hold Left Shift while moving to drag. Esc saves and returns to the launcher. F11 switches fullscreen.
- Gamepad: left stick moves the cursor, A taps, hold RT to drag. B does nothing. Start + Select + L1 saves and returns. D-pad and A work in the launcher.
- Mouse: tap and drag.

## Testing status

Windows: built from this kit in a fresh folder, then started, tapped through and saved in an automated run. The keyboard and gamepad code passed automated input checks. Long sessions were not tested for this release. This is an alpha; other computers may behave differently. A successful build is not permission to redistribute the output.

Frog Minutes © 2013 Planet G Co.,Ltd. / Grasshopper Manufacture.
Independent preservation fan project, not affiliated with or endorsed by the rights holders. SDL3 and shared font notices are included; all original rights are retained.

## Windows x64

Use a Windows developer PowerShell with LLVM Clang, Visual Studio C++ Build Tools/Windows SDK, CMake, Ninja and .NET Framework C# compiler. Provide SDL3 source or an installed Windows x64 SDL3 3.4.14 prefix.

    python build.py --apk "C:/path/to/original.apk" --out "../frog-windows-local" --sdl-source "../SDL-release-3.4.14"

Or replace --sdl-source with --sdl-prefix for an installed matching Windows SDL3 SDK. Run the generated Windows-local/Frog-Minutes-Launcher.exe. Choose the original APK. Save data stays in the `saves` folder beside the launcher. To keep progress from v0.1.0-alpha, copy its `saves` folder beside the new launcher before you start. Mouse speed applies to desktop held drag only.
