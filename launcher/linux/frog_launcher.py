#!/usr/bin/env python3
"""Killers' Heaven Frog Minutes Linux launcher (local source candidate).
Requires a genuine local Linux runtime; no game payload included.
"""
from __future__ import annotations
import argparse, hashlib, json, os, pathlib, subprocess, sys, tempfile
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
    # Only explicitly chosen local roots. Count directories and files, not just files.
    try:
        folder=pathlib.Path(folder).expanduser()
        if folder.is_symlink() or not folder.is_dir():return None
        root=folder.resolve(strict=True)
        pending=[(root,0)]; visited=0
        while pending:
            current,depth=pending.pop()
            with os.scandir(current) as entries:
                for entry in entries:
                    visited+=1
                    if visited>512:return None
                    if entry.is_symlink():continue
                    p=pathlib.Path(entry.path)
                    if not p.resolve(strict=True).is_relative_to(root):continue
                    if entry.is_dir(follow_symlinks=False) and depth<8:pending.append((p,depth+1))
                    elif entry.is_file(follow_symlinks=False) and p.suffix.lower()==".apk" and verify(p):return p
    except (OSError,ValueError,RuntimeError):return None
    return None

def config_paths():
    cfg=pathlib.Path(os.environ.get("XDG_CONFIG_HOME",pathlib.Path.home()/".config"))/"killersheaven"/"frogminutes"
    saves=pathlib.Path(os.environ.get("XDG_DATA_HOME",pathlib.Path.home()/".local/share"))/"killersheaven"/"frogminutes"/"saves"
    return cfg/"launcher.json",saves

