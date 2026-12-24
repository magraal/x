# First-run verification and triage checklist

Use this order. A later failure is ambiguous if a preflight check was skipped. Commands assume the repo root as the working directory.

Labels follow the `craft-anything` method: observed results come from a command or probe, derived results are computed from them, inferred results are judgment, and unknowns are open.

Next: [docs/TRIAGE-RUNTIME.md](docs/TRIAGE-RUNTIME.md) (renderer, logcat, definition of done). Observed results: [docs/RECORDS.md](docs/RECORDS.md).

## 0. Preflight

Run in Termux on the target device:

```sh
pkg install -y android-tools
bash harness/termux_probe.sh termux-probe.txt
```

Read `termux-probe.txt`: `uname_m` (usually `aarch64`), `abilist`/`abilist32`/`abilist64`, `page_size` (`16384` means 16 KB pages), the tool checks (`proot`, `box86`, `box64`, `wine`, `termux-x11`, `vulkaninfo`, `glxinfo`; `missing` means not installed), property hints `vulkan_driver`/`egl_driver`, and optional `vulkan summary`/`glx info` output.

Device ABI and page size:

```sh
adb shell getprop ro.product.cpu.abilist
adb shell getprop ro.product.cpu.abilist32
adb shell getprop ro.product.cpu.abilist64
adb shell getconf PAGESIZE
```

- `arm64-v8a` missing from `abilist`: this arm64 APK cannot install.
- `abilist32` empty: the device is 64-bit-only for apps. Do not build or install an `armeabi-v7a` shell. Box86 cannot run (`docs/DECISION.md`, E9). Only Box64/Box32 remains, and it is experimental.
- `abilist32` has `armeabi-v7a`: the Box86 path is possible in a 32-bit userspace. The shell APK can stay arm64-only.
- `PAGESIZE` is `16384`: every loaded shared library must be 16 KB aligned (section 2).

## 1. Build checks (GitHub Actions)

```sh
gh workflow run android.yml -f abis=arm64-v8a -f allow_armeabi_v7a=false
RUN_ID=$(gh run list --workflow android.yml --limit 1 --json databaseId --jq '.[0].databaseId')
gh run watch "$RUN_ID" --exit-status
gh run download "$RUN_ID" -D artifacts
APK=$(find artifacts -name app-debug.apk | head -n 1)
```

The workflow installs exactly: JDK 17 (Temurin), Gradle 8.13, platform 36, build-tools 35.0.0, NDK 27.0.12077973, CMake 3.22.1. Local build with the same pieces:

```sh
gradle :app:assembleDebug -Penforcer.abis=arm64-v8a -Penforcer.allowArmeabiV7a=false --stacktrace
```

Build failure triage:

| Symptom | Check | Fix |
| --- | --- | --- |
| `SDK location not found.` | `echo "$ANDROID_HOME"` | Set `ANDROID_HOME`, or run in Actions. |
| `requires Java 17` / `invalid source release: 17` / `Unsupported class file major version` | `gradle --version`, `java -version` | Gradle 8.13 must run on JDK 17. |
| `Failed to find target with hash string 'android-36'` | `ls "$ANDROID_HOME/platforms"` | `sdkmanager "platforms;android-36"` |
| `NDK not configured.` | `ls "$ANDROID_HOME/ndk/27.0.12077973/source.properties"` | `sdkmanager "ndk;27.0.12077973"` |
| `CMake '3.22.1' was not found` | `ls "$ANDROID_HOME/cmake"` | `sdkmanager "cmake;3.22.1"` |
| `Unsupported ABI(s)` / `arm64-v8a is required.` | `-Penforcer.abis` | Use only `arm64-v8a` or `arm64-v8a,armeabi-v7a`. |
| `armeabi-v7a is gated.` | Expected guard | Check every runtime `.so` for an `armeabi-v7a` slice, then pass `-Penforcer.allowArmeabiV7a=true`. |
| `ANDROID_ABI='...' is not in ENFORCER_ABI_LIST` | `echo "$ENFORCER_ABIS"` | Set the list only through `-Penforcer.abis`. |
| `enforcer_probe builds only for Android with the NDK toolchain.` | AGP `externalNativeBuild` | Build with Gradle, not host `cmake`. |
| `Could not resolve com.android.tools.build:gradle:8.13.2` | `grep -n "google()" settings.gradle.kts` | Add `google()` to both repository blocks. |
| `ABI slices in APK ... do not match expected` | `unzip -l "$APK"` | Do not add an ABI through CMake or `ndk.abiFilters`. |

`unzip -l "$APK"` must list `lib/arm64-v8a/libenforcer_probe.so` and `classes.dex`.

## 2. APK inspection before install

```sh
NDK_BIN="$ANDROID_HOME/ndk/27.0.12077973/toolchains/llvm/prebuilt/linux-x86_64/bin"
unzip -o "$APK" 'lib/arm64-v8a/libenforcer_probe.so' -d apk-libs
PROBE_SO=apk-libs/lib/arm64-v8a/libenforcer_probe.so
"$NDK_BIN/llvm-readelf" -h "$PROBE_SO" | grep -E 'Class:|Machine:'
"$NDK_BIN/llvm-readelf" -lW "$PROBE_SO" | grep LOAD
```

Expected: `ELF64` / `AArch64` (`ELF32` / `ARM` for `armeabi-v7a`) and every `LOAD` aligned to `0x4000` (16 KB), set by `-Wl,-z,max-page-size=16384`. If `armeabi-v7a` is built, run `llvm-readelf` on every `.so` in the unpacked runtime library folder too. Enable `armeabi-v7a` only when every loaded library has an `ELF32`/`ARM` slice with the expected alignment.

