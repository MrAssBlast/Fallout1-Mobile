package com.alexbatalov.falloutce;

import android.os.Bundle;
import android.os.Build;
import android.view.MotionEvent;
import android.view.ViewConfiguration;
import android.view.WindowInsets;
import android.graphics.Insets;
import java.io.File;

/** Private resources; Android has one direct-touch route, independent of UI style. */
public class StandaloneActivity extends MainActivity {
    private static native void configureNativeTouch(int slop, int holdMillis, float density, int width, int height);
    private static native void cancelNativeTouch();

    private void updateTouchMetrics() {
        if (mSurface == null || mSurface.getWidth() <= 0 || mSurface.getHeight() <= 0) return;
        configureNativeTouch(ViewConfiguration.get(this).getScaledTouchSlop(),
                ViewConfiguration.getLongPressTimeout(), getResources().getDisplayMetrics().density,
                mSurface.getWidth(), mSurface.getHeight());
    }
    @Override public boolean dispatchTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_CANCEL
                || (Build.VERSION.SDK_INT >= 33 && (event.getFlags() & MotionEvent.FLAG_CANCELED) != 0)) {
            // Queued before SDL's translated UP, preserving chronological cancellation.
            cancelNativeTouch();
        }
        return super.dispatchTouchEvent(event);
    }
    @Override protected void onPause() { cancelNativeTouch(); super.onPause(); }
    @Override public void onWindowFocusChanged(boolean focus) {
        if (!focus) cancelNativeTouch();
        super.onWindowFocusChanged(focus);
        if (focus) updateTouchMetrics();
    }
    @Override public void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // Narrow, idempotent migration: unrelated preferences/configuration/saves survive.
        getSharedPreferences("input", MODE_PRIVATE).edit().putBoolean("direct_touch", true).apply();
        mSurface.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or_,ob) -> {
            if (r-l != or_-ol || b-t != ob-ot) cancelNativeTouch();
            updateTouchMetrics();
        });
        mLayout.setOnApplyWindowInsetsListener((view, insets) -> {
            int left, top, right, bottom;
            if (Build.VERSION.SDK_INT >= 30) {
                Insets safe = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                left=safe.left; top=safe.top; right=safe.right; bottom=safe.bottom;
            } else {
                left=insets.getSystemWindowInsetLeft(); top=insets.getSystemWindowInsetTop();
                right=insets.getSystemWindowInsetRight(); bottom=insets.getSystemWindowInsetBottom();
                if (Build.VERSION.SDK_INT >= 28 && insets.getDisplayCutout() != null) {
                    left=Math.max(left,insets.getDisplayCutout().getSafeInsetLeft());
                    top=Math.max(top,insets.getDisplayCutout().getSafeInsetTop());
                    right=Math.max(right,insets.getDisplayCutout().getSafeInsetRight());
                    bottom=Math.max(bottom,insets.getDisplayCutout().getSafeInsetBottom());
                }
            }
            // IME remains owned by SDL/Activity; don't apply its inset a second time.
            if (view.getPaddingLeft()!=left || view.getPaddingTop()!=top
                    || view.getPaddingRight()!=right || view.getPaddingBottom()!=bottom) {
                cancelNativeTouch(); view.setPadding(left,top,right,bottom);
            }
            return insets;
        });
        mLayout.requestApplyInsets();
        mSurface.post(this::updateTouchMetrics);
    }
    @Override public File getExternalFilesDir(String type) {
        if (type != null) throw new IllegalArgumentException("Only the game working directory is supported");
        return new File(getFilesDir(), "work");
    }
}
