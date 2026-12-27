<!--
SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
-->

# Asset formats

No published reverse-engineering writeup of this game's files turned up.
Fighters Anthology and [OpenFA](openfa.md), Digital Integration's F/A-18E,
Fleet Command's J3D, the IAF/USAF `.p3d` models, and MicroProse F-15
Strike Eagle II are other engines. OpenFA is not used here.

The mesh layout below is the one walked by `F18.exe` 1.01F, checked
against all 533 `.3DG` files in `Ncape/OBJECTS`. `fa18view` draws the
parts that are known. The window is SDL3 with an OpenGL 3.3 core context.

```sh
nix build .#fa18view
./result/bin/fa18view --check /path/to/Ncape/OBJECTS
./result/bin/fa18view /path/to/Ncape/OBJECTS/F18ED.3DG
```

`--shot FILE` writes one PPM and does not open a window. `--check` parses
every `.3DG` in a directory. It fails if a file does not load, a face
index points past the vertex list, or the farthest vertex disagrees with
the header radius.

## Meshes (`.3DG`)

Little-endian. The cache loader is at `0x5aa820`. It calls the parser at
`0x5aaa50`. The chunk walkers at `0x5aae10` and `0x5ab160` share the
payload sizes below. On this install the check is clean: all 533 files
load, no face index is out of range, and every vertex block's farthest
point stays within 0.95 to 1.08 of the header radius. The viewer keeps
125735 faces.

### File layout

`file+0x00` is a float, the bounding radius. The parser skips it. It
matches the farthest vertex.

`file+0x04` is three zero dwords. The parser skips those too.

`file+0x10` is a dword. Its low word selects the header variant. The
loader stores the high word on the object. On the files read while
tracing the loader, that high word is 3 (`0x00030000` or'd into the
dword).

* Low word `0x8000`: consume that dword. There is no indirection table.
  `120MMB.3DG` is this case.
* Low word `0x8001`: consume that dword, then a u32 count, then that many
  u32s. A chunk offset whose high bit is set indexes this table.
  `F18ED.3DG` has 85 table entries. `BL02B.3DG` is this case too.
* Any other value, including 0 and 1: do not consume the dword. The loader
  treats the flags word as 0, and that same dword is the texture-record
  count. `BUCAMELB.3DG` has flags 1, so the count is 1 and `SPLAT.PCX`
  sits inside the first 32-byte record. `LAND01.3DG` has flags 0, so it
  has no texture records.

Next is a u32 count and that many 32-byte texture records. The name is a
NUL-terminated 8.3 string at the start of the record (`SPLAT.PCX`,
`Iceberg.pcx`, `F18EWNL2.PCX`). The floats at `+0x18` and `+0x1c` are
multiplied by 2^-19 when the stored flags word is 0. That constant is at
`0x5fc3bc`. `16777216` times the scale is 32. When the flags word is
`0x8000` or `0x8001` the floats are kept, and they are often 1.0. The u32
at `+0x14` takes several unrelated values and is not a reliable float.

Section A follows only when the stored flags word is not 0: a u32 count,
then 16-byte records. It is usually empty. `F18ED.3DG` has 8. If byte 12
of a record is `0xff`, the loader replaces the first 12 bytes with three
floats, bytes 15, 14 and 13 each divided by 255. That constant is at
`0x5f8c40`. It is an RGB color. The viewer skips the section.

Vertices: a u32 count, then xyz floats. Then `(count + 3) & ~3` bytes, one
per vertex, padded to a multiple of 4. The meaning of the byte is unknown.
The runtime expands each vertex to a 16-byte stride. That expansion is
done by the loader and is not the on-disk layout.

Section C: a u32 count, then 16-byte records. On simple files the first 12
bytes are a unit normal and the last 4 are 0. `LAND01.3DG` stores four
plane equations, a normal plus a distance. The viewer computes a normal
from each polygon's vertices and does not read this section. The second
u16 stored with a face corner is not a reliable index into it.

Section D: a u32 count, then 8-byte records. The u32 is only ever 0 or 8
in this set, then a u16 vertex index, then a second u16. Every vertex
index is in range. The second u16 often falls outside the normal list.
The records are not grouped by three, and their order is not the order of
the textured faces. The viewer parses past them and does not draw them.
`SRAD02B.3DG` has no face chunks, and its section D indices are a vertical
strip. That strip is not a face list that works for the other meshes.

