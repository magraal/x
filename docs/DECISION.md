# Feasibility and architecture decision

Date: 2026-12-23

Method: evidence-first record following the `craft-anything` skill (`storytold/craft-anything`, `crates/setup/src/skill.md`). The Craft Anything MCP tools were not connected in this environment, so evidence IDs (`ev_...`) were not assigned. Each claim is labeled Observed, Derived, Inferred, or Unknown. Absence of a source is not proof.

Evidence table E1-E13: [EVIDENCE.md](EVIDENCE.md). Observed run results: [RECORDS.md](RECORDS.md).

## Question

Can X-COM: Enforcer be rebuilt as a native Android app for arm64-v8a (with optional armeabi-v7a), and what can this repository deliver through Termux plus GitHub Actions without game source?

## Decision

### 1. Native recompilation of the shipped game: rejected

X-COM: Enforcer is a closed-source, 32-bit x86 Windows binary (E1, E2). No game or engine source is present in this repository, and none was verified from a public source. This repository will not fabricate engine code, reverse-engineered code, or game assets.

Derived: a source-level native ARM64 build is not possible without game or engine source. A clean-room rewrite is a separate product and is outside this scope. Inferred: static or dynamic x86-to-ARM recompilation of the shipped executable was not tested and is not planned here.

### 2. What this repository builds now

An Android shell APK with four functions:

- launcher shell: activity in `app/src/main/java/dev/enforcer/shell/MainActivity.java`; v0.2.0 adds the Kotlin components and the `androidx.documentfile` dependency listed in section 6;
- asset/SAF folder picker: `Intent.ACTION_OPEN_DOCUMENT_TREE`, persistable read permission, a bounded read-only scan (5000 entries, depth 6) that reports counts, extensions, top-level names, and whether a `System` folder exists;
- crash logger: uncaught exception handler writes `files/logs/crash-*.txt`, flushes and syncs it to disk, and logs to logcat; the app lists recent process exit reasons through `ApplicationExitInfo` on API 30 and newer; optional external link handling opens an http or https URL passed in the `enforcer_open_url` intent extra;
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
  2. Every prebuilt runtime `.so` you intend to load has an `armeabi-v7a` slice and matches the expected ELF class and machine. This includes the translation stack (Box86, armhf libraries, Wine, GL bridge), not only `libenforcer_probe.so`.

Derived: a 32-bit x86 game needs a 32-bit execution path. On a 64-bit-only Android device (`ro.product.cpu.abilist32` empty), Box86 cannot run (E9). That is a runtime limit, not a reason to add an `armeabi-v7a` slice to this arm64 shell APK. On a device with 32-bit ARM support, the APK can still be arm64-only while Termux runs a 32-bit proot userspace for Box86. The two decisions are separate.

### 5. Renderer decision

- Observed: the checked game data lists Direct3D 7, DirectDraw 2 software, Glide 2, and software renderer, and does not list OpenGL (E4). Testing GLES 2/3 in the APK is a device capability check for the translation bridge, not a game backend.
- Direct3D 7 is below DXVK's range of Direct3D 8 to 11 (E5). Plain DXVK is not a direct D3D7 path.
- D3D7 paths to test, in order of documented support:
  1. WineD3D, which maps Direct3D 1 to 11 to OpenGL under Wine (E5). On Android, OpenGL must come from a bridge such as gl4es (OpenGL to GLES) or Zink (OpenGL to Vulkan). Both are unverified for this game. gl4es with the ES2 backend has known Wine issues (E7).
  2. D7VK, a separate D3D7 fork that goes D3D7 to D3D9 to Vulkan (E5). It needs a working Vulkan driver and is unverified under Termux/Wine for this game.
  3. Glide wrappers or a software renderer, only if the chosen wrapper provides them. dgVoodoo2 is documented as a Windows tool, not a supported target under Wine (E5).
- Vulkan probes answer a prerequisite question only: does `libvulkan.so` load, and what instance version does it report? A loader can exist without a working GPU driver. Turnip applies to Adreno and PanVK applies to Mali (E8); they are Vulkan drivers, not Direct3D translators.

