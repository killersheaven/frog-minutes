using System;
using System.Diagnostics;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Windows.Forms;
using Microsoft.Win32;

// RECOMPILED BY KILLERS' HEAVEN, 2026
// Private Windows launcher. The verified existing game runtime is never copied or modified.
static class Program {
    const string ApkHash="9B6398514B5FF2205688FC777DE8CB23FC978EA94590F90ADFBA54358DEF6C4E";
    const string ExeHash="5EC92C28F53E5ABEB3DB59B7E20A36E7462E2DD326C8E96C8603BD3F0184AA69";
    const string DllHash="17B82A88762609B2DA347BDDCFC79A9C1FFD9143F6C621900552CC82D44A0232";
    const string Key="Software\\KillersHeaven\\FrogMinutesPrivateQA";
    static readonly string Here=AppDomain.CurrentDomain.BaseDirectory;
    static readonly string Root=Path.GetFullPath(Path.Combine(Here,"..","..","..",".."));
    static readonly string Bin=Path.Combine(Here,"build");
    static readonly string Exe=Path.Combine(Bin,"froggrav.exe");
    static readonly string Save=Path.GetFullPath(Path.Combine(Here,"test-saves"));
    static readonly Color Ink=Color.FromArgb(10,10,12), Panel=Color.FromArgb(31,29,31), Bone=Color.FromArgb(240,233,218), Red=Color.FromArgb(212,21,28);
    static bool Match(string file,string sha) { try { if (String.IsNullOrWhiteSpace(file)||file.StartsWith("\\\\")||!File.Exists(file)) return false; using(var s=File.OpenRead(file)) using(var h=SHA256.Create()) return BitConverter.ToString(h.ComputeHash(s)).Replace("-","")==sha; } catch { return false; } }

    static class MenuPad {
        [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern IntPtr LoadLibrary(string path);
        [DllImport("SDL3.dll",CallingConvention=CallingConvention.Cdecl)] [return:MarshalAs(UnmanagedType.I1)] static extern bool SDL_InitSubSystem(uint flags);
        [DllImport("SDL3.dll",CallingConvention=CallingConvention.Cdecl)] static extern void SDL_QuitSubSystem(uint flags);
        [DllImport("SDL3.dll",CallingConvention=CallingConvention.Cdecl)] static extern void SDL_UpdateGamepads();
        [DllImport("SDL3.dll",CallingConvention=CallingConvention.Cdecl)] static extern IntPtr SDL_GetGamepads(out int count);
        [DllImport("SDL3.dll",CallingConvention=CallingConvention.Cdecl)] static extern void SDL_free(IntPtr p);
        [DllImport("SDL3.dll",CallingConvention=CallingConvention.Cdecl)] static extern IntPtr SDL_OpenGamepad(uint id);
        [DllImport("SDL3.dll",CallingConvention=CallingConvention.Cdecl)] static extern void SDL_CloseGamepad(IntPtr p);
        [DllImport("SDL3.dll",CallingConvention=CallingConvention.Cdecl)] [return:MarshalAs(UnmanagedType.I1)] static extern bool SDL_GamepadConnected(IntPtr p);
        [DllImport("SDL3.dll",CallingConvention=CallingConvention.Cdecl)] [return:MarshalAs(UnmanagedType.I1)] static extern bool SDL_GetGamepadButton(IntPtr p,int b);
        static IntPtr pad; static bool enabled,attempted,armed; static int previous;
        public static int Poll(bool active) {
            try {
                if(!attempted){attempted=true;if(!RuntimeOK()||LoadLibrary(Path.Combine(Bin,"SDL3.dll"))==IntPtr.Zero)return 0;enabled=SDL_InitSubSystem(0x2000);}
                if(!enabled)return 0;
                SDL_UpdateGamepads();
                if(pad!=IntPtr.Zero&&!SDL_GamepadConnected(pad)){SDL_CloseGamepad(pad);pad=IntPtr.Zero;armed=false;previous=0;}
                if(pad==IntPtr.Zero){int count;IntPtr ids=SDL_GetGamepads(out count);try{for(int i=0;i<count&&pad==IntPtr.Zero;i++)pad=SDL_OpenGamepad(unchecked((uint)Marshal.ReadInt32(ids,i*4)));}finally{if(ids!=IntPtr.Zero)SDL_free(ids);}armed=false;previous=0;}
                if(pad==IntPtr.Zero)return 0;
                int bits=(SDL_GetGamepadButton(pad,11)?1:0)|(SDL_GetGamepadButton(pad,12)?2:0)|(SDL_GetGamepadButton(pad,13)?4:0)|(SDL_GetGamepadButton(pad,14)?8:0)|(SDL_GetGamepadButton(pad,0)?16:0);
                if(!active){armed=false;previous=bits;return 0;}
                if(!armed){if(bits==0)armed=true;previous=bits;return 0;}
                int rise=bits&~previous;previous=bits;return rise;
            }catch{enabled=false;return 0;}
        }
        public static void Stop(){try{if(pad!=IntPtr.Zero)SDL_CloseGamepad(pad);if(enabled)SDL_QuitSubSystem(0x2000);}catch{}pad=IntPtr.Zero;enabled=false;}
    }