### Chunk stream

The tail is a stream of chunks. The type is the next u32 masked with
`0x00ffffff`. Type 0 ends that stream. Further data is reached by relative
pointers inside chunks.

When the stored flags word is `0x8001` or higher, a u16 with bit 15 set
indexes the indirection table and the address is `base + table[index] * 4`.
Otherwise the address is `base + u16 * 4`. The resolvers in the exe are
`0x5aad90` and `0x5aadb0`.

Payload sizes come from `0x5aae10`. A nested u16 of 0 means "do not
recurse."

| Type | Payload |
| --- | --- |
| `0x100` | 8 bytes. Nested u16 at `+2`. |
| `0x200` | `0x10`, or `0x14` when the stored flags word is not 0. Nested u16 at `+2`. |
| `0x300` | Face. The byte at `+12` is the corner count. u16 indices start at `+14`. The stored run rounds the count up to an odd number. A u16 with bit 15 set ends the list early. When the count is even, the padding u16 is `0xbeaf`. The exe tests the sign bit. It does not compare that constant. |
| `0x301`, `0x400`, `0x504`, `0xf00` | `0x0c + byte(+0x0a) * 4`. Nested u16 at `+2`. |
| `0x8000` | `2 * (byte(+0x13) * 5 + 0x0a + (that byte & 1))`. Nested u16 at `+2`. |
| `0x8001` | Textured face. The byte at `+0x13` is the corner count (it is the top byte of the dword at `+0x10`). Payload is `0x14 + count * 12`. Each corner is a u16 vertex, a u16, then float u and float v. The byte at `+0x12` selects the texture record. |
| `0x10000` | 8 bytes. Three nested u16s, at `+6`, `+0` and `+4`. |
| `0x20000`, `0x50000` | `0x0c`. Nested u16 at `+0`. |
| `0x30000`, `0x80000` | `0x1c`. Nested u16 at `+0`. |
| `0x40000` | `0x38`. Nested u16 at `+0`. |
| `0x60000` | 2 bytes. Nested u16 at `+0`. |
| `0x70000` | `0x2c`. No nested pointer. |
| `0xd0000` | `0x14`. Nested u16 at `+0`. |
| `0xe0000` | 4 bytes. The u32 is a dword offset. The nested stream starts at `payload + dword * 4`. |
| `0xf0000` | 4 bytes. Nested u16 at `+0`. |

`0x400`, `0x60000`, `0xd0000` and `0xe0000` have sizes in the loader and do
not occur in these 533 files. Every other type in the table does.

### What is drawn

`0x8001` polygons use the texture named by the byte at `+0x12`. The file
is looked up beside the mesh, case-insensitive. `0x300` polygons are flat
shaded. The two sets are different geometry.

* `F18ED.3DG`: 3664 vertices, 4243 textured faces that form the F/A-18,
  200 plain faces on the airframe, 27 texture names.
* `120MMB.3DG`: 188 vertices, 143 plain faces that form the gun, 6
  textured faces.
* `LAND01.3DG`: 8 vertices, 4 plain quads, an open box.
* `BL02B.3DG`: one textured quad (`CRATR128.PCX`).
* `ICE15.3DG`: one textured pentagon (`Iceberg.pcx`).

A file with 3 or 4 vertices and no face chunk is drawn as one polygon in
vertex order, with the first texture when it has one. `BUCAMELB.3DG` (four
vertices, `SPLAT.PCX`) and `ATAXI10B.3DG` (three vertices) are the only two.
That polygon is a viewer rule for a splat. The loader has no chunk that
says so.

The same check leaves 124 meshes with vertices and nothing to draw. They
stay blank. `AEND01B.3DG` is one of them: a runway end with 76 vertices,
four texture names, and no recovered polygon.

Pictures are PCX (8-bit, one plane, palette marker 12), uncompressed BMP
(8-bit or 24-bit), and uncompressed TGA (24-bit or 32-bit). The viewer
fits them in the window.

### Still unknown

126 files contain no `0x300` chunk and no `0x8001` chunk. The two
splats above are drawn by the viewer rule, and the other 124 stay blank.
The cluster is
airfield pieces (`AEND`, `ARUN`, `ATAX`, `LTGR`) and building models
(`BU*`). `AEND01B.3DG` continues, after section D, with 84 chunks of type
`0x100`, 9 of type `0x8000`, and 2 of type `0x50000`. Walking their
pointers still finds no face. The missing polygons are inside those
payloads. On the 126 files, the common unread types are `0x8000` (5130),
`0x100` (3594), `0x301` (2648) and `0x10000` (1613).

