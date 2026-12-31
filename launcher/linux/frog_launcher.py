#!/usr/bin/env python3
"""Killers' Heaven Frog Minutes Linux launcher (local source candidate).
Requires a genuine local Linux runtime; no game payload included.
"""
from __future__ import annotations
import argparse, hashlib, json, os, pathlib, subprocess, sys
from dataclasses import dataclass, asdict

HERE=pathlib.Path(__file__).resolve().parent
APK_SIZE=37237512
APK_SHA="9b6398514b5ff2205688fc777de8cb23fc978ea94590f90adfba54358def6c4e"
RESOLUTIONS=("960x540","960x720","1280x720","1280x960","1440x1080","1600x900","1600x1200","1920x1080","1920x1440","2560x1440")
GAINS=(50,75,100,125,150,175,200)
@dataclass
class Options:
    aspect43:bool=False
    fill:bool=False
    resolution:str="1280x720"
    drag:int=100
    enhanced:bool=False
    mute:bool=False
    fullscreen:bool=False
    japanese:bool=False

def load_options(raw):
    known={k:v for k,v in raw.items() if k in Options.__dataclass_fields__}
    o=Options(**known)
    if o.resolution not in RESOLUTIONS:o.resolution="1280x720"
    if o.drag not in GAINS:o.drag=100
    for k in ("aspect43","fill","enhanced","mute","fullscreen","japanese"):
        setattr(o,k,getattr(o,k) is True)
    return o

def argv(runtime,game,saves,o):
    args=[str(runtime),str(game),f"--savedir={saves}",f"--size={o.resolution}",
          "--aspect=4:3" if o.aspect43 else "--aspect=16:9",f"--drag-gain={o.drag}","--escape-return"]
    if o.fill:args.append("--fill-screen")
    if o.enhanced:args.append("--sprite-2x")
    if o.mute:args.append("--mute")
    if o.fullscreen:args.append("--fullscreen")
    if o.japanese:args.append("--ja")
    return args

def verify(p):
    try:
        if not p.is_file() or p.stat().st_size!=APK_SIZE:return False
        h=hashlib.sha256()
        with p.open("rb") as f:
            for b in iter(lambda:f.read(65536),b""):h.update(b)
        return h.hexdigest()==APK_SHA
    except OSError:return False

def find_folder(folder):
    visited=0
    for base,dirs,files in os.walk(folder,followlinks=False):
        depth=len(pathlib.Path(base).relative_to(folder).parts)
        if depth>=8:dirs[:]=[]
        for name in files:
            visited+=1
            if visited>512:return None
            p=pathlib.Path(base)/name
            if name.lower().endswith(".apk") and verify(p):return p
    return None

def splash_name(w,h,saved=None):
    four=saved if saved is not None else h>0 and w/h<1.54
    return "kh_splash_43.png" if four else "kh_splash.png"

def fit_size(w,h,iw,ih):
    if min(w,h,iw,ih)<=0:return (0,0)
    s=min(w/iw,h/ih)
    return max(1,int(iw*s)),max(1,int(ih*s))

def self_test():
    assert splash_name(1280,960)=="kh_splash_43.png"
    assert splash_name(1920,1080)=="kh_splash.png"
    assert splash_name(1920,1080,True)=="kh_splash_43.png"
    assert splash_name(1280,960,False)=="kh_splash.png"
    assert fit_size(1280,960,1280,720)==(1280,720)
    assert fit_size(1920,1080,1280,960)==(1440,1080)
    a=argv("runtime","game","saves",Options())
    assert "--aspect=16:9" in a and "--fill-screen" not in a and "--sprite-2x" not in a
    b=argv("runtime","game","saves",Options(aspect43=True,fill=True,drag=125,resolution="1280x960",fullscreen=True))
    assert {"--aspect=4:3","--fill-screen","--drag-gain=125","--size=1280x960","--fullscreen"}<=set(b)
    assert load_options({"drag":999,"resolution":"invalid"}).drag==100
    assert load_options({"aspect43":"yes"}).aspect43 is False
    print("Linux launcher option forwarding/defaults PASS")

