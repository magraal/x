# Feasibility and architecture decision

Date: 2026-12-23

Method: evidence-first record following the `craft-anything` skill (`storytold/craft-anything`, `crates/setup/src/skill.md`). The Craft Anything MCP tools were not connected in this environment, so evidence IDs (`ev_...`) were not assigned. Each claim is labeled Observed, Derived, Inferred, or Unknown. Absence of a source is not proof.

## Question

Can X-COM: Enforcer be rebuilt as a native Android app for arm64-v8a (with optional armeabi-v7a), and what can this repository deliver through Termux plus GitHub Actions without game source?

## Evidence

| ID | Claim | Label | Source |
| --- | --- | --- | --- |
| E1 | X-COM: Enforcer is a Windows game released 2001-04-19 and uses Unreal Engine 1. | Observed | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/X-COM:_Enforcer), [Wikipedia](https://en.wikipedia.org/wiki/X-COM:_Enforcer) |
| E2 | The shipped game is a 32-bit Windows executable. | Observed | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/X-COM:_Enforcer), API table: Executable 32-bit |
| E3 | Game config is in `<path-to-game>\System\XCom.ini`; save data is in `<path-to-game>\System\User.ini`. Sourced keys include `FullscreenViewportX`, `FullscreenViewportY`, `WindowedViewportX`, `WindowedViewportY`, `StartupFullscreen`, and the section `[WinDrv.WindowsClient]`. | Observed | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/X-COM:_Enforcer) |
| E4 | Graphics APIs listed are Direct3D 7, DirectDraw 2 (software renderer), Glide 2, and the software renderer. OpenGL is not listed in the checked source. | Observed | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/X-COM:_Enforcer), API table |
| E5 | DXVK covers Direct3D 8, 9, 10, and 11 only. For older than Direct3D 8, the documented alternative is dgVoodoo2 on Windows. WineD3D covers Direct3D 1 to 11 under Wine. D7VK is a separate DXVK fork for Direct3D 3/5/6/7 that goes through a Direct3D 9 backend. | Observed | [DXVK FAQ](http://dxvk.dev/faq), [DXVK alternatives](https://dxvk.dev/vs), [DXVK README](https://github.com/doitsujin/dxvk), [Wikipedia DXVK](https://en.wikipedia.org/wiki/DXVK) |
| E6 | WineD3D maps Direct3D to OpenGL. gl4es maps OpenGL up to 2.1 to OpenGL ES 2.0/1.1. | Observed | [gl4es issue 506](https://github.com/ptitSeb/gl4es/issues/506), [gl4es usage](https://ptitseb.github.io/gl4es/USAGE.html), [Box86 README](https://github.com/ptitSeb/box86) |
| E7 | gl4es with the ES2 backend has known issues with Wine, and the gl4es owner says gl4es does not support Wine. Treat that path as unverified. | Observed | [Box86 README](https://github.com/ptitSeb/box86), [gl4es issue 488](https://github.com/ptitSeb/gl4es/issues/488) |
| E8 | Turnip is a Mesa Vulkan driver for Qualcomm Adreno GPUs. PanVK is the Mesa Vulkan driver for Arm Mali GPUs, with Bifrost and later support in the Mesa documentation. | Observed | [Mesa Freedreno](https://docs.mesa3d.org/drivers/freedreno.html), [Mesa Panfrost](https://docs.mesa3d.org/drivers/panfrost.html), [Collabora Turnip article](https://www.collabora.com/news-and-blog/news-and-events/mesa-on-android-how-we-brought-turnip,-skiavk,-and-cuttlefish-to-ci.html) |
| E9 | Box86 runs 32-bit x86 Linux code and needs a 32-bit ARM subsystem; it is not usable on 64-bit-only systems. Box64 runs x86_64 and has an optional Box32 build for 32-bit x86 on 64-bit hosts. | Observed | [Box86 README](https://github.com/ptitSeb/box86), [Box64 issue 1891](https://github.com/ptitSeb/box64/issues/1891), [Box64 issue 196](https://github.com/ptitSeb/box64/issues/196), [Box64 COMPILE.md](https://github.com/ptitSeb/box64/blob/main/docs/COMPILE.md), [box86.org 2024 post](https://box86.org/2024/12/new-version-of-box64-v0-3-2-and-box86-v0-3-8) |
| E10 | Non-root Android can run Windows x86 software through Termux plus proot, Box86/Box64, Wine, Termux:X11, and Mesa components in community projects. This does not prove X-COM: Enforcer works. | Observed | [Ivon blog](https://ivonblog.com/en-us/posts/termux-proot-box86-box64/), [mobox](https://github.com/olegos2/mobox), [Winlator](https://github.com/brunodev85/winlator), [Termux:X11](https://github.com/termux/termux-x11) |
| E11 | AGP 8.13.2 requires Gradle 8.13 and JDK 17, supports up to API 36.1, and defaults to build-tools 35.0.0 and NDK 27.0.12077973. | Observed | [AGP 8.13 release notes](https://developer.android.com/build/releases/past-releases/agp-8-13-0-release-notes), [AGP and Gradle table](https://developer.android.com/build/releases/about-agp) |
| E12 | Android reports ABI support through `Build.SUPPORTED_ABIS`, `SUPPORTED_32_BIT_ABIS`, and `SUPPORTED_64_BIT_ABIS`, and system properties `ro.product.cpu.abilist`, `abilist32`, and `abilist64`. A 64-bit CPU does not prove 32-bit app or userspace support. | Observed | [Android Build reference](https://developer.android.com/reference/android/os/Build), [Android NDK ABI guide](https://developer.android.com/ndk/guides/abis) |

## Decision

### 1. Native recompilation of the shipped game: rejected

X-COM: Enforcer is a closed-source, 32-bit x86 Windows binary (E1, E2). No game or engine source is present in this repository, and none was verified from a public source. This repository will not fabricate engine code, reverse-engineered code, or game assets.

Derived: a source-level native ARM64 build is not possible without game or engine source. A clean-room rewrite is a separate product and is outside this scope. Inferred: static or dynamic x86-to-ARM recompilation of the shipped executable was not tested and is not planned here.

### 2. What this repository builds now

An Android shell APK with four functions:

- launcher shell: Java activity in `app/src/main/java/dev/enforcer/shell/MainActivity.java`, no AndroidX or Kotlin dependencies;
- asset/SAF folder picker: `Intent.ACTION_OPEN_DOCUMENT_TREE`, persistable read permission, a bounded scan (5000 entries, depth 6) that reports counts, extensions, top-level names, and whether a `System` folder exists;
- crash logger: uncaught exception handler writes `files/logs/crash-*.txt`, flushes and syncs it to disk, and logs to logcat; the app also lists recent process exit reasons through `ApplicationExitInfo` on API 30 and newer; optional external link handling opens an http or https URL that is passed in the `enforcer_open_url` intent extra;
- translation/runtime test harness:
  - `libenforcer_probe.so`: returns compile-time ABI, pointer size, page size, EGL version, GLES 2 and GLES 3 context creation plus GL strings, and Vulkan loader presence/version. It does not run the game.
  - `harness/termux_probe.sh`: reports Termux/Android properties, ABI lists, page size, tools, device nodes, and optional `vulkaninfo`/`glxinfo` output.

### 3. What runs the game: outside the APK

The game execution path stays outside this APK and is unverified for X-COM: Enforcer:

- Candidate path A: Termux:X11 plus proot with a 32-bit ARM userspace, Box86, 32-bit Wine, and a GL/GLES bridge.
- Candidate path B: on 64-bit-only devices, Box64 with Box32 plus 64-bit Wine. Box32 is newer work (E9), so treat it as experimental.
- The APK does not bundle, launch, or redistribute Wine, Box86/Box64, Mesa, or game files. An ordinary Android app cannot assume it can execute another app's files or binaries from shared storage.

### 4. ABI decision

- Default APK and CI target: `arm64-v8a` only.
- `armeabi-v7a` is optional and gated behind `-Penforcer.allowArmeabiV7a=true`.
- Add `armeabi-v7a` only when both conditions hold:
  1. The device reports `armeabi-v7a` in `ro.product.cpu.abilist32`.
  2. Every prebuilt runtime `.so` you intend to load has an `armeabi-v7a` slice and matches the expected ELF class and machine. This includes the game translation stack (Box86, armhf libraries, Wine and GL bridge), not only `libenforcer_probe.so`.

Derived: a 32-bit x86 game needs a 32-bit execution path. On a 64-bit-only Android device (`ro.product.cpu.abilist32` empty), Box86 cannot run (E9). That is a runtime limit, not a reason to add an `armeabi-v7a` slice to this arm64 shell APK. On a device with 32-bit ARM support, the APK can still be arm64-only while Termux runs a 32-bit proot userspace for Box86. The two decisions are separate.

### 5. Renderer decision

- Observed: the checked game data lists Direct3D 7, DirectDraw 2 software, Glide 2, and software renderer, and does not list OpenGL (E4). Testing GLES 2/3 in the APK is a device capability check for the translation bridge, not a game backend.
- Direct3D 7 is below DXVK's range of Direct3D 8 to 11 (E5). Plain DXVK is not a direct D3D7 path.
- D3D7 paths to test, in order of documented support:
  1. WineD3D, which maps Direct3D 1 to 11 to OpenGL under Wine (E5). On Android, OpenGL must come from a bridge such as gl4es (OpenGL to GLES) or Zink (OpenGL to Vulkan). Both are unverified for this game. gl4es with the ES2 backend has known Wine issues (E7).
  2. D7VK, a separate D3D7 fork that goes D3D7 to D3D9 to Vulkan (E5). It needs a working Vulkan driver and is unverified under Termux/Wine for this game.
  3. Glide wrappers or a software renderer, only if the chosen wrapper provides them. dgVoodoo2 is documented as a Windows tool, not a supported target under Wine (E5), so do not plan around it for Termux unless a separate experiment proves it.
- Vulkan probes answer a prerequisite question only: does `libvulkan.so` load, and what instance version does it report? A loader can exist without a working GPU driver. Turnip applies to Adreno and PanVK applies to Mali (E8); they are Vulkan drivers, not Direct3D translators.

## Build layers and change order

Keep each change inside one layer:

1. Layer 0, docs and evidence: `docs/DECISION.md`, `TRIAGE.md`, `README.md`.
2. Layer 1, Android shell: `AndroidManifest.xml`, `MainActivity.java`, `strings.xml`.
3. Layer 2, native probe: `NativeProbe.java`, `CMakeLists.txt`, `enforcer_probe.cpp`.
4. Layer 3, CI and Gradle: `settings.gradle.kts`, `build.gradle.kts`, `gradle.properties`, `app/build.gradle.kts`, `.github/workflows/android.yml`.
5. Layer 4, runtime harness: `harness/termux_probe.sh`.

## Predictions to verify on first run

These predictions follow the "predict, then verify" rule. Record which fail.

1. GitHub Actions run with `abis=arm64-v8a` and `allow_armeabi_v7a=false` produces `app-debug.apk` containing only `lib/arm64-v8a/libenforcer_probe.so`.
2. On an arm64 Android 8.0 or newer device, the app installs and launches, and the probe prints `compileTimeAbi=arm64-v8a` and a `pageSizeBytes` value equal to `adb shell getconf PAGESIZE`.
3. The probe prints an EGL version and either creates or reports a specific EGL error for each GLES context. It does not crash the app.
4. The SAF picker returns a report with `files=`, `dirs=`, `SystemFolderPresent=`, and extension counts. It does not copy or modify game data.
5. The crash logger self-test writes one `crash-*.txt` file and the process stays alive.
6. On a 64-bit-only device, `supported32BitAbis=` is empty, and the app must not be switched to an armeabi-v7a-only build.

## Known unknowns

- Exact game executable filename and command line were not verified in the sources read.
- The renderer-selection key in `XCom.ini` was not verified. Only viewport, window, and FOV keys are sourced.
- Whether Wine, Box86/Box64, Box32, gl4es, Zink, VirGL, or D7VK can run X-COM: Enforcer on a real device was not tested.
- The APK was built locally on Linux with JDK 17, Android SDK, NDK, and Gradle 8.13 (see TRIAGE.md section 9). It was not installed or run on a device or emulator here.
- GPU driver behavior for a specific phone model is unknown until the probe and `vulkaninfo`/`glxinfo` run on that device.
- No performance claims are made.
