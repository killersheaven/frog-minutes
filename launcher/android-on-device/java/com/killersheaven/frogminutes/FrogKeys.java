package com.killersheaven.frogminutes;

import android.util.Log;
import android.view.KeyEvent;
import java.util.HashSet;
import java.util.Set;

final class FrogKeys {
    private final String screen;
    private final Set<String> reported = new HashSet<>();

    FrogKeys(String screen) {
        this.screen = screen;
    }

    boolean blocksBack(KeyEvent event) {
        int code = event.getKeyCode();
        if (code != KeyEvent.KEYCODE_BUTTON_B && code != KeyEvent.KEYCODE_BACK) return false;

        boolean fallback = (event.getFlags() & KeyEvent.FLAG_FALLBACK) != 0;
        boolean blocked = code == KeyEvent.KEYCODE_BUTTON_B || fallback;
        if (event.getRepeatCount() == 0) {
            String details = "key=" + KeyEvent.keyCodeToString(code)
                    + " action=" + event.getAction() + " source=" + event.getSource()
                    + " scan=" + event.getScanCode() + " fallback=" + fallback
                    + " consumed=" + blocked;
            if (reported.add(details)) Log.i("KH_FROG_INPUT", screen + " " + details);
        }
        return blocked;
    }

    static int returnChordBit(int code) {
        switch (code) {
            case KeyEvent.KEYCODE_BUTTON_START: return 1;
            case KeyEvent.KEYCODE_BUTTON_SELECT: return 2;
            case KeyEvent.KEYCODE_BUTTON_L1: return 4;
            default: return 0;
        }
    }
}