class SelectionStore:
    def __init__(self,config):
        self.config=pathlib.Path(config)
        try: self.data=json.loads(self.config.read_text(encoding="utf-8"))
        except (OSError,ValueError):self.data={}
        if not isinstance(self.data,dict):self.data={}
        self.options=load_options(self.data.get("options",{}) if isinstance(self.data.get("options"),dict) else {})
        self.game=pathlib.Path(self.data["game"]) if isinstance(self.data.get("game"),str) and self.data["game"] else None
        self.folder=pathlib.Path(self.data["folder"]) if isinstance(self.data.get("folder"),str) and self.data["folder"] else None
    def commit(self,game,folder,options=None):
        options=self.options if options is None else options
        payload={"game":str(game) if game else None,"folder":str(folder) if folder else None,"options":asdict(options)}
        temp=None
        try:
            self.config.parent.mkdir(parents=True,exist_ok=True,mode=0o700)
            fd,name=tempfile.mkstemp(prefix=".launcher-",suffix=".tmp",dir=self.config.parent)
            temp=pathlib.Path(name)
            with os.fdopen(fd,"w",encoding="utf-8") as f:
                json.dump(payload,f);f.flush();os.fsync(f.fileno())
            os.replace(temp,self.config)
        except (OSError,ValueError):
            if temp is not None:
                try:temp.unlink(missing_ok=True)
                except OSError:pass
            return False
        self.game,self.folder,self.options,self.data=game,folder,options,payload
        return True
    def select_file(self,path):
        try:p=pathlib.Path(path).expanduser().resolve(strict=True)
        except (OSError,ValueError,RuntimeError):return False
        return verify(p) and self.commit(p,None)
    def select_folder(self,path):
        try:
            r=pathlib.Path(path).expanduser()
            if r.is_symlink():return False
            r=r.resolve(strict=True)
        except (OSError,ValueError,RuntimeError):return False
        p=find_folder(r)
        return p is not None and self.commit(p,r)
    def rescan(self):
        if self.folder is not None:
            p=find_folder(self.folder)
            return p is not None and (p==self.game or self.commit(p,self.folder))
        return self.game is not None and verify(self.game)
    def reset(self):return self.commit(None,None)
    def set_options(self,o):return self.commit(self.game,self.folder,o)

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
    config,saves=config_paths();state=SelectionStore(config)
    print("FROG MINUTES | RECOMPILED BY KILLERS' HEAVEN, 2026")
    print("Tk graphical launcher unavailable; local terminal menu.")
    def select():
        mode=input("Choose original APK (F), custom folder (D), or cancel: ").strip().lower()
        if mode not in ("f","d"):return
        name=input("Original APK path or chosen folder: ").strip()
        if not name:return
        ok=state.select_file(name) if mode=="f" else state.select_folder(name)
        print("Original APK verified." if ok else "Selection not saved; previous selection retained.")
    try:
        if not state.rescan():select()
        while True:
            o=load_options(asdict(state.options));print("1 Start | 2 Change game files | 3 Rescan | 4 Reset selection")
            print("5 Aspect | 6 Fit/Fill | 7 Resolution | 8 Mouse speed | 9 Sprites | F Fullscreen | M Mute | Q Quit")
            print(f"Current: {'4:3' if o.aspect43 else '16:9'} / {'Fill' if o.fill else 'Fit'} / {o.resolution} / {o.drag}%")
            choice=input("Choose: ").strip().lower()
            if choice=="q":return
            if choice=="1":
                if not runtime.is_file() or state.game is None or not verify(state.game):print("Select a verified original APK and local runtime first.");continue
                try:
                    saves.mkdir(parents=True,exist_ok=True,mode=0o700)
                    subprocess.call(argv(runtime.resolve(),state.game,saves,o),cwd=str(runtime.resolve().parent))
                except OSError:print("Could not launch local game.")
                continue
            if choice=="2":select();continue
            if choice=="3":print("Original APK verified." if state.rescan() else "No verified APK found; previous selection retained.");continue
            if choice=="4":
                if input("Reset game selection only? Saves stay unchanged. (y/N): ").strip().lower()=="y":
                    print("Selection reset." if state.reset() else "Could not save selection change.")
                continue
            if choice=="5":o.aspect43=not o.aspect43
            elif choice=="6":o.fill=not o.fill
            elif choice=="7":
                print(", ".join(RESOLUTIONS));v=input("Resolution: ").strip()
                if v in RESOLUTIONS:o.resolution=v
            elif choice=="8":
                print(", ".join(map(str,GAINS)));v=input("Mouse speed: ").strip()
                if v.isdigit() and int(v) in GAINS:o.drag=int(v)
            elif choice=="9":o.enhanced=not o.enhanced
            elif choice=="f":o.fullscreen=not o.fullscreen
            elif choice=="m":o.mute=not o.mute
            else:continue
            if not state.set_options(o):print("Options not saved; previous settings retained.")
    except (EOFError,KeyboardInterrupt):return

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--self-test",action="store_true")
    ap.add_argument("--runtime",type=pathlib.Path,default=HERE/"froggrav")
    args=ap.parse_args()
    if args.self_test:self_test();return
    try: import tkinter as tk
    except ImportError: terminal_menu(args.runtime);return
    from tkinter import ttk,filedialog,messagebox
    config,saves=config_paths();state=SelectionStore(config)
    state.rescan()
    data=state.data;o=state.options
    root=tk.Tk();root.title("Frog Minutes 0.2.0-alpha | Killers' Heaven");root.geometry("800x700");root.minsize(600,590)
    root.configure(bg="#191919")
    def refresh():
        good=state.game is not None and verify(state.game)
        status.set("Verified original game file" if good else "Choose your original Frog Minutes APK")
        if not args.runtime.is_file():status.set(status.get()+" | Linux runtime not built")
        start.configure(state="normal" if good and args.runtime.is_file() else "disabled")
    def choose_file():
        name=filedialog.askopenfilename(title="Select original Frog Minutes APK",filetypes=[("Android APK","*.apk"),("All files","*")])
        if not name:return
        if not state.select_file(name):messagebox.showerror("Game files","Selection could not be verified or saved. Previous selection retained.")
        refresh()
    def choose_folder():
        name=filedialog.askdirectory(title="Select game folder (includes nested folders)")
        if not name:return
        if not state.select_folder(name):messagebox.showerror("Game files","No verified APK found or selection could not be saved. Previous selection retained.")
        refresh()
    def rescan():
        if not state.rescan():messagebox.showerror("Game files","No verified APK found. Choose the file or folder again.")
        refresh()
    def reset():
        if messagebox.askyesno("Game files","Reset game selection only? Saved progress is unchanged."):
            if not state.reset():messagebox.showerror("Game files","Selection could not be reset.")
            refresh()
    def prompt():
        choice=messagebox.askyesnocancel("Game files","Choose original APK (Yes), custom folder (No), or cancel.")
        if choice is True:choose_file()
        elif choice is False:choose_folder()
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
            new=Options(aspect.get().startswith("4:3"),scaling.get().startswith("Fill"),resolution.get(),int(drag.get()),enhanced.get(),mute.get(),full.get(),ja.get())
            if state.set_options(new):o=new;win.destroy()
            else:messagebox.showerror("Options","Options could not be saved; previous settings retained.")
        buttons=ttk.Frame(win);buttons.pack(pady=10);ttk.Button(buttons,text="Reset defaults",command=reset).pack(side="left");ttk.Button(buttons,text="Apply",command=save).pack(side="left");ttk.Button(buttons,text="Cancel",command=win.destroy).pack(side="left")
    def launch():
        if state.game is None or not verify(state.game) or not args.runtime.is_file():refresh();return
        try:
            saves.mkdir(parents=True,exist_ok=True,mode=0o700)
            p=subprocess.Popen(argv(args.runtime.resolve(),state.game,saves,o),cwd=str(args.runtime.resolve().parent))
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
        menu_buttons=[start]
        for label,fn in (("Change game file",choose_file),("Choose custom folder",choose_folder),("Rescan game files",rescan),("Reset game selection",reset),("Options",options),("Quit",root.destroy)):
            b=ttk.Button(root,text=label,command=fn);b.pack(fill="x",padx=50,pady=3);menu_buttons.append(b)
        ttk.Label(root,text="Frog Minutes © 2013 Planet G Co.,Ltd. / Grasshopper Manufacture\nIndependent fan project; not affiliated with the original rights holders.",justify="center").pack(pady=15)
        ttk.Label(root,text="Keyboard in game: WASD or arrow keys move the cursor, Space tap, hold Left Shift to drag, Esc saves and returns.").pack()
        ttk.Label(root,text="Controller: D-pad/A menu; stick/A/RT in game. Start+Select+L1 saves and returns.").pack()
        refresh()
        if state.game is None or not verify(state.game):root.after(150,prompt)
        # SDL bundled alongside the local runtime. Do not load a system substitute.
        try:
            import ctypes as C
            lib=C.CDLL(str(HERE/"libSDL3.so.0"))
            def bind(name,restype,*args):
                fn=getattr(lib,name);fn.restype=restype;fn.argtypes=args;return fn
            init=bind("SDL_InitSubSystem",C.c_bool,C.c_uint32)
            update=bind("SDL_UpdateGamepads",None)
            get=bind("SDL_GetGamepads",C.POINTER(C.c_uint32),C.POINTER(C.c_int))
            free=bind("SDL_free",None,C.c_void_p)
            op=bind("SDL_OpenGamepad",C.c_void_p,C.c_uint32)
            close=bind("SDL_CloseGamepad",None,C.c_void_p)
            connected=bind("SDL_GamepadConnected",C.c_bool,C.c_void_p)
            button=bind("SDL_GetGamepadButton",C.c_bool,C.c_void_p,C.c_int)
            quit_sub=bind("SDL_QuitSubSystem",None,C.c_uint32)
            if not init(0x2000):raise RuntimeError("SDL gamepad init failed")
            pad=None;previous=0;armed=False
            def poll_pad():
                nonlocal pad,previous,armed
                if not root.winfo_exists():return
                update()
                if pad and not connected(pad):close(pad);pad=None;armed=False
                if not pad:
                    n=C.c_int();ids=get(C.byref(n))
                    try:
                        for i in range(n.value if ids else 0):
                            pad=op(ids[i])
                            if pad:break
                    finally:
                        if ids:free(ids)
                    armed=False
                bits=sum((1<<i) for i,bid in enumerate((11,12,13,14,0)) if pad and button(pad,bid))
                active=root.state()=="normal" and root.grab_current() is None and root.focus_displayof() is not None and root.focus_displayof().winfo_toplevel()==root
                if not active:armed=False
                elif not armed:armed=bits==0
                else:
                    rise=bits&~previous
                    enabled=[b for b in menu_buttons if "disabled" not in b.state()]
                    if rise and enabled:
                        selected=root.focus_get()
                        if selected not in enabled:enabled[0].focus_set()
                        elif rise&16:selected.invoke()
                        elif rise&15:
                            i=enabled.index(selected)
                            enabled[(i+(-1 if rise&5 else 1))%len(enabled)].focus_set()
                previous=bits
                if root.winfo_exists():root.after(35,poll_pad)
            root.after(35,poll_pad)
            def finish_pad(event):
                nonlocal pad
                if event.widget==root:
                    if pad:close(pad);pad=None
                    quit_sub(0x2000)
            root.bind("<Destroy>",finish_pad,add="+")
        except (OSError,AttributeError,RuntimeError):pass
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

