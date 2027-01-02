#!/usr/bin/env python3
"""Build Frog Minutes locally from the player's exact original Android APK.
No game bytes, lifted sources or playable game binaries are in this kit.
"""
from __future__ import annotations
import argparse, getpass, hashlib, os, pathlib, re, shutil, subprocess, sys, zipfile

ROOT=pathlib.Path(__file__).resolve().parent
APK_SHA="9b6398514b5ff2205688fc777de8cb23fc978ea94590f90adfba54358def6c4e"
LIB_SHA="c0d7622282531b771668b7700f9f0241128f557f94cb109aa2a73b93133e3245"
ICON_SHA="5c32b8166f7a7d4b0a4dc0fcca5799545a6f669adcceb5dc17d8687dca697952"
APK_SIZE=37237512

def digest(p):
    with pathlib.Path(p).open("rb") as f:
        h=hashlib.sha256()
        for b in iter(lambda:f.read(1024*1024),b""):h.update(b)
        return h.hexdigest()

def run(args,env=None):
    # Never use shell command construction.
    r=subprocess.run([str(x) for x in args],env=env)
    if r.returncode:raise SystemExit("A local build command failed; see the error above.")

def tool(name):
    p=shutil.which(name)
    if not p:raise SystemExit(f"Required local tool not found: {name}")
    return p

def need(f):
    if not pathlib.Path(f).exists():raise SystemExit("Required local build input is missing.")
    return pathlib.Path(f)

def verify_and_prepare(apk,out):
    if apk.stat().st_size!=APK_SIZE or digest(apk)!=APK_SHA:
        raise SystemExit("Unsupported APK. This alpha accepts the exact original Frog Minutes Android 1.0.2 release.")
    files=out/"local-input"; files.mkdir()
    with zipfile.ZipFile(apk) as z:
        for member,name,size,sha in [
            ("lib/armeabi/libKaeruMain.so","libKaeruMain.so",598572,LIB_SHA),
            ("res/drawable-hdpi/icon.png","frog-icon.png",7311,ICON_SHA)]:
            info=z.getinfo(member)
            if info.file_size!=size:raise SystemExit("Original input member size mismatch.")
            b=z.read(info)
            if hashlib.sha256(b).hexdigest()!=sha:raise SystemExit("Original input member identity mismatch.")
            (files/name).write_bytes(b)
    gen=out/"generated";gen.mkdir()
    run([sys.executable,"-B",ROOT/"tools/lift.py",files/"libKaeruMain.so",gen])
    if not (gen/"funcs.inc").is_file() or not any(gen.glob("gen_*.c")):raise SystemExit("Lifting did not produce expected local files.")
    from PIL import Image
    base=Image.open(ROOT/"brand/icon-template-no-game-art.png").convert("RGBA")
    frog=Image.open(files/"frog-icon.png").convert("RGBA").resize((160,160),Image.Resampling.LANCZOS)
    base.alpha_composite(frog,(176,54));base.save(out/"frog-icon-local.png")
    base.save(out/"frog-icon-local.ico",sizes=[(16,16),(24,24),(32,32),(48,48),(64,64),(128,128),(256,256)])
    return gen

def android_tools():
    default=pathlib.Path(os.environ.get("LOCALAPPDATA",""))/"Android/Sdk" if os.name=="nt" else pathlib.Path.home()/"Android/Sdk"
    sdk=pathlib.Path(os.environ.get("ANDROID_SDK_ROOT") or os.environ.get("ANDROID_HOME") or default)
    ndk=need(sdk/"ndk/30.0.16248370")
    bt=need(sdk/"build-tools/36.0.0")
    jar=need(sdk/"platforms/android-36/android.jar")
    return sdk,ndk,bt,jar

def configure_build(src,build,args):
    run([tool("cmake"),"-S",src,"-B",build,"-G","Ninja","-DCMAKE_BUILD_TYPE=Release",*args])
    run([tool("cmake"),"--build",build,"--parallel","4"])

def find_sdl_config(prefix):
    found=list(prefix.rglob("SDL3Config.cmake"))
    if not found:raise SystemExit("SDL3 CMake package not found in the installed prefix.")
    return found[0].parent

