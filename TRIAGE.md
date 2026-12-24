# First-run verification and triage checklist

Use this order. A later failure is ambiguous if a preflight check was skipped. Commands assume the repo root as the working directory.

Labels follow the `craft-anything` method: observed results come from a command or probe, derived results are computed from them, inferred results are judgment, and unknowns are open.

## 0. Preflight

### 0.1 Termux runtime probe

Run this in Termux on the target device:

```sh
pkg install -y android-tools
bash harness/termux_probe.sh termux-probe.txt
```

Check these lines in `termux-probe.txt`:

- `uname_m`: usually `aarch64` on arm64 phones.
- `abilist`, `abilist32`, `abilist64`: compare with the APK ABI.
- `page_size`: `16384` means 16 KB pages, even if the value is printed in bytes.
- `proot`, `box86`, `box64`, `wine`, `termux-x11`, `vulkaninfo`, `glxinfo`: `missing` means the candidate runtime path is not installed yet.
- `vulkan_driver` and `egl_driver`: vendor driver hints from Android properties.
- `vulkan summary` and `glx info`: actual driver load results when the tools exist.

### 0.2 Device ABI and page size

```sh
adb shell getprop ro.product.cpu.abilist
adb shell getprop ro.product.cpu.abilist32
adb shell getprop ro.product.cpu.abilist64
adb shell getconf PAGESIZE
```

Decision:

- `arm64-v8a` missing from `abilist`: this arm64 APK cannot install. Use a supported device or emulator.
- `abilist32` empty: the device is 64-bit-only for apps. Do not build or install an `armeabi-v7a` shell for it. Box86 cannot run (see `docs/DECISION.md`, E9). Only the Box64/Box32 path remains, and it is experimental.
- `abilist32` contains `armeabi-v7a`: the Box86 path is possible in a 32-bit userspace. The shell APK can still be arm64-only.
- `PAGESIZE` is `16384`: every loaded shared library must be 16 KB aligned. Check it in section 2.

## 1. Build checks (GitHub Actions)

Trigger the default arm64-v8a build:

```sh
gh workflow run android.yml -f abis=arm64-v8a -f allow_armeabi_v7a=false
RUN_ID=$(gh run list --workflow android.yml --limit 1 --json databaseId --jq '.[0].databaseId')
gh run watch "$RUN_ID" --exit-status
gh run download "$RUN_ID" -D artifacts
APK=$(find artifacts -name app-debug.apk | head -n 1)
echo "$APK"
```

The workflow installs exactly these SDK pieces:

- JDK 17 (Temurin)
- Gradle 8.13
- Android platform 36
- build-tools 35.0.0
- NDK 27.0.12077973
- CMake 3.22.1

For a local build, install the same SDK pieces and run:

```sh
java -version
gradle --version
gradle :app:assembleDebug \
  -Penforcer.abis=arm64-v8a \
  -Penforcer.allowArmeabiV7a=false \
  --stacktrace
```

### 1.1 Gradle build failure triage

