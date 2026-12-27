# How complete is OpenFA?

OpenFA is an early alpha of a black-box reimplementation of the Jane's
Fighters Anthology engine, written in Rust by Terrence Cole. It can load a
Fighters Anthology install, draw shapes and terrain, and fly around a static
mission in an external view. It is not a playable game.

The last tagged build is **0.2.14** (5 July 2024). The changelog already
describes an unreleased 0.2.15. The last commit on `main` is 29 October 2024,
and the GitLab project has been idle since January 2025.

* Repo: <https://gitlab.com/openfa/openfa>
* Site: <https://openfa.org>
* License: GPLv3

This note follows Cole's own roadmap in the repo, which he marks as
aspirational. Two of eleven milestones are checked off.

## Done

**Flight.** You can fly around a static map or mission. The 0.1 demo
(November 2022) loads a mission from the console
(`game.load_mission("~B21.M")`) and flies it in the external camera. The
model is a new one, tuned to feel like Fighters Anthology, built on David
Allerton's flight-simulation framework. It does not read the original aero
tables as a simulation. Ground contact, collisions, vectored thrust, and any
flying AI are out of scope for this milestone.

**Terrain rendering.** Height tiles are computed on the CPU, can be streamed,
and can be queried for height. Imagery import goes through GDAL.
Satellite-imagery color was dropped. Collisions, moving ground objects, and
correctly placed ground scenery are not part of this milestone.

**Asset reading**, which is ahead of the game. These parse:

* Libraries (`.LIB`)
* Pictures and palettes (`.PIC`, `.PAL`)
* Brent object files (`.OT`, `.PT`, `.JT`, `.NT`, `.SEE`)
* Shapes (`.SH`)
* Terrain (`.T2`)
* Missions (`.M`, `.MM`)

Shape files are a bytecode virtual machine with embedded x86, and OpenFA
simulates that. Fighters Codex later audited OpenFA's shape decoder and found
the same 55 opcodes.

`ofa-tools` round-trips the Brent files through YAML, exports and imports
`.T2` as YAML and PNG, unpacks and repacks `.LIB` and `.PIC`, and includes a
shape editor with undo and a texture-paint experiment. `.GAS` and `.ECM`
gained editor support in 0.2.11. The README checklist was not updated for
them.

## Started

Landing and takeoff is milestone 3, and every box there is still empty: gear
and shape collisions, missions that start on the ground, touch-and-goes, and
taxi. Commits after 0.2.14 do runway work (linking airport objects, flattening
the terrain under airports, aligning runway halves). The unreleased 0.2.15
notes include that work and a candidate shape-scale factor. "Correctly placed
runways" is not checked off.

## Not started

The rest of the roadmap is unchecked, in this order:

1. Network play
2. HUD and cockpit
3. Guns and damage
4. AI bytecode (`.AI` / `.BI`)
5. A trivial waypoint AI
6. Radar and targeting
7. Missiles
8. Mission success or failure

Cole's note after that last item is that only then would some mission be
playable "in spirit," and that campaigns are a further decade of work he was
not planning yet.

The README leaves these unread or unused at runtime: mission-event scripts
(`.MC`), sound (`.11K` / `.8K` / `.5K`, `.XMI`), campaigns (`.CAM`), briefings
(`.MT`), HUD files, menus (`.DLG`, `.MNU`), the encyclopedia, and video
(`.VDO`). There is no menu, so the program boots to a console and a view of
the world. Textures are nearest-neighbor, with no mipmaps. There is no sound
playback.

The README's flight-model checkboxes are also still empty. The roadmap and
the 0.1 demo are the later statement: flying a static mission works, and the
flight-dynamics section of the README was not brought up to date.

## How to run it

Linux and Windows x86-64 binaries ship. Drop `openfa.exe` next to `FA.EXE`
and point it at an install of Fighters Anthology, or of an earlier game on
that engine (US Navy Fighters, Advanced Tactical Fighters, US Navy Fighters
'97). The release does not contain the game data.

## Where it stands

The useful part today is the format work and the viewer. The flight demo
shows the engine can integrate a flight model with those assets. Combat,
avionics, AI, sound, menus, and campaigns are absent, and work stopped about
two years ago.