### 6. Shell upgrade v0.2.0: launcher, touch bridge, inventory, RE layer

- Observed (local build, 2026-12-24): the app now compiles Kotlin (`org.jetbrains.kotlin.android` 2.2.0) and uses `androidx.documentfile:documentfile:1.0.1`; `android.useAndroidX=true` is set in `gradle.properties`.
- `LauncherStateMachine.kt` holds the five states: `NO_FOLDER`, `SCANNING`, `INVALID_SET`, `READY_FOR_BRIDGE`, `READY_FOR_RE`. `INVALID_SET` means no `.exe` or no `System` folder. `READY_FOR_BRIDGE` means a valid folder. `READY_FOR_RE` means a PE `.exe` (MZ magic) and at least one DLL were found.
- `TouchControlsOverlay.kt` and `TouchLayoutStore.kt` add a toggleable virtual controller (move stick, look pad, Fire, Alt-Fire, Jump, Pause) with edit mode (drag, resize, opacity) saved in `SharedPreferences`. Events go to `InputBridge`. The default `LogInputBridge` only logs, so the overlay is not wired to any game.
- `SafInventoryScanner.kt` does a read-only `DocumentFile` scan (5000 entries, depth 6) and writes `files/logs/re-inventory.json` with `exeFound`, `peExeFound` (4-byte `4D5A`), `dllCount`, sizes, extensions, and magic hex. It never writes to the game folder.
- RE findings and the checklist live in `re/FINDINGS.md` and `re/TRIAGE_STEPS.md`. `re/FINDINGS.md` labels every file-level claim Unknown until the owner's copy is scanned. No game file has been inspected in this repository.
- The bridge boundary stays as in section 3: the APK does not run the game. The scanner and touch bridge prepare the data and input layers only.

## Build layers and change order

Keep each change inside one layer:

1. Layer 0, docs and evidence: `docs/DECISION.md`, `docs/EVIDENCE.md`, `docs/RECORDS.md`, `TRIAGE.md`, `docs/TRIAGE-RUNTIME.md`, `README.md`.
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

### Observed results (2026-12-24)

