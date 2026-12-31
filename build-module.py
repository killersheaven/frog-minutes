#!/usr/bin/env python3
"""Create the exact player-owned module accepted by the host-only APK.
The produced module contains locally translated game code; it is not a release asset.
"""
from __future__ import annotations
import argparse, pathlib, os, sys, shutil
from build import ROOT, verify_and_prepare, prepare_sdl, android_tools, find_sdl_config, configure_build, need, run, digest
MODULE_SHA="e41d0ce20acfdcb153ded85e0a7a6d18aeaae1d6efbecbf9f3d4ec296f4f24ea"
MODULE_SIZE=1877584
def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--apk",type=pathlib.Path,required=True)
    ap.add_argument("--out",type=pathlib.Path,required=True)
    ap.add_argument("--sdl-prefix",type=pathlib.Path)
    ap.add_argument("--sdl-source",type=pathlib.Path)
    a=ap.parse_args()
    if os.name!="nt":ap.error("The reproducible module workflow is currently validated on a Windows build host.")
    if not a.sdl_prefix and not a.sdl_source:ap.error("Supply official SDL3 3.4.14 source or an installed ARM64 Android SDL3 SDK.")
    out=a.out.resolve()
    if out==ROOT or ROOT in out.parents:ap.error("Use a fresh output folder outside this source kit.")
    if out.exists() and any(out.iterdir()):ap.error("Choose an empty output folder.")
    out.mkdir(parents=True,exist_ok=True)
    a.apk=a.apk.resolve()
    if a.sdl_source:a.sdl_source=a.sdl_source.resolve()
    gen=verify_and_prepare(a.apk,out)
    _,ndk,_,_=android_tools()
    sdl=prepare_sdl(a,out,"android",ndk)
    flags=f"-ffile-prefix-map={ROOT.as_posix()}=FrogMinutes -ffile-prefix-map={gen.as_posix()}=FrogMinutes/generated -fno-strict-aliasing"
    build=out/"module-build"
    configure_build(ROOT,build,[f"-DCMAKE_TOOLCHAIN_FILE={ndk/'build/cmake/android.toolchain.cmake'}","-DANDROID_ABI=arm64-v8a","-DANDROID_PLATFORM=android-33","-DCMAKE_C_FLAGS_RELEASE=-O2 -DNDEBUG",f"-DFROG_GENERATED_DIR={gen}",f"-DSDL3_DIR={find_sdl_config(sdl)}",f"-DCMAKE_C_FLAGS={flags}","-DCMAKE_SHARED_LINKER_FLAGS=-Wl,--build-id=none"])
    pending=out/"unverified-local-module.so"
    shutil.copyfile(need(build/"libmain.so"),pending)
    strip=need(ndk/"toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-strip.exe")
    run([strip,"--strip-all",pending])
    if pending.stat().st_size!=MODULE_SIZE or digest(pending)!=MODULE_SHA:
        raise SystemExit("Module did not reproduce the accepted hash. Do not import or distribute it; report the build configuration.")
    module=out/"Frog-Minutes-Local-Module.so"
    pending.rename(module)
    print("Verified local module ready. Transfer it and your original APK to your own Android device; select both in Frog Minutes. Do not distribute this module.")
if __name__=="__main__":main()