def terminal_menu(runtime):
    """Local smoke-test fallback when the optional Tk toolkit is missing."""
    o=Options(); selected=None
    saves=pathlib.Path(os.environ.get("XDG_DATA_HOME",pathlib.Path.home()/".local/share"))/"killersheaven"/"frogminutes"/"saves"
    print("FROG MINUTES | RECOMPILED BY KILLERS' HEAVEN, 2026")
    print("Tk graphical launcher unavailable; local terminal test menu.")
    while True:
        print("1 Start game  |  2 Choose original APK  |  3 Choose custom folder")
        print("4 Game aspect  |  5 Screen Fit/Fill  |  6 Resolution  |  7 Mouse speed")
        print("8 Sprites  |  9 Fullscreen  |  M Mute  |  Q Quit")
        print(f"Current: {'4:3' if o.aspect43 else '16:9'} / {'Fill' if o.fill else 'Fit'} / {o.resolution} / {o.drag}%")
        try: choice=input("Choose: ").strip().lower()
        except (EOFError,KeyboardInterrupt):return
        if choice=="q":return
        if choice=="1":
            if not runtime.is_file() or selected is None or not verify(selected):print("Select a verified original APK and genuine Linux runtime first.");continue
            saves.mkdir(parents=True,exist_ok=True,mode=0o700)
            subprocess.call(argv(runtime.resolve(),selected,saves,o),cwd=str(runtime.resolve().parent))
        elif choice=="2":
            p=pathlib.Path(input("Original APK path: ")).expanduser()
            if verify(p):selected=p;print("Original APK verified.")
            else:print("No matching APK; previous selection retained.")
        elif choice=="3":
            p=find_folder(pathlib.Path(input("Custom folder path: ")).expanduser())
            if p:selected=p;print("Original APK verified.")
            else:print("No matching APK; previous selection retained.")
        elif choice=="4":o.aspect43=not o.aspect43
        elif choice=="5":o.fill=not o.fill
        elif choice=="6":
            print(", ".join(RESOLUTIONS));v=input("Resolution: ").strip()
            if v in RESOLUTIONS:o.resolution=v
        elif choice=="7":
            print(", ".join(map(str,GAINS)));v=input("Mouse speed: ").strip()
            if v.isdigit() and int(v) in GAINS:o.drag=int(v)
        elif choice=="8":o.enhanced=not o.enhanced
        elif choice=="9":o.fullscreen=not o.fullscreen
        elif choice=="m":o.mute=not o.mute

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--self-test",action="store_true")
    ap.add_argument("--runtime",type=pathlib.Path,default=HERE/"froggrav")
    args=ap.parse_args()
    if args.self_test:self_test();return
    try: import tkinter as tk
    except ImportError: terminal_menu(args.runtime);return
    from tkinter import ttk,filedialog,messagebox
    cfg=pathlib.Path(os.environ.get("XDG_CONFIG_HOME",pathlib.Path.home()/".config"))/"killersheaven"/"frogminutes"
    saves=pathlib.Path(os.environ.get("XDG_DATA_HOME",pathlib.Path.home()/".local/share"))/"killersheaven"/"frogminutes"/"saves"
    config=cfg/"launcher.json"
    try: data=json.loads(config.read_text(encoding="utf-8"))
    except (OSError,ValueError):data={}
    if not isinstance(data,dict):data={}
    o=load_options(data.get("options",{}) if isinstance(data.get("options"),dict) else {})
    selected=pathlib.Path(data["game"]) if isinstance(data.get("game"),str) else None
    root=tk.Tk();root.title("Frog Minutes | Killers' Heaven");root.geometry("800x640");root.minsize(600,500)
    root.configure(bg="#191919")
    def persist():
        cfg.mkdir(parents=True,exist_ok=True,mode=0o700)
        temp=cfg/".launcher.tmp"
        fd=os.open(temp,os.O_WRONLY|os.O_CREAT|os.O_TRUNC,0o600)
        with os.fdopen(fd,"w",encoding="utf-8") as f:json.dump({"game":str(selected) if selected else None,"options":asdict(o)},f)
        os.replace(temp,config)
    def refresh():
        good=selected is not None and verify(selected)
        status.set("Verified original game file" if good else "Choose your original Frog Minutes APK")
        if not args.runtime.is_file():
            status.set(status.get()+" | Linux runtime not built")
        start.configure(state="normal" if good and args.runtime.is_file() else "disabled")
    def choose_file():
        nonlocal selected
        name=filedialog.askopenfilename(title="Select original Frog Minutes APK",filetypes=[("Android APK","*.apk"),("All files","*")])
        if not name:return
        p=pathlib.Path(name)
        if verify(p):selected=p;persist();refresh()
        else:messagebox.showerror("Game files","This file is not the verified original APK; previous selection retained.")
    def choose_folder():
        nonlocal selected
        name=filedialog.askdirectory(title="Select game folder (includes nested folders)")
        if not name:return
        p=find_folder(pathlib.Path(name))
        if p:selected=p;persist();refresh()
        else:messagebox.showerror("Game files","No matching original APK found. Choose the APK directly.")
    def options():
        nonlocal o
        win=tk.Toplevel(root);win.title("Options");win.transient(root);win.grab_set()
        aspect=tk.StringVar(value="4:3 (native game & HUD)" if o.aspect43 else "16:9 (original)")
        scaling=tk.StringVar(value="Fill (stretch to screen)" if o.fill else "Fit (preserve aspect)")
        resolution=tk.StringVar(value=o.resolution);drag=tk.StringVar(value=str(o.drag))
        entries=[("Game & HUD aspect",aspect,("16:9 (original)","4:3 (native game & HUD)")),("Screen scaling",scaling,("Fit (preserve aspect)","Fill (stretch to screen)")),("Display resolution",resolution,RESOLUTIONS),("Mouse drag sensitivity (%)",drag,tuple(map(str,GAINS)))]
        for label,var,values in entries:
            ttk.Label(win,text=label).pack(anchor="w",padx=15,pady=(6,0));ttk.Combobox(win,textvariable=var,values=values,state="readonly",width=35).pack(padx=15)
        enhanced=tk.BooleanVar(value=o.enhanced);mute=tk.BooleanVar(value=o.mute);full=tk.BooleanVar(value=o.fullscreen);ja=tk.BooleanVar(value=o.japanese)
        for label,var in (("2x enhanced sprites (experimental)",enhanced),("Mute audio",mute),("Fullscreen",full),("Japanese",ja)):
            ttk.Checkbutton(win,text=label,variable=var).pack(anchor="w",padx=15,pady=2)
        def reset():
            aspect.set("16:9 (original)");scaling.set("Fit (preserve aspect)");resolution.set("1280x720");drag.set("100");enhanced.set(False);mute.set(False);full.set(False);ja.set(False)
        def save():
            nonlocal o
            o=Options(aspect.get().startswith("4:3"),scaling.get().startswith("Fill"),resolution.get(),int(drag.get()),enhanced.get(),mute.get(),full.get(),ja.get());persist();win.destroy()
        buttons=ttk.Frame(win);buttons.pack(pady=10);ttk.Button(buttons,text="Reset defaults",command=reset).pack(side="left");ttk.Button(buttons,text="Apply",command=save).pack(side="left");ttk.Button(buttons,text="Cancel",command=win.destroy).pack(side="left")
    def launch():
        if selected is None or not verify(selected) or not args.runtime.is_file():refresh();return
        try:
            saves.mkdir(parents=True,exist_ok=True,mode=0o700)
            p=subprocess.Popen(argv(args.runtime.resolve(),selected,saves,o),cwd=str(args.runtime.resolve().parent))
        except OSError:messagebox.showerror("Frog Minutes","Could not start the local Linux runtime.");return
        root.withdraw()
        def poll():
            if p.poll() is None:root.after(300,poll)
            else:root.deiconify();refresh()
        poll()
    def build():
        splash.destroy()
        ttk.Label(root,text="FROG MINUTES  /  KLRS-014",font=("TkDefaultFont",20,"bold")).pack(pady=8)
        ttk.Label(root,text="RECOMPILED BY KILLERS' HEAVEN, 2026").pack()
        nonlocal start,status
        status=tk.StringVar();ttk.Label(root,textvariable=status).pack(pady=14)
        start=ttk.Button(root,text="Start game",command=launch);start.pack(fill="x",padx=50,pady=3)
        for label,fn in (("Change game file",choose_file),("Choose custom folder",choose_folder),("Options",options),("Quit",root.destroy)):
            ttk.Button(root,text=label,command=fn).pack(fill="x",padx=50,pady=3)
        ttk.Label(root,text="Frog Minutes © 2013 Planet G Co.,Ltd. / Grasshopper Manufacture\nIndependent fan project; not affiliated with the original rights holders.",justify="center").pack(pady=15)
        refresh()
        if selected is None:root.after(150,choose_file)
    start=None;status=None
    splash=tk.Label(root,text="Killers' Heaven\nFROG MINUTES\nRECOMPILED BY KILLERS' HEAVEN, 2026",bg="#191919",fg="#f0e9da",font=("TkDefaultFont",24,"bold"))
    saved_aspect=o.aspect43 if isinstance(data.get("options"),dict) and "aspect43" in data["options"] else None
    splash_images={}
    def resize_splash(event=None):
        width=max(1,splash.winfo_width()); height=max(1,splash.winfo_height())
        if width<2 or height<2:return
        name=splash_name(width,height,saved_aspect)
        try:
            if name not in splash_images:splash_images[name]=tk.PhotoImage(file=str(HERE/name))
            image=splash_images[name]; iw,ih=image.width(),image.height()
            tw,th=fit_size(width,height,iw,ih)
            if tw>=iw and th>=ih:
                factor=max(1,min(tw//iw,th//ih)); view=image.zoom(factor,factor)
            else:
                factor=max(1,(iw+tw-1)//tw,(ih+th-1)//th); view=image.subsample(factor,factor)
            splash.image=view;splash.configure(image=view,text="")
        except tk.TclError:pass
    splash.bind("<Configure>",resize_splash)
    splash.pack(fill="both",expand=True);root.after(3000,build);root.mainloop()

if __name__=="__main__":main()

