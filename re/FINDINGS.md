# RE findings: X-COM: Enforcer (owner-supplied retail copy)

Status date: 2026-12-24. Labels follow the `craft-anything` method: Observed, Derived, Inferred, Unknown. No game file has been inspected inside this repository yet, so every file-level claim below is open until the scan in `re/TRIAGE_STEPS.md` runs on the owner's copy.

The repository does not contain, download, or bundle retail game files. The APK never reads game files except through the user-selected SAF tree, and it never writes to that tree.

## Fixed facts (public sources, see `docs/EVIDENCE.md`)

- Observed (E1, E2): X-COM: Enforcer is a closed-source Windows game (2001-04-19, Unreal Engine 1) shipped as a 32-bit x86 executable.
- Observed (E4): listed graphics APIs are Direct3D 7, DirectDraw 2 software, Glide 2, and the software renderer. OpenGL is not listed.
- Observed (E3): config is `<path-to-game>\System\XCom.ini`; saves are in `System\User.ini`.
- Observed (device, `docs/RECORDS.md`): Xiaomi 2506BPN68G, Android 17 (API 37), arm64-v8a only, page size 4096, EGL 1.5, GLES 3.2 on Mali-G925-Immortalis MC12, Vulkan loader 1.4.0 (driver not tested).

## What the app records (Observed after a scan)

`SafInventoryScanner` writes `files/logs/re-inventory.json` with: `exeFound`, `peExeFound` (first 4 bytes `4D5A`), `dllCount`, `totalFiles`, `totalDirs`, `totalBytes`, `scanTruncated`, `systemFolderPresent`, `topLevel[]`, `extensions{}`, `magicCounts{}`, `exeFiles[]`, `dllFiles[]`, and up to 200 `samples[]` (name, ext, size, magic hex, depth). Everything is metadata plus the first 4 bytes of each file. The summary is also shown on screen and mirrored to the app external files folder.

## Engine and dependency classes to confirm

- Inferred: Unreal Engine 1 games usually ship data packages with extensions such as `.u`, `.utx`, `.uax`, `.umx`, and `.int`, plus a map folder. The scan's `extensions{}` will confirm or refute this for this title. Do not assume names that the scan has not listed.
- Inferred: the executable likely links against DirectX 7 era DLLs (`ddraw`, `d3d`/`d3dim`, `dsound`, `dinput`). The `dllFiles[]` list and a PE import table tool will confirm the exact imports.
- Unknown: exact executable name, exact DLL names, whether the Glide driver (`GlideDrv`/glide2x) is present, and whether any copy protection or launcher wrapper exists.
- Unknown: the renderer-selection key in `XCom.ini`. Only viewport/window/FOV keys are sourced (E3).

## Asset container formats

- Unknown until the scan and a hex look at `.u`/`.utx` files. Unreal Engine 1 package files usually start with the package tag `C1832A9E` (little-endian `0x9E2A83C1`). Check `magicCounts{}` after the scan; a 4-byte hex value that is not `4D5A` is the first clue.
- Derived: the shell only records 4-byte magic. A format viewer belongs in the RE/viewer layer, offline on a desktop, or as a later read-only in-app viewer. The app does not parse or execute package code.

## Feasibility split

| Layer | Where it runs | Status | Notes |
| --- | --- | --- | --- |
| Native shell (launcher, SAF scanner, touch bridge, probe, crash logger) | Inside this APK | Built, v0.2.0 | No game code. Touch input goes to `InputBridge`. |
| RE inventory and viewers | Offline or read-only in-app | Inventory built; viewers not built | Viewer work needs the real `extensions{}` and `magicCounts{}` from a scan first. |
| External runtime (Box64/Wine + GL bridge) | Outside the APK (Termux/Winlator class stack) | Not built, unverified | The device is 64-bit-only, so Box86 cannot run (E9). Only Box64 with Box32 remains, and it is experimental. |

## Current verdict

Observed: the shell, scanner, touch overlay, JNI probe, and crash logger build and install as `dev.enforcer.shell` 0.2.0 for arm64-v8a. Inferred: the retail game still needs an x86 translation layer or a clean-room reimplementation; this APK proves and hosts neither. No claim is made that X-COM: Enforcer runs.

## Open questions

1. What are the real top-level folders and extensions? Resolve with a scan of the owner's copy.
2. Does the `.exe` carry the `4D5A` MZ header and which DLLs import what? Resolve with `pefile`/`objdump -p` on a desktop, outside the repo.
3. Which assets use Unreal packages? Resolve from `magicCounts{}` and a desktop hex look.
4. Does a real Vulkan driver exist on the device (PanVK family for Mali, E8)? Resolve with `vulkaninfo --summary` after Termux is installed.
5. Can Box64/Box32 plus Wine start the game at all? Resolve only by an out-of-repo experiment; record the result here.
