package com.killersheaven.frogminutes;

import android.app.*;
import android.content.*;
import android.database.Cursor;
import android.net.Uri;
import android.os.*;
import android.provider.DocumentsContract;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.nio.file.*;
import java.security.*;
import java.util.*;
import java.util.concurrent.*;

public final class FrogLauncherActivity extends Activity {
    private static final long SIZE=37237512L;
    private static final String SHA="9B6398514B5FF2205688FC777DE8CB23FC978EA94590F90ADFBA54358DEF6C4E";
    private static final int FILE=21, TREE=22;
    private final FrogKeys keys = new FrogKeys("launcher");
    private final ExecutorService io=Executors.newSingleThreadExecutor();
    private boolean ready, busy, shown, moduleReady, promptedThisSession;
    private Uri pendingSelection;
    private boolean pendingTree;
    private int pendingFlags;
    private Button play, change, rescan, options;
    private native String generate(String stdlib,String nativeDir,String working);
    private native String compileModule(String working);
    private TextView status;
    private android.content.SharedPreferences prefs;
    private File original() { return new File(getFilesDir(),"original.apk"); }
    private File saves() { return new File(getFilesDir(),"saves"); }
    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (keys.blocksBack(event)) return true;
        if (event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_A) {
            event = new KeyEvent(event.getDownTime(), event.getEventTime(), event.getAction(),
                    KeyEvent.KEYCODE_DPAD_CENTER, event.getRepeatCount(), event.getMetaState(),
                    event.getDeviceId(), event.getScanCode(), event.getFlags(), event.getSource());
        }
        return super.dispatchKeyEvent(event);
    }
    private boolean dialogKey(DialogInterface dialog, int ignored, KeyEvent event) {
        return keys.blocksBack(event);
    }
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        prefs=getSharedPreferences("options",MODE_PRIVATE);
        promptedThisSession=state!=null&&state.getBoolean("pickerPromptedThisSession",false);
        if(prefs.contains("gain"))prefs.edit().remove("gain").apply();
        if (state==null) {
            ImageView splash=new ImageView(this);
            splash.setBackgroundColor(android.graphics.Color.BLACK);
            splash.setScaleType(ImageView.ScaleType.FIT_CENTER);
            Runnable chooseSplash=()->{
                int w=splash.getWidth(),h=splash.getHeight();
                if(w<=0||h<=0){w=getResources().getDisplayMetrics().widthPixels;h=getResources().getDisplayMetrics().heightPixels;}
                boolean four=prefs.contains("aspect43")?prefs.getBoolean("aspect43",false):(h>0&&(double)w/h<1.54);
                int resource=four?R.drawable.kh_splash_43:R.drawable.kh_splash;
                if(!Integer.valueOf(resource).equals(splash.getTag())){splash.setTag(resource);splash.setImageResource(resource);}
            };
            splash.addOnLayoutChangeListener((view,l,t,r,b,ol,ot,or,ob)->chooseSplash.run());
            chooseSplash.run();
            setContentView(splash);
            new Handler(Looper.getMainLooper()).postDelayed(()->{if(!isFinishing()) menu();},3000);
        } else menu();
    }
    @Override protected void onResume(){super.onResume();if(!shown||busy)return;File f=new File(saves(),"last-error.txt");if(f.isFile()&&f.length()<=4096&&f.lastModified()>prefs.getLong("lastErrorSeen",0)){try{String msg=new String(Files.readAllBytes(f.toPath()),java.nio.charset.StandardCharsets.UTF_8);prefs.edit().putLong("lastErrorSeen",f.lastModified()).apply();new AlertDialog.Builder(this).setTitle("Last game error").setMessage(msg).setPositiveButton("OK",null).setOnKeyListener(this::dialogKey).show();}catch(Exception ignored){}}}
    @Override protected void onSaveInstanceState(Bundle state) {
        state.putBoolean("pickerPromptedThisSession",promptedThisSession);
        super.onSaveInstanceState(state);
    }
    @Override protected void onDestroy() { io.shutdown(); super.onDestroy(); }
    private int dp(int n) { return (int)(n*getResources().getDisplayMetrics().density+.5f); }
    private Button item(LinearLayout body,String label,Runnable action) {
        Button b=new Button(this); b.setText(label); b.setAllCaps(false);
        b.setMinHeight(dp(44)); b.setOnClickListener(v->action.run()); body.addView(b); return b;
    }
    private void menu() {
        if(shown) return; shown=true;
        ScrollView scroll=new ScrollView(this); scroll.setFillViewport(true);
        LinearLayout body=new LinearLayout(this); body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(24),dp(8),dp(24),dp(8));
        body.setGravity(Gravity.CENTER_HORIZONTAL);
        body.setBackgroundColor(0xff202020);
        ImageView logo=new ImageView(this);
        logo.setScaleType(ImageView.ScaleType.FIT_CENTER); logo.setImageResource(R.drawable.kh_wordmark);
        body.addView(logo,new LinearLayout.LayoutParams(-1,dp(62)));
        TextView title=new TextView(this); title.setText("FROG MINUTES  /  KLRS-014  /  0.2.0-alpha");
        title.setTextSize(20); title.setTextColor(0xffffffff); body.addView(title);
        TextView controls = new TextView(this);
        controls.setText("In the pond, press Start + Select + L1 or use Android Back to save and return.");
        controls.setTextColor(0xffdddddd);
        body.addView(controls);
        status=new TextView(this); status.setTextColor(0xffffffff); status.setPadding(0,dp(5),0,dp(5));
        body.addView(status);
        play=item(body,"Start game",()->verifyAndPlay());
        change=item(body,"Change game files",()->choose());
        rescan=item(body,"Rescan selected location",()->rescan());
        options=item(body,"Options",()->options());
        item(body,"Quit",()->finish());
        TextView credits=new TextView(this);
        credits.setText("RECOMPILED BY KILLERS' HEAVEN, 2026\nFrog Minutes © 2013 Planet G Co.,Ltd. / Grasshopper Manufacture\nIndependent fan project. Not affiliated with the original rights holders.");
        credits.setTextColor(0xffdddddd); credits.setTextSize(12); credits.setGravity(Gravity.CENTER);
        body.addView(credits); scroll.addView(body); setContentView(scroll);
        verify(false);
    }
    private void update(String msg) {
        if(status==null || isFinishing() || isDestroyed()) return;
        status.setText(msg); play.setEnabled(ready&&!busy); change.setEnabled(!busy);
        rescan.setEnabled(!busy && prefs.contains("location")); options.setEnabled(!busy);
    }
    private void verify(boolean launch) {
        if(busy)return; busy=true; update("Checking selected files.");
        io.execute(()->{
            boolean game=check(original()), module=LocalModule.verify(this); String buildError=null;
            if(launch && game && !module){try{String result=buildOriginal();module=LocalModule.verify(this);if(!module)buildError=result;}catch(Throwable e){buildError="Generation failed: "+e.getClass().getSimpleName()+": "+e.getMessage();}}
            final boolean validGame=game,validModule=module;final String error=buildError;
            runOnUiThread(()->{
                if(isFinishing()||isDestroyed())return;
                moduleReady=validModule;ready=validGame;busy=false;
                update(error!=null?error:!validGame?"Select your original Frog Minutes APK":!validModule?"Original APK verified. Start game to compile locally.":"Original APK and generated game verified");
                if(launch&&validGame&&validModule){
                    if(!saves().isDirectory()&&!saves().mkdirs()){update("Could not open private save folder");return;}
                    startActivity(new Intent(this,FrogGameActivity.class).putExtra("aspect43",prefs.getBoolean("aspect43",false)).putExtra("fill",prefs.getBoolean("fill",false)).putExtra("enhanced",prefs.getBoolean("enhanced",false)).putExtra("mute",prefs.getBoolean("mute",false)));
                }else if(drainSelection()){
                    return;
                }else if(!validGame&&!promptedThisSession){promptedThisSession=true;choose();}
            });
        });
    }
    public void generationProgress(String message){runOnUiThread(()->update(message));}
    private static String digest(File file)throws Exception {MessageDigest d=MessageDigest.getInstance("SHA-256");try(InputStream in=new FileInputStream(file)){byte[] b=new byte[65536];int n;while((n=in.read(b))!=-1)d.update(b,0,n);}StringBuilder s=new StringBuilder();for(byte b:d.digest())s.append(String.format(Locale.ROOT,"%02x",b&255));return s.toString();}
    private static void copyBounded(InputStream source,File dest,long limit)throws Exception{try(InputStream in=source;OutputStream out=new FileOutputStream(dest)){byte[] b=new byte[65536];int n;long total=0;while((n=in.read(b))!=-1){total+=n;if(total>limit)throw new IOException("size limit");out.write(b,0,n);}}}
    private String buildOriginal()throws Exception{
        if(!check(original()))return "Unsupported original APK";
        generationProgress("Preparing local generation. Keep the app open.");
        File work=new File(getFilesDir(),"build-"+System.nanoTime());if(!work.mkdir())throw new IOException("private build directory");
        File lib=new File(work,"libKaeruMain.so");try(java.util.zip.ZipFile z=new java.util.zip.ZipFile(original())){java.util.zip.ZipEntry e=z.getEntry("lib/armeabi/libKaeruMain.so");if(e==null||e.getSize()!=598572L)throw new IOException("unsupported original library");copyBounded(z.getInputStream(e),lib,598572L);}
        if(lib.length()!=598572L||!digest(lib).equals("c0d7622282531b771668b7700f9f0241128f557f94cb109aa2a73b93133e3245"))throw new IOException("original library identity");
        File tools=new File(work,"tools");if(!tools.mkdir())throw new IOException("tools directory");for(String n:new String[]{"elf32.py","lift.py","overrides.txt","in_process_lift.py","expected.json","generation_gate.py"})copyBounded(getAssets().open("tools/"+n),new File(tools,n),1000000);
        File stdlib=new File(work,"stdlib.zip");copyBounded(getAssets().open("stdlib.zip"),stdlib,64000000);
        System.loadLibrary("froggenerator");generationProgress("Generating native source from your original APK...");String translated=generate(stdlib.getAbsolutePath(),getApplicationInfo().nativeLibraryDir,work.getAbsolutePath());if(translated==null||!translated.startsWith("PASS: original input; exact generation 22/22"))return translated==null?"Generation failed":translated;
        generationProgress("Preparing trusted compiler headers and runtime...");File capsule=new File(work,"sdk-runtime.zip");copyBounded(getAssets().open("sdk-runtime.zip"),capsule,64000000);if(!digest(capsule).equals("fc040a51225cd73549504cf5162594fbc9e477475005520e199de49fc7718643"))throw new IOException("bundled SDK identity");
        int entries=0;long total=0;try(java.util.zip.ZipInputStream z=new java.util.zip.ZipInputStream(new FileInputStream(capsule))){java.util.zip.ZipEntry e;byte[] b=new byte[65536];while((e=z.getNextEntry())!=null){String n=e.getName();if(++entries>4000||e.isDirectory()||!(n.startsWith("sdk/")||n.startsWith("runtime/")||n.equals("fixed-build-plan.json")))throw new IOException("bundled SDK member");File target=new File(work,n);if(!target.toPath().normalize().startsWith(work.toPath())||target.exists())throw new IOException("bundled SDK destination");File parent=target.getParentFile();if(!parent.isDirectory()&&!parent.mkdirs())throw new IOException("SDK directory");try(OutputStream out=new FileOutputStream(target)){int k;while((k=z.read(b))!=-1){total+=k;if(total>256000000L)throw new IOException("SDK size");out.write(b,0,k);}}}}
        if(!new File(work,"objects").mkdir())throw new IOException("object directory");System.loadLibrary("frogmodulecompiler");String rebuilt=compileModule(work.getAbsolutePath());if(rebuilt==null||!rebuilt.startsWith("PASS:"))return rebuilt==null?"Compiler failed":rebuilt;
        File compiled=new File(work,"libmain.so");if(!LocalModule.acceptGenerated(this,compiled))return "Generated module did not match the verified reference; no game code loaded. SHA256: "+digest(compiled);
        return "Original APK and generated game verified";
    }
    private void verifyAndPlay(){verify(true);}
    private void choose() {
        new AlertDialog.Builder(this).setTitle("Choose game files")
          .setOnKeyListener(this::dialogKey)
          .setItems(new String[]{"Select original APK","Select a folder (includes nested folders)"},(d,n)->pick(n==0?FILE:TREE)).show();
    }
    private void pick(int request) {
        try {
            Intent intent=new Intent(request==TREE?Intent.ACTION_OPEN_DOCUMENT_TREE:Intent.ACTION_OPEN_DOCUMENT);
            if(request!=TREE) {intent.setType("*/*");intent.addCategory(Intent.CATEGORY_OPENABLE);}
            intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            startActivityForResult(intent,request);
        } catch(Exception e){update("File picker unavailable");}
    }
    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        if((request!=FILE&&request!=TREE)||result!=RESULT_OK||data==null||data.getData()==null)return;
        Uri uri=data.getData();
        pendingSelection=uri;pendingTree=request==TREE;pendingFlags=data.getFlags();
        drainSelection();
    }
    private boolean drainSelection(){
        if(pendingSelection==null||busy||!shown||isFinishing()||isDestroyed())return false;
        Uri u=pendingSelection; boolean tree=pendingTree; int flags=pendingFlags;
        pendingSelection=null;importInput(u,tree,true,flags);return true;
    }
    private boolean hasReadGrant(Uri u){
        try{for(UriPermission p:getContentResolver().getPersistedUriPermissions())
            if(u.equals(p.getUri())&&p.isReadPermission())return true;
        }catch(Exception ignored){}
        return false;
    }
    private void releaseReadGrant(Uri u){
        try{if(hasReadGrant(u))getContentResolver().releasePersistableUriPermission(u,Intent.FLAG_GRANT_READ_URI_PERMISSION);}catch(Exception ignored){}
    }
    // Validate using the picker result's temporary grant first. Invalid/cancelled selections never take a persistent grant.
    // Keep the old selection until the replacement grant and preference commit both succeed.
    private boolean rememberVerifiedInput(Uri u,boolean tree,int flags){
        String previous=prefs.getString("location",null);boolean previousTree=prefs.getBoolean("tree",false);
        Uri old=previous==null?null:Uri.parse(previous);boolean alreadyHeld=hasReadGrant(u);
        if(!alreadyHeld){
            if((flags&Intent.FLAG_GRANT_READ_URI_PERMISSION)==0||(flags&Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION)==0)return false;
            try{getContentResolver().takePersistableUriPermission(u,Intent.FLAG_GRANT_READ_URI_PERMISSION);}catch(Exception ignored){return false;}
        }
        if(!hasReadGrant(u))return false;
        if(!prefs.edit().putString("location",u.toString()).putBoolean("tree",tree).commit()){
            android.content.SharedPreferences.Editor restore=prefs.edit();
            if(previous==null)restore.remove("location").remove("tree");else restore.putString("location",previous).putBoolean("tree",previousTree);
            boolean restored=restore.commit();
            // On ambiguous preference persistence keep the grant rather than invalidating the stored location.
            if(restored&&!alreadyHeld&&!u.equals(old))releaseReadGrant(u);
            return false;
        }
        if(old!=null&&!old.equals(u))releaseReadGrant(old);
        return true;
    }
    private void rescan(){
        String u=prefs.getString("location",null); if(u==null){choose();return;}
        Uri uri=Uri.parse(u);
        if(!hasReadGrant(uri)){update("Saved location is no longer accessible. Choose game files again; verified cached files and saves are retained.");choose();return;}
        importInput(uri,prefs.getBoolean("tree",false),false,0);
    }
    private void importInput(Uri u,boolean tree,boolean remember,int flags) {
        if(busy)return;busy=true;update("Verifying original APK…");
        io.execute(()->{
            boolean good=false;
            try {
                if(tree) good=findTree(u);
                else good=copyExact(u);
            }catch(Exception ignored){}
            boolean success=good;
            boolean remembered=!remember||(success&&rememberVerifiedInput(u,tree,flags));
            boolean existing=check(original());
            runOnUiThread(()->{
                if(isFinishing()||isDestroyed())return;
                busy=false;moduleReady=LocalModule.verify(this);ready=existing;
                String message=success?(moduleReady?"Original APK and generated game verified":"APK verified; Start game to compile locally."):(existing?"Selection did not match; previous file retained":"No matching original APK found. Try selecting the APK directly.");
                if(success&&!remembered)message+=" Location not saved; choose again to enable rescan.";
                update(message);drainSelection();
            });
        });
    }
    private boolean findTree(Uri tree)throws Exception{
        ArrayDeque<String> ids=new ArrayDeque<>();ArrayDeque<Integer> depth=new ArrayDeque<>();
        Set<String> seen=new HashSet<>();ids.add(DocumentsContract.getTreeDocumentId(tree));depth.add(0);
        int visited=0;
        String[] columns={DocumentsContract.Document.COLUMN_DOCUMENT_ID,DocumentsContract.Document.COLUMN_DISPLAY_NAME,DocumentsContract.Document.COLUMN_MIME_TYPE,DocumentsContract.Document.COLUMN_SIZE};
        while(!ids.isEmpty()&&visited<512){
            String parent=ids.remove();int level=depth.remove();if(!seen.add(parent))continue;
            Uri children=DocumentsContract.buildChildDocumentsUriUsingTree(tree,parent);
            try(Cursor c=getContentResolver().query(children,columns,null,null,null)){
                if(c==null)continue;
                while(c.moveToNext()&&visited++<512){
                    String id=c.getString(0),name=c.getString(1),mime=c.getString(2);
                    if(DocumentsContract.Document.MIME_TYPE_DIR.equals(mime)){if(level<8){ids.add(id);depth.add(level+1);}continue;}
                    if(name==null||!name.toLowerCase(Locale.ROOT).endsWith(".apk"))continue;
                    if(!c.isNull(3)&&c.getLong(3)!=SIZE)continue;
                    if(c.isNull(3)&&!name.equals("jp.co.artnw.kaerugoogleplay-1.apk"))continue;
                    if(copyExact(DocumentsContract.buildDocumentUriUsingTree(tree,id)))return true;
                }
            }
        }
        return false;
    }
    private static String hex(byte[] hash){
        StringBuilder b=new StringBuilder();for(byte x:hash)b.append(String.format(Locale.ROOT,"%02X",x&255));return b.toString();
    }
    private static boolean check(File f){
        if(!f.isFile()||f.length()!=SIZE)return false;
        try(InputStream in=new FileInputStream(f)){
            MessageDigest digest=MessageDigest.getInstance("SHA-256");byte[] buf=new byte[65536];int n;
            while((n=in.read(buf))!=-1)if(n>0)digest.update(buf,0,n);
            return SHA.equals(hex(digest.digest()));
        }catch(Exception e){return false;}
    }
    private boolean copyExact(Uri u)throws Exception {
        File temp=File.createTempFile("selected-", ".tmp",getFilesDir());
        try {
            MessageDigest digest=MessageDigest.getInstance("SHA-256");
            long count=0;
            try(InputStream in=getContentResolver().openInputStream(u);FileOutputStream out=new FileOutputStream(temp)){
                if(in==null)return false;
                byte[] buf=new byte[65536];int n;
                while((n=in.read(buf))!=-1){
                    if(n==0)continue;
                    if(count>SIZE-n)return false;
                    out.write(buf,0,n); digest.update(buf,0,n);count+=n;
                }
                out.getFD().sync();
            }
            if(count!=SIZE||!SHA.equals(hex(digest.digest())))return false;
            Files.move(temp.toPath(),original().toPath(),StandardCopyOption.ATOMIC_MOVE,StandardCopyOption.REPLACE_EXISTING);
            return check(original());
        }finally{if(temp.exists())temp.delete();} // app-owned temporary import only
    }
    private void options(){
        LinearLayout body=new LinearLayout(this);body.setOrientation(LinearLayout.VERTICAL);body.setPadding(dp(20),dp(8),dp(20),0);
        TextView aspectLabel=new TextView(this);aspectLabel.setText("Game & HUD aspect");body.addView(aspectLabel);
        Spinner aspect=new Spinner(this);aspect.setAdapter(new ArrayAdapter<String>(this,android.R.layout.simple_spinner_dropdown_item,new String[]{"16:9 (original)","4:3 (native game & HUD)"}));aspect.setSelection(prefs.getBoolean("aspect43",false)?1:0);body.addView(aspect);
        TextView scaleLabel=new TextView(this);scaleLabel.setText("Screen scaling");body.addView(scaleLabel);
        Spinner scale=new Spinner(this);scale.setAdapter(new ArrayAdapter<String>(this,android.R.layout.simple_spinner_dropdown_item,new String[]{"Fit (preserve aspect)","Fill (stretch to screen)"}));scale.setSelection(prefs.getBoolean("fill",false)?1:0);body.addView(scale);
        CheckBox enhanced=new CheckBox(this);enhanced.setText("2x enhanced sprites (experimental)");enhanced.setChecked(prefs.getBoolean("enhanced",false));body.addView(enhanced);
        CheckBox mute=new CheckBox(this);mute.setText("Mute audio");mute.setChecked(prefs.getBoolean("mute",false));body.addView(mute);
        new AlertDialog.Builder(this).setTitle("Options").setView(body)
         .setOnKeyListener(this::dialogKey)
         .setPositiveButton("Save",(d,w)->prefs.edit().putBoolean("aspect43",aspect.getSelectedItemPosition()==1).putBoolean("fill",scale.getSelectedItemPosition()==1).putBoolean("enhanced",enhanced.isChecked()).putBoolean("mute",mute.isChecked()).apply())
         .setNeutralButton("Reset defaults",(d,w)->prefs.edit().putBoolean("aspect43",false).putBoolean("fill",false).putBoolean("enhanced",false).putBoolean("mute",false).apply())
         .setNegativeButton("Cancel",null).show();
    }
}

