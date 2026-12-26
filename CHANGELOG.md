# Changelog

Changes that players will notice, newest first. For v0.9.8 and earlier, see the
[GitHub releases](https://github.com/neuviemeporte/f15se2-ex/releases) and the completed
improvements in the [README](README.md#completed-improvements).

## Unreleased

### Added

- Modified game files can be used: a file that differs from the original only logs a warning.
- Blender add-on for importing and exporting the game's 3D models (`tools/f15se2_3d3_blender.py`).

### Changed

- The pilot roster is saved per user instead of in the game directory, except on DOS. Existing
  pilots carry over. See [Running](README.md#running) for the location.
- Gunfire hits whether or not the tracer is on screen. This includes enemy rounds coming from
  behind you.
- The software renderer is faster.

### Fixed

- Aircraft shot down with the gun leave a falling wreck.
- Short hit flashes are no longer over in a single frame.
- The bomb sight's range bars work when banked more than 45 degrees.
- The HUD only shows a HARM lock on radar sites that are active.
- The chase and side cameras no longer jump to the other side of the aircraft in a loop.
- Wrong angles in some directions, which affected missile warnings and enemy aim, among others.
- Leftovers from the previous mission, such as missiles, target locks and damage to buildings,
  no longer carry over into the next one.
- Missions where one of the targets has no friendly base in range.
- Starting with `--nointro` no longer overwrites a pilot.
- Damaged or incomplete game files give an error message instead of a crash.
