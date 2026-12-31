#!/usr/bin/env python3
"""Build the code-free Android host (no original or translated game payload)."""
from __future__ import annotations
import argparse,getpass,os,pathlib,shutil,zipfile
from build import ROOT,android_tools,prepare_sdl,find_lib,need,run,tool
def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out",type=pathlib.Path,required=True)
    ap.add_argument("--sdl-source",type=pathlib.Path,required=True)
    ap.add_argument("--sdl-prefix",type=pathlib.Path)
    ap.add_argument("--keystore",type=pathlib.Path,required=True)
    ap.add_argument("--alias",default="frog-release")
    ap.add_argument("--icon",type=pathlib.Path,help="Optional approved private composite; default original KH type-only art.")
    a=ap.parse_args()
    out=a.out.resolve()
    if ROOT in out.parents or out==ROOT or (out.exists() and any(out.iterdir())):ap.error("Choose a fresh output folder outside the repository.")
    out.mkdir(parents=True,exist_ok=True);a.sdl_source=a.sdl_source.resolve()
    _,ndk,bt,jar=android_tools();sdl=prepare_sdl(a,out,"android",ndk)
    stage=out/"stage";stage.mkdir();res=stage/"res/drawable-nodpi";res.mkdir(parents=True)
    for n in ("kh_splash.png","kh_splash_43.png","kh_wordmark.png"):shutil.copyfile(ROOT/"brand"/n,res/n)
    shutil.copyfile(a.icon or ROOT/"brand/host-icon.png",res/"kh_icon.png")
    java=stage/"java";java.mkdir();classes=stage/"classes";classes.mkdir();dex=stage/"dex";dex.mkdir()
    def bttool(n):return bt/(n+(".bat" if n in ("d8","apksigner") else ".exe") if os.name=="nt" else n)
    run([bttool("aapt2"),"compile","--dir",res.parent,"-o",stage/"res.zip"])
    run([bttool("aapt2"),"link","-o",stage/"base.apk","-I",jar,"--manifest",ROOT/"launcher/android-host/AndroidManifest.xml","--java",java,stage/"res.zip"])
    sources=list((ROOT/"launcher/android-host/java").rglob("*.java"))+list((a.sdl_source/"android-project/app/src/main/java").rglob("*.java"))+list(java.rglob("*.java"))
    af=stage/"javac.args"
    def q(x):return '"'+str(x).replace("\\","/").replace('"','\\"')+'"'
    af.write_text("\n".join(q(x) for x in ["-encoding","UTF-8","-source","8","-target","8","-classpath",jar,"-d",classes,*sources]),encoding="utf-8")
    run([tool("javac"),"@"+str(af)]);run([tool("jar"),"cf",stage/"classes.jar","-C",classes,"."]);run([bttool("d8"),"--min-api","33","--lib",jar,"--output",dex,stage/"classes.jar"])
    s=stage/"libSDL3.so";shutil.copyfile(find_lib(sdl,"libSDL3.so"),s)
    host="windows-x86_64" if os.name=="nt" else "linux-x86_64"
    run([need(ndk/"toolchains/llvm/prebuilt"/host/"bin"/("llvm-strip.exe" if os.name=="nt" else "llvm-strip")),"--strip-all",s])
    unsigned=stage/"unsigned.apk";aligned=stage/"aligned.apk";shutil.copyfile(stage/"base.apk",unsigned)
    with zipfile.ZipFile(unsigned,"a") as z:
        z.write(dex/"classes.dex","classes.dex",compress_type=zipfile.ZIP_DEFLATED)
        z.write(s,"lib/arm64-v8a/libSDL3.so",compress_type=zipfile.ZIP_STORED)
        z.write(ROOT/"notices/SDL3-LICENSE.txt","assets/SDL3-LICENSE.txt")
    run([bttool("zipalign"),"-P","16","-f","4",unsigned,aligned])
    key=need(a.keystore);password=getpass.getpass("Signing key password: ");env=dict(os.environ,KH_LOCAL_KEY_PASS=password)
    apk=out/"Frog-Minutes-v0.1.0-alpha-Android-host.apk"
    run([bttool("apksigner"),"sign","--ks",key,"--ks-key-alias",a.alias,"--ks-pass","env:KH_LOCAL_KEY_PASS","--key-pass","env:KH_LOCAL_KEY_PASS","--v1-signing-enabled","false","--v2-signing-enabled","true","--v3-signing-enabled","true","--out",apk,aligned],env)
    run([bttool("apksigner"),"verify",apk]);run([bttool("zipalign"),"-c","-P","16","4",apk])
    with zipfile.ZipFile(apk) as z:
        if [n for n in z.namelist() if n.endswith(".so")]!=["lib/arm64-v8a/libSDL3.so"]:raise SystemExit("Unexpected native payload; do not distribute.")
    print("Code-free host package built; player module is a separate local output.")
if __name__=="__main__":main()

