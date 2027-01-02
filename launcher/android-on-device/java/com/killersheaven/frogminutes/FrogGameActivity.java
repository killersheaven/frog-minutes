package com.killersheaven.frogminutes;
import android.os.Bundle;
import android.util.SparseIntArray;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.ViewGroup;
import org.libsdl.app.SDLActivity;
import java.io.File;
import java.util.ArrayList;
public final class FrogGameActivity extends SDLActivity {
    private volatile boolean mainReturned,mainStarted;
    private boolean exitRequested;
    private ControllerCursor controllerCursor;
    private final FrogKeys keys = new FrogKeys("pond");
    private final SparseIntArray returnChordByDevice = new SparseIntArray();

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (mLayout == null || mSurface == null) return;
        controllerCursor = new ControllerCursor(this, mSurface,
                getIntent().getBooleanExtra("aspect43", false),
                getIntent().getBooleanExtra("fill", false));
        mLayout.addView(controllerCursor, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
    }

    @Override public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (acceptsControllerInput() && controllerCursor.handleMotion(event)) return true;
        return super.dispatchGenericMotionEvent(event);
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (keys.blocksBack(event)) return true;
        int chordBit = FrogKeys.returnChordBit(event.getKeyCode());
        if (chordBit != 0) {
            int device = event.getDeviceId();
            int held = returnChordByDevice.get(device);
            if (event.getAction() == KeyEvent.ACTION_UP) {
                int remaining = held & ~chordBit;
                if (remaining == 0) returnChordByDevice.delete(device);
                else returnChordByDevice.put(device, remaining);
            } else if (event.getAction() == KeyEvent.ACTION_DOWN
                    && event.getRepeatCount() == 0 && acceptsControllerInput()) {
                int current = held | chordBit;
                returnChordByDevice.put(device, current);
                if (current == 7 && held != current) requestReturn();
            }
            return true;
        }
        if (acceptsControllerInput() && event.isFromSource(InputDevice.SOURCE_GAMEPAD)
                && controllerCursor.handleKey(event)) {
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override public boolean dispatchTouchEvent(MotionEvent event) {
        if (controllerCursor != null) controllerCursor.beforeTouch(event);
        return super.dispatchTouchEvent(event);
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        if (!focused) {
            returnChordByDevice.clear();
            if (controllerCursor != null) controllerCursor.reset();
        }
        super.onWindowFocusChanged(focused);
    }

    private boolean acceptsControllerInput() {
        return controllerCursor != null && mainStarted && !mainReturned
                && !exitRequested && hasWindowFocus();
    }

    @Override protected void main(){if(!LocalModule.verify(this)){runOnUiThread(()->{android.widget.Toast.makeText(this,"Verified local module required",android.widget.Toast.LENGTH_LONG).show();finish();});mainReturned=true;return;}mainStarted=true;try{super.main();}finally{mainReturned=true;}}
    private void requestReturn(){if(!mainStarted||mainReturned||exitRequested)return;if(controllerCursor!=null)controllerCursor.reset();exitRequested=true;SDLActivity.onNativeKeyDown(KeyEvent.KEYCODE_ESCAPE);SDLActivity.onNativeKeyUp(KeyEvent.KEYCODE_ESCAPE);}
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

