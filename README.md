# Enforcer Shell

Non-root Android host for a user-owned X-COM: Enforcer data folder. It includes a native 3D level explorer and a native retro FPS play mode over the retail maps, and it ships no game code and no game assets. Play mode is a clean-room reimplementation, not the original game logic.

The project follows the evidence-first conventions of the `craft-anything` skill from `storytold/craft-anything` (`crates/setup/src/skill.md`): claims are labeled observed, derived, inferred, or unknown, and sources are listed.

Read these first:

- [docs/DECISION.md](docs/DECISION.md): feasibility, architecture, ABI and renderer decision.
- [TRIAGE.md](TRIAGE.md) and [docs/TRIAGE-RUNTIME.md](docs/TRIAGE-RUNTIME.md): first-run checks and triage.
- [docs/RECORDS.md](docs/RECORDS.md): observed build and device results.
- [re/FINDINGS.md](re/FINDINGS.md) and [re/TRIAGE_STEPS.md](re/TRIAGE_STEPS.md): RE findings and the steps that fill them.

## What this repository builds

- `dev.enforcer.shell` (v0.4.0): a Kotlin + Java + C++ Android app with:
  - a launcher state machine (`LauncherStateMachine.kt`): `NO_FOLDER`, `SCANNING`, `INVALID_SET`, `READY_FOR_BRIDGE`, `READY_FOR_RE`;
  - a read-only SAF inventory scanner (`SafInventoryScanner.kt`, `androidx.documentfile`): counts, sizes, extensions, and 4-byte magic hex into `files/logs/re-inventory.json`;
  - a toggleable virtual controller (`TouchControlsOverlay.kt`, `TouchLayoutStore.kt`): move stick, look pad, Fire, Alt-Fire, Jump, Pause; edit mode drags, resizes, and changes opacity; layout is saved in `SharedPreferences`;
  - an `InputBridge` interface (`InputBridge.kt`) for a future native engine host or external runtime; the default `LogInputBridge` only logs;
  - a crash logger (file plus recent process exit reasons) and a native probe for ABI, page size, OpenGL ES 2/3 context, and Vulkan loader presence;
  - a native **3D level explorer** (`ExplorerActivity`, `libenforcer_explorer.so`): a clean-room Unreal Engine 1 package reader (`app/src/main/cpp/ue1/ue1.cpp`) parses the world BSP of a retail `.xcm` map and decodes its `.utx` textures (palettized P8 with palettes), and an OpenGL ES 3 renderer (`app/src/main/cpp/explorer_jni.cpp`) draws the triangles with a fly camera moved by the same touch overlay. It starts at the map's `PlayerStart`.
  - a native **play mode** (`app/src/main/cpp/play/play.cpp`, `libenforcer_explorer.so`): a small clean-room FPS over the same map data. The reader also parses the map's actors (`Sectoid`, `SnakeMan` and other monster classes, `AlienGenerator` spawn points, `ItemSpawner` items) and the `LevelInfo` title. The player walks with gravity and triangle collision, shoots a hitscan blaster (plus `ShotGun`/`FlameThrower` pickups), picks up health and score items, and fights map enemies that chase and fire bolts. HUD line: `HP`, weapon/ammo, `KILLS`, `SCORE`, map title. Enemy and item sprites are generated placeholder billboards (the retail actor meshes are not decoded yet). Enemy AI, weapon feel and mission rules are native approximations, not the retail UnrealScript logic.
- `libenforcer_probe.so`: the JNI probe built by CMake.
- `.github/workflows/android.yml`: builds the debug APK with JDK 17, Gradle 8.13, AGP 8.13.2, Kotlin 2.2.0, NDK 27.0.12077973, and CMake 3.22.1. It uploads the APK and checks the ABI slices.
- `harness/termux_probe.sh`: a Termux-side runtime probe for the translation stack and GPU properties.

## Build with GitHub Actions

