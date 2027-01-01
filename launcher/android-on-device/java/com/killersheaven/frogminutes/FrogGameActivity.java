package com.killersheaven.frogminutes;
import org.libsdl.app.SDLActivity;
import java.io.File;
import java.util.ArrayList;
public final class FrogGameActivity extends SDLActivity {
    private volatile boolean mainReturned,mainStarted;
    private boolean exitRequested;
    @Override protected void main(){if(!LocalModule.verify(this)){runOnUiThread(()->{android.widget.Toast.makeText(this,"Verified local module required",android.widget.Toast.LENGTH_LONG).show();finish();});mainReturned=true;return;}mainStarted=true;try{super.main();}finally{mainReturned=true;}}
    private void requestReturn(){if(!mainStarted||mainReturned||exitRequested)return;exitRequested=true;SDLActivity.onNativeKeyDown(android.view.KeyEvent.KEYCODE_ESCAPE);SDLActivity.onNativeKeyUp(android.view.KeyEvent.KEYCODE_ESCAPE);}
    @Override public void onBackPressed(){if(mainReturned||!mainStarted){super.onBackPressed();return;}requestReturn();}
    @Override protected void onPause(){if(mainStarted&&!mainReturned)requestReturn();super.onPause();}
    @Override protected String getMainSharedObject(){return LocalModule.path(this).getAbsolutePath();}
    @Override protected void onDestroy(){super.onDestroy();if(mainReturned){new android.os.Handler(android.os.Looper.getMainLooper()).postDelayed(()->android.os.Process.killProcess(android.os.Process.myPid()),100);}}
    @Override protected String[] getLibraries(){ return new String[]{"SDL3"}; }
    @Override protected String[] getArguments(){
        ArrayList<String> args=new ArrayList<>();
        android.content.Intent p=getIntent();
        args.add(new File(getFilesDir(),"original.apk").getAbsolutePath());
        args.add("--savedir="+new File(getFilesDir(),"saves").getAbsolutePath());
        args.add("--fullscreen"); args.add("--escape-return");
        args.add(p.getBooleanExtra("aspect43",false)?"--aspect=4:3":"--aspect=16:9");
        if(p.getBooleanExtra("fill",false))args.add("--fill-screen");
        if(p.getBooleanExtra("enhanced",false))args.add("--sprite-2x");
        if(p.getBooleanExtra("mute",false))args.add("--mute");
        return args.toArray(new String[0]);
    }
}

