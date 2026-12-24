package dev.enforcer.shell;

final class NativeProbe {

    static {
        System.loadLibrary("enforcer_probe");
    }

    private NativeProbe() {
    }

    static native String abiInfo();

    static native String rendererProbe();

    static native String vulkanProbe();
}