```sh
gh workflow run android.yml -f abis=arm64-v8a -f allow_armeabi_v7a=false
RUN_ID=$(gh run list --workflow android.yml --limit 1 --json databaseId --jq '.[0].databaseId')
gh run watch "$RUN_ID" --exit-status
gh run download "$RUN_ID" -D artifacts
find artifacts -name app-debug.apk -print
```

The default artifact is arm64-v8a only. `armeabi-v7a` is gated. See [docs/DECISION.md](docs/DECISION.md) for the slice check that must pass before you enable it.

## Build locally

Local builds need JDK 17, Android SDK platform 36, build-tools 35.0.0, NDK 27.0.12077973, CMake 3.22.1, and Gradle 8.13.

```sh
gradle :app:assembleDebug \
  -Penforcer.abis=arm64-v8a \
  -Penforcer.allowArmeabiV7a=false \
  --stacktrace
```

## Install and run

```sh
APK=$(find artifacts -name app-debug.apk | head -n 1)
adb install -r "$APK"
adb shell am start -n dev.enforcer.shell/.MainActivity
```

Buttons: **Pick game data folder (SAF)**, **Run device + renderer probe**, **Show crash log summary**, **Write crash logger self-test**, **Toggle touch controls**, **Edit touch layout**, **Reset touch layout**, **PLAY Map00 (retro FPS mode)**, **Explore Map00 (fly camera only)**.

Play mode: pick the game folder first, wait for `state=READY_FOR_RE`, then tap **PLAY Map00 (retro FPS mode)**. The app copies `Maps/Map00.xcm` and `Textures/*.utx` from the picked SAF folder into app-private storage (once), loads the map and starts the native game. Touch controls: **MOVE** walks with collision, **LOOK** aims, **FIRE** shoots (hold for auto fire), **JUMP** jumps, **ALT** restarts the level, **II** exits. On Map00 the mission is to clear the map's aliens (placed `Sectoid`/`SnakeMan` actors plus one alien per `AlienGenerator`); the HUD line shows health, weapon/ammo, kills, score and the map title. `LEVEL CLEAR` shows when the last alien falls; tap **FIRE** to restart. Dying restarts after a short delay.

Level explorer: pick the game folder first, wait for `state=READY_FOR_RE`, then tap **Explore Map00 (fly camera only)**. The app copies `Maps/Map00.xcm` and `Textures/*.utx` from the picked SAF folder into app-private storage (once), loads the world BSP, and shows it in landscape. Touch controls: **MOVE** walks, **LOOK** turns, **FIRE** (hold) moves faster, **JUMP** flies up, **ALT** flies down, **II** exits. The overlay layout is the same one you edit in the shell.

Optional: open an external http or https link in the browser. The app does not embed any download link.

```sh
adb shell am start -n dev.enforcer.shell/.MainActivity \
  --es enforcer_open_url "https://example.com/file.zip"
```

The app writes reports and crash files to `files/logs/` inside the app sandbox, and mirrors reports to the app external files folder. Each file is flushed and synced to disk before the write returns. Use the commands in [TRIAGE.md](TRIAGE.md) to collect them.

## Scope boundary

- The vendor game source is proprietary and not in this repository.
- Level explorer and play mode: what works is the world BSP geometry with its original textures, first-person walking with collision, a blaster and enemy damage, map enemies, pickups and a simple kill-all mission on the map's actors. What is missing for a full port: the original UnrealScript actor logic, retail enemy meshes and animations, movers/doors, triggers, audio, the original HUD/weapon art, and mission flow (UnrealScript bytecode in the map packages plus native code in `Enforcer.u`/`XCom.exe`).
- Native recompilation of the shipped Windows x86 game is not a source build. The game source is not in this repository, and no game source was verified from a public source.
- The actual x86 to ARM translation stack (Termux, proot, Box86/Box64, Wine, X11, GL/Vulkan bridges) runs outside this APK. It is unverified for X-COM: Enforcer.
- Use game data you own. This repository does not include, download, or redistribute game files.