| Exact or near-exact symptom | Check | Fix |
| --- | --- | --- |
| `SDK location not found.` | `echo "$ANDROID_HOME"; ls "$ANDROID_HOME/platforms"` | Set `ANDROID_HOME` to the Android SDK root, or run in Actions. |
| `Android Gradle plugin requires Java 17 to run. You are currently using Java ...` | `java -version` | Use JDK 17 for the Gradle JVM. |
| `Failed to find target with hash string 'android-36'` | `ls "$ANDROID_HOME/platforms"` | `sdkmanager "platforms;android-36"` |
| `NDK not configured.` or `NDK at ... did not have a source.properties file` | `ls "$ANDROID_HOME/ndk/27.0.12077973/source.properties"` | `sdkmanager "ndk;27.0.12077973"` |
| `CMake '3.22.1' was not found` or `CMake ... not found` | `ls "$ANDROID_HOME/cmake"` | `sdkmanager "cmake;3.22.1"` |
| `Unsupported ABI(s): ...` | Check `-Penforcer.abis` | Use only `arm64-v8a` or `arm64-v8a,armeabi-v7a`. |
| `arm64-v8a is required.` | Check `-Penforcer.abis` | Always include `arm64-v8a`. |
| `armeabi-v7a is gated.` | Expected guard | Confirm every prebuilt runtime `.so` has an `armeabi-v7a` slice, then pass `-Penforcer.allowArmeabiV7a=true`. |
| `ANDROID_ABI='...' is not in ENFORCER_ABI_LIST='...'` | `echo "$ENFORCER_ABIS"` and the Gradle command | Do not pass separate CMake ABI flags. Set the list only through `-Penforcer.abis`. |
| `enforcer_probe builds only for Android with the NDK toolchain.` | Check that AGP `externalNativeBuild` ran CMake | Build with Gradle, not host `cmake`. |
| `Could not resolve com.android.tools.build:gradle:8.13.2` | `grep -n "google()" settings.gradle.kts` and network | Ensure `google()` is in both repository blocks, or run in Actions. |
| `invalid source release: 17` | `gradle --version` and `java -version` | The Gradle JVM must be JDK 17. |
| `Unsupported class file major version` | `gradle --version` | Use Gradle 8.13 with JDK 17. |
| `unzip -l "$APK"` cannot find the APK | `find app/build/outputs -name "*.apk" -print` | `assembleDebug` did not finish. Read the first Gradle error above. |
| `ABI slices in APK ... do not match expected ...` | Compare the `lib/` entries from `unzip -l "$APK"` with `-Penforcer.abis` | Do not add an ABI through CMake or `ndk.abiFilters` outside `app/build.gradle.kts`. |

Check that the APK exists and the workflow artifact name matches the commit:

```sh
ls -l "$APK"
unzip -l "$APK" | grep -E 'lib/(arm64-v8a|armeabi-v7a)/|classes.*\.dex'
```

Expected for the default build:

```text
lib/arm64-v8a/libenforcer_probe.so
classes.dex
```

## 2. APK inspection before install

Extract the probe library and inspect its ABI and page alignment. Set `ANDROID_HOME` first.

```sh
NDK_BIN="$ANDROID_HOME/ndk/27.0.12077973/toolchains/llvm/prebuilt/linux-x86_64/bin"
unzip -o "$APK" 'lib/arm64-v8a/libenforcer_probe.so' -d apk-libs
PROBE_SO=apk-libs/lib/arm64-v8a/libenforcer_probe.so
"$NDK_BIN/llvm-readelf" -h "$PROBE_SO" | grep -E 'Class:|Machine:'
"$NDK_BIN/llvm-readelf" -lW "$PROBE_SO" | grep LOAD
```

Expected:

- Class `ELF64`, Machine `AArch64` for `arm64-v8a`. If `armeabi-v7a` is also built, its extract must show Class `ELF32`, Machine `ARM`.
- Each `LOAD` line shows alignment `0x4000` (16 KB) for 16 KB page devices. The CMake link option `-Wl,-z,max-page-size=16384` sets this.

If the build includes `armeabi-v7a`, check the runtime libraries too. Set `RUNTIME_ARCHIVE` to the archive that holds the prebuilt translation stack and `RUNTIME_LIB_DIR` to the unpacked library folder:

```sh
unzip -l "$RUNTIME_ARCHIVE" | grep -E 'lib/(arm64-v8a|armeabi-v7a)/'
for lib in "$RUNTIME_LIB_DIR"/*.so; do
  echo "== $lib"
  "$NDK_BIN/llvm-readelf" -h "$lib" | grep -E 'Class:|Machine:'
  "$NDK_BIN/llvm-readelf" -lW "$lib" | grep LOAD
done
```

Only enable `armeabi-v7a` when every library in that folder that the runtime will load has an `ELF32` / `ARM` slice with the expected page alignment. One arm64-only library in a 32-bit process is an ABI mismatch.

## 3. Install and first launch

```sh
adb install -r "$APK"
adb shell am start -n dev.enforcer.shell/.MainActivity
```

Triage install and launch errors:

