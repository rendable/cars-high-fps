# Cars High FPS

Higher frame rate for **Disney Pixar Cars** (2006, Steam, Windows), with real
in-between frames. The game still updates 29.97 times a second, so physics and
timers are unchanged; camera, cars, characters and wheels are moved between
those updates.

This is a `d3d9.dll` that runs inside the game. A DLL can do anything your user
account can, so do not take a stranger's word for one: the source is in `src/`,
the download is built from it by GitHub Actions, and you can build it yourself.

## Install

1. Download `CarsHighFPS.bat` from the [latest release](../../releases/latest).
2. Put it in the game folder, next to `Cars.exe` (Steam: right-click the game,
   Manage, Browse local files).
3. Close the game and double-click the file.
4. Pick what you want:

       1. Install high FPS / change FPS
       2. Remove high FPS
       3. Install HD menu and HUD textures
       4. Remove HD textures

`Cars.exe` is never edited. A `d3d9.dll` that is already there (dgVoodoo, for
example) is renamed to `d3d9_next.dll` and still used.

By hand: rename any existing `d3d9.dll` to `d3d9_next.dll`, then copy the
release's `d3d9.dll` into the game folder.

## Settings

The frame rate follows your monitor. To change it, put `CarsFPS.ini` next to the
DLL:

```ini
[CarsFPS]
FPS=144
Counter=0
```

In game, **F8** turns smoothing off and on and **F9** shows a counter (white:
frames shown, green: frames that differ).

## Check or build it yourself

With the [GitHub CLI](https://cli.github.com), check that a download came from
this repository:

    gh attestation verify d3d9.dll --repo rendable/cars-high-fps

To build it, install Visual Studio Build Tools with "Desktop development with
C++", then run `.\build.ps1`. The result is `out\d3d9.dll`, which
`CarsHighFPS.bat` uses instead of downloading when run from the same folder.

## HD menu and HUD textures (optional)

4x menu and HUD textures and 2x fonts and collectible icons, installed with
option 3 of `CarsHighFPS.bat`. They work with or without high FPS. Loading
screens are unchanged. The originals are kept as `Data\*.pak.original`, and
option 4 restores them.

## What the DLL does

- Redirects one call in the game's main loop, in memory, so it shows frames more
  often (`PatchGame` in `src/carsfps.cpp`).
- Passes Direct3D 9 calls on, and blends object positions and car shapes before
  drawing (`src/interp.h`, `src/vbuf.h`, `src/rigid.h`).
- Asks Windows for a 1 ms timer, without which the game stops near 64 FPS.
- Reads `CarsFPS.ini`, reads the F8 and F9 keys, and writes `CarsFPS.log` only
  when something is wrong. It makes no network connections.

## Limits

- The picture runs about 33 ms (one game update) behind.
- Testing has been limited.

Fan-made and not affiliated with Disney, Pixar or THQ. The textures in
`hud-pack/` are upscaled versions of the game's own art, which belongs to its
owners; the MIT license covers the code only.
