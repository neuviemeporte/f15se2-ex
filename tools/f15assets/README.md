# F-15 SE II Asset Tools

Developer and customizer tools for converting original F-15 Strike Eagle II assets into modern, editable files.
The overlapping MicroProse formats used by F-117A are partially supported too,
including external `.PAL` palettes for `PIC` images.

Edited images and world data can be converted back into game files, which work in this port and are in the original format for the DOS game. For 3D models, use the Blender add-on (`tools/f15se2_3d3_blender.py`) instead. Fonts and sounds are export only.

## Source and output layout

Typical source assets:

```text
/home/xor/games/f15
```

Recommended output folder:

```text
converted_assets_all
```

## Commands

`f15assets` is in the same folder as the game, both in the release packages and in the `build`
folder. It is not made for DOS. Run it with `--help` for all options.

## Convert all game assets

```bash
f15assets convert-all /home/xor/games/f15 converted_assets_all
```

This produces:

- `*.png` for all supported `PIC`/`SPR` image assets.
- `*.json` sidecars for decoded assets.
- `*.3D3.glb` model files for Blender and other glTF tools.
- `fonts/font_<id>.bdf`, `fonts/font_<id>.png`, and `fonts/font_<id>.json`.
- `sounds/f15dgtl_raw.wav`, driver-backed `sounds/voice_cue_*.wav`, and sound metadata JSON.

Use a different source path if your original DOS game files are not in
`/home/xor/games/f15`.

For F-117A CD assets, use the F-117A game folder as the source:

```bash
f15assets convert-tree /home/xor/games/F117A/F117.CD converted_f117_assets
```

Optional flags:

- Add `--pretty` for pretty-printed JSON.
- Use `convert-tree` directly if you need recursive input or non-default model output.
- Use `export-sounds` directly if you need a non-default sample rate.

Convert a whole asset tree:

```bash
f15assets convert-tree /home/xor/games/f15 converted_assets_all
```

Decode one asset:

```bash
f15assets decode /home/xor/games/f15/VN.WLD converted_assets_all/VN.WLD.json
```

## Convert edited files back

```bash
f15assets encode TITLE16.png /home/xor/games/f15/TITLE16.PIC
f15assets encode VN.WLD.json /home/xor/games/f15/VN.WLD
```

The output is overwritten, so keep a copy of the original game files.

Images (`PIC`, `SPR`):

- The PNG must be 320x200 and indexed, with the same colors at the same palette indexes as the
  exported one. Anything else is refused, because the game only gets the indexes. Many editors
  reorder or drop colors unless told not to.
- F-117A images need `--sidecar` with the JSON of the exported original, for its palette.
- `TITLE640.PIC` and `1.PIC`..`4.PIC` cannot be written.

World data (`WLD`, `3DT`, `3DG`), from JSON:

- Edits the game would refuse to load are reported with the field that is wrong.
- Mission generation would search forever in a world without free terrain cells or suitable
  targets, so those are refused too. Checking for targets takes all three files of the theater:
  the other two are read from the output folder, and there is a warning if they are not there.
- The preset Desert Storm missions look for targets at fixed places. These are not checked, so
  try those missions after editing `JP`.
- Names can be edited in `name_strings`; `name_table` is only used when they are unchanged.
- `ground_unit_count` and `world_object_count` divide the world objects: first the ground units
  and targets, then from `world_object_count` on the bases. The map editor does not change them
  (or `waypointIdx`) when it adds or deletes an object, so correct them by hand.

Export fonts:

```bash
f15assets export-fonts converted_assets_all/fonts
```

Export digitized sounds and driver sidecars:

```bash
f15assets --pretty export-sounds /home/xor/games/f15 converted_assets_all/sounds --sample-rate 7850
```

## Converted formats

| Original | Modern output | Notes |
| --- | --- | --- |
| `*.PIC`, `*.SPR` | indexed PNG + JSON sidecar | PNG keeps palette-based pixels; sidecar keeps original decode metadata and source bytes. |
| F-117A `*.PIC` + `*.PAL` | indexed PNG + JSON sidecar | Same-stem `.PAL` is used first; known aliases handle files such as `256LEFT.PIC` using `FLIGHT.PAL` and `CLIMBIN.PIC` using `ADV.PAL`; otherwise `PALETTES.PAL` chunk 0 is used as an F-117A fallback. |
| `TITLE640.PIC` | `640x350` PNG + sidecar | Stored as alternating left/right rows by the original 640-mode loader. |
| `1.PIC`..`4.PIC` | VGA-style PNG + sidecar | Demo-only images use a different byte-indexed loader path. |
| `*.3D3` | `.glb` + JSON sidecar | Blender-friendly model export. JSON keeps shape ids, offsets, raw chunks, and metadata. |
| `*.3DT` | JSON sidecar | Terrain object placement tables. |
| `*.3DG` | JSON sidecar | Terrain grid lookup data. |
| `*.WLD` | JSON sidecar | Theater/world objects, terrain grid, mission object type table, flight-unit templates, and names. |
| fonts | BDF + PNG + JSON | Uses Unicode codepoints while preserving original CP437 source bytes. |
| `F15DGTL.BIN` | raw WAV + cue WAVs + JSON | Unsigned 8-bit mono PCM at 7850 Hz by default. |
| sound drivers | JSON sidecars | Driver executables are preserved for reverse-engineering metadata. |

