# Cars High FPS

Higher frame rate for **Disney Pixar Cars** (2006, Steam, Windows), with real
in-between frames. The game still updates 29.97 times a second, so physics and
timers are unchanged; camera, cars, characters and wheels are moved between
those updates.

This is a `d3d9.dll` that runs inside the game. A DLL can do anything your user
account can, so do not take a stranger's word for one: the source is in `src/`,
the download is built from it by GitHub Actions, and you can build it yourself.

## Install

1. Download `d3d9.dll` from the [latest release](../../releases/latest).
2. Open the game folder (Steam: right-click the game, Manage, Browse local files).
3. If a `d3d9.dll` is already there (dgVoodoo, for example), rename it to
   `d3d9_next.dll`. It is still used.
4. Copy the downloaded `d3d9.dll` in and start the game through Steam.

`CarsHighFPS.bat` does the same steps for you. No game file is edited. To
uninstall, delete the mod's `d3d9.dll` and rename `d3d9_next.dll` back.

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
C++", then run `.\build.ps1`. The result is `out\d3d9.dll`.

## HD menu and HUD textures (optional)

`hud-pack/Cars-HD-HUD.zip` has 4x menu and HUD textures and 2x fonts and
collectible icons. It works with or without the frame rate mod. Loading screens
are unchanged.

1. Download the zip and extract it.
2. Close the game.
3. In PowerShell, from the extracted folder, run this with your own game folder:

       powershell -ExecutionPolicy Bypass -File Install-CarsHUD.ps1 -GameDir "C:\Program Files (x86)\Steam\steamapps\common\Cars"

The installer keeps your originals as `Data\*.pak.original`. Add `-Uninstall`
to the same command to restore them.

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
