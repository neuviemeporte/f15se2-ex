# VR

Experimental. Fly the in-flight game seated in VR: stereo 3D world, head-tracked
look-around, and the cockpit, HUD and MFDs readable in the headset. Menus, briefing and
debrief are shown on a flat virtual screen.

Linux/X11 with the `opengl1` renderer only. Developed against the Steam Frame, streamed
from a Linux PC through SteamVR.

## Build and run

VR is off by default and has to be compiled in:

```
cmake -S . -B build-vr -DVR=ON
cmake --build build-vr
build-vr/f15se2-ex --game <path to the game files>
```

- Needs X11 and GLX. The OpenXR loader comes from the system, or is downloaded and linked
  statically when it isn't installed (unless `DOWNLOAD_DEPENDENCIES=OFF`).
- Start SteamVR and connect the headset first. There is no runtime switch: a VR build
  always looks for a headset at startup, and runs flat if it finds no runtime or headset.
- A VR build asks SDL for the `x11` video driver, since the OpenXR session binds to an
  Xlib/GLX context. `SDL_VIDEODRIVER` still overrides it, but VR won't start on another
  driver.
- `F12` recenters the view. It also recenters by itself on entering flight.
- Controls are keyboard and joystick/gamepad through SDL, as in the flat game. The
  headset's own controllers are not supported.
- Use detail level 4 (Alt+D). Below that, terrain is only fetched around the direction the
  nose points, so it can be missing when looking to the side or back.

## How it works

`src/xr.c` owns everything OpenXR (`xr.h` stubs it out when `VR` is off); the stereo
rendering is in `src/r3d_gl.c`.

- **Session:** `gl_init` calls `xr_probe`, creates the window, then `xr_startSession` binds
  the session to SDL's GL context. All OpenXR calls that may touch GL stay on the main
  thread, where that context is current. When the runtime ends the session, the game
  continues flat.
- **Frame loop:** `gl_beginScene` opens the headset frame (`xr_beginFrame`), and
  `xrWaitFrame` paces the loop instead of desktop vsync. The present copies the window into
  a swapchain and submits the frame (`xr_presentWindow`). Screens without a 3D scene open
  and submit their frame in the present.
- **Virtual screen:** non-flight frames show the window on a quad 1.5 m ahead.
- **Keep-alive:** SteamVR treats an app that misses frames as hung, but menus present only
  on change. `xr_idle` (from `timerPump`) re-submits the last window image when no frame
  went out for 5 ms.
- **Stereo world** (`renderVrEyes`): the recorded scene is replayed once per eye into a
  swapchain of the runtime's recommended size, with the asymmetric projection from the
  eye's `XrFovf`. Modelview = eye view × head rotation × S, where S scales the submitted
  `(camX, camY, depth/65536)` to metres and flips Z. The scale is ~1024 camera units per
  foot (`VR_UNITS_PER_METRE`), measured from ground-plane distance against altitude.
- **Culling follows the head:** `applyHeadRotation` rotates `viewRotMatrix` into the head
  frame right after `beginScene`, so objects are transformed and culled around the
  gaze; `renderVrEyes` rotates them back. The object cull is also widened ×4
  (`VR_CULL_WIDEN`).
- **Sky/ground dome** (`drawVrDome`): the flat horizon sphere's palette ramps laid on a
  sphere. Sky ring k is at `atan(horizonSkyRadiuses[k]/256)`; the ground rings depend on
  altitude (`viewPosZ`, captured at scene begin because the tile walk reuses the global).
- **Cockpit quad:** in flight the window (cockpit, HUD, MFDs, HD art) is a quad 1 m ahead,
  sized so a window pixel subtends the same angle as in the flat projection. The HUD
  therefore lines up with the world as seen from the centre eye.
- **Transparent windscreen:** the main 3D view is not drawn into the window in VR, and the
  windscreen is cleared to (0,0,0,0). OpenXR quads are premultiplied by default, so any RGB
  left under alpha 0 adds onto the world as a ghost image. The 2D overlay blends through
  `glBlendFuncSeparate` to keep alpha as coverage.
- **Recenter:** re-anchors the seated `LOCAL` space at the head's position and yaw, on the
  first stereo frame after a non-stereo one or on `F12`.

## Testing

- Add `-DAUTOSTART=ON` to go straight into flight.
- SteamVR logs session and focus transitions in
  `~/.local/share/Steam/logs/xrclient_f15se2-ex.txt`; the game logs its own session states.
- A headset in SteamVR standby leaves the session stuck at SYNCHRONIZED.
- Monado's simulated headset should allow development without hardware (untried).

## Known gaps

- **Idle frames in flight drop the stereo world.** `xr_idle` submits only the window quad,
  at the virtual-screen position. While the game is paused, the headset therefore shows the
  flat window, and the view recenters on resume.
- **Focus:** opening the SteamVR dashboard doesn't pause the game, and exiting from the
  dashboard makes the game continue flat instead of quitting.
- **Aircraft, missiles, smoke and the wreck away from the nose:** `updateTargetsAndDrawObjects`
  (`egtarget.c`) gates drawing them on `projectWorldToHud`, which uses the nose-aligned
  `camOrientMatrix`. They likely vanish or flicker when looking away from the nose; aircraft,
  smoke and the wreck test a stale `screenProjectedDist` there. Needs a headset check.
- **HUD** is a flat quad at 1 m, not collimated at infinity.
- **Desktop window** shows a black windscreen while flying in VR.
- **No anti-aliasing:** the eye swapchains are single-sampled, and window MSAA is off in VR
  because the back buffer is copied.
- **Interpolation** uses the game clock, not the headset's predicted display time.
- **Fog** uses forward depth in the head frame, so the haze on an object can change as the
  head turns.
- **Line/point tests by screen span** (`s_proj`, `s_vpW`) still use the window's projection,
  not the eye's.
- Fixed look views and director cameras are unchanged in VR. Screen shake moves only the
  cockpit image, not the world.

## Remaining work

1. Keep the last eye images and cockpit quad up during idle frames.
2. Pause on focus loss, quit when the session is exited from the dashboard.
3. Runtime opt-in, so a VR build can be used for flat play without starting SteamVR.
4. Headset controllers: OpenXR actions fed into the existing gamepad input
   (`joystick.c`). The session needs actions attached to get full input focus.
5. Head-aware draw gate for aircraft, missiles, smoke and the wreck in `updateTargetsAndDrawObjects`.
6. Mirror one eye to the desktop window; MSAA for the eyes.
7. Comfort options: fixed look views, director cameras, shake.
8. 3D cockpit model (Blender add-on, `tools/f15se2_3d3_blender.py`) with the window and MFDs
   as textures, and a collimated HUD.
9. Native build for the Steam Frame.

### Native Steam Frame build

The headset is a Snapdragon 8 Gen 3 running an aarch64 Arch-based OS with Mesa Turnip; its
native graphics API is Vulkan. It needs an aarch64 build of the port, and either GL on
Zink/freedreno or a Vulkan backend behind `r3d.h`.

## Open questions

- Is the on-device OpenXR runtime SteamVR-on-ARM or Monado-based, and does it accept GL or
  only Vulkan? How are native apps packaged?
- Is the interpolated simulation smooth enough at 90 Hz head motion? First flights were
  "mostly smooth" with other load on the machine.