    static bool RuntimeOK(){return Match(Exe,ExeHash)&&Match(Path.Combine(Bin,"SDL3.dll"),DllHash);}
    static bool GameOK(string f){try{return LocalPath(f)&&String.Equals(Path.GetExtension(f),".apk",StringComparison.OrdinalIgnoreCase)&&new FileInfo(f).Length==37237512&&Match(f,ApkHash);}catch{return false;}}
    static bool LocalPath(string p){return !String.IsNullOrWhiteSpace(p)&&p.Length>=3&&Char.IsLetter(p[0])&&p[1]==':'&&(p[2]=='\\'||p[2]=='/');}
    static bool PlainEntry(string p){return (File.GetAttributes(p)&FileAttributes.ReparsePoint)==0;}
    static string FindFolder(string path){
        try{
            if(!LocalPath(path)||!Directory.Exists(path)||!PlainEntry(path))return null;
            string root=Path.GetFullPath(path).TrimEnd(Path.DirectorySeparatorChar,Path.AltDirectorySeparatorChar)+Path.DirectorySeparatorChar;
            var pending=new Stack<Tuple<string,int>>();pending.Push(Tuple.Create(root,0));int visited=0;
            while(pending.Count>0){var item=pending.Pop();foreach(var entry in Directory.EnumerateFileSystemEntries(item.Item1)){
                if(++visited>512)return null;string full=Path.GetFullPath(entry);
                if(!full.StartsWith(root,StringComparison.OrdinalIgnoreCase)||!PlainEntry(full))continue;
                if(Directory.Exists(full)){if(item.Item2<8)pending.Push(Tuple.Create(full,item.Item2+1));}
                else if(GameOK(full))return full;
            }}
        }catch{}return null;
    }
    // One encrypted registry value commits the file and its optional chosen root together.
    // The existing v1 direct-file selection is still read if v2 has never been saved.
    static string Unprotect(string s){return Encoding.UTF8.GetString(ProtectedData.Unprotect(Convert.FromBase64String(s),null,DataProtectionScope.CurrentUser));}
    static Tuple<string,string> LoadSelection(){
        try{using(var k=Registry.CurrentUser.OpenSubKey(Key)){
            if(k==null)return Tuple.Create<string,string>(null,null);
            var s=k.GetValue("NativeSelectionV2") as string;
            if(s!=null){var fields=Unprotect(s).Split(new[]{'\n'},2);if(fields.Length!=2)return Tuple.Create<string,string>(null,null);return Tuple.Create(String.IsNullOrEmpty(fields[0])?null:fields[0],String.IsNullOrEmpty(fields[1])?null:fields[1]);}
            var legacy=k.GetValue("NativeSelection") as string;return Tuple.Create<string,string>(legacy==null?null:Unprotect(legacy),null);
        }}catch{return Tuple.Create<string,string>(null,null);}
    }
    static bool Persist(string f,string folder){
        try{if((f??"").Contains("\n")||(folder??"").Contains("\n"))return false;
            var b=ProtectedData.Protect(Encoding.UTF8.GetBytes((f??"")+"\n"+(folder??"")),null,DataProtectionScope.CurrentUser);
            using(var k=Registry.CurrentUser.CreateSubKey(Key)){k.SetValue("NativeSelectionV2",Convert.ToBase64String(b));}return true;
        }catch{return false;}
    }
    static Image LoadImage(string name){using(var s=Assembly.GetExecutingAssembly().GetManifestResourceStream(name))using(var b=Image.FromStream(s))return new Bitmap(b);}
    static Rectangle Placement(int w,int h,int iw,int ih){if(w<=0||h<=0||iw<=0||ih<=0)return Rectangle.Empty;float scale=Math.Min((float)w/iw,(float)h/ih);int dw=(int)(iw*scale),dh=(int)(ih*scale);return new Rectangle((w-dw)/2,(h-dh)/2,dw,dh);}
    static bool Wide(int w,int h){return h>0&&(double)w/h>=1.54;}
    [STAThread] static int Main(string[] args){if(args.Length==2&&args[0]=="--check")return RuntimeOK()&&GameOK(args[1])?0:2;if(args.Length==1&&args[0]=="--self-test"){var a=Placement(1280,960,1280,720);var b=Placement(1920,1080,1280,720);return !Wide(1280,960)&&Wide(1920,1080)&&a.Width==1280&&a.Height==720&&a.Y==120&&b.Width==1920&&b.Height==1080?0:3;}if(args.Length!=0)return 2;Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);if(!RuntimeOK()){MessageBox.Show("The verified local Windows candidate is missing or has changed.","Frog Minutes");return 2;}Application.Run(new Launcher());return 0;}