def prepare_sdl(a,out,platform,ndk=None):
    if a.sdl_prefix:return a.sdl_prefix.resolve()
    source=need(a.sdl_source)
    version=(source/"include/SDL3/SDL_version.h").read_text()
    for k,v in (("MAJOR",3),("MINOR",4),("MICRO",14)):
        if not re.search(r"#define SDL_"+k+r"_VERSION\s+"+str(v)+r"\b",version):raise SystemExit("Requires official SDL 3.4.14 source.")
    prefix=out/"sdl-install";bd=out/"sdl-build"
    opts=[f"-DCMAKE_INSTALL_PREFIX={prefix}","-DSDL_SHARED=ON","-DSDL_STATIC=OFF","-DSDL_TEST_LIBRARY=OFF","-DSDL_TESTS=OFF","-DSDL_EXAMPLES=OFF"]
    if platform=="android":
        opts += [f"-DCMAKE_TOOLCHAIN_FILE={ndk/'build/cmake/android.toolchain.cmake'}","-DANDROID_ABI=arm64-v8a","-DANDROID_PLATFORM=android-33","-DCMAKE_SHARED_LINKER_FLAGS=-Wl,-z,max-page-size=16384"]
    elif platform=="windows":
        opts += ["-DCMAKE_C_COMPILER=clang","-DCMAKE_CXX_COMPILER=clang++"]
    configure_build(source,bd,opts);run([tool("cmake"),"--install",bd])
    return prefix

def find_lib(prefix,name):
    matches=[p for p in prefix.rglob(name) if p.is_file()]
    if not matches:raise SystemExit("Required SDL3 shared library not found.")
    return matches[0]

def check_linux_opengl(prefix):
    # Some SDKs ship SDL3 built without OpenGL. The game window needs it.
    if b"libGL.so" not in find_lib(prefix,"libSDL3.so.0.4.14").read_bytes():
        raise SystemExit("This SDL3 was built without OpenGL. Use --sdl-source with the official SDL 3.4.14 source, or an SDL3 that has OpenGL.")

def copy_brand(dest,out):
    for name in ("kh_splash.png","kh_splash_43.png","kh_wordmark.png"):
        shutil.copyfile(ROOT/"brand"/name,dest/name)
    shutil.copyfile(out/"frog-icon-local.png",dest/"kh_icon.png")

def windows_bundle(out,build,sdl):
    local=out/"Windows-local";local.mkdir();bin=local/"build";bin.mkdir()
    exe=need(build/"froggrav.exe");dll=find_lib(sdl,"SDL3.dll")
    shutil.copyfile(exe,bin/"froggrav.exe");shutil.copyfile(dll,bin/"SDL3.dll")
    source=(ROOT/"launcher/windows/Launcher.cs").read_text(encoding="utf-8-sig")
    source=re.sub(r'const string ExeHash="[A-F0-9]+";',f'const string ExeHash="{digest(exe).upper()}";',source)
    source=re.sub(r'const string DllHash="[A-F0-9]+";',f'const string DllHash="{digest(dll).upper()}";',source)
    source=source.replace("FrogMinutesPrivateQA","FrogMinutes").replace('"test-saves"','"saves"').replace("bool muted=true","bool muted=false").replace('GetValue("Mute",1)','GetValue("Mute",0)').replace("mu.Checked=true","mu.Checked=false").replace("Mute audio (QA)","Mute audio")
    source=source.replace('Text="Frog Minutes 0.2.0-alpha | Killers\' Heaven";','Text="Frog Minutes 0.2.0-alpha | Killers\' Heaven";Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);')
    cs=out/"Launcher-local.cs";cs.write_text(source,encoding="utf-8")
    csc=pathlib.Path(os.environ.get("WINDIR","C:/Windows"))/"Microsoft.NET/Framework64/v4.0.30319/csc.exe"
    if not csc.is_file():csc=pathlib.Path(tool("csc"))
    run([csc,"/nologo","/target:winexe","/platform:x64","/optimize+","/r:System.Windows.Forms.dll","/r:System.Drawing.dll","/r:System.Security.dll",f"/out:{local/'Frog-Minutes-Launcher.exe'}",f"/win32icon:{out/'frog-icon-local.ico'}",
         f"/resource:{ROOT/'brand/kh_splash.png'},splash16",f"/resource:{ROOT/'brand/kh_splash_43.png'},splash43",f"/resource:{ROOT/'brand/kh_wordmark.png'},wordmark",cs])
    return local

