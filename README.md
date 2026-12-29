# PortalWorks

**A portal gun for [VISE](https://github.com/letilav0/VISE).** Shoot one blue and one orange portal at walls, floors or ceilings, look through them, and walk, fall or drive through. People, traffic and loose objects go through too.

![The portal gun, an original model made for this mod](docs/gun.png)

> **This is a beta (0.22.5).** It is playable, but unfinished and has known problems. Save your game first.
> It is for offline single-player only.

*For game build 1.0.2.1 with VISE 1.1.0. It has been tested on one PC only.*

**Press Shift+P to equip the portal gun.** Then left click (R2) for the blue portal and right click (L2) for the orange one.

[**Download the latest release**](https://github.com/nfmous/PortalWorks/releases)

## How far along is it?

**Roughly two thirds done.** That is an estimate, not a measurement: the hard part, a true view through a portal and going through it, works. What is left is mainly reliability, performance and portals seen inside portals.

| Part | State |
|---|---|
| Real 3D view through both portals | Works |
| Placing, moving and resizing portals | Works |
| Walking and falling through | Works |
| People and objects going through | Works |
| Cars going through | Works, but cars can be knocked back at the exit |
| Showing both halves of something halfway in | Works, but light and shadow on the second half are not matched |
| Portal gun, effects and sounds | Works, the look is still being tuned |
| Glow at night and indoors | Brightness is a guess, only daylight was checked |
| Portal quality setting | Built, not confirmed in the game |
| Full frame rate for both portals | Not built |
| Portals seen inside portals | Not built |
| Portals very far apart, such as across the city | Not tested |

### The ten goals

The project set out to do these ten things:

| | Goal | State |
|---|---|---|
| 1 | See yourself through the portals | Done, one level deep |
| 2 | Watch live traffic through a portal | Done |
| 3 | The view shifts correctly as you walk sideways | Done |
| 4 | Fall into a floor portal and fly out of a wall | Done |
| 5 | Send a vehicle through | Partly: see the knock-back problem below |
| 6 | Send a pedestrian through | Done |
| 7 | Fall over and over between two portals | Seen with a pedestrian (five times in a row), not tested at length |
| 8 | Portals visible inside portals | Not started |
| 9 | Portals on opposite sides of the city | Not tested |
| 10 | Walk through slowly without a snap | Smooth on foot. Driving and first person are not confirmed |

## Features

**Portals**
- The view is a second live camera in the game world, not a mirror or a flat picture. Perspective, traffic and people in it are real.
- People, cars and objects in front of a portal cover it properly. From behind, a portal is solid.
- Portals attach to walls, floors and ceilings where you aim. The dot turns red and a line of text says why when one does not fit.
- Resize both with the mouse wheel, from 40% to 300%.
- An animated energy edge in blue and orange.

**Going through**
- Anything can go through, however big. The opening makes room for that one thing only, and the portal never looks bigger.
- People and objects keep their speed and direction, turned to match the other portal.
- Cars leave the way the exit faces, with a small push (at least 5 m/s) so they get clear of it.
- Something halfway in shows at both portals.
- The camera glides through instead of jumping.
- People who fall more than a few steps tumble loosely instead of floating.
- What goes in must come out. If something goes wrong, it is placed at the exit with the speed it had. A car stuck in a wall for two seconds is freed.

**The gun**
- An original model with moving claws, recoil, a glowing core, flying shots, sparks and soft sounds.
- It is not a real weapon: it fires no bullets, so nobody reacts to gunfire. You can sprint with it.
- Choosing another weapon puts it away.
- Its place in the hand, size, brightness, effects and volume can be set in the menu.
- The model can be replaced: `plugins\PortalWorks\gun.obj` and `gun.mtl`.

## Install

You need [VISE](https://github.com/letilav0/VISE) with its Luau and menu plugins (`vise-luau.asi` and `vise-menu.asi`).

1. Close the game.
2. Open the `bin` folder that has `vise_core.dll` in it.
3. Copy the `plugins` and `scripts` folders from the zip into it.
4. Start the game.
5. **Press Shift+P to equip the portal gun.** Press it again to put it away.
6. Shoot a blue portal (left click or R2) and an orange one (right click or L2), then walk through.

To remove it, delete `plugins\PortalWorks.asi`, `plugins\PortalWorks`, `scripts\PortalWorks.luau` and `scripts\portalworks_sounds`.

## Controls

| | Keyboard and mouse | Controller |
|---|---|---|
| **Equip or put away the portal gun** | **Shift+P** | Use the menu |
| Blue portal | Left click | R2 / RT |
| Orange portal | Right click | L2 / LT |
| Resize both portals | Mouse wheel | |
| Remove both portals | R | Reload button |

The gun can also be switched on in the **PortalWorks** window of the VISE menu (**F4** or **Insert**). Shots are ignored while that menu is open.

## Settings

Both windows are in the VISE menu:

- **PortalWorks:** gun on or off, and portal quality from 30% to 100%. A new quality starts with the next game start.
- **PortalWorks gun:** position, angle, size, brightness, effects, sound volume, and whether the arm stays raised.

## Known problems

- **Cars can be knocked back at the exit.** They jump up to a few metres and are then put back on their way. In the last short test this happened to 7 of 26 cars, mostly coming out of walls. The new handling may be a little better than before (12 of 33), but the test was too small to be sure.
- **Cars may pass through each other at a busy exit** for up to a second. This is on purpose, to keep the game from throwing them apart.
- **Each portal updates less often than the game** when both are in sight, because they take turns.
- **Portals cost performance,** since the game draws the world a second time.
- **No portals inside portals.** What you see through a portal is one level deep.
- **Two crashes at start-up** happened with an older build (0.21.0). The cause was not found. It has not come back in the few starts since.
- **A truck was once seen driving without its cab** for a few seconds. The cause is not known.
- The mod writes many diagnostic lines to `vise.log`.

## Help: it doesn't work

- **"no camera yet" and no gun:** you have 0.22.4, which was broken. Get 0.22.5 or newer and replace all files.
- **Still the same with a newer version:** the plugin did not start. Check that both `plugins\PortalWorks.asi` and `plugins\PortalWorks\core.dll` are there, and that the game is build 1.0.2.1. `vise.log` should say `PortalWorks: ready`.
- **Nothing happens on Shift+P:** the script did not start. Check `scripts\PortalWorks.luau` and that VISE's `vise-luau.asi` is installed.

## What comes next

1. Stop cars from being knocked back at the exit.
2. An option for full frame rate on both portals, off by default.
3. Portals visible inside portals.
4. Better performance, and light and shadow on the second half of things.
5. Tests with portals far apart, at night, indoors, and on more PCs.
6. Remove the diagnostics.

## Report a problem

[Open an issue](https://github.com/nfmous/PortalWorks/issues) with your mod version, VISE version, what you did, and the `PortalWorks` lines from `vise.log`. Look through the log before you post it: it can contain folder names from your PC and lines from other mods.

## How it works

- The game can draw the world a second time, for mirrors. The mod uses that pass with a camera moved through the portals, and cuts away what lies behind the exit.
- The finished picture is put into the scene with depth, so things in front cover it.
- Physics contacts inside a portal's opening are switched off, so the wall or ground there lets things through.
- When something crosses, its place, direction, speed and spin are moved to the other portal.
- Something halfway in is drawn a second time at the other portal.

It uses fixed places in the game's code, which is why it needs exactly build 1.0.2.1. No game files are changed.

## Build

Needs Visual Studio's C++ tools. Run `build.cmd`; the result is in `package`. It also runs the tests. Two are skipped unless you set these:

- `GAME_EXE`: path to the game's exe, to check the hooks against it.
- `LUAU`: path to `luau.exe`, to test the script (also needs Node.js).

| Folder | |
|---|---|
| `src` | The plugin (`portal.cpp` and its headers) and the loader (`loader.cpp`), which can swap in a new `core.dll` while the game runs |
| `package/scripts` | The Luau script: aiming, placing, menu and keys |
| `test` | Tests that run without the game |
| `tools` | Make the gun model and the sounds from code: `gun.js` and `sounds.js` |

## Changes

See [CHANGELOG.md](CHANGELOG.md).

## License

[MIT](LICENSE). VISE's header is listed in [THIRD-PARTY.md](THIRD-PARTY.md).

This is a fan project inspired by Valve's *Portal* games. It is not affiliated with or endorsed by Valve or by the game's publisher. It contains no Valve assets and no files from either game: the model, sounds and effects were made for this mod.