| Symptom | Check | Fix |
| --- | --- | --- |
| `INSTALL_FAILED_NO_MATCHING_ABIS` | `adb shell getprop ro.product.cpu.abilist` | Build an ABI the device lists. Do not install an armeabi-v7a-only APK on a 64-bit-only device. |
| `INSTALL_FAILED_OLDER_SDK` | `adb shell getprop ro.build.version.sdk` | The app needs API 26 or newer. |
| `Activity class ... does not exist` | Check `classes.dex` in `unzip -l "$APK"`, then check `Activity` and `enabled` in `adb shell dumpsys package dev.enforcer.shell` | Reinstall the APK from the latest artifact. Check the manifest activity name `.MainActivity`. |
| App opens with a blank screen or closes at once | `adb logcat -b crash -d -v threadtime` | See section 4 and section 7. |

Check the installed package:

```sh
adb shell dumpsys package dev.enforcer.shell | grep -E 'versionName|primaryCpuAbi|secondaryCpuAbi|nativeLibraryDir|codePath'
NATIVE_DIR=$(adb shell dumpsys package dev.enforcer.shell | sed -n 's/.*nativeLibraryDir=\([^ ]*\).*/\1/p' | head -n 1 | tr -d '\r')
echo "$NATIVE_DIR"
adb shell ls -l "$NATIVE_DIR"
```

`primaryCpuAbi` should be `arm64-v8a` for the default build. The native directory must contain `libenforcer_probe.so`.

## 4. ABI and JNI checks

Tap **Run device + renderer probe**. The report starts like this:

```text
device=...
androidRelease=...
androidApi=...
supportedAbis=...
supported32BitAbis=...
supported64BitAbis=...
javaPageSizeBytes=...
nativeAbi=compileTimeAbi=...
...
```

Check these relations:

- `nativeAbi` contains `compileTimeAbi=arm64-v8a` for the default APK.
- `nativeAbi` `pageSizeBytes` equals `javaPageSizeBytes` and `adb shell getconf PAGESIZE`.
- `nativeAbi` `pointerSizeBytes` is 8 for arm64-v8a and 4 for armeabi-v7a.
- `supported32BitAbis` matches `ro.product.cpu.abilist32`.

JNI and ABI failure table:

| Symptom in app or logcat | Check | Fix |
| --- | --- | --- |
| `FAILED UnsatisfiedLinkError: dlopen failed: library "libenforcer_probe.so" not found` | Check that `unzip -l "$APK"` lists `lib/.../libenforcer_probe.so`, and run `adb shell getprop ro.product.cpu.abilist` | Build the ABI the device lists. Check `abiFilters` in `app/build.gradle.kts` and the `ENFORCER_ABIS` value in Actions. |
| `dlopen failed: ... is 32-bit instead of 64-bit` or the reverse | Run `llvm-readelf -h` on every `.so` in the APK and in the runtime folder | Remove the mismatched ABI from `-Penforcer.abis` or use matching runtime slices. Do not mix slices. |
| `No implementation found for java.lang.String dev.enforcer.shell.NativeProbe.abiInfo()` | Run the symbol check below | The Java package, class, or method name and the C++ `Java_...` name disagree. Fix both names together. |
| `java.lang.ExceptionInInitializerError` caused by `UnsatisfiedLinkError` | Run `adb logcat -d -v threadtime` and look for `UnsatisfiedLinkError`, `enforcer_probe`, or `dlopen` | Treat it as a library load failure. Check slices and symbols first. |
| Probe text says `FAILED NoClassDefFoundError` on a later tap | Reinstall a fresh debug APK, then check logcat | The class failed to initialize once. Fix the first load error. |
| Native library loads but `eglGetDisplay` or `eglInitialize` fails | See section 6 | This is a renderer/EGL problem, not a JNI name problem. |

Symbol check:

```sh
"$NDK_BIN/llvm-nm" -D "$PROBE_SO" | grep -E 'Java_dev_enforcer_shell_NativeProbe_(abiInfo|rendererProbe|vulkanProbe)'
```

Expected: three exported text symbols (`T`). If they are missing, check `NativeProbe.java` package `dev.enforcer.shell`, class `NativeProbe`, and method names `abiInfo`, `rendererProbe`, `vulkanProbe`.

## 5. SAF folder picker check

1. Put a copy of your own game data folder somewhere the picker can reach, for example under `/sdcard/Download/Enforcer`.
2. Tap **Pick game data folder (SAF)** and select that folder.
3. Read the report. It must show:

