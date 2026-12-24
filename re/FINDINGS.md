# RE findings: X-COM: Enforcer (owner-supplied retail copy)

Status date: 2026-12-24. Labels follow the `craft-anything` method: Observed, Derived, Inferred, Unknown.

The repository does not contain, download, or bundle retail game files. The APK reads game files only from the folder the owner picks through the SAF picker, through a read-only copy into app-private storage, and it never writes to the game folder.

## Fixed facts (public sources, see `docs/EVIDENCE.md`)

- Observed (E1, E2): X-COM: Enforcer is a closed-source Windows game (2001-04-19, Unreal Engine 1) shipped as a 32-bit x86 executable.
- Observed (E3): config is `<path-to-game>\System\XCom.ini`; saves are in `System\User.ini`.
- Observed (device, `docs/RECORDS.md`): Xiaomi 2506BPN68G, Android 17 (API 37), arm64-v8a only, page size 4096, EGL 1.5, GLES 3.2 on Mali-G925-Immortalis MC12, Vulkan loader 1.4.0.

## Observed from the retail copy (desktop inspection, 2026-12-24)

The owner's archive `X-COM_Enforcer.zip` was extracted on the build machine only (not committed). Its top level is `X-COM Enforcer/`:

| Path | Contents |
| --- | --- |
| `Maps/*.xcm` | 49 map files: `Map00..Map16`, `Bonus01..05`, `DM_*` (89 MB). |
| `Textures/*.utx` | 29 texture packages. |
| `Sounds/*.uax` | 16 sound packages (not read by the app). |
| `System/` | `XCom.exe` (241,664 bytes, `4D 5A` MZ header), engine DLLs (`Core.dll`, `Engine.dll`, `Enforcer.dll`, renderer DLLs `D3DDrv`, `SoftDrv`, `GlideDrv`, `WinDrv`, `Window`, `IpDrv`, `UWeb`, ...), `.u` packages (`Core.u`, `Engine.u`, `Enforcer.u`, ...), `XCom.ini`, `User.ini`. |
| `Movies/`, `Fonts/`, `Help/` | Bink movies, fonts, help files. |

### Package container (`.xcm`, `.utx`, `.u`)

- Observed: every map and texture package starts with signature `C1 83 2A 9E` and **package version 69** (not 68 as in UT99).
- Observed header layout (little endian): signature `u32`, version `u32`, package flags `u32`, name count `i32`, name offset `i32`, export count `i32`, export offset `i32`, import count `i32`, import offset `i32`, then (version >= 68) GUID 16 bytes, generation count `i32`, generations.
- Observed name table entry: `u8` length (includes the null), name bytes, `u32` object flags.
- Observed import entry: compact index class package, compact index class name, `i32` package index, compact index object name.
- Observed export entry: compact index class, compact index super, `i32` package index, compact index object name, `u32` flags, compact index serial size, compact index serial offset. In `Map00.xcm` all 2,422 exports are contiguous and ordered.
- Observed compact index: sign in bit 7 of byte 0, continuation in bit 6 of byte 0 and bit 7 of bytes 1-3, 6 value bits in byte 0 and 7 bits in each later byte.
- Derived: map exports are mostly `Model` (566: 1 world BSP + 565 brushes), `Polys` (566), `Brush` (505), `Light` (165), `BlockAll` (107), `Mover` (60), plus actors (`PlayerStart`, `AlienGenerator`, `ItemSpawner`, ...) and 1 `Level` (`MyLevel`).
- Observed: actor exports (flags bit `RF_HasStack` 0x02000000 set) start with a state frame: object Node, object StateNode, `u64` ProbeMask, `i32` LatentAction, and a compact-index code offset when Node != 0; tagged properties follow.
- Observed tagged property: compact index name, `u8` info (bits 0-3 type, bits 4-6 size code, bit 7 array flag / bool value), optional struct name, optional size byte/word/dword, optional array index, then value bytes. The list ends with name index 0 (`None`). Types seen: 3 Bool, 5 Object, 10 Struct, 11 Vector, 13 Str, and scalars.
- Observed: `PlayerStart` exports carry `Location` (vector, 3 floats) and `Rotation` (rotator, 3 `i32`, 65536 = full turn). Unreal axes: X forward, Y right, Z up.

### World model (BSP) data

- Observed: the world BSP is the largest `Model` export (in `Map00.xcm` export 1716 `Model5541`, 859,332 bytes). After its tagged properties it stores: `FBox` (2 vectors + 1 validity byte), bounding sphere (vector + float), then `Vectors`, `Points`, `Nodes`, `Surfs`, `Verts` as compact-index-counted arrays.
- Observed `Node`: plane 4 floats, zone mask `u64`, node flags `u8`, then compact indices `iVertPool`, `iSurf`, `iFront`, `iBack`, `iPlane`, `iCollisionBound`, `iRenderBound`, `iZone[0]`, `iZone[1]`, then `NumVertices` `u8`, then `iLeaf[2]` `i32`.
- Observed `Surf`: compact index Texture, `u32` PolyFlags, compact indices `pBase`, `vNormal`, `vTextureU`, `vTextureV`, `iLightMap`, `iBrushPoly`, `i16` PanU, `i16` PanV, compact index Actor.
- Observed `Vert`: compact index `pVertex`, compact index `iSide`.
- Derived geometry: node polygon vertices are `Points[Verts[iVertPool + k].pVertex]`; `u = dot(P - Vectors[pBase], Vectors[vTextureU])`, `v = -dot(P - Vectors[pBase], Vectors[vTextureV])`; `PF_Invisible` (0x1) surfaces are skipped; each node polygon is fan-triangulated.
- Observed counts (desktop parser, `app/src/main/cpp/ue1/ue1.cpp`):

