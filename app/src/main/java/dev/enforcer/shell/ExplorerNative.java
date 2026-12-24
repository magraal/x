package dev.enforcer.shell;

import android.view.Surface;

/** JNI entry points for the native level explorer (libenforcer_explorer.so). */
final class ExplorerNative {

    static {
        System.loadLibrary("enforcer_explorer");
    }

    private ExplorerNative() {
    }

    /** Selects the native mode: false = explore (fly camera), true = play. */
    static native void nativeSetPlayMode(boolean play);

    /** Loads a map and its textures. Returns a one-line report. Blocking. */
    static native String nativeOpenLevel(String mapPath, String textureDir);

    static native void nativeSetSurface(Surface surface, int width, int height);

    static native void nativeClearSurface();

    static native void nativeOnMove(float x, float y);

    static native void nativeOnLook(float dx, float dy);

    static native void nativeOnButton(String id, boolean pressed);

    static native String nativeStatus();
}