```text
persistablePermission=granted
tree=content://...
files=...
dirs=...
bytes=...
scanTruncated=no
SystemFolderPresent=yes
topLevel=...
extensions:
  ...
```

Triage:

- `persistablePermission=failed`: the provider did not allow persistable read access. The scan still runs for this session. Pick a folder from a provider that supports persistable permissions, or copy the data to local storage.
- `SystemFolderPresent=no`: you selected the wrong folder. PCGamingWiki lists `<path-to-game>\System\XCom.ini` (see `docs/DECISION.md`, E3). Select the parent folder that contains `System`.
- `scanTruncated=yes`: the tree has more than 5000 entries or is deeper than 6 levels. Select a narrower folder.
- `files=0`: the provider returned no children. Check that the folder is readable in another file manager.
- `queryError=...`: note the exception text and collect logcat with `adb logcat -d -v threadtime | grep EnforcerShell`.

The scan is read-only. It does not delete, move, or copy game files.

## 6. Renderer init triage

### 6.1 Read the probe output

Tap **Run device + renderer probe**, then open the report in the app or pull it with section 7 commands. Look for:

```text
nativeRenderer=EGL version=...
GLES 2 context: created
  GL_VENDOR=...
  GL_RENDERER=...
  GL_VERSION=...
  GL_SHADING_LANGUAGE_VERSION=...
GLES 3 context: created
...
nativeVulkan=Vulkan loader: loadable
  instanceVersion=...
  note=loader presence does not prove a working GPU driver
```

or the matching `unavailable` / `not loadable` lines with EGL error codes.

Interpretation:

| Probe result | Label | What it means | Next check |
| --- | --- | --- | --- |
| `GLES 2 config: unavailable` or `GLES 2 context: unavailable` | Observed | The device EGL driver did not give a GLES 2 config or context. | Check `adb shell getprop ro.hardware.egl`, `adb shell ls -l /vendor/lib64/egl`, and test another device or emulator image. The shell cannot use a translation bridge reliably without a working EGL/GLES base. |
| `GLES 2 context: created`, `GLES 3 context: unavailable` | Observed | GLES 2 is available; GLES 3 is not. | The bridge must target GLES 2. gl4es with the ES2 backend has known Wine issues (`docs/DECISION.md`, E7). Treat Wine plus gl4es as unverified. |
| `GLES 3 context: created` | Observed | GLES 3 is available. | This is still not a game backend. The game uses D3D7, Glide, or software (E4). |
| `Vulkan loader: not loadable` | Observed | `libvulkan.so` did not load. | No DXVK/D7VK/Zink/PanVK/Turnip path on this device. Use a GL/GLES bridge or try another device. |
| `Vulkan loader: loadable` and an instance version | Observed (prerequisite only) | The loader exists. A GPU driver may still fail. | Run `vulkaninfo --summary` in Termux or check `ro.hardware.vulkan` and `/vendor/lib64/hw/vulkan.*.so`. If `vulkaninfo` fails with `VK_ERROR_INCOMPATIBLE_DRIVER`, the loader has no working driver. |
| `Vulkan loader: loadable, vkEnumerateInstanceVersion missing` | Observed | Older Vulkan loader, likely 1.0 behavior. | Treat Vulkan feature level as limited. Check the driver before choosing a Vulkan bridge. |

Device driver checks:

```sh
adb shell getprop ro.board.platform
adb shell getprop ro.hardware.egl
adb shell getprop ro.hardware.vulkan
adb shell ls -l /vendor/lib64/egl 2>/dev/null
adb shell ls -l /vendor/lib64/hw/vulkan.*.so 2>/dev/null
adb shell ls -l /vendor/lib/egl 2>/dev/null
adb shell ls -l /vendor/lib/hw/vulkan.*.so 2>/dev/null
```

GPU family hints (inferred from `ro.board.platform` and vendor properties; confirm with `vulkaninfo`):

- Qualcomm Snapdragon / Adreno: Turnip is the Mesa Vulkan driver family (E8).
- Arm Mali (MediaTek, Tensor, Exynos, and similar): PanVK is the Mesa Vulkan driver family (E8).

