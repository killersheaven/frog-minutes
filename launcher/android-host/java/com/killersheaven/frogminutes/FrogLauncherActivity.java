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
    private static final int FILE=21, TREE=22, MOD=23;
    private final ExecutorService io=Executors.newSingleThreadExecutor();
    private boolean ready, busy, shown, moduleReady;
    private Button play, change, rescan, options, moduleButton;
    private TextView status;
    private android.content.SharedPreferences prefs;
    private File original() { return new File(getFilesDir(),"original.apk"); }
    private File saves() { return new File(getFilesDir(),"saves"); }
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        prefs=getSharedPreferences("options",MODE_PRIVATE);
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
        TextView title=new TextView(this); title.setText("FROG MINUTES  /  KLRS-014");
        title.setTextSize(20); title.setTextColor(0xffffffff); body.addView(title);
        status=new TextView(this); status.setTextColor(0xffffffff); status.setPadding(0,dp(5),0,dp(5));
        body.addView(status);
        play=item(body,"Start game",()->verifyAndPlay());
        change=item(body,"Change game files",()->choose());
        moduleButton=item(body,"Select locally built game module",()->pick(MOD));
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
        status.setText(msg); play.setEnabled(ready&&!busy); change.setEnabled(!busy);moduleButton.setEnabled(!busy);
        rescan.setEnabled(!busy && prefs.contains("location")); options.setEnabled(!busy);
    }
    private void verify(boolean launch) {
        if(busy)return; busy=true; update("Checking selected files…");
        io.execute(()->{
            boolean game=check(original()); boolean module=LocalModule.verify(this);
            runOnUiThread(()->{
                if(isFinishing()||isDestroyed())return;
                moduleReady=module;ready=game&&module;busy=false;
                update(!game?"Select your original Frog Minutes APK":!module?"Select the locally built game module": "Original APK and local module verified");
                if(launch && ready){
                    if(!saves().isDirectory() && !saves().mkdirs()){update("Could not open private save folder");return;}
                    startActivity(new Intent(this,FrogGameActivity.class).putExtra("aspect43",prefs.getBoolean("aspect43",false)).putExtra("fill",prefs.getBoolean("fill",false)).putExtra("enhanced",prefs.getBoolean("enhanced",false)).putExtra("mute",prefs.getBoolean("mute",false)));
                }else if(!game&&!prefs.contains("prompted")){
                    prefs.edit().putBoolean("prompted",true).apply();choose();
                }
            });
        });
    }
    private void verifyAndPlay(){verify(true);}
    private void choose() {
        new AlertDialog.Builder(this).setTitle("Choose game files")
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
        if((request!=FILE&&request!=TREE&&request!=MOD)||result!=RESULT_OK||data==null||data.getData()==null)return;
        Uri uri=data.getData();
        if(request==MOD){importModule(uri);return;}
        try{getContentResolver().takePersistableUriPermission(uri,Intent.FLAG_GRANT_READ_URI_PERMISSION);}catch(Exception ignored){}
        importInput(uri,request==TREE,true);
    }
    private void rescan(){
        String u=prefs.getString("location",null); if(u==null){choose();return;}
        importInput(Uri.parse(u),prefs.getBoolean("tree",false),false);
    }
    private void importInput(Uri u,boolean tree,boolean remember) {
        if(busy)return;busy=true;update("Verifying original APK…");
        io.execute(()->{
            boolean good=false;
            try {
                if(tree) good=findTree(u);
                else good=copyExact(u);
            }catch(Exception ignored){}
            boolean success=good;
            boolean existing=check(original());
            runOnUiThread(()->{
                if(isFinishing()||isDestroyed())return;
                if(success&&remember)prefs.edit().putString("location",u.toString()).putBoolean("tree",tree).apply();
                busy=false;moduleReady=LocalModule.verify(this);ready=existing&&moduleReady;update(success?(moduleReady?"Original APK and local module verified":"APK verified; select your locally built game module"):(existing?"Selection did not match; previous file retained":"No matching original APK found. Try selecting the APK directly."));
            });
        });
    }
    private void importModule(Uri uri){
        if(busy)return;busy=true;update("Verifying the locally built module…");
        io.execute(()->{
            boolean good=false;try{good=LocalModule.importUri(this,uri);}catch(Exception ignored){}
            boolean verified=LocalModule.verify(this),game=check(original()),success=good;
            runOnUiThread(()->{
                if(isFinishing()||isDestroyed())return;
                busy=false;moduleReady=verified;ready=verified&&game;
                update(success?(game?"Original APK and local module verified":"Module verified; select your original APK"):(verified?"Module did not match; previous verified module retained":"Module did not match the exact local build; no code loaded."));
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
        CheckBox enhanced=new CheckBox(this);enhanced.setText("2× enhanced sprites (experimental)");enhanced.setChecked(prefs.getBoolean("enhanced",false));body.addView(enhanced);
        CheckBox mute=new CheckBox(this);mute.setText("Mute audio");mute.setChecked(prefs.getBoolean("mute",false));body.addView(mute);
        new AlertDialog.Builder(this).setTitle("Options").setView(body)
         .setPositiveButton("Save",(d,w)->prefs.edit().putBoolean("aspect43",aspect.getSelectedItemPosition()==1).putBoolean("fill",scale.getSelectedItemPosition()==1).putBoolean("enhanced",enhanced.isChecked()).putBoolean("mute",mute.isChecked()).apply())
         .setNeutralButton("Reset defaults",(d,w)->prefs.edit().putBoolean("aspect43",false).putBoolean("fill",false).putBoolean("enhanced",false).putBoolean("mute",false).apply())
         .setNegativeButton("Cancel",null).show();
    }
}