- Prediction 1: passed (Actions run 51488117697; arm64-only APK uploaded and later installed on the owner's device).
- Prediction 2: passed (`compileTimeAbi=arm64-v8a`, `pointerSizeBytes=8`, `pageSizeBytes=4096` equal to `javaPageSizeBytes`).
- Prediction 3: passed (EGL 1.5; GLES 2 and GLES 3 contexts created on a Mali-G925-Immortalis MC12; no crash).
- Prediction 4: not reported yet.
- Prediction 5: passed (one `crash-*.txt` written; process stayed alive).
- Prediction 6: passed (`supported32BitAbis=` empty; the app stays arm64-only).
- Vulkan loader loaded (`instanceVersion=1.4.0`); a working driver is not proven.
- Recent exit reason `13` is `REASON_OTHER` (E13), not a crash code.

Details: [RECORDS.md](RECORDS.md).

## Known unknowns

- Exact game executable filename and command line were not verified in the sources read.
- The renderer-selection key in `XCom.ini` was not verified. Only viewport, window, and FOV keys are sourced.
- Whether Wine, Box86/Box64, Box32, gl4es, Zink, VirGL, or D7VK can run X-COM: Enforcer on a real device was not tested.
- The owner installed and ran the APK on a Xiaomi 2506BPN68G (Android 17, API 37, arm64-v8a only, Mali-G925-Immortalis MC12). The SAF picker result and the Vulkan driver test were not reported.
- GPU driver behavior for a specific phone model is unknown until the probe and `vulkaninfo`/`glxinfo` run on that device. The Vulkan loader loaded on the reported device, but no driver test ran.
- No performance claims are made.


## 7. v0.3.0: native level explorer

Observed on the owner's retail data (2026-12-24, see `re/FINDINGS.md`): maps and textures are Unreal Engine 1 package files at package version 69; the world BSP is the largest `Model` export; textures are palettized P8 with palettes in the same `.utx` package.

Decision: implement the first playable layer as a clean-room C++ reader plus an OpenGL ES 3 renderer inside the APK (`libenforcer_explorer.so`), not as an x86 translation stack. Reasons:

- It uses only public file-format facts and data the owner supplies; it contains no game code.
- It runs natively on arm64-v8a and Mali-G925 with GLES 3.2, without Wine/Box64.
- The same reader is the base for later gameplay work: actor exports, UnrealScript bytecode, and textures are parsed from the same packages.

Scope of this layer: world BSP triangles, original textures, flat normal-based shading, a fly camera from `PlayerStart`, and the existing touch overlay as input. Not in this layer: enemies, weapons, projectiles, pickups, doors/movers, collision, audio, HUD, mission rules, or the `Enforcer.u` UnrealScript VM.

Verification: desktop parser matches a Python reference parser on 6 maps; a Python software rasterizer rendered `Map00.xcm` with original textures and showed a correct first-person view; the C++ reader reproduces the same counts and texture bytes. On-device run is not verified (no device/emulator in the build environment).

## 8. v0.4.0: native play mode (clean-room, map data only)

Goal: a play button, not just a viewer. Decision: add a third layer in the same APK — a clean-room game simulation over the map data that `ue1` already parses. It contains no game code and does not run the retail UnrealScript bytecode.

- Reader additions (`ue1.h/.cpp`): parse tagged properties of actor exports (state frame first, then `Location`, `Rotation`, `ItemName`, `prototype`, `ExtraTypes`) and the `LevelInfo` `Title` string. Actors collected: monster classes (`Sectoid`, `SnakeMan`, `Cyberdisc`, `Reaper`, `Chrysalid`, `Muton`, `ArmoredDrone`, `RepairBot`, `Basilisk`, `CyberDiscLarge`, `CyberAscidian`, `Sectopod`, `ReaperBoss`, `WingedTerror`, `Silverback`), `AlienGenerator` (prototype or first `ExtraTypes` object, location) and `ItemSpawner` (its `ItemName` object).
- Simulation (`app/src/main/cpp/play/play.h/.cpp`, no GL or Android headers): player capsule (two spheres, radius 26) moved by gravity and resolved against the world BSP triangles through a uniform grid; jump; wall sliding. Hitscan blaster (`20` damage, `0.15 s`) with infinite ammo; `ShotGun` (3 rays) and `FlameThrower` pickups change the weapon; `HealthPowerUp` adds 25 HP; other pickups add score. Enemies from the map actors and generators chase the player on the ground and fire bolts (8 damage for `Sectoid`, 12 for `SnakeMan`); player HP 100. Kill all enemies to clear the level; death restarts the level after 2.2 s; ALT restarts at any time.
- Renderer (`explorer_jni.cpp`): play mode uses the same world BSP draw plus a second GLES 3 program for alpha-tested billboards and clip-space HUD quads (crosshair, health bar, muzzle flash, damage flash, level-clear/dead tint). Enemy/pickup/bolt sprites and the HUD are generated in code (placeholder art) because retail actor meshes are not decoded yet.
- UI: **PLAY Map00 (retro FPS mode)** in `MainActivity` starts `ExplorerActivity` with `enforcer_play=true`; the existing explorer button stays as fly-camera mode. In play mode `FIRE` shoots, `JUMP` jumps, `ALT` restarts, `II` exits; the HUD line is the activity status text.
- Limits: not the retail game. Actor/weapon/enemy/mission behavior is inferred from map data; retail animation, movers, triggers, audio and mission scripting are not implemented. `Map16` player starts sit outside the parsed world geometry bounds (open question in `re/FINDINGS.md`).

Verification: desktop simulation test over retail `Map00`, `Map01`, `Map10` (settle on floor, walk, jump, line-of-sight kill, health pickup, enemy bolt damage); `Map00` ground-floor fight kills a `Sectoid` in 0.35 s of fire. Local arm64 debug build and CI build; on-device run is not verified.