A driver family name does not prove a working driver on a specific phone. Use the probe and `vulkaninfo` output.

### 6.2 Game renderer path checks

The game renderer is not GLES or Vulkan directly (E4). Check the translation stack, one variable at a time.

1. **WineD3D + OpenGL bridge (D3D7 path).** WineD3D maps D3D7 to OpenGL (E5). On Android, check which OpenGL bridge is active:
   - gl4es: maps OpenGL to GLES. Confirm the GLES 2 probe result and expect known Wine issues (E7).
   - Zink: maps OpenGL to Vulkan. Confirm the Vulkan loader and a working driver first.
   - VirGL: check that the chosen Termux/Termux:X11 stack exposes it. This scaffold does not install it.

   Verify the exact bridge by checking the Wine prefix's DLL overrides and the process environment. Do not assume that an OpenGL library name alone means the bridge loaded.

2. **D7VK (D3D7 to D3D9 to Vulkan).** This is a separate fork (E5). It needs a working Vulkan driver. Install and verify it only inside the Wine prefix, then check Wine logs for D3D device creation. This path is unverified for X-COM: Enforcer.

3. **DXVK.** DXVK starts at Direct3D 8 (E5). It is not a direct D3D7 fix. If the stack offers a D3D8 or D3D9 wrapper in front of D3D7, that is a separate, unverified experiment.

4. **Glide or software renderer.** PCGamingWiki notes the default Glide renderer and a startup hang with Direct3D 7 that users work around. Wrappers such as dgVoodoo2 are Windows tools and are not a supported target under Wine (E5). Keep the software renderer only as a slow diagnostic.

Verified config keys and files from PCGamingWiki (E3):

```text
<path-to-game>\System\XCom.ini
  FullscreenViewportX=
  FullscreenViewportY=
  [WinDrv.WindowsClient]
  WindowedViewportX=
  WindowedViewportY=
  StartupFullscreen=False

<path-to-game>\System\User.ini
  DesiredFOV=
  DefaultFOV=
```

The renderer-selection key was not verified in the sources read. Do not invent a key name. Use the game's video settings or launcher to select the renderer, then compare the window and viewport keys above.

### 6.3 Termux-side renderer checks

In Termux:

```sh
echo "DISPLAY=${DISPLAY:-unset}"
command -v vulkaninfo >/dev/null && vulkaninfo --summary | tee vulkan-summary.txt
command -v glxinfo >/dev/null && glxinfo -B | tee glxinfo-b.txt
bash harness/termux_probe.sh termux-probe.txt
```

- If `vulkaninfo` is missing, install the package that provides it in your Termux or proot distribution, then run it again.
- If `glxinfo` is missing, run it only after the X server and GL bridge are working in that distribution.
- If `DISPLAY` is unset, the X server is not connected. Start Termux:X11 first and set `DISPLAY` as your Termux:X11 instructions require. The display number is environment-specific; read it from your X server startup output.

## 7. Logcat and crash capture

Clean logcat, launch, reproduce, then collect:

```sh
adb logcat -c
adb shell am force-stop dev.enforcer.shell
adb shell am start -n dev.enforcer.shell/.MainActivity
# Tap the buttons you want to test, then run the next commands.
adb logcat -d -v threadtime > enforcer-logcat.txt
grep -E 'EnforcerShell|AndroidRuntime|DEBUG|libc|linker|EGL|OpenGLRenderer|Vulkan|enforcer_probe' enforcer-logcat.txt
adb logcat -b crash -d -v threadtime > crash-buffer.txt
```

List app logs:

```sh
adb shell run-as dev.enforcer.shell ls -lt files/logs
adb shell ls -l /sdcard/Android/data/dev.enforcer.shell/files/logs
```

Pull the latest runtime probe report:

```sh
LATEST_REPORT=$(adb shell run-as dev.enforcer.shell sh -c 'ls -t files/logs/runtime-probe-*.txt 2>/dev/null | head -1' | tr -d '\r')
if [ -n "$LATEST_REPORT" ]; then
  adb exec-out run-as dev.enforcer.shell cat "files/logs/$LATEST_REPORT" > runtime-probe-latest.txt
fi
```