## 3D model customization

`3D3` assets are exported to glTF binary (`.glb`) for Blender and other modern tools.

Important constraints:

- Shape ids must remain stable. Do not compact or renumber shapes if the game will use the edited asset as a replacement.
- Some original shapes are intentionally 2D or single-sided. The exporter keeps one-sided planes instead of fabricating backfaces, because duplicated reverse faces can create z-fighting.
- Some theater model slots are non-renderable placeholders. They are skipped in GLB nodes but preserved in sidecar metadata.
- Shape names are not embedded in `.3D3`; names are derived from matching `.WLD` object labels where possible.
- For runtime replacement, use both `.glb` and the `.3D3.json` sidecar. GLB alone is not enough to preserve game-specific ids and flags.

## World and mission editing

Open the standalone map editor:

```text
tools/f15assets/map_editor.html
```

Use it to load exported `*.WLD.json` files. It supports:

- viewing the 16x16 terrain grid;
- viewing, selecting, dragging, duplicating, and deleting world objects;
- editing raw object fields such as `x_coord`, `y_coord`, `unitRef`, `unitType`, `targetFlags`, `occupantType`, `patrolCount`, and `objectIdx`;
- derived labels for base candidates, target candidates, ground units, disabled objects, and waypoint/reference points;
- linked flight-unit summaries via `waypointIdx`;
- exporting edited JSON.

Primary and secondary mission targets are not fixed fields in `.WLD`. The start-module mission generator chooses them dynamically from world objects, `mission_object_type_table`, terrain constraints, and `targetFlags`.

Proven `.WLD` table names:

```text
terrain_target_ids.land/water       first two bytes; copied to groundWreckageObjectShape/waterWreckShape
shape_target_category_table         copied to g_shapeTargetCategory and used by weapon/target compatibility
kill_tally_or_unit_flags            read into worldUnitFlags, which START, EGAME and END share
mission_object_type_table           used by START mission generation against missionTable[].tensionMask
```

Known useful `targetFlags` bits:

```text
0x001  mission/placeable candidate
0x008  random removable unit
0x080  destroyed/inactive marker in runtime tables
0x100  airbase
0x200  large/runway/carrier-like target handling
0x400  waypoint/no intercept behavior
0x800  disabled
0x1000 enemy-counted runtime target flag
```

The `.WLD` format does not expose a simple universal friend/enemy enum. Some runtime flags imply combat behavior, but faction semantics are partly generated at mission load from `targetFlags`, `flight_units[].flags`, generated target slots, and runtime object placement.

## Sound cues

`F15DGTL.BIN` is exported as one raw WAV plus driver-backed cue WAVs recovered from ASOUND.

ASOUND cue ranges are inclusive in the driver:

```text
audio_playSample(0): 0x0000..0x31F3
audio_playSample(4): 0x31F4..0x4796
audio_playSample(2), variant 0: 0x4797..0x5C92
audio_playSample(2), variant 1: 0x5C93..0x6A1A
audio_playSample(2), variant 2: 0x6A1B..0x7D9D
```

`voiceCueThresholds` in the game code are availability checks before playback, not the full cue split table.

The sample rate defaults to `7850` Hz. This comes from recovered driver timer behavior in the 8 kHz range, not from a WAV header in the original asset.

## Runtime replacement recommendation

For future game loading, prefer a manifest-like approach:

```json
{
  "VN.WLD": { "world": "VN.WLD.json" },
  "VN.3D3": { "geometry": "VN.3D3.glb", "metadata": "VN.3D3.json" },
  "TITLE640.PIC": { "image": "TITLE640.png", "metadata": "TITLE640.json" },
  "F15DGTL.BIN": { "sounds": "sounds/f15dgtl_raw.json" }
}
```

Do not rely on PNG, GLB, or WAV alone for game replacement. The sidecar JSON carries ids, flags, palette metadata, original offsets, and unresolved bytes that the runtime may need.

## Source code

The tool is C++ and is built along with the game (CMake target `f15assets`):

```text
cli.cpp       commands and options
pic.cpp       PIC/SPR images
world.cpp     WLD, 3DT and 3DG
checks.cpp    what the game accepts in edited world data
model3d.cpp   3D3 models to glTF
fonts.cpp     fonts to BDF and PNG
sounds.cpp    digitized sounds to WAV
io.cpp        files, base64 and text encoding
json.cpp      JSON values
```

The tests are `tests/asset_tools_behavior_tests.cpp`, and `tests/asset_tools_game_files_tests.cpp` for the original game files. The latter reads them from `F15SE2_DIR`, or else from the build folder, and is skipped without them.