def linux_bundle(out,build,sdl):
    local=out/"Linux-local";local.mkdir()
    shutil.copyfile(need(build/"froggrav"),local/"froggrav")
    shutil.copyfile(find_lib(sdl,"libSDL3.so.0.4.14"),local/"libSDL3.so.0")
    shutil.copyfile(ROOT/"launcher/linux/frog_launcher.py",local/"frog_launcher.py")
    copy_brand(local,out)
    for f in ("froggrav","frog_launcher.py"): (local/f).chmod(0o755)
    return local

def android_bundle(a,out,build,sdl,ndk,bt,jar):
    if not a.sdl_source:raise SystemExit("Android needs the same SDL3 source tree for its Java activity; pass --sdl-source.")
    local=out/"Android-local";local.mkdir();res=local/"res/drawable-nodpi";res.mkdir(parents=True);copy_brand(res,out)
    stage=out/"android-stage";stage.mkdir();java=stage/"java";java.mkdir();classes=stage/"classes";classes.mkdir();dex=stage/"dex";dex.mkdir()
    def bttool(n):return bt/(n+(".bat" if n in ("d8","apksigner") else ".exe") if os.name=="nt" else n)
    # Windows batch tools are invoked through the host's installed SDK.
    run([bttool("aapt2"),"compile","--dir",res.parent,"-o",stage/"res.zip"])
    run([bttool("aapt2"),"link","-o",stage/"base.apk","-I",jar,"--manifest",ROOT/"launcher/android/AndroidManifest.xml","--java",java,stage/"res.zip"])
    j=list((ROOT/"launcher/android/java").rglob("*.java"))+list((a.sdl_source/"android-project/app/src/main/java").rglob("*.java"))+list(java.rglob("*.java"))
    # Java argument file avoids Windows command-line limits.
    def quote(p):return '"'+str(p).replace("\\","/").replace('"','\\"')+'"'
    argfile=stage/"javac.args";argfile.write_text("\n".join(quote(x) for x in ["-encoding","UTF-8","-source","8","-target","8","-classpath",jar,"-d",classes,*j]),encoding="utf-8")
    run([tool("javac"),"@"+str(argfile)]);run([tool("jar"),"cf",stage/"classes.jar","-C",classes,"."])
    run([bttool("d8"),"--min-api","33","--lib",jar,"--output",dex,stage/"classes.jar"])
    host="windows-x86_64" if os.name=="nt" else "linux-x86_64"
    strip=need(ndk/"toolchains/llvm/prebuilt"/host/"bin"/("llvm-strip.exe" if os.name=="nt" else "llvm-strip"))
    libdir=stage/"native";libdir.mkdir()
    for src,name in [(need(build/"libmain.so"),"libmain.so"),(find_lib(sdl,"libSDL3.so"),"libSDL3.so")]:
        shutil.copyfile(src,libdir/name);run([strip,"--strip-all",libdir/name])
    unsigned=stage/"unsigned.apk";aligned=stage/"aligned.apk";shutil.copyfile(stage/"base.apk",unsigned)
    with zipfile.ZipFile(unsigned,"a") as z:
        z.write(dex/"classes.dex","classes.dex",compress_type=zipfile.ZIP_DEFLATED)
        for n in ("libmain.so","libSDL3.so"):z.write(libdir/n,"lib/arm64-v8a/"+n,compress_type=zipfile.ZIP_STORED)
        z.write(ROOT/"notices/SDL3-LICENSE.txt","assets/SDL3-LICENSE.txt")
    run([bttool("zipalign"),"-P","16","-f","4",unsigned,aligned])
    key=a.keystore.resolve()
    if not key.parent.is_dir():key.parent.mkdir(parents=True,exist_ok=True)
    password=getpass.getpass("Your local APK signing password: ")
    if len(password)<6:raise SystemExit("Signing password must contain at least six characters.")
    env=dict(os.environ,KH_LOCAL_KEY_PASS=password)
    if not key.exists():run([tool("keytool"),"-genkeypair","-keystore",key,"-storetype","PKCS12","-storepass:env","KH_LOCAL_KEY_PASS","-keypass:env","KH_LOCAL_KEY_PASS","-alias","frog-local","-dname","CN=Frog Minutes Local Build","-keyalg","RSA","-keysize","2048","-validity","3650"],env)
    apk=local/"Frog-Minutes-v0.2.0-alpha-local.apk"
    run([bttool("apksigner"),"sign","--ks",key,"--ks-key-alias","frog-local","--ks-pass","env:KH_LOCAL_KEY_PASS","--key-pass","env:KH_LOCAL_KEY_PASS","--v1-signing-enabled","false","--v2-signing-enabled","true","--v3-signing-enabled","true","--out",apk,aligned],env)
    run([bttool("apksigner"),"verify",apk]);run([bttool("zipalign"),"-c","-P","16","4",apk])
    return local

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--apk",type=pathlib.Path,required=True)
    ap.add_argument("--out",type=pathlib.Path,required=True)
    ap.add_argument("--platform",choices=("windows","linux","android"),default=(ROOT/"PLATFORM.txt").read_text().strip() if (ROOT/"PLATFORM.txt").exists() else None)
    ap.add_argument("--sdl-prefix",type=pathlib.Path)
    ap.add_argument("--sdl-source",type=pathlib.Path)
    ap.add_argument("--keystore",type=pathlib.Path)
    ap.add_argument("--prepare-only",action="store_true")
    a=ap.parse_args()
    if not a.platform:ap.error("select --platform")
    if a.platform=="windows" and os.name!="nt":ap.error("Windows kit needs Windows host")
    if a.platform=="linux" and not sys.platform.startswith("linux"):ap.error("Linux kit needs Linux host")
    if not a.prepare_only and not a.sdl_prefix and not a.sdl_source:ap.error("pass official SDL3 source or an installed SDL3 prefix")
    if not a.prepare_only and a.platform=="android" and (not a.keystore or not a.sdl_source):ap.error("Android needs --keystore and --sdl-source")
    out=a.out.resolve()
    if out==ROOT or ROOT in out.parents:ap.error("use an output folder outside the source kit")
    if out.exists() and any(out.iterdir()):ap.error("choose a fresh empty output folder")
    out.mkdir(parents=True,exist_ok=True);a.apk=a.apk.resolve()
    if a.sdl_source:a.sdl_source=a.sdl_source.resolve()
    gen=verify_and_prepare(a.apk,out)
    if a.prepare_only:print("Exact local translation and icon prepared; no build or publication.");return
    ndk=bt=jar=None
    if a.platform=="android":_,ndk,bt,jar=android_tools()
    sdl=prepare_sdl(a,out,a.platform,ndk)
    if a.platform=="linux":check_linux_opengl(sdl)
    build=out/"native-build";opts=[f"-DFROG_GENERATED_DIR={gen}",f"-DSDL3_DIR={find_sdl_config(sdl)}"]
    if a.platform=="android":opts += [f"-DCMAKE_TOOLCHAIN_FILE={ndk/'build/cmake/android.toolchain.cmake'}","-DANDROID_ABI=arm64-v8a","-DANDROID_PLATFORM=android-33"]
    elif a.platform=="windows":opts += ["-DCMAKE_C_COMPILER=clang","-DCMAKE_CXX_COMPILER=clang++"]
    configure_build(ROOT,build,opts)
    if a.platform=="windows":local=windows_bundle(out,build,sdl)
    elif a.platform=="linux":local=linux_bundle(out,build,sdl)
    else:local=android_bundle(a,out,build,sdl,ndk,bt,jar)
    shutil.copyfile(ROOT/"notices/SDL3-LICENSE.txt",local/"SDL3-LICENSE.txt")
    print("Your local build is ready in the output folder. Do not redistribute locally generated game code or original assets.")

if __name__=="__main__":main()

