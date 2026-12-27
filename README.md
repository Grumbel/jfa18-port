<!--
SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
-->

# Jane's F/A-18 1.01F under Wine

This runs the original *Jane's Combat Simulations: F/A-18*, version 1.01F,
on x86-64 Linux. Wine runs `F18.exe`. The flake assembles the install from
the disc image and the 1.01F patch, then starts it in a private prefix.

A note on [OpenFA](docs/openfa.md), an early alpha of a Fighters Anthology
reimplementation, is in the tree as well. This project runs the original
program.

## Run

The disc zip and the patch zip sit next to this checkout and stay out of
git. `flake.nix` names them as `inputs.disc` and `inputs.patch`. The paths
are absolute, because a relative path is resolved from the flake's copy in
the Nix store and cannot see the files beside the checkout.

Those inputs currently point at `/home/ingo/projects/jane-fa18/trunk/`.
The zips are in `/home/ingo/projects/jfa18/trunk/`. A build that has to
read the inputs again needs the paths brought in line. `result` is a
launcher built while the old path still resolved.

```sh
nix run
```

A display is required (`DISPLAY` or `WAYLAND_DISPLAY`).

The first launch creates `~/.local/share/jane-fa18`, copies the assembled
tree to `prefix/drive_c/FA-18`, and writes the Jane's registry keys. The
Nix store is read-only, and the sim writes logs and saves beside itself.
A later launch reuses that copy until the assembled tree changes. The
registry is written again on every start, so an old prefix picks up path
corrections.

The launcher prints the paths it is using:

| | |
| --- | --- |
| prefix | `~/.local/share/jane-fa18/prefix` |
| game | `prefix/drive_c/FA-18` |
| pilots | `Resource/PILOTS` |
| squadrons | `Resource/SQUADRON` |
| log | `Resource/f18dev.log` |

Inherited Wine settings are cleared, so a `WINEPREFIX` already pointing
at `~/.wine` stays out of this process. The prefix is 64-bit Wine 11.0
(wow64). The sim is the 32-bit executable.

`nix develop` provides Wine, unshield, 7-Zip, unzip, and Python.

## Window

Menus are 640×480. The sim asks the display for its own mode. Explorer's
virtual desktop holds that mode, so the host resolution stays put. The
desktop starts at 1024×768, which leaves room for the sim, and the game
resizes it to the mode it picks.

Gamescope scales that window onto the monitor and keeps 4:3. The default
filter is nearest, so the pixels stay sharp. Fullscreen is the default.
`FA18_GAMESCOPE=0` leaves the window at one host pixel per game pixel.

| Variable | Default | |
| --- | --- | --- |
| `FA18_DESKTOP` | `1024x768` | Virtual desktop, and the Gamescope nested screen |
| `FA18_GAMESCOPE` | `1` | `0` turns the scaler off |
| `FA18_GAMESCOPE_FILTER` | `nearest` | `linear`, `nearest`, `fsr`, `nis`, `pixel`, `sgsr` |
| `FA18_GAMESCOPE_SCALER` | `fit` | `auto`, `integer`, `fit`, `fill`, `stretch` |
| `FA18_GAMESCOPE_OUTPUT` | fullscreen | A size such as `1920x1440` asks for a window |
| `FA18_WINEDEBUG` | `-all` | Passed through to Wine |

Inside Gamescope: Super+F toggles fullscreen, Super+G grabs the keyboard,
Super+N is nearest, Super+B is bilinear.

The sim's timing loop misbehaves when it is scheduled across cores, so
the launcher pins `F18.exe` to CPU 0. Gamescope stays off that pin.

## Keys

The default map is [docs/keyboard.md](docs/keyboard.md), taken from the
install's `F18KEYS.INI`. The flight manual uses the same function names.
Rebind them on the in-game custom mapping screen.

P pauses. G toggles the gear. F1 is the cockpit, F8 the chase view.
Alt+S takes a screenshot.

## How the install is built

`jane-fa18-data` builds a 1.01F tree. InstallShield `setup.exe` is left
out.

The disc zip holds an Alcohol 120% image, Mode 1, with 2352-byte sectors.
`nix/mdf2iso.py` keeps the 2048-byte payload of each sector and checks for
an ISO 9660 primary volume descriptor. 7-Zip then extracts the filesystem.

Campaign, Cockpits, Data, Joystick, Lng, Movies, Ncape, Sound, and Wrapper
are ordinary directories on the disc, along with the DLLs the sim loads
(`SKUNK*.DLL`, `WRAPPER.DLL`, Smacker, Miles, and the rest). Mission,
Training, and Resource are the groups packed in `data1.cab`. unshield
extracts that cabinet.

The 1.01F update is a WinZip self-extractor (`f18upd01.exe`) inside the
patch zip. It replaces data files, object files under `Ncape/OBJECTS`, and
several DLLs. The build checks that `FNLOADDB.DAT` and `F18ED.3DG` are the
patched copies and that `Mission/*.cmf` came out of the cabinet.

SafeDisc 1.35 does not run under Wine. The patch archive also carries the
protected stub. The tree installs the no-CD `F18.exe` from that archive
and drops the SafeDisc helpers.

## Display under Wine

The 32-bit `ddraw.dll` is the one rebuilt piece. The rest is stock Wine
11.0. The menus attach a clipper to the primary surface and call
`SetHWnd` afterwards. Stock Wine leaves the swapchain on the window it
already had, and the menu stays white. `nix/ddraw-clipper-window.patch`
moves the swapchain to the clipper's window on the next front-buffer
draw. The builtin-DLL marker in the file is cleared, and the launcher
loads it from the game directory (`WINEDLLOVERRIDES` includes
`ddraw=n,b`).

`textures` is the effect-sprite directory. Those PCX files, including
`smokeap.pcx`, live in `Ncape\OBJECTS`. Terrain palettes stay on the
`terrain` path, `Ncape\`. Flight setup loads a sprite through `textures`
and then reads a float at offset 0x40 of the file. With `textures` pointed
at `Ncape\`, the load returned nothing and `F18.exe` page-faulted at
`f18+0xb9f4f`. `nix/fa18.reg` points `textures` and `objects` at
`Ncape\OBJECTS`.

Wine's Direct3D `VideoMemorySize` is set to 512 on each launch.

## Where it stands

On x86-64 Linux the sim starts from this tree. The menus draw. Flight
setup gets past the effect-sprite load. The window is scaled, and the
host resolution is left alone.

The program that runs is the original 32-bit executable, with the no-CD
binary in place of the SafeDisc stub and with one patched DirectDraw DLL.
The checked path is startup through the menus and into flight setup.
`Resource/f18dev.log` in the prefix copy is the sim's own log.

```sh
nix run                      # launch
nix build .#jane-fa18-data   # the assembled 1.01F tree
nix build .#jane-fa18-ddraw  # the patched ddraw.dll
```

The data package is unfree. The flake allows unfree packages for its own
Nixpkgs import.
