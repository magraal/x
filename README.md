# Enforcer Shell

Non-root Android host for a user-owned X-COM: Enforcer data folder. It includes a native 3D level explorer that draws the retail maps with their original textures, and it ships no game code and no game assets. It is not yet the full game.

The project follows the evidence-first conventions of the `craft-anything` skill from `storytold/craft-anything` (`crates/setup/src/skill.md`): claims are labeled observed, derived, inferred, or unknown, and sources are listed.

Read these first:

- [docs/DECISION.md](docs/DECISION.md): feasibility, architecture, ABI and renderer decision.
- [TRIAGE.md](TRIAGE.md) and [docs/TRIAGE-RUNTIME.md](docs/TRIAGE-RUNTIME.md): first-run checks and triage.
- [docs/RECORDS.md](docs/RECORDS.md): observed build and device results.
- [re/FINDINGS.md](re/FINDINGS.md) and [re/TRIAGE_STEPS.md](re/TRIAGE_STEPS.md): RE findings and the steps that fill them.

## What this repository builds

- `dev.enforcer.shell` (v0.3.0): a Kotlin + Java + C++ Android app with:
  - a launcher state machine (`LauncherStateMachine.kt`): `NO_FOLDER`, `SCANNING`, `INVALID_SET`, `READY_FOR_BRIDGE`, `READY_FOR_RE`;
  - a read-only SAF inventory scanner (`SafInventoryScanner.kt`, `androidx.documentfile`): counts, sizes, extensions, and 4-byte magic hex into `files/logs/re-inventory.json`;
  - a toggleable virtual controller (`TouchControlsOverlay.kt`, `TouchLayoutStore.kt`): move stick, look pad, Fire, Alt-Fire, Jump, Pause; edit mode drags, resizes, and changes opacity; layout is saved in `SharedPreferences`;
  - an `InputBridge` interface (`InputBridge.kt`) for a future native engine host or external runtime; the default `LogInputBridge` only logs;
  - a crash logger (file plus recent process exit reasons) and a native probe for ABI, page size, OpenGL ES 2/3 context, and Vulkan loader presence;
  - a native **3D level explorer** (`ExplorerActivity`, `libenforcer_explorer.so`): a clean-room Unreal Engine 1 package reader (`app/src/main/cpp/ue1/ue1.cpp`) parses the world BSP of a retail `.xcm` map and decodes its `.utx` textures (palettized P8 with palettes), and an OpenGL ES 3 renderer (`app/src/main/cpp/explorer_jni.cpp`) draws the triangles with a fly camera moved by the same touch overlay. It starts at the map's `PlayerStart`. It is an interactive level viewer, not the game: there are no enemies, weapons, pickups, or mission rules.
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

Buttons: **Pick game data folder (SAF)**, **Run device + renderer probe**, **Show crash log summary**, **Write crash logger self-test**, **Toggle touch controls**, **Edit touch layout**, **Reset touch layout**, **Open 3D level explorer (Map00)**.

Level explorer: pick the game folder first, wait for `state=READY_FOR_RE`, then tap **Open 3D level explorer (Map00)**. The app copies `Maps/Map00.xcm` and `Textures/*.utx` from the picked SAF folder into app-private storage (once), loads the world BSP, and shows it in landscape. Touch controls: **MOVE** walks, **LOOK** turns, **FIRE** (hold) moves faster, **JUMP** flies up, **ALT** flies down, **II** exits. The overlay layout is the same one you edit in the shell.

Optional: open an external http or https link in the browser. The app does not embed any download link.

```sh
adb shell am start -n dev.enforcer.shell/.MainActivity \
  --es enforcer_open_url "https://example.com/file.zip"
```

The app writes reports and crash files to `files/logs/` inside the app sandbox, and mirrors reports to the app external files folder. Each file is flushed and synced to disk before the write returns. Use the commands in [TRIAGE.md](TRIAGE.md) to collect them.

## Scope boundary

- The vendor game source is proprietary and not in this repository.
- Interactive level explorer: what works is the world BSP geometry, the original textures, and first-person movement over them. What is missing for a full port: actor/AI/gameplay logic (UnrealScript bytecode in the map packages plus native code in `Enforcer.u`/`XCom.exe`), weapon and enemy simulation, collision, audio, HUD, and mission flow.
- Native recompilation of the shipped Windows x86 game is not a source build. The game source is not in this repository, and no game source was verified from a public source.
- The actual x86 to ARM translation stack (Termux, proot, Box86/Box64, Wine, X11, GL/Vulkan bridges) runs outside this APK. It is unverified for X-COM: Enforcer.
- Use game data you own. This repository does not include, download, or redistribute game files.