    sealed class Splash : Control {
        Image wide=LoadImage("splash16"), square=LoadImage("splash43");
        readonly bool? savedFour; public Splash(bool? selected){savedFour=selected;DoubleBuffered=true;BackColor=Ink;Dock=DockStyle.Fill;}
        protected override void OnPaint(PaintEventArgs e){base.OnPaint(e);bool four=savedFour.HasValue?savedFour.Value:!Wide(ClientSize.Width,ClientSize.Height);var i=four?square:wide;var r=Placement(ClientSize.Width,ClientSize.Height,i.Width,i.Height);if(!r.IsEmpty){e.Graphics.InterpolationMode=System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic;e.Graphics.DrawImage(i,r);}}
        protected override void Dispose(bool d){if(d){wide.Dispose();square.Dispose();}base.Dispose(d);}
    }
    sealed class Launcher : Form {
        string selected, selectedFolder; string resolution="1280x720"; bool muted=true, fullscreen=false, japanese=false, sprite2x=false, escapeReturn=true,aspect43=false,fillScreen=false,hasAspectChoice=false; int dragGain=100;
        static readonly string[] Sizes={"960x540","960x720","1280x720","1280x960","1440x1080","1600x900","1600x1200","1920x1080","1920x1440","2560x1440"};
        static readonly int[] Gains={50,75,100,125,150,175,200};
        Button start; Label status; Process game; Timer gameWatch, padWatch; Splash splash; TableLayoutPanel padMenu;
        public Launcher(){Text="Frog Minutes 0.2.0-alpha | Killers' Heaven";BackColor=Ink;ForeColor=Bone;Font=new Font("Segoe UI",11F);StartPosition=FormStartPosition.CenterScreen;MinimumSize=new Size(740,610);ClientSize=new Size(970,720);AutoScaleMode=AutoScaleMode.Dpi;LoadOptions();splash=new Splash(hasAspectChoice?(bool?)aspect43:null);Controls.Add(splash);Shown+=delegate{var timer=new Timer();timer.Interval=3000;timer.Tick+=delegate{timer.Stop();timer.Dispose();Controls.Remove(splash);splash.Dispose();BuildMenu();var remembered=LoadSelection();selected=remembered.Item1;selectedFolder=remembered.Item2;RefreshStatus();if(!GameOK(selected))BeginInvoke((Action)Choose);};timer.Start();};}
        Label TextLabel(string t,float size,bool bold,Color color){return new Label{Text=t,Font=new Font("Segoe UI",size,bold?FontStyle.Bold:FontStyle.Regular),ForeColor=color,BackColor=Color.Transparent,TextAlign=ContentAlignment.MiddleCenter,Dock=DockStyle.Fill,Margin=new Padding(0),AutoEllipsis=false};}
        Button MakeButton(string t,Action action){var b=new Button{Text=t,BackColor=Panel,ForeColor=Bone,FlatStyle=FlatStyle.Flat,Font=new Font("Segoe UI",13F,FontStyle.Bold),Dock=DockStyle.Fill,Margin=new Padding(6),UseVisualStyleBackColor=false};b.FlatAppearance.BorderColor=Red;b.FlatAppearance.BorderSize=1;b.Click+=delegate{action();};return b;}
        void BuildMenu(){var layout=new TableLayoutPanel{Dock=DockStyle.Fill,Padding=new Padding(24,12,24,12),ColumnCount=1,RowCount=4,BackColor=Ink};layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));layout.RowStyles.Add(new RowStyle(SizeType.Percent,29));layout.RowStyles.Add(new RowStyle(SizeType.Percent,8));layout.RowStyles.Add(new RowStyle(SizeType.Percent,46));layout.RowStyles.Add(new RowStyle(SizeType.Percent,17));Controls.Add(layout);
            var header=new TableLayoutPanel{Dock=DockStyle.Fill,ColumnCount=1,RowCount=4,Margin=new Padding(0)};header.RowStyles.Add(new RowStyle(SizeType.Percent,43));header.RowStyles.Add(new RowStyle(SizeType.Percent,26));header.RowStyles.Add(new RowStyle(SizeType.Percent,15));header.RowStyles.Add(new RowStyle(SizeType.Percent,16));header.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));var logo=new PictureBox{Dock=DockStyle.Fill,Image=LoadImage("wordmark"),SizeMode=PictureBoxSizeMode.Zoom,Margin=new Padding(4)};header.Controls.Add(logo,0,0);header.Controls.Add(TextLabel("FROG MINUTES",24,true,Bone),0,1);header.Controls.Add(TextLabel("KLRS-014",12,true,Red),0,2);header.Controls.Add(TextLabel("RECOMPILED BY KILLERS' HEAVEN, 2026",11,true,Bone),0,3);layout.Controls.Add(header,0,0);
            status=TextLabel("Choose your original game file",11,false,Bone);layout.Controls.Add(status,0,1);
            var menus=new TableLayoutPanel{Dock=DockStyle.Fill,Margin=new Padding(34,0,34,0),ColumnCount=2,RowCount=4};menus.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,50));menus.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,50));for(int i=0;i<4;i++)menus.RowStyles.Add(new RowStyle(SizeType.Percent,25));start=MakeButton("START GAME",Play);start.BackColor=Red;menus.Controls.Add(start,0,0);menus.SetColumnSpan(start,2);menus.Controls.Add(MakeButton("CHANGE GAME FILES",Choose),0,1);menus.Controls.Add(MakeButton("RESCAN GAME FILES",Rescan),1,1);menus.Controls.Add(MakeButton("OPTIONS",Options),0,2);menus.Controls.Add(MakeButton("CONTROLS",delegate{MessageBox.Show(this,"Keyboard: WASD or arrow keys move the cursor; Space tap; hold Left Shift to drag.\nController: left stick cursor; A tap; RT drag. B does nothing.\nStart + Select + L1: save and return.\nD-pad and A navigate the launcher.\nMouse: tap and drag. F11: fullscreen. Escape returns if enabled.","Controls");}),1,2);menus.Controls.Add(MakeButton("CREDITS",delegate{MessageBox.Show(this,"Frog Minutes \u00a9 2013 Planet G Co.,Ltd. / Grasshopper Manufacture\n\nRECOMPILED BY KILLERS' HEAVEN, 2026\nKLRS-014\n\nIndependent fan project; not affiliated with the rights holders.","Credits");}),0,3);menus.Controls.Add(MakeButton("QUIT",Close),1,3);layout.Controls.Add(menus,0,2);padMenu=menus;padWatch=new Timer{Interval=35};padWatch.Tick+=delegate{PollMenu();};padWatch.Start();FormClosed+=delegate{padWatch.Stop();padWatch.Dispose();MenuPad.Stop();};
            layout.Controls.Add(TextLabel("Frog Minutes \u00a9 2013 Planet G Co.,Ltd. / Grasshopper Manufacture\nA free fan project, not affiliated with or endorsed by the rights holders.\nRequires your own copy of the game.",10,false,Bone),0,3);AcceptButton=start;
        }
        void PollMenu(){
            int n=MenuPad.Poll(Visible&&Form.ActiveForm==this&&game==null);
            if(n==0||padMenu==null)return;
            var ordered=new List<Button>();foreach(Control c in padMenu.Controls){var b=c as Button;if(b!=null&&b.Enabled)ordered.Add(b);}
            if(ordered.Count==0)return;int i=ordered.IndexOf(ActiveControl as Button);
            // Focus may be nested in the table. The button's Focused property is authoritative.
            for(int j=0;j<ordered.Count;j++)if(ordered[j].Focused)i=j;
            if(i<0){ordered[0].Focus();return;}
            if((n&16)!=0){ordered[i].PerformClick();return;}
            var pos=padMenu.GetPositionFromControl(ordered[i]);int best=-1,score=9999;
            for(int j=0;j<ordered.Count;j++){if(j==i)continue;var q=padMenu.GetPositionFromControl(ordered[j]);int dr=q.Row-pos.Row,dc=q.Column-pos.Column;
                bool valid=(n&1)!=0?dr<0:(n&2)!=0?dr>0:(n&4)!=0?dc<0:(n&8)!=0&&dc>0;
                if(!valid)continue;int cost=((n&3)!=0?Math.Abs(dr)*10+Math.Abs(dc):Math.Abs(dc)*10+Math.Abs(dr));if(cost<score){score=cost;best=j;}}
            if(best>=0)ordered[best].Focus();
        }
        void RefreshStatus(){bool ok=GameOK(selected);start.Enabled=ok;status.Text=ok?"Game file verified | "+resolution+(fullscreen?" | Fullscreen":" | Windowed")+(muted?" | Muted":" | Audio on")+(sprite2x?" | 2x sprites":" | Original")+" | Drag "+dragGain+"%":"Choose your verified original Frog Minutes APK.";}
        bool CommitSelection(string f,string folder){if(f!=null&&!GameOK(f))return false;if(!Persist(f,folder)){MessageBox.Show(this,"The selection could not be saved. Previous selection retained.","Game files");return false;}selected=f;selectedFolder=folder;RefreshStatus();return true;}
        void ChooseFile(){using(var d=new OpenFileDialog{Title="Choose your original Frog Minutes APK",Filter="Android package (*.apk)|*.apk",CheckFileExists=true,Multiselect=false,RestoreDirectory=true}){if(d.ShowDialog(this)!=DialogResult.OK)return;if(!GameOK(d.FileName)){MessageBox.Show(this,"This file is not the verified original Frog Minutes APK. Previous selection retained.","Game files");return;}CommitSelection(Path.GetFullPath(d.FileName),null);}}
        void ChooseFolder(){using(var d=new FolderBrowserDialog{Description="Choose the folder containing your original Frog Minutes APK",ShowNewFolderButton=false}){if(d.ShowDialog(this)!=DialogResult.OK)return;string folder=Path.GetFullPath(d.SelectedPath);var f=FindFolder(folder);if(f==null){MessageBox.Show(this,"No verified APK found in the selected folder. Previous selection retained.","Game files");return;}CommitSelection(f,folder);}}
        void Rescan(){if(selectedFolder!=null){var f=FindFolder(selectedFolder);if(f!=null){if(f!=selected)CommitSelection(f,selectedFolder);else RefreshStatus();return;}MessageBox.Show(this,"No verified APK found in the selected folder. Choose it again if moved.","Game files");RefreshStatus();return;}RefreshStatus();if(!GameOK(selected))Choose();}
        void ResetSelection(){if(MessageBox.Show(this,"Reset game selection only? Saved progress will not change.","Game files",MessageBoxButtons.YesNo)==DialogResult.Yes)CommitSelection(null,null);}
        void Choose(){
            using(var f=new Form{Text="Choose game files",StartPosition=FormStartPosition.CenterParent,FormBorderStyle=FormBorderStyle.FixedDialog,MaximizeBox=false,MinimizeBox=false,ClientSize=new Size(440,240),BackColor=Ink,ForeColor=Bone}){
                var p=new TableLayoutPanel{Dock=DockStyle.Fill,RowCount=4,ColumnCount=1,Padding=new Padding(12)};
                for(int i=0;i<4;i++)p.RowStyles.Add(new RowStyle(SizeType.Percent,25));
                p.Controls.Add(MakeButton("CHOOSE ORIGINAL APK",delegate{f.DialogResult=DialogResult.Yes;}),0,0);
                p.Controls.Add(MakeButton("CHOOSE CUSTOM FOLDER",delegate{f.DialogResult=DialogResult.No;}),0,1);
                p.Controls.Add(MakeButton("RESET GAME SELECTION",delegate{f.DialogResult=DialogResult.Retry;}),0,2);
                var cancel=MakeButton("CANCEL",delegate{f.DialogResult=DialogResult.Cancel;});p.Controls.Add(cancel,0,3);f.CancelButton=cancel;f.Controls.Add(p);
                var result=f.ShowDialog(this);if(result==DialogResult.Yes)ChooseFile();else if(result==DialogResult.No)ChooseFolder();else if(result==DialogResult.Retry)ResetSelection();
            }
        }
        void LoadOptions(){try{using(var k=Registry.CurrentUser.OpenSubKey(Key)){if(k==null)return;string s=k.GetValue("Resolution","1280x720") as string;if(Array.IndexOf(Sizes,s)>=0)resolution=s;object g=k.GetValue("DragGain",100);if(g is int&&Array.IndexOf(Gains,(int)g)>=0)dragGain=(int)g;muted=(int)k.GetValue("Mute",1)!=0;fullscreen=(int)k.GetValue("Fullscreen",0)!=0;japanese=(int)k.GetValue("Japanese",0)!=0;sprite2x=(int)k.GetValue("Sprite2x",0)!=0;escapeReturn=(int)k.GetValue("EscapeReturn",1)!=0;hasAspectChoice=k.GetValue("Aspect43")!=null;aspect43=(int)k.GetValue("Aspect43",0)!=0;fillScreen=(int)k.GetValue("FillScreen",0)!=0;}}catch{}}
        void SaveOptions(){try{using(var k=Registry.CurrentUser.CreateSubKey(Key)){k.SetValue("Resolution",resolution);k.SetValue("DragGain",dragGain);k.SetValue("Mute",muted?1:0);k.SetValue("Fullscreen",fullscreen?1:0);k.SetValue("Japanese",japanese?1:0);k.SetValue("Sprite2x",sprite2x?1:0);k.SetValue("EscapeReturn",escapeReturn?1:0);k.SetValue("Aspect43",aspect43?1:0);hasAspectChoice=true;k.SetValue("FillScreen",fillScreen?1:0);}}catch{MessageBox.Show(this,"Could not remember options; changes apply this session.","Options");}}
        void Options(){using(var f=new Form{Text="Options",StartPosition=FormStartPosition.CenterParent,FormBorderStyle=FormBorderStyle.FixedDialog,MaximizeBox=false,MinimizeBox=false,ClientSize=new Size(480,Math.Min(660,Screen.FromControl(this).WorkingArea.Height-75)),BackColor=Ink,ForeColor=Bone,Font=new Font("Segoe UI",11F)}){
            var p=new FlowLayoutPanel{Dock=DockStyle.Fill,FlowDirection=FlowDirection.TopDown,WrapContents=false,AutoScroll=true,Padding=new Padding(18)};
            p.Controls.Add(new Label{Text="Display resolution",AutoSize=true});var combo=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList,Width=390};combo.Items.AddRange(Sizes);combo.SelectedItem=resolution;p.Controls.Add(combo);
            p.Controls.Add(new Label{Text="Game & HUD aspect",AutoSize=true});var aspect=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList,Width=390};aspect.Items.AddRange(new object[]{"16:9 (original)","4:3 (native game & HUD)"});aspect.SelectedIndex=aspect43?1:0;p.Controls.Add(aspect);
            p.Controls.Add(new Label{Text="Screen scaling",AutoSize=true});var scale=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList,Width=390};scale.Items.AddRange(new object[]{"Fit (preserve aspect)","Fill (stretch to screen)"});scale.SelectedIndex=fillScreen?1:0;p.Controls.Add(scale);
            p.Controls.Add(new Label{Text="Sprite quality",AutoSize=true});var quality=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList,Width=390};quality.Items.AddRange(new object[]{"Original (recommended)","2x enhanced sprites (experimental)"});quality.SelectedIndex=sprite2x?1:0;p.Controls.Add(quality);
            p.Controls.Add(new Label{Text="Mouse drag sensitivity",AutoSize=true});var gain=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList,Width=390};foreach(int g in Gains)gain.Items.Add(g+"%");gain.SelectedIndex=Array.IndexOf(Gains,dragGain);p.Controls.Add(gain);p.Controls.Add(new Label{Text="Taps remain accurate; only held motion is scaled.",AutoSize=true,ForeColor=Bone});
            var fs=new CheckBox{Text="Fullscreen",Checked=fullscreen,AutoSize=true};var mu=new CheckBox{Text="Mute audio (QA)",Checked=muted,AutoSize=true};var ja=new CheckBox{Text="Japanese",Checked=japanese,AutoSize=true};var esc=new CheckBox{Text="Escape returns to launcher",Checked=escapeReturn,AutoSize=true};p.Controls.Add(fs);p.Controls.Add(mu);p.Controls.Add(ja);p.Controls.Add(esc);
            var buttons=new FlowLayoutPanel{Width=410,Height=48,FlowDirection=FlowDirection.LeftToRight};var reset=new Button{Text="Reset defaults",AutoSize=true};reset.Click+=delegate{combo.SelectedItem="1280x720";quality.SelectedIndex=0;aspect.SelectedIndex=0;scale.SelectedIndex=0;gain.SelectedIndex=2;fs.Checked=false;mu.Checked=true;ja.Checked=false;esc.Checked=true;};var ok=new Button{Text="Apply",DialogResult=DialogResult.OK,AutoSize=true};var cancel=new Button{Text="Cancel",DialogResult=DialogResult.Cancel,AutoSize=true};buttons.Controls.Add(reset);buttons.Controls.Add(ok);buttons.Controls.Add(cancel);p.Controls.Add(buttons);f.Controls.Add(p);f.AcceptButton=ok;f.CancelButton=cancel;
            if(f.ShowDialog(this)==DialogResult.OK){resolution=(string)combo.SelectedItem;aspect43=aspect.SelectedIndex==1;fillScreen=scale.SelectedIndex==1;dragGain=Gains[gain.SelectedIndex];sprite2x=quality.SelectedIndex==1;fullscreen=fs.Checked;muted=mu.Checked;japanese=ja.Checked;escapeReturn=esc.Checked;SaveOptions();RefreshStatus();}}}
        void Play(){if(!RuntimeOK()||!GameOK(selected)){RefreshStatus();MessageBox.Show(this,"Game or runtime verification failed.","Start game");return;}try{Directory.CreateDirectory(Save);string a="\""+selected+"\" --size="+resolution+" \"--savedir="+Save+"\""+(fullscreen?" --fullscreen":"")+(aspect43?" --aspect=4:3":" --aspect=16:9")+(fillScreen?" --fill-screen":"")+(muted?" --mute":"")+(japanese?" --ja":"")+(sprite2x?" --sprite-2x":"")+" --drag-gain="+dragGain+(escapeReturn?" --escape-return":"");game=Process.Start(new ProcessStartInfo{FileName=Exe,Arguments=a,WorkingDirectory=Bin,UseShellExecute=false,CreateNoWindow=true});Hide();gameWatch=new Timer{Interval=250};gameWatch.Tick+=delegate{if(!game.HasExited)return;gameWatch.Stop();gameWatch.Dispose();int result=game.ExitCode;game.Dispose();game=null;Show();Activate();if(result!=0)MessageBox.Show(this,"Game exited with code "+result+".","Frog Minutes");};gameWatch.Start();}catch{Show();MessageBox.Show(this,"Could not launch the verified game.","Frog Minutes");}}
    }
}