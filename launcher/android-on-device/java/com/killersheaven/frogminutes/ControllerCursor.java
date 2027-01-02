package com.killersheaven.frogminutes;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.hardware.input.InputManager;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import org.libsdl.app.SDLActivity;

/** A gamepad-controlled finger on the same SDL surface as physical touch. */
final class ControllerCursor extends View implements InputManager.InputDeviceListener {
    private static final int CURSOR_TOUCH_DEVICE = 0x464d0000;
    private static final int NO_CONTROLLER = Integer.MIN_VALUE;
    private static final float STICK_DEAD_ZONE = 0.18f;
    private final View surface;
    private final float aspect;
    private final boolean fill;
    private final InputManager inputManager;
    private final RectF viewport = new RectF();
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Runnable frame = this::advance;
    private final float density;

    private int controller = NO_CONTROLLER;
    private float x = 0.5f;
    private float y = 0.5f;
    private float moveX;
    private float moveY;
    private boolean aPressed;
    private boolean triggerKeyPressed;
    private boolean triggerAxisPressed;
    private boolean touching;
    private boolean physicalTouch;
    private boolean visible;
    private boolean framePending;
    private long lastFrame;

    ControllerCursor(Context context, View surface, boolean aspect43, boolean fill) {
        super(context);
        this.surface = surface;
        this.aspect = aspect43 ? 4f / 3f : 16f / 9f;
        this.fill = fill;
        inputManager = context.getSystemService(InputManager.class);
        density = getResources().getDisplayMetrics().density;
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        setFocusable(false);
        setClickable(false);
    }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        inputManager.registerInputDeviceListener(this, new Handler(Looper.getMainLooper()));
    }

    @Override protected void onDetachedFromWindow() {
        inputManager.unregisterInputDeviceListener(this);
        reset();
        super.onDetachedFromWindow();
    }

    @Override public void onInputDeviceAdded(int id) {}
    @Override public void onInputDeviceChanged(int id) {
        if (controller == id) resetController();
    }
    @Override public void onInputDeviceRemoved(int id) {
        if (controller == id) resetController();
    }

    boolean handleMotion(MotionEvent event) {
        if (!event.isFromSource(InputDevice.SOURCE_JOYSTICK)
                || event.getActionMasked() != MotionEvent.ACTION_MOVE) return false;

        float stickX = event.getAxisValue(MotionEvent.AXIS_X);
        float stickY = event.getAxisValue(MotionEvent.AXIS_Y);
        float magnitude = (float) Math.hypot(stickX, stickY);
        float trigger = Math.max(triggerValue(event, MotionEvent.AXIS_RTRIGGER),
                triggerValue(event, MotionEvent.AXIS_GAS));
        boolean active = magnitude > STICK_DEAD_ZONE || trigger >= 0.55f;
        if (!selectController(event.getDeviceId(), active)) return false;

        boolean wasPressed = pressed();
        triggerAxisPressed = trigger >= (triggerAxisPressed ? 0.35f : 0.55f);
        if (magnitude > STICK_DEAD_ZONE && !physicalTouch) {
            float strength = (Math.min(1f, magnitude) - STICK_DEAD_ZONE) / (1f - STICK_DEAD_ZONE);
            moveX = stickX / magnitude * strength;
            moveY = stickY / magnitude * strength;
            show();
            scheduleFrame();
        } else {
            stopMovement();
        }
        updatePress(wasPressed);
        return true;
    }

    boolean handleKey(KeyEvent event) {
        int key = event.getKeyCode();
        if (key != KeyEvent.KEYCODE_BUTTON_A && key != KeyEvent.KEYCODE_BUTTON_R2) return false;
        boolean down = event.getAction() == KeyEvent.ACTION_DOWN;
        if (!down && event.getAction() != KeyEvent.ACTION_UP) return false;
        if (event.getRepeatCount() > 0) return true;
        if (!selectController(event.getDeviceId(), down)) return false;
        boolean wasPressed = pressed();
        if (key == KeyEvent.KEYCODE_BUTTON_A) aPressed = down;
        else triggerKeyPressed = down;
        updatePress(wasPressed);
        return true;
    }

    private boolean selectController(int id, boolean active) {
        if (controller == id) return true;
        if (!active || pressed() || moveX != 0f || moveY != 0f) return false;
        controller = id;
        return true;
    }

    private static float triggerValue(MotionEvent event, int axis) {
        InputDevice device = event.getDevice();
        if (device == null) return 0f;
        InputDevice.MotionRange range = device.getMotionRange(axis, event.getSource());
        if (range == null || range.getRange() <= 0f) return 0f;
        return (event.getAxisValue(axis) - range.getMin()) / range.getRange();
    }

    private boolean pressed() {
        return aPressed || triggerKeyPressed || triggerAxisPressed;
    }

    private void updatePress(boolean wasPressed) {
        if (pressed() && !wasPressed && !physicalTouch && surface.getWidth() > 1
                && surface.getHeight() > 1) {
            show();
            touching = true;
            sendTouch(MotionEvent.ACTION_DOWN);
        } else if (!pressed()) {
            releaseFinger();
        }
        invalidate();
    }

    void beforeTouch(MotionEvent event) {
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                releaseFinger();
                stopMovement();
                physicalTouch = true;
                visible = false;
                invalidate();
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                physicalTouch = false;
                break;
            default:
                break;
        }
    }

    void reset() {
        physicalTouch = false;
        resetController();
    }

    private void resetController() {
        releaseFinger();
        stopMovement();
        controller = NO_CONTROLLER;
        aPressed = triggerKeyPressed = triggerAxisPressed = false;
        visible = false;
        invalidate();
    }

    private void releaseFinger() {
        // SDL's touch-to-mouse path uses up to end the current guest drag.
        if (touching) {
            sendTouch(MotionEvent.ACTION_UP);
            touching = false;
        }
    }

    private void stopMovement() {
        removeCallbacks(frame);
        framePending = false;
        lastFrame = 0;
        moveX = moveY = 0f;
    }

    private void show() {
        visible = true;
        invalidate();
    }

    private void scheduleFrame() {
        if (!framePending) {
            framePending = true;
            postOnAnimation(frame);
        }
    }

    private void advance() {
        framePending = false;
        long now = SystemClock.uptimeMillis();
        float dt = lastFrame == 0 ? 0.016f : Math.min(now - lastFrame, 40) / 1000f;
        lastFrame = now;
        updateViewport();
        if (viewport.width() > 2f && viewport.height() > 2f) {
            float distance = viewport.height() * 1.15f * dt;
            float nextX = clamp(x + moveX * distance / viewport.width());
            float nextY = clamp(y + moveY * distance / viewport.height());
            if (nextX != x || nextY != y) {
                x = nextX;
                y = nextY;
                if (touching) sendTouch(MotionEvent.ACTION_MOVE);
                invalidate();
            }
        }
        scheduleFrame();
    }

    private static float clamp(float v) {
        return Math.max(0f, Math.min(1f, v));
    }

    private void updateViewport() {
        int surfaceWidth = surface.getWidth();
        int surfaceHeight = surface.getHeight();
        int width = fill ? surfaceWidth : Math.min(surfaceWidth, Math.round(surfaceHeight * aspect));
        int height = fill ? surfaceHeight : Math.min(surfaceHeight, Math.round(surfaceWidth / aspect));
        int left = (surfaceWidth - width) / 2;
        int top = (surfaceHeight - height) / 2;
        viewport.set(left, top, left + width, top + height);
    }

    private float surfaceX() {
        return viewport.left + 1f + Math.max(0f, viewport.width() - 3f) * x;
    }

    private float surfaceY() {
        return viewport.top + 1f + Math.max(0f, viewport.height() - 3f) * y;
    }

    private void sendTouch(int action) {
        updateViewport();
        float nx = clamp(surfaceX() / Math.max(1, surface.getWidth() - 1));
        float ny = clamp(surfaceY() / Math.max(1, surface.getHeight() - 1));
        SDLActivity.onNativeTouch(CURSOR_TOUCH_DEVICE, 0, action, nx, ny,
                action == MotionEvent.ACTION_UP ? 0f : 1f);
    }

    @Override protected void onDraw(Canvas canvas) {
        if (!visible) return;
        updateViewport();
        float cx = surfaceX() + surface.getLeft();
        float cy = surfaceY() + surface.getTop();
        float radius = 8f * density;
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(4f * density);
        paint.setColor(Color.BLACK);
        canvas.drawCircle(cx, cy, radius, paint);
        paint.setStrokeWidth(2f * density);
        paint.setColor(touching ? 0xffa6df77 : Color.WHITE);
        canvas.drawCircle(cx, cy, radius, paint);
    }
}
