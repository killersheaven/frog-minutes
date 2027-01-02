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

Linux: built from this kit on Ubuntu 26.04 under WSL, then run with scripted touches: title, pond, menu, save and reload, in 16:9 and 4:3, with and without 2x sprites, on X11 and Wayland with Mesa software graphics. It has not been played by hand, on a desktop Linux PC, on a real graphics card or with a gamepad yet. In WSL, forcing Mesa's D3D12 graphics-card driver stalled while loading; leave WSL on its default graphics. Long sessions were not tested for this release. This is an alpha; other computers may behave differently. A successful build is not permission to redistribute the output.

Frog Minutes © 2013 Planet G Co.,Ltd. / Grasshopper Manufacture.
Independent preservation fan project, not affiliated with or endorsed by the rights holders. SDL3 and shared font notices are included; all original rights are retained.

## Linux x86_64

Use a native Linux environment with GCC/Clang, CMake, Ninja, Python, OpenGL/EGL development libraries, an installed libsndfile.so.1 runtime with the required codecs, and the dependencies described by SDL's official Linux build instructions. Python Tk is required for the graphical launcher; a terminal test menu is available without it.

    python3 build.py --apk "/path/to/original.apk" --out "../frog-linux-local" --sdl-source "../SDL-release-3.4.14"

Or use --sdl-prefix for an installed matching Linux SDL3 SDK. It must be built with OpenGL; some SDKs turn it off, and the build tool stops if it is missing. Run python3 ../frog-linux-local/Linux-local/frog_launcher.py. The local runtime uses the Linux system libraries of your build host; the tested Ubuntu 26.04 local binary required glibc 2.43. Older distributions and Steam Deck compatibility are not certified.
