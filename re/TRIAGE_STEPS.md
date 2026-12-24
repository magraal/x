# Triage steps: inspect the extracted archive and update findings

Do these in order. Steps 1 to 2 run on a desktop. Steps 3 to 6 run on the phone through the installed shell APK. Step 7 updates `re/FINDINGS.md`.

Keep retail game files out of this repository and out of the APK at every step. Work on a copy you own.

## 1. Extract and list the archive (desktop)

```sh
mkdir -p ~/enforcer-own && cd ~/enforcer-own
unzip -q /path/to/X-COM_Enforcer.zip -d game
find game -maxdepth 3 -type d | sort
find game -type f | wc -l
```

Record: the top-level folder name, the folder that holds the `.exe`, and whether a `System` folder exists (E3 expects `<path-to-game>\System\XCom.ini`).

## 2. Quick desktop inventory (desktop)

```sh
find game -type f | sed 's/.*\.//' | tr 'A-Z' 'a-z' | sort | uniq -c | sort -rn | head -30
find game -iname '*.exe' -o -iname '*.dll' | sort
```

For each `.exe` and `.dll`, inspect the PE header and imports (needs `python3` with `pefile`, or `objdump -p`):

```sh
python3 -m pip install --user pefile
python3 - <<'PY'
import glob, pefile
for path in sorted(glob.glob('game/**/*.[eE][xX][eE]', recursive=True) + glob.glob('game/**/*.[dD][lL][lL]', recursive=True)):
    try:
        pe = pefile.PE(path, fast_load=True)
        pe.parse_data_directories()
        imports = sorted({entry.dll.decode(errors='replace') for entry in getattr(pe, 'DIRECTORY_ENTRY_IMPORT', [])})
        print(path, 'machine=0x%x' % pe.FILE_HEADER.Machine, 'imports=', imports)
    except Exception as exc:
        print(path, 'error', exc)
PY
```

Record: DLL names, DirectX imports, machine type (`0x14c` = x86), and any unusual packer section names.

## 3. Copy your own game folder to the phone

Put the folder that contains `System` (the parent of `System`) under a place the SAF picker can reach, for example `/sdcard/Download/Enforcer`. Do not put it inside the app sandbox.

## 4. Scan with the shell APK

1. Open **Enforcer Shell** (`dev.enforcer.shell`).
2. Tap **Pick game data folder (SAF)** and select `/sdcard/Download/Enforcer` (the folder that contains `System`).
3. Read the on-screen report. The state line shows `state=READY_FOR_RE`, `READY_FOR_BRIDGE`, or `INVALID_SET`.

Expected report fields: `exeFound=`, `peExeFound(MZ)=`, `dllCount=`, `totalFiles=`, `scanTruncated=`, `SystemFolderPresent=`, `extensions:`, `magicHex:`.

- `INVALID_SET` with `exeFound=false`: you selected the wrong folder. Select the parent of `System`.
- `scanTruncated=yes`: the tree has more than 5000 entries or is deeper than 6 levels. Select a narrower folder.
- `magicHex` shows `4D5A=` for PE files and other 4-byte values for data files.

## 5. Pull `re-inventory.json`

```sh
adb exec-out run-as dev.enforcer.shell cat files/logs/re-inventory.json > re-inventory.json
python3 - <<'PY'
import json
d = json.load(open('re-inventory.json'))
for key in ('exeFound', 'peExeFound', 'dllCount', 'totalFiles', 'totalDirs', 'totalBytes', 'scanTruncated', 'systemFolderPresent'):
    print(key, '=', d[key])
print('topLevel =', d['topLevel'])
print('extensions =', d['extensions'])
print('magicCounts =', d['magicCounts'])
PY
```

Keep the JSON out of git if it lists file names you do not want to publish.

## 6. Touch controls and probe sanity check

1. Tap **Toggle touch controls**. Drag on **MOVE** and **LOOK**, tap **FIRE**, **ALT**, **JUMP**, **II**. Each event prints `input: ...` in the app log area.
2. Tap **Edit touch layout**. Drag a control to move it, drag the blue corner handle to resize it, double tap to change opacity. Tap **Reset touch layout** to restore defaults.
3. Tap **Run device + renderer probe** and confirm the old fields (`nativeAbi`, `nativeRenderer`, `nativeVulkan`) still appear.

## 7. Update `re/FINDINGS.md`

For each question in `re/FINDINGS.md`:

- Replace "Unknown" with the observed value and label it Observed.
- Say where the value came from (desktop command or the scan JSON field).
- If a check could not run, say so and keep the item open. Absence is not proof.

Also add any new surprise (copy protection, extra launcher, unusual archive nesting) to the open questions list.

## 8. Explorer check (v0.3.0, on the phone)

1. With the game folder selected and `state=READY_FOR_RE`, tap **Open 3D level explorer (Map00)**.
2. Wait for the texture copy (first run only) and the status line `map=Map00.xcm ... tris=6592 ... start=1`.
3. Walk with **MOVE**, turn with **LOOK**, hold **FIRE** to move faster, **JUMP**/**ALT** to change height, **II** to exit.
4. Record in `docs/RECORDS.md`: frame rate feel, any missing textures (`missingPkg=`), crashes, and the status line text.
5. If `loadMap failed`, capture `adb logcat -s EnforcerExplorer` and add the message to `re/FINDINGS.md` open questions.

## 9. Play check (v0.4.0, on the phone)

1. With the game folder selected and `state=READY_FOR_RE`, tap **PLAY Map00 (retro FPS mode)**.
2. Wait for the copy and for the HUD line: `HP 100/100  Blaster inf  KILLS 0/20  SCORE 0  |  X-COM LAB`. `KILLS x/20` = 8 placed monsters + 12 `AlienGenerator` spawn points.
3. Check: **MOVE** walks on the floor (no falling through, no wall pass), **LOOK** aims, **JUMP** jumps, **FIRE** shoots (tracer and lower-right muzzle flash), **ALT** restarts, **II** exits.
4. Walk to an alien (a green sprite). It chases you and fires purple bolts; HP drops at the top line and the screen flashes red. Kill all aliens to see `LEVEL CLEAR ... tap FIRE to restart`. Walk over a green cross to add 25 HP; walk over a weapon box to switch to `ShotGun`/`FlameThrower` with ammo.
5. Record in `docs/RECORDS.md`: frame rate feel, any missing textures (`missingPkg=`), crashes, the HUD line text, and whether `Map00` reaches `LEVEL CLEAR`.
6. Known limits: sprites are placeholder billboards, not retail meshes. `Explore Map00 (fly camera only)` must still work and **II** must exit back to the shell.
