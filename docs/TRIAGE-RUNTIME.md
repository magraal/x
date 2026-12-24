# Renderer triage, logcat, and definition of done

Part 2 of [TRIAGE.md](../TRIAGE.md). Observed results: [RECORDS.md](RECORDS.md).

## 6. Renderer init triage

Look in the probe report for `nativeRenderer=EGL version=...`, `GLES 2 context: created`/`unavailable`, `GLES 3 context: created`/`unavailable`, and `nativeVulkan=Vulkan loader: loadable`/`not loadable` with `instanceVersion=...`.

| Probe result | What it means | Next check |
| --- | --- | --- |
| GLES 2 config/context unavailable | No GLES 2 base. | Check `ro.hardware.egl` and `/vendor/lib64/egl`, or try another device. A bridge needs a working EGL/GLES base. |
| GLES 2 created, GLES 3 unavailable | Only GLES 2. | Target GLES 2. gl4es with the ES2 backend has known Wine issues (E7). |
| GLES 3 created | GLES 3 exists. | Still not a game backend. The game uses D3D7, Glide, or software (E4). |
| Vulkan loader not loadable | No DXVK/D7VK/Zink/PanVK/Turnip path. | Use a GL/GLES bridge or try another device. |
| Vulkan loader loadable with instance version | Loader only; the driver may fail. | Run `vulkaninfo --summary` in Termux or check `ro.hardware.vulkan` and `/vendor/lib64/hw/vulkan.*.so`. |
| `vkEnumerateInstanceVersion` missing | Older 1.0 loader. | Treat Vulkan feature level as limited. |

GPU family hints (inferred; confirm with `vulkaninfo`): Qualcomm Adreno uses the Turnip driver family; Arm Mali uses the PanVK driver family (E8). A family name does not prove a working driver on a phone.

Game renderer paths (E4, E5):

1. WineD3D + OpenGL bridge (D3D7 path): WineD3D maps D3D7 to OpenGL. The bridge can be gl4es (GLES; known Wine issues E7), Zink (Vulkan; check the driver first), or VirGL (not installed here). Verify the active bridge through the Wine prefix DLL overrides and environment.
2. D7VK: D3D7 to D3D9 to Vulkan. Needs a working Vulkan driver. Install and verify it only inside the Wine prefix. Unverified for this game.
3. DXVK: starts at Direct3D 8. Not a direct D3D7 fix.
4. Glide or software renderer: PCGamingWiki notes a default Glide renderer and a D3D7 startup hang workaround. dgVoodoo2 is a Windows tool, not a supported Wine target (E5). Use software only as a slow diagnostic.

Verified config keys (E3): `<path-to-game>\System\XCom.ini` (`FullscreenViewportX`, `FullscreenViewportY`, `[WinDrv.WindowsClient]`, `WindowedViewportX`, `WindowedViewportY`, `StartupFullscreen=False`) and `System\User.ini` (`DesiredFOV`, `DefaultFOV`). The renderer-selection key was not verified. Do not invent a key name.

Termux-side checks:

```sh
echo "DISPLAY=${DISPLAY:-unset}"
command -v vulkaninfo >/dev/null && vulkaninfo --summary | tee vulkan-summary.txt
command -v glxinfo >/dev/null && glxinfo -B | tee glxinfo-b.txt
bash harness/termux_probe.sh termux-probe.txt
```

Install a missing tool in your Termux or proot distribution, then run it again. If `DISPLAY` is unset, start Termux:X11 first.

## 7. Logcat and crash capture

```sh
adb logcat -c
adb shell am force-stop dev.enforcer.shell
adb shell am start -n dev.enforcer.shell/.MainActivity
# Tap the buttons you want to test, then run the next commands.
adb logcat -d -v threadtime > enforcer-logcat.txt
grep -E 'EnforcerShell|AndroidRuntime|DEBUG|libc|linker|EGL|OpenGLRenderer|Vulkan|enforcer_probe' enforcer-logcat.txt
adb logcat -b crash -d -v threadtime > crash-buffer.txt
```

App logs are in `files/logs` inside the app sandbox and in `/sdcard/Android/data/dev.enforcer.shell/files/logs`. Pull the latest probe report:

```sh
LATEST_REPORT=$(adb shell run-as dev.enforcer.shell sh -c 'ls -t files/logs/runtime-probe-*.txt 2>/dev/null | head -1' | tr -d '\r')
adb exec-out run-as dev.enforcer.shell cat "files/logs/$LATEST_REPORT" > runtime-probe-latest.txt
```

Crash logger self-test: tap **Write crash logger self-test**, then:

```sh
LATEST_CRASH=$(adb shell run-as dev.enforcer.shell sh -c 'ls -t files/logs/crash-*.txt 2>/dev/null | head -1' | tr -d '\r')
adb exec-out run-as dev.enforcer.shell cat "files/logs/$LATEST_CRASH" > crash-selftest.txt
head -n 8 crash-selftest.txt
```

Expected: a `crash-*.txt` file with `timestamp=`, `thread=`, `device=`, `androidApi=`, `supportedAbis=`, then a stack trace. The process stays alive. A real Java crash writes the same file before the process ends. For a native crash, use `crash-buffer.txt` and the **Show crash log summary** button. On API 30 and newer, `ApplicationExitInfo` gives the recent exit reason, but not a native backtrace.

## 8. Definition of done

- The Actions run is green and uploads `app-debug.apk` with only `lib/arm64-v8a/libenforcer_probe.so`.
- The APK installs and launches on an arm64 device with API 26 or newer.
- `nativeAbi` shows `compileTimeAbi=arm64-v8a`, pointer size 8, and page size equal to `getconf PAGESIZE`.
- `nativeRenderer` shows the EGL version and the GLES 2/3 results without a crash.
- `nativeVulkan` shows a load failure or a loader version with the warning line.
- The SAF scan reports file counts and `SystemFolderPresent`.
- The crash logger self-test writes `crash-*.txt`.
- Any failure has a matching logcat excerpt and triage row.

This scaffold does not prove that X-COM: Enforcer runs. That needs a separate runtime test on the device with the Termux translation stack.