Test the crash logger without killing the app:

1. Tap **Write crash logger self-test**.
2. Run:

```sh
adb shell run-as dev.enforcer.shell ls -lt files/logs
LATEST_CRASH=$(adb shell run-as dev.enforcer.shell sh -c 'ls -t files/logs/crash-*.txt 2>/dev/null | head -1' | tr -d '\r')
echo "$LATEST_CRASH"
adb exec-out run-as dev.enforcer.shell cat "files/logs/$LATEST_CRASH" > crash-selftest.txt
head -n 8 crash-selftest.txt
```

Expected: a file named `crash-*.txt` exists, and `head` shows `timestamp=`, `thread=`, `device=`, `androidApi=`, `supportedAbis=`, then a stack trace. The app process stays alive.

For a real Java crash, the same handler writes the same file before the process ends. For a native crash, use `crash-buffer.txt` and the app's **Show crash log summary** button. On API 30 and newer, `ApplicationExitInfo` lists the recent exit reason, but it does not provide a full native backtrace.

## 8. Definition of done for this scaffold

All of these must be observed before treating the scaffold as working:

- GitHub Actions run is green and uploads `app-debug.apk`.
- The APK contains `lib/arm64-v8a/libenforcer_probe.so` and no unexpected ABI slices.
- The APK installs and launches on an API 26 or newer arm64 device.
- `nativeAbi` reports `compileTimeAbi=arm64-v8a`, a pointer size of 8, and a page size that matches `getconf PAGESIZE`.
- `nativeRenderer` reports the EGL version and GLES 2/3 results without crashing the app.
- `nativeVulkan` reports either a load failure or a loader version, with the loader warning line.
- The SAF scan reports file counts and `SystemFolderPresent`.
- The crash logger self-test writes `crash-*.txt`.
- Any failure has a matching logcat excerpt and the triage row used.

The scaffold does not prove that X-COM: Enforcer runs. That needs a separate runtime test on the target device with the Termux translation stack.

## 9. Observed local build record

Date: 2026-12-24. Toolchain: Temurin JDK 17.0.21.1+2, Gradle 8.13, Android SDK platform 36, build-tools 35.0.0, NDK 27.0.12077973, CMake 3.22.1, AGP 8.13.2.

Observed results:

- `gradle :app:assembleDebug -Penforcer.abis=arm64-v8a -Penforcer.allowArmeabiV7a=false` finished with `BUILD SUCCESSFUL`.
- The APK contains `classes.dex`, `classes2.dex`, and only `lib/arm64-v8a/libenforcer_probe.so`.
- `aapt2 dump badging` shows package `dev.enforcer.shell`, versionName `0.1.0`, compileSdk 36, targetSdk 36, launchable activity `dev.enforcer.shell.MainActivity`, and native-code `arm64-v8a`.
- `llvm-readelf` shows `ELF64` / `AArch64`, with all `LOAD` segments aligned to `0x4000` (16 KB).
- `llvm-nm -D` shows the three exported symbols `Java_dev_enforcer_shell_NativeProbe_abiInfo`, `_rendererProbe`, and `_vulkanProbe`. The DEX shows the three matching native methods in `dev.enforcer.shell.NativeProbe`.
- `-Penforcer.abis=arm64-v8a,armeabi-v7a` without `-Penforcer.allowArmeabiV7a=true` failed with `armeabi-v7a is gated`.
- `-Penforcer.abis=x86_64` failed with `arm64-v8a is required`.
- `-Penforcer.abis=arm64-v8a,armeabi-v7a -Penforcer.allowArmeabiV7a=true` built both slices. The `armeabi-v7a` library shows `ELF32` / `ARM` with `0x4000` alignment.
- The workflow slice-check script passed for the arm64-only APK and failed as expected when the expected ABI list did not match the APK.

Not observed in this environment: the GitHub Actions run itself, APK install, device launch, SAF picker, crash logger, and renderer probe output. Those need a runner and a device.

A first local build failed on `app/build.gradle.kts` because `arguments.addAll(...)` and `cppFlags.addAll(...)` resolved to the wrong overload in Kotlin DSL. The file now uses single-value `add(...)` calls. This was the only script change needed for a green build.