`0x8000` is also common on meshes that already have faces (43745 of them
in the whole set). `0x5aae10` uses it in a per-texture special-effect walk
(the burner and alpha names), so it is not only a stand-in for the missing
buildings.

Also unread, and left out of the viewer on purpose:

* Section A, including the RGB expansion.
* The per-vertex byte after the positions.
* The role of section D. It is a valid index buffer, and it is not the
  face list. LOD, shadow, collision, and the engine's own draw order are
  all still possible. `SRAD02B.3DG` would look like a vertical line if
  those indices were stroked. The buildings would not.
* The second u16 of each `0x8001` corner. It is not a reliable vertex
  index or normal index.
* What the 200 plain faces on `F18ED.3DG` are. They lie on the airframe.
  Markings, cockpit, and a second pass are all still open, and the viewer
  draws them with the hull.
* The texture-record u32 at `+0x14`, and the unit of the floats at `+0x18`
  and `+0x1c`. The `2^-19` scale is in the loader. The unit is not.
* Every chunk payload other than `0x300` and `0x8001`. The walker follows
  pointers and does not interpret the bytes.
* How a multi-part aircraft is assembled beyond the 27 texture names and
  the two face sets on `F18ED.3DG`.

## Other files, identified only

The viewer does not parse these. The identifications are the magic and the
symbol names, not field layouts.

* `.CMP` is the SKUNKCMP catalog. `SKUNKCMP.DLL` still exports `CCat`,
  `CChunkFile`, `FILEHDR`, `CHUNKREC`, and PKWARE implode (Data Compression
  Library for Win32 1.11). `CREDITS.CMP` starts with a count of 9, padding,
  then `credits.bmp` in a fixed name field. The `CHUNKREC` fields were not
  checked against a file.
* `Ncape/NCAPE.FAM` is the family index (`ExpLoadFamilyFile`,
  `LoadFamilyFile`). It is the ASCII words "First Group" and then names
  such as `BL01B.3dg`. `.PLG` under `Ncape/PLUGIN` is a plug-in
  (`LoadPlugInHeader`). The records are unread.
* Terrain files are `NCAPE.C1U`, `C2U`, `C4U`, `NCAPE.SMP`, `TIL`, `H4U`,
  `RDU`, `INS`, and `WBD`. `C1U` and `C2U` repeat `47 21`. `C4U` repeats
  `28 3a`. `NCAPE.SMP` starts with `fe ca ef be` (`0xbeefcafe`). The height
  calls in the exe (`GetWorldHeight`, `GetLandHeightFromDisk`,
  `CloseTerrain`) were not tied to these bytes.
* `.CMF` missions and `GRAND.MCF`. The exe rejects an "Old Mission format".
  `CChkPilotMission` and `CChunkFile` may own the current one. No mission
  file was checked field by field. `GRAND.MCF` starts with `40 00 00 00`.
* `Data/FAIRDB.DAT` is dBase III and names the F-15E. `FSHIPDB`, `FVEHIDB`,
  `FRADDB`, `FWEAPDB`, and `FNLOADDB` stop there. `Data/*.IFR` starts with
  `ifpr`.
* `.WVE` movies are EA `SCHl`, which FFmpeg's EA demuxer reads. `.SMK` is
  Smacker.
* `Sound/SOUNDZ.RWV` starts `fc cf fc cf` and then an index of `.wav`
  names. `SKUNKSND.DLL` treats it as a signed catalog (`InitiateSignature`,
  `ValidateSignature`). The check itself was not reproduced.
* `Lng/*.LNG` starts with `LNG`. `Cockpits/*.FNT` starts with `BBF2`.
  `Resource/builder.mmf` starts with `SMF`. `map.prf` starts with `BPF`.

## Viewer

`src/view` builds as the `fa18view` package. Drag orbits a mesh, the wheel
zooms, and Left and Right move through the directory. Keys 1, 2 and 3 show
the textured faces, the plain faces, or both. W draws edges. T switches
between both sets and the textured set. Y is up, which is the axis of the
file.
