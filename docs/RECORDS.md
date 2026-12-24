# Observed results

Recorded on 2026-12-24. Labels follow the `craft-anything` method: observed, derived, inferred, unknown.

## 9. Local build and CI record

Toolchain: Temurin JDK 17.0.21.1+2, Gradle 8.13, AGP 8.13.2, Android platform 36, build-tools 35.0.0, NDK 27.0.12077973, CMake 3.22.1.

- `gradle :app:assembleDebug -Penforcer.abis=arm64-v8a -Penforcer.allowArmeabiV7a=false` finished with `BUILD SUCCESSFUL`.
- The APK contains `classes.dex`, `classes2.dex`, and only `lib/arm64-v8a/libenforcer_probe.so`.
- `aapt2 dump badging` shows package `dev.enforcer.shell`, versionName `0.1.0`, compileSdk 36, targetSdk 36, launchable activity `dev.enforcer.shell.MainActivity`, native-code `arm64-v8a`.
- `llvm-readelf` shows `ELF64` / `AArch64` with all `LOAD` segments aligned to `0x4000`.
- `llvm-nm -D` shows the exported symbols `Java_dev_enforcer_shell_NativeProbe_abiInfo`, `_rendererProbe`, `_vulkanProbe`; the DEX shows the matching native methods.
- `-Penforcer.abis=arm64-v8a,armeabi-v7a` without `-Penforcer.allowArmeabiV7a=true` failed with `armeabi-v7a is gated`.
- `-Penforcer.abis=x86_64` failed with `arm64-v8a is required`.
- With `-Penforcer.allowArmeabiV7a=true`, both slices built; the `armeabi-v7a` library shows `ELF32` / `ARM` with `0x4000` alignment.
- The workflow slice-check script passed for the arm64-only APK and failed as expected on a mismatch.
- A first local build failed on `app/build.gradle.kts` because `arguments.addAll(...)` and `cppFlags.addAll(...)` resolved to the wrong Kotlin DSL overload; the file now uses single-value `add(...)` calls.
- GitHub Actions run 51488117697 on commit `d704c3f` passed and uploaded the arm64-only APK artifact.

## 10. Device probe record

Source: report text from the owner's device. APK: default arm64-v8a build.

Device facts (observed from the app report):

- Device: Xiaomi 2506BPN68G. Android release 17, API 37.
- `supportedAbis=arm64-v8a`, `supported32BitAbis=` (empty), `supported64BitAbis=arm64-v8a`.
- `javaPageSizeBytes=4096`, native `pageSizeBytes=4096` (not 16 KB).
- `nativeAbi compileTimeAbi=arm64-v8a`, `pointerSizeBytes=8`.

Renderer facts:

- `nativeRenderer`: `EGL version=1.5`; GLES 2 and GLES 3 contexts created.
- `GL_VENDOR=ARM`, `GL_RENDERER=Mali-G925-Immortalis MC12`, `GL_VERSION=OpenGL ES 3.2 ...`.
- `nativeVulkan`: Vulkan loader loadable, `instanceVersion=1.4.0`. Loader only; no driver test ran.

Other observations:

- `translationApps`: `com.termux`, `com.termux.x11`, `com.termux.api`, `com.winlator` are not installed.
- `recentExitInfo`: `reason=13`, which is `ApplicationExitInfo.REASON_OTHER` (system kill for other reasons), not a crash code. No Java crash (4) or native crash (5) code is listed.
- The crash logger self-test wrote `crash-20261224-051859-519.txt` and the process stayed alive.
- Probe report, crash summary, and self-test summary were written to the internal and external log directories.

Derived conclusions for this device:

- The device is 64-bit-only for apps. Do not build or install an `armeabi-v7a` shell. Box86 cannot run here (E9). Only Box64 with Box32 remains, and it is experimental.
- Page size is 4 KB. The 16 KB link alignment is still safe here.
- GLES 2 and GLES 3 are available, so a GLES bridge has a base to target. This does not choose a game renderer path.
- The GPU is Arm Mali, so PanVK is the Mesa Vulkan driver family (E8). The loader loads, but a working driver is not proven. Run `vulkaninfo --summary` after Termux is installed.

Not yet observed: SAF folder picker scan (TRIAGE.md section 5), `adb` package fields, a working Vulkan driver (`vulkaninfo`), Termux probe output (`harness/termux_probe.sh`), and any game launch.

## 11. v0.4.0 play mode record (desktop only)

Date: 2026-12-24. Source: local build environment and desktop test binaries (retail data in /tmp only, not committed).

- Local build: `gradle :app:assembleDebug -Penforcer.abis=arm64-v8a -Penforcer.allowArmeabiV7a=false --no-daemon` finished with `BUILD SUCCESSFUL`. APK: `app-debug.apk` (about 1.32 MB), versionName `0.4.0` (versionCode 4), contains `classes.dex`, `classes2.dex`, `classes3.dex`, `lib/arm64-v8a/libenforcer_explorer.so` and `lib/arm64-v8a/libenforcer_probe.so`.
- `llvm-nm -D` on `libenforcer_explorer.so` lists `Java_dev_enforcer_shell_ExplorerNative_nativeOpenLevel`, `_nativeSetPlayMode`, `_nativeStatus`.
- Native compile warnings: none after removing an unused constant.
- Desktop simulation test (`play.cpp` + `ue1.cpp`, g++ `-O2 -Wall -Wextra`), retail `Map00`, `Map01`, `Map10`:
  - `Map00`: title `X-COM LAB`; actors 33 (8 monsters, 12 generators, 13 items) -> 20 enemies, 13 pickups; player settles at floor z=0.00, grounded; walks 305 units/s; jump rises 118 units and lands; health pickup raises HP 50 -> 75; ground-floor fight kills a `Sectoid` in 0.35 s of blaster fire.
  - `Map01`: title `KANYON KAOS`; 21 generators, 16 items; player settles on floor z=-1024; walks 430 units/s; jump works; line-of-sight kill of a `SnakeMan` in 0.68 s; enemy bolt hits the player (HP 100 -> 92).
  - `Map10`: title `City Street Cleanup`; 0 enemies, 5 pickups; player settles on floor z=-944; walk and jump work.
  - `Map16`: 11 `PlayerStart` actors have no floor below them in the parsed world model; not play-tested (open question 5 in `re/FINDINGS.md`).
- Not observed: on-device run of play mode (no device or emulator here): GLES sprite/HUD rendering, frame rate, touch feel, orientation, and the SAF copy path in play mode.
