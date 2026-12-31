# Android host-only workflow — Frog Minutes

The host APK contains the launcher and SDL3 shared library, not the Frog Minutes compiled game module. It will refuse a module that does not match the verified local-build identity, rechecks it before loading in the isolated game process, and does not fetch or execute arbitrary libraries.

1. On a Windows build host, use the Android host module build kit with Python dependencies, Clang/NDK 30.0.16248370, CMake/Ninja and SDL3 3.4.14 (ARM64 API33). Supply your own original Android 1.0.2 APK.
2. Run `python build-module.py --apk /path/to/original.apk --out ../frog-module-local --sdl-prefix /path/to/android-sdl3-sdk` (or `--sdl-source /path/to/SDL-release-3.4.14`).
3. The tool generates and validates `Frog-Minutes-Local-Module.so` locally. It must match SHA256 `E41D0CE20ACFDCB153DED85E0A7A6D18AEAAE1D6EFBECBF9F3D4EC296F4F24EA` (1,877,584 bytes). Do not redistribute it. If your build differs, stop and report your compiler/SDK combination.
4. Install the officially signed host APK (when published). Transfer your own original APK and your locally generated module to your device, then select both via the host launcher. Original game code and game files remain on your own devices. The locally generated module is not a release attachment.

Two separate local builds produced an identical stripped ARM64 module. Physical Nova host-only launch is still under test. Recompa integration remains pending until the host APK is accepted and publicly released. The original frog art is used in local player builds from their own APK.
