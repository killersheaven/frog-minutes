# Frog Minutes v0.1.0-alpha — KLRS-014

RECOMPILED BY KILLERS' HEAVEN, 2026

First alpha **local-build kit**, not a prebuilt game executable. It includes host runtime source, original launcher design resources, and the build tools. The player supplies their own original Android 1.0.2 APK. No original APK, extracted game assets, generated game functions, saves, or translated game executable are included. iOS IPA is not supported by this alpha.

The local build tool verifies the supported APK, generates the necessary code in the chosen private output directory, and composes the icon with the original frog image from that same local copy. Do not redistribute the locally generated game code, source outputs, or original game artwork.

Original 16:9 graphics and sprites are default. Options include a native 4:3 game/HUD surface, Fit or Fill, optional 2x sprites, desktop mouse sensitivity, and a choice of local game file/folder. Launcher splash follows the display on first use or saved aspect on subsequent startup.

## Common prerequisites

Python with the packages in requirements.txt, CMake 3.24+ and Ninja, the platform compiler/SDK, and SDL3 3.4.14. Supply the official source checkout (release-3.4.14, commit 147a8ee32dbf9ac02f3794964490687b6bbda1bc) or a matching installed SDK. The build tool does not download dependencies automatically.

Official SDL3 release: https://github.com/libsdl-org/SDL/releases/tag/release-3.4.14

Install the Python dependencies in your own virtual environment before building:
    python -m pip install -r requirements.txt

Use an empty output folder outside this kit. To test local preparation without compiling, append --prepare-only (use a new output folder for the subsequent full build).

## Testing status

Owner confirmed Nova Android 13 4:3 HUD, touch and sound in the tested local native runtime. Windows local gameplay/control tests and new launcher checks passed; final display checks remain. Linux native link, dependency checks and synthetic decoder smoke passed; hands-on play and GUI testing remain pending. These source kits are alpha build tooling; clean end-to-end execution on other computers is not yet established. A successful build is not permission to redistribute the output.

Frog Minutes © 2013 Planet G Co.,Ltd. / Grasshopper Manufacture.
Independent preservation fan project, not affiliated with or endorsed by the rights holders. SDL3 and shared font notices are included; all original rights are retained.

## Android ARM64 (Android 13/API 33 test target)

Build on a Windows or Linux computer with Python, CMake/Ninja, Java JDK, Android SDK platform 36, build-tools 36.0.0, NDK 30.0.16248370, and the official SDL3 3.4.14 source. Set ANDROID_SDK_ROOT to your SDK path if needed. The local builder requires your own signing key path; it can create that key if absent. Keep it for future in-place updates.

    python build.py --apk "/path/to/original.apk" --out "../frog-android-local" --sdl-source "../SDL-release-3.4.14" --keystore "../frog-local-signing.p12"

The output Android-local/Frog-Minutes-v0.1.0-alpha-local.apk is a personal locally generated APK, not a distributed game binary. Install it on your device and choose your own original APK via the launcher. The ARM64 app targets Android 13. Android touch is 1:1 and there is no mouse sensitivity setting. Original sprites, 16:9 and Fit are default. The app's local signing identity is not the private development/test certificate.
