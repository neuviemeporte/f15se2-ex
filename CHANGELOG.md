# Changelog

Changes that players will notice, newest first. The first release, v0.9.0, lists what changed from
the original DOS game (v451.03). Downloads are on the
[GitHub releases](https://github.com/neuviemeporte/f15se2-ex/releases) page.

## Unreleased

### Added

- Modified game files can be used: a file that differs from the original only logs a warning.
- Blender add-on for importing and exporting the game's 3D models (`tools/f15se2_3d3_blender.py`).
- `f15assets`, a command line tool next to the game that converts the game files to editable files,
  and edited PNG images and world data back. See [its README](tools/f15assets/README.md).

### Changed

- The pilot roster is saved per user instead of in the game directory, except on DOS. Existing
  pilots carry over. See [Running](README.md#running) for the location.
- Gunfire hits whether or not the tracer is on screen. This includes enemy rounds coming from
  behind you.
- The software renderer is faster.

### Fixed

- Aircraft shot down with the gun leave a falling wreck.
- Flights no longer open with an empty frame and the camera gliding to the aircraft.
- A missile no longer flashes up in front of the cockpit for a moment when fired.
- Short hit flashes are no longer over in a single frame.
- The bomb sight's range bars work when banked more than 45 degrees.
- The HUD only shows a HARM lock on radar sites that are active.
- The chase and side cameras no longer jump to the other side of the aircraft in a loop.
- The aircraft no longer flips or loses its attitude when pointing almost straight up or down.
- Wrong angles in some directions, which affected missile warnings and enemy aim, among others.
- The bearing (`BRG`) on the target screen no longer gets stuck on one value.
- With the software renderer, models that reach behind the camera no longer lose parts of their
  faces or get stray horizontal lines.
- With the software renderer, buildings and other models follow the detail setting: simpler ones up
  close at low detail, and always the finest ones at the highest.
- Leftovers from the previous mission, such as missiles, target locks and damage to buildings,
  no longer carry over into the next one.
- Pictures in the debriefing and the menus no longer go missing from the fourth mission in a row.
- Missions where one of the targets has no friendly base in range.
- Starting with `--nointro` no longer overwrites a pilot.
- Damaged or incomplete game files give an error message instead of a crash.
- Mountains that could be flown through are solid.
- All bombs, not just free-fall ones, count a near miss on the target that was locked when they were
  dropped.
- Firing with four weapons in flight, or releasing a decoy with three out, no longer wastes one.
- The explosion of an aircraft shot down with the gun lasts as long as it should.
- Dying in an ejection is reported as "Bailed & Died" in the debriefing instead of "Crashed".
- The debriefing no longer mixes up friendly and enemy targets when scoring what was destroyed.
- POW camps are no longer picked as targets to destroy or photograph.
- The descriptions of the "Bridges to Nowhere" and "Republican Guards" missions were swapped.
- Aircraft landing at an airbase no longer come in at the height of a carrier deck, or the other way
  around.
- Below the highest detail level, distant terrain to the sides is no longer missing.
- Objects too far away to be seen are no longer drawn in the wrong place.
- The aiming reticle no longer covers the cockpit when it is at the bottom of the view.

## v0.9.8 - 2026-10-21

### Added

- Ready-to-run downloads for Linux (AppImage and `.tar.gz`), Windows and macOS.
- DOS version for 386 and up. It plays music and effects on the sound card's own FM chip, supports
  a joystick, and fits on a 1.44 MB floppy. See [docs/dos.md](docs/dos.md).
- Experimental VR in flight on Linux, with `F12` to recenter the view. It has to be built from
  source; see [docs/vr.md](docs/vr.md).
- `--verbose` option for detailed logging. On DOS the log is written to `F15.LOG`.

### Changed

- Frames are paced evenly when vsync isn't available.

## v0.9.7 - 2026-09-10

### Changed

- The software renderer is faster.

### Fixed

- Cameras that track a target no longer turn upside down.
- A new mission no longer starts with the "Nice landing" call or the "Weapons replenished" message
  from the previous one, or with its accelerated time or autopilot still on.
- The second fire button or trigger works as cancel in the briefing menus.
- Garbled text on Windows.
- Wrong aircraft attitude on some ARM devices.

## v0.9.6 - 2026-07-23

### Fixed

- Mountains are solid again with the OpenGL renderer, instead of letting you fly through them.
- The debriefing shows the full name of aircraft you shot down, such as "MiG-23 Flogger".
- The debriefing map no longer loses its flight path and markers when the window is resized or
  covered.
- Pausing with `Alt-P` no longer keeps the CPU busy.

## v0.9.5 - 2026-07-22

### Fixed

- SAMs launch from their own site instead of from a stale position.

## v0.9.4 - 2026-07-17

### Added

- Widescreen. Set the environment variable `F15_WIDESCREEN=0` to keep the 3D view at 4:3.
- The picture has the original 4:3 proportions, so circles are round.
- Anti-aliasing, and haze towards the horizon.
- The HUD, map, radar and target screen are drawn at the resolution of the window and move
  smoothly.
- High-resolution gun sight, missile seeker and radar aircraft icons with OpenGL. More art can be
  added as PNG files; see [assets/README.md](assets/README.md).
- macOS support.
- `--game` option and `F15SE2_DIR` environment variable to set the location of the game files.
- `--nointro` option to skip the intro.
- Tools for exporting and converting the game's models, sprites, fonts and maps, with a map editor
  and a 3D model viewer (`tools/f15assets`).
- The game files are checked at startup, so missing or damaged files are reported.

### Changed

- Ejecting takes two presses of `Esc`, to prevent accidents.
- Gun and missile hits are based on the size of the target's 3D model instead of one size for all.
  Your missiles have to get closer to their target to hit.
- Gun rounds spread more naturally, so the gun can be aimed.
- Air-to-air missiles follow the target you had locked when firing, not the nearest aircraft.
- Tracers and explosions are part of the 3D world: they get smaller with distance and can be hidden
  behind other objects.
- Aircraft shadows have the shape of the aircraft. With OpenGL they are also transparent and follow
  its bank and pitch.
- At detail level 4, distant objects are drawn at their true size instead of being enlarged.
- Missiles stand out more on the radar, and their lines point in the exact direction of flight.
- The MicroProse logo screens at the start of the intro are gone.

### Fixed

- Objects and surfaces that showed through each other with the OpenGL renderer.
- Missiles guide on targets that are due north of them.
- Cameras that track a target or a missile no longer shake.
- The view no longer flips over for a moment in loops and rolls.
- The gun trigger no longer sticks or reacts late on the keyboard.
- Training mode can be turned off again with `Alt-T`.
- The aircraft's tail is back in the rear view (`F4`).
- Missing green text on the title screen.
- A crash when looking up the nearest ground object.

## v0.9.3 - 2026-06-28

### Fixed

- Closing the window quits the game from every screen.
- Menus and other still screens are redrawn when the window is resized or made fullscreen.
- The ejection sequence works when flying straight up or down.
- Missions start in the cockpit view instead of the last view of the previous mission.

## v0.9.0 - 2026-06-27

The first release of the port, compared to the original DOS game.

### Added

- Runs natively on Linux and Windows as a single program, in a resizable window or fullscreen
  (`Alt-Enter`).
- OpenGL renderer that draws the 3D world at the resolution of the window. The original 320x200
  look is still available with the environment variable `F15_RENDER=software`.
- Smooth motion at the refresh rate of your display, instead of at most 15 frames per second. The
  game itself runs at the same speed as before.
- Detail level 4, which draws everything at full detail and much further away. It is the default;
  `Alt-D` switches between levels.
- Gamepad and joystick support, including plugging in while playing. On a gamepad the buttons also
  cover weapons, countermeasures, throttle, landing gear and views.
- `T` cycles through air targets when an air-to-air missile is selected.

### Changed

- AdLib music and effects are emulated, so no sound card setup is needed.
- Several keys can be held at the same time, and controls respond faster.
- Accelerated time (`Alt-A`) runs at exactly double speed without making the simulation less
  precise.