## 3. Install and first launch

```sh
adb install -r "$APK"
adb shell am start -n dev.enforcer.shell/.MainActivity
```

| Symptom | Check | Fix |
| --- | --- | --- |
| `INSTALL_FAILED_NO_MATCHING_ABIS` | `ro.product.cpu.abilist` | Build an ABI the device lists. Do not install an armeabi-v7a-only APK on a 64-bit-only device. |
| `INSTALL_FAILED_OLDER_SDK` | `ro.build.version.sdk` | The app needs API 26 or newer. |
| `Activity class ... does not exist` | `unzip -l "$APK"`, `dumpsys package dev.enforcer.shell` | Reinstall the latest APK. Check `.MainActivity`. |
| Blank screen or closes at once | `adb logcat -b crash -d -v threadtime` | See sections 4 and 7. |

`dumpsys package dev.enforcer.shell` must show `primaryCpuAbi=arm64-v8a` and a `nativeLibraryDir` that contains `libenforcer_probe.so`.

## 4. ABI and JNI checks

Tap **Run device + renderer probe**. Check: `nativeAbi` has `compileTimeAbi=arm64-v8a` and `pointerSizeBytes=8` (4 for armeabi-v7a); native `pageSizeBytes` equals `javaPageSizeBytes` and `adb shell getconf PAGESIZE`; `supported32BitAbis` matches `ro.product.cpu.abilist32`.

| Symptom | Check | Fix |
| --- | --- | --- |
| `UnsatisfiedLinkError: dlopen failed: library "libenforcer_probe.so" not found` | `unzip -l "$APK"`, `abilist` | Build the ABI the device lists. |
| `dlopen failed: ... is 32-bit instead of 64-bit` (or reverse) | `llvm-readelf -h` on each `.so` | Remove the mismatched ABI or use matching runtime slices. |
| `No implementation found for ... NativeProbe.abiInfo()` | Symbol check below | Java and C++ names disagree. Fix both together. |
| `ExceptionInInitializerError` caused by `UnsatisfiedLinkError` | `adb logcat -d -v threadtime` | Treat it as a library load failure. |
| Native library loads but `eglGetDisplay`/`eglInitialize` fails | Section 6 | Renderer/EGL problem, not JNI. |

Symbol check: `"$NDK_BIN/llvm-nm" -D "$PROBE_SO" | grep -E 'Java_dev_enforcer_shell_NativeProbe_(abiInfo|rendererProbe|vulkanProbe)'` must show three exported text symbols (`T`).

## 5. SAF folder picker check

Copy your own game data folder to a readable place (for example `/sdcard/Download/Enforcer`), tap **Pick game data folder (SAF)**, and read the report: `persistablePermission=granted`, `tree=content://...`, `exeFound=`, `peExeFound(MZ)=`, `dllCount=`, `totalFiles=`, `totalDirs=`, `totalBytes=`, `scanTruncated=no`, `SystemFolderPresent=yes`, `topLevel=`, `extensions:`, `magicHex:`. The state line shows `READY_FOR_RE`, `READY_FOR_BRIDGE`, or `INVALID_SET` (section 6 of `docs/DECISION.md`). The full JSON is saved as `files/logs/re-inventory.json`; see `re/TRIAGE_STEPS.md`.

- `persistablePermission=failed`: use a provider that supports persistable permissions, or copy the data to local storage. The scan still runs for this session.
- `SystemFolderPresent=no`: wrong folder. PCGamingWiki lists `<path-to-game>\System\XCom.ini` (E3). Select the parent of `System`.
- `scanTruncated=yes`: more than 5000 entries or deeper than 6 levels. Select a narrower folder.
- `totalFiles=0`: the provider returned no children. Check that another file manager can read the folder.
- `error=...` lines: note the text and collect `adb logcat -d -v threadtime | grep EnforcerShell`.
- `exeFound=false` and state `INVALID_SET`: wrong folder. Select the parent of `System`.

The scan is read-only. It does not delete, move, or copy game files.


## Explorer check (v0.3.0)

1. Pick the game data folder with SAF and wait for `state=READY_FOR_RE`.
2. Tap **Explore Map00 (fly camera only)**. First run copies `Maps/Map00.xcm` and every `Textures/*.utx` into app-private storage; the status line shows copy progress.
3. When the level appears: the status line shows `map=..., tris=..., textures=ok/total, start=1` (plus `missingPkg=` when a texture package could not be read).
4. Move with the **MOVE** pad, turn with **LOOK**, hold **FIRE** for faster movement, **JUMP** flies up, **ALT** flies down, **II** exits back to the shell.
5. If the screen stays black, check `adb logcat -s EnforcerExplorer` and the status line for `loadMap failed: ...` or `EGL init failed`.

## Play check (v0.4.0)

1. With `state=READY_FOR_RE`, tap **PLAY Map00 (retro FPS mode)**.
2. HUD line: `HP 100/100  Blaster inf  KILLS 0/20  SCORE 0  |  X-COM LAB`. If it shows `loadMap failed` or a black screen, collect `adb logcat -s EnforcerExplorer`.
3. **MOVE** walks with collision, **LOOK** aims, **FIRE** shoots, **JUMP** jumps, **ALT** restarts the level, **II** exits. Aliens (green billboards) chase and shoot purple bolts; health boxes and weapon boxes are pickups.
4. Kill all 20 aliens for `LEVEL CLEAR`. Record frame rate feel, crashes and the HUD text in `docs/RECORDS.md`.
5. Play mode is a native reimplementation over the retail map data. Sprites are placeholders, not retail meshes.