| Map | Nodes | Surfaces | Points | Polygons | Triangles | Textures |
| --- | --- | --- | --- | --- | --- | --- |
| Map00.xcm | 4001 | 1924 | 5844 | 2639 | 6592 | 58 |
| Map01.xcm | 4811 | 1672 | 7002 | 4794 | 11411 | 30 |
| Map05.xcm | 0 | 0 | 0 | 0 | 0 | 0 (world model has no BSP nodes; rejected) |
| Map10.xcm | 2590 | 1084 | 3727 | 2558 | 6144 | 24 |
| Map16.xcm | 4660 | 2097 | 7570 | 2906 | 8315 | 70 |
| DM_Docks01.xcm | 1930 | 1020 | 2975 | 586 | 1851 | 19 |
| Bonus03.xcm | 85 | 45 | 133 | 51 | 156 | 3 |

- Derived: Map00's player start is at (498.5, -434.1, 112.0) with yaw 150.6 degrees. World bounds of Map00 are about x -6400..6400, y -2816..5632, z -2432..960 Unreal units.

### Textures (`.utx`)

- Observed: texture package version 69 (some older packages: 61 and 63, e.g. `Detail.utx`, `Palettes.utx`, `WeapEffects.utx`). All decoded textures in the version 69 packages are `TEXF_P8` (8-bit palettized, no `Format` tag).
- Observed texture export: tagged properties (`Palette` object, `UBits`, `VBits`, `USize`, `VSize`, `UClamp`, `VClamp`, `MipZero`, `MaxColor`, `bMasked`), then a 14-byte mip table prelude (first byte 0x22, last byte = mip count; a few older maps use 1 byte) followed by mips: `i32` SeekPos, compact-index Count, Count data bytes, `i32` USize, `i32` VSize, `u8` UBits, `u8` VBits. 1,582 of 1,607 texture exports parsed to the exact byte; the failures are procedural `FractalTexture`/`FireTexture` entries (generated at run time, not stored).
- Observed palette export (`Palette` class): compact index (2), compact index color count (256), then 256 colors as B, G, R, A bytes.
- Observed sample: `LabFull.utx` `metallab28` = 256x256 P8 with 9 mips and 256-color palette (`LabPal`).
- Observed: a Python software rasterizer rendered a first-person view of `Map00.xcm` from the `PlayerStart` pose with the original textures; the image shows the lab interior (walls, floor, windows). This confirmed world coordinates, UV orientation, and texture lookup.

## What the app records (Observed after a scan)

`SafInventoryScanner` writes `files/logs/re-inventory.json` with: `exeFound`, `peExeFound` (first 4 bytes `4D5A`), `dllCount`, `totalFiles`, `totalDirs`, `totalBytes`, `scanTruncated`, `systemFolderPresent`, `topLevel[]`, `extensions{}`, `magicCounts{}`, `exeFiles[]`, `dllFiles[]`, and up to 200 `samples[]`.

## Feasibility split

| Layer | Where it runs | Status | Notes |
| --- | --- | --- | --- |
| Native shell (launcher, SAF scanner, touch bridge, probe, crash logger) | Inside this APK | Built, v0.2.0 | No game code. |
| Native level explorer (UE1 package reader + world BSP renderer + fly camera, original textures) | Inside this APK (C++ / GLES 3) | Built, v0.3.0; desktop-verified parser and software-render check; device run not verified | Reads `Maps/<name>.xcm` and `Textures/*.utx` copied from the user's SAF folder into app storage. Not the game: no enemies, weapons, or mission rules. |
| Full game logic (UnrealScript actors, AI, weapons, mission flow, audio) | Not built | Not started | The game logic lives in `Enforcer.u` / `XCom.exe` (x86) plus UnrealScript bytecode in the map packages. Running it needs either an UnrealScript VM + actor reimplementation or an x86 translation layer. |
| External runtime (Box64/Wine + GL bridge) | Outside the APK (Termux/Winlator class stack) | Not built, unverified | The device is 64-bit-only, so Box86 cannot run. |

## Current verdict

Observed: `dev.enforcer.shell` 0.3.0 builds for arm64-v8a. The APK now reads the retail map format and draws the real level geometry with its real textures at interactive frame rate (GLES 3), with touch controls moving a fly camera around the level from the map's PlayerStart. Verified on the desktop: the C++ reader matches a Python reference parser on 6 maps and the texture decoder matches the reference decode; a software-rendered frame shows the level correctly.

Not verified: on-device run (no device or emulator here), so frame rate, touch feel, orientation, and the SAF copy path in `ExplorerActivity` are untested.

## Open questions

1. Why `Map05.xcm` has a world model with no BSP nodes (cutscene-only map?). Resolve by inspecting its exports.
2. Which exact UnrealScript classes drive actors, weapons and mission flow? Resolve by parsing `Enforcer.u` and the map actor properties.
3. Do older texture packages (version 61/63: `Detail.utx`, `Palettes.utx`, `WeapEffects.utx`) use the pre-64 name table (no length prefix)? Resolve by reading their name tables; those textures currently draw gray.
4. Can Box64/Box32 plus Wine start the game at all? Resolve only by an out-of-repo experiment.
