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
For all other data formats in the install (terrain, instances, missions,
databases, archives, audio), see [formats.md](formats.md).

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
207363 faces. 21 meshes have vertices and no polygon.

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
floats: byte 15, byte 14 and byte 13, each multiplied by the double at
`0x5f8c40` (1/255). Otherwise those three floats are already the color.
`0xf00` indexes this table. `0x301` and `0x8000` can copy a vector into
the emit record as well. The viewer expands the table and uses it for
`0xf00` only.

Vertices: a u32 count, then xyz floats, 12 bytes each. The fetch at
`0x5ab790` reads that stride. Then `(count + 3) & ~3` bytes, one per
vertex, padded to a multiple of 4. The draw path converts the byte with
`fild`, multiplies by the float at `0x10bf6f8`, and adds it to an emit
float. It is a scalar bias, not a part index.

Section C: a u32 count, then 16-byte records. The first 12 bytes are a
normal. On the polygons this install draws, that vector is unit length.
The last 4 bytes are the plane constant `w`. `0x5b1f00` evaluates
`dot(xyz, point) - w`. `LAND01.3DG` stores four plane equations. The
viewer shades with `xyz` and does not run that test.

Section D: a u32 count, then 8-byte records. These are not a face list.
`0x5b1bc0` takes a section-D index. Byte 0 bit `0x08` skips the record.
Otherwise the u16 at `+6` selects the section-C normal and the u16 at `+4`
is the vertex that normal belongs to. The helper passes that normal and
that vertex to the registered light callbacks, then clamps each returned
component to at most 1. Those callbacks are not stored in the mesh. The
viewer shades with the section-C normal. Across these 533 files every
index a drawn polygon passes is in range, and the normal agrees with the
polygon. Bytes 1–3 of the record are unread. `SRAD02B.3DG` has no polygon
chunks, and stroking its section D indices does not recover a building.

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
| `0x100` | 8 bytes. Point light / vertex marker (`0x5aec70`). Flag byte `+0`, `OBJPAL.PCX` color index byte `+1` (e.g. `0xfa`/`0xff` white approach lights in `LTGR02B.3DG`, `0x32..0x35` red nav lights in `F18ED.3DG`), nested u16 at `+2`, u16 vertex at `+4`. |
| `0x200` | `0x10`, or `0x14` when the stored flags word is not 0. Line segment / mast / wire (`0x5ae1d0`). Flag byte `+0`, `OBJPAL.PCX` color index byte `+1` (e.g. `0x2e`/`0xd8` red/white lattice in `RTOWERB.3DG`, `0xe8` steel in `VOLTB.3DG`), nested u16 at `+2`, u16 vertex endpoints at `+8` and `+0x0c` (with section-D indices at `+0x0a` and `+0x0e`). |
| `0x300` | Face. Byte `+1` indexes `Ncape/OBJECTS/OBJPAL.PCX` (e.g. `0x47` olive drab, `0x7f` forest green, `0xec`/`0xef` dark gray/black, `0xfe` cream). The byte at `+12` is the corner count. u16 indices start at `+14`. The stored run rounds the count up to an odd number. A u16 with bit 15 set ends the list early. When the count is even, the padding u16 is `0xbeaf`. The exe tests the sign bit. It does not compare that constant. Flag bit `0x01` skips lighting. Otherwise the u16 at `+0x0a` is one section-D index for the whole face (`0x5abb4c`), so the shade is flat. The u16 at `+8` indexes the section-C plane for `0x5b1f00`. A zero return skips the face. |
| `0x301` | Untextured face. Byte `+1` indexes `Ncape/OBJECTS/OBJPAL.PCX` (e.g. `0x2e` ship waterline red, `0x47` olive drab, `0xe0` tactical gray). The byte at `+0x0a` is the corner count. Payload is `0x0c + count * 4`. Each corner is a u16 vertex and a u16 section-D index. The draw loop passes that index to `0x5b1bc0` once per corner, unless flag bit `0x01` is set. These files never set that bit, so the shade follows the corners. The u16 at `+8` is the plane index for `0x5b1f00`, and a zero return skips the face. Nested u16 at `+2`. |
| `0x400` | Same size as `0x301`. It does not occur in these files, and the dispatcher has no arm for it. |
| `0x504` | Same size as `0x301`: `0x0c + byte(+0x0a) * 4`. Nested u16 at `+2`. `0x5adba0` submits an untextured polygon only when bit 0 of the mode dword at `0x10bfc88` is clear. That dword is a pass id. Stores write 0 and 8 (bit 0 clear) and 9 and `0x19` (bit 0 set). Visually these are **translucent glass/canopy/bridge-window polygons** (e.g. `F18ED.3DG` 50 canopy faces `secA[7]=(130,130,130)` + 2 green HUD faces `secA[5]=(0,121,0)`, `F14.3DG` 30 canopy faces `secA[0]=(130,130,130)`, `NITB5.3DG` 26 bridge-window faces `secA[2]=(130,130,130)`). The viewer draws them in a second alpha-blended pass (`alpha = 0.42`, depth writes disabled). When the bit is clear, byte `+1` indexes the section-A color and each corner is a vertex plus a section-D index. A nonzero float at `+4` sends that index to `0x5b1d40`. The u16 at `+8` is the plane test, and a zero return skips the face. |
| `0xf00` | Same size as `0x301`. Nested u16 at `+2`. `0x5ad730` draws an untextured polygon when flag bit `0x80` is clear. In these files that byte is `0x02` on every drawn record. Corners at `+0x0c` are a u16 vertex and a u16 scalar. The scalar is multiplied by the float at `0x5f8a34` (1/255). Flag bit `0x02` blends `s * sectionA + (1 - s) * white` on that corner. Byte `+1` indexes section A. Flag bit `0x80` only widens the box at `0xc38fa8` and is not drawn. There is no section-D index, so the shade is the polygon normal. A set flag bit `0x20` would skip the record while mode bit 0 is set. These files leave that bit clear. The u16 at `+8` is the plane test, and a zero return skips the face. |
| `0x8000` | Textured face. The byte at `+0x13` is the corner count and the byte at `+0x12` selects the texture. Payload is `2 * (count * 5 + 0x0a + (count & 1))`. Corners start at `+0x14`, ten bytes each: a u16 vertex, then float u and float v. Those floats are added to a base that is 0 except in the atlas case (flag bit `0x04`). Flag bit `0x01` skips lighting. Otherwise the u16 at `+0x0e` is one section-D index for the whole face (`0x5ac9ac`). The u16 at `+0x0c` is the plane index for `0x5b1f00`. A zero return skips the face. Nested u16 at `+2`. |
| `0x8001` | Textured face. The byte at `+0x13` is the corner count (it is the top byte of the dword at `+0x10`). Payload is `0x14 + count * 12`. Each corner is a u16 vertex, a u16 section-D index, then float u and float v. Both emit loops in `0x5ace00` pass that index to `0x5b1bc0`, so the shade follows the corners. The byte at `+0x12` selects the texture record. The u16 at `+0x0c` is the plane index for `0x5b1f00`, and a zero return skips the face. |
| `0x10000` | 8 bytes. Order node. Middle child at `+0`, section-C plane at `+2`, side children at `+4` and `+6`. |
| `0x20000` | `0x0c`. Binary state/visibility switch. Nested u16 at `+0`, `u16 slot` at `+4`, `u16 invert` at `+6` (`0x0000` = draw when `state[slot] == 0`, `0x8000` = draw only when `state[slot] != 0`). Verified across `AIM9X.3DG`/`AIM120.3DG`/`AIM7.3DG` (`slot 0, 0x8000` = `mflame.pcx` rocket exhaust plume), `F18ED.3DG` (`slot 1` gear doors closed/open, `slot 4` wings unfolded/folded, `slot 10` nose gear, `slot 25` speedbrake), and `NITB5.3DG` (`slots 5/6/8` carrier deck elevators). The viewer defaults to `state = 0`, skipping `0x8000` alternate branches. |
| `0x50000` | `0x0c`. LOD selector (`0x5afc90`). Nested u16 at `+0`, `i16` detail level at `+2` (tested against `ds:0xc3d992`), float `min_dist` at `+4`, float `max_dist` at `+8`. If `max_dist == 0` or distance `<= max_dist`, the handler walks the child and returns 0, stopping sibling LODs. Present in 512 of the 533 files (1738 nodes). Distances use the world unit (`0.17411` units/ft, e.g. `87.1` = 500 ft, `174.1` = 1000 ft, `3482.2` = 20000 ft). |
| `0x30000`, `0x80000` | `0x1c`. Nested u16 at `+0`. On `0x30000` (`0x5af460`), `+2` is a pivot vertex, `+4` is flags (`0x04`/`0x01`/`0x02` XOR the `+0x08/+0x0c/+0x10` delta with `0xffff0000`; `0x38` selects row scaling between float `+0x14` and `+0x18`, with `0x10` scaling row 1 and `0x20` scaling row 2, e.g. `F18ED.3DG` afterburner cones), `+6` is an `anim_state` byte-array slot index (`draw_ctx + 0x108`), and `+0x08..+0x13` are three start/end u16 angle pairs (turns of 2π/65536). Descendants are placed at `pivot + M * v` where `M = Euler(a0, a1, a2)` (61 nodes across 34 files, all with nonzero pivots: e.g. `F14.3DG` slot `1` = variable-sweep wings at `(±2.18, 0.35, 1.09)`, ±`51°`; `E2.3DG` slot `5` = rotodome at `(0, 1.83, 0)`; `NITB5.3DG` slot `0` = spinning radar dish; `F18ED.3DG` slots `9`/`14`/`15`/`16` = tailhook, canopy, horizontal stabilators). |
| `0x40000` | `0x38`. Rest placement of the nested mesh at the u16 at `+0` (`0x5af920`). The u16 at `+2` is a pivot vertex, `+4` is flags (`0x04`/`0x01`/`0x02` XOR delta with `0xffff0000` for the three `+0x08/+0x0c/+0x10` start/end u16 angle pairs in turns of 2π/65536), `+6` is an `anim_state` slot id (`draw_ctx + 0x108`; e.g. `F18ED.3DG` slots `11/12/13/17/19` for flaps/ailerons/rudders/slats). When `anim_state` is null the start words are used directly; otherwise each pair interpolates by `state[slot] / 255` (`0x5f8a34`). Nine floats at `+0x14` are a 3×3 hinge frame `S`, and the matrix is `S * Euler(a0, a1, a2)` (`0x5c6d00`, then `0x5c7100`). A descendant vertex becomes `pivot + M * v`. Across all 533 files there are 60 `0x40000` nodes: 53 have start angles `(0, 0, 0)` and the 7 nonzero ones are symmetric `mode=1` control surfaces (`±40°`, `±45°`, `±30°`) centered at `0°` when `state = 128`. |
| `0x60000` | 2 bytes. Nested u16 at `+0`. |
| `0x70000` | `0x2c`. Nested u16 at `+0`. Hardpoint/attachment/sub-object socket: `+2` is a pivot vertex, `+4` is the station/slot id (`F14.3DG` has 6 slots `1..6`; `F18ED.3DG` has 16 unique slots across 43 nodes), `+6` is flags (`0x8000` or `0`), and `+8..+0x2b` holds a local rotation 3×3 (e.g. `±0.7071` for 45° canted pylons). Verified `F18ED.3DG` slots (1:1 world units, wingspan `±3.86`, length `10.49`): `11`/`35` (`±2.44`) outer wing, `14`/`32` (`±1.87`) mid wing, `17`/`29` (`±1.31`) inner wing, `21`/`27` (`±0.61`, 45° canted) fuselage cheeks, `23` (`0.00`) centerline, `0` (`-2.29`) nose gear, `1` (`+1.48`) main gear/hook, `2` (`+3.72`, `0x8000`) engine exhaust FX, `6` (`-4.24`, `0x8000`) nose/cockpit, `7` (`+0.34,+2.26`, `0x8000`) chaff/flare. `0x5b0140` evaluates that for animation/attachment and does not move mesh vertices. On `F18ED.3DG` the child u16 is 0. |
| `0xd0000` | `0x14`. Nested u16 at `+0`. |
| `0xe0000` | 4 bytes. The u32 is a dword offset. The nested stream starts at `payload + dword * 4`. |
| `0xf0000` | 4 bytes. Nested u16 at `+0`. |

`0x400`, `0x60000`, `0xd0000` and `0xe0000` have sizes in the loader and do
not occur in these 533 files. Every other type in the table does.

The handler table at `0x619f30` (indexed by `(type >> 16) & 0xf`) maps
`0x0`→`0x5af220`, `0x2`→`0x5af2e0`, `0x3`→`0x5af460`, `0x4`→`0x5af920`,
`0x5`→`0x5afc90`, `0x6`→`0x5afcf0`, `0x7`→`0x5afd20`, `0x8`→`0x5afda0`,
`0xd`→`0x5afe70`, `0xe`→`0x5aff30`, `0xf`→`0x5aff50`, and `0x1`/`0x9..0xc`
→`0x5e84c0`. (`0x10000` is handled inline by `0x5b0020`.)

### Drawing order

Each face chunk stores its own corners. The handler passes that list and
a count to `0x5aded0`. Chunks that share a stream are visited in the
order they are stored. After a low-type chunk is drawn, `0x5af220`
follows the nested u16 at payload `+2` before the next sibling. The
stream walker is `0x5b0020`. Type 0 ends a stream.

`0x10000` is handled inside that walker. It does not use the handler
table at `0x619f30`. Every other type does. The table index is
`(type >> 16) & 0xf`, and the handler returns the pointer of the next
chunk.

The payload is four u16s. `+0` is the middle child, `+2` is a section-C
index, and `+4` and `+6` are the two sides. A zero word is not followed.
When both side words are zero, only the middle child is followed. A walk
with no depth cap finds 43620 of these nodes, in 446 of the 533 files,
and none of them has both side words clear. 22796 have both sides, 15713
have only `+6`, and 5111 have only `+4`. The middle word is zero on 2141.
The viewer's depth limit of 12 reaches 39945 of the nodes.

When a side word is set, the walker calls `0x5b1f00` with the word
at `+2`. A zero return draws `+4`, then `+0`, then `+6`. Any other return
draws `+6`, then `+0`, then `+4`. Both sides are drawn. The call chooses
which side comes first, and the middle child stays between them. The
walker then continues at the next chunk in the same stream. Each child
is resolved from the payload through `ds:0xc39840`.

`0x5b1f00` reads one section-C record as a plane. The draw context is the
pointer at `ds:0xc39838`. Its first dword is the mesh, and section C is
at mesh `+0x22`. The value is `dot(xyz, point) - w`. The point is the
vec3 at draw-context `+0xb0`, `+0xb4` and `+0xb8`. The compare is `fldz`
then `fcompp`. The status mask `0x4500` is zero only when the value is
negative, and that case returns 0. A zero or positive value returns 1.
An unordered compare returns 1 as well. The address of the plane record
is stored at `ds:0xc38e48`.

The side is cached on the draw context. The dword at `+0x100` points at
one byte per plane index: bit `0x02` means the test has run, and bit
`0x04` is set for the nonzero return. The dword at `+0x104` points at
the stored float, with stride 8. A hit returns `byte & 4`. Callers test
that the same way they test a fresh return.

The same function gates a polygon. A zero return skips that face. The
index is the u16 at payload `+8` on `0x300`, `0x301`, `0x504` and `0xf00`,
and the u16 at payload `+0x0c` on `0x8000` and `0x8001`. An order node
does not drop a side.

Every order-node index falls inside section C. `xyz` is unit length on
41380 of them. The other 2240 are shorter, often `0.707` or `0.5`. The
fourth float is nonzero on 41857. The polygon plane indices are in range, those records are unit length,
and their fourth float is usually a distance. On `LAND01.3DG` the four quads index the four
plane records.

The point is not a field in the mesh. The stores at `0x589848`,
`0x589866` and `0x589884` write it as the first vector of nine floats
at draw-context `+0xb0` through `+0xd0`. Those nine floats are copied to
`ds:0x6ffc9c`, and the six dwords at `+0x50` are copied to `ds:0x6ffc48`.
Doubles at `+0x80`, `+0x88` and `+0x90` are stored as floats at
`ds:0x6ffc90`, `0x6ffc94` and `0x6ffc98`. The routine was entered
mid-body, so the point is not tied to a named source.

The viewer follows `+6`, then `+0`, then `+4` on every order node. That
is the order of a nonzero return. It draws a face the plane test would
skip. Opaque meshes are separated by the depth test `GL_LESS`.

### What is drawn

`0x8001` and `0x8000` polygons use the texture named by the byte at
`+0x12`. The file is looked up beside the mesh, case-insensitive. `0x300`,
`0x301` and `0xf00` polygons are untextured. The sets are different
geometry. An `0xf00` corner carries the section-A blend above and has no
stored normal, so that shade is the polygon normal.
Where a corner carries a section-C normal, that normal is the one drawn.
Corners of one face that differ are interpolated, which is the smooth
shade. A face with a single section-D index keeps that normal on every
corner, so it stays flat. A corner with no normal uses the polygon's own
normal. A `0x40000` copy rotates the stored normal by the same matrix as
the position and does not add the pivot.
Faces reached through a `0x40000` node are drawn at that node's rest
placement. The viewer copies those vertices, so the rest of the mesh keeps
the positions stored in the file.

* `F18ED.3DG`: 3664 vertices, 4572 textured faces and 728 plain faces.
  The local-space stores under its sixteen `0x40000` nodes sit on the
  airframe. Wingtip missiles point along the fuselage. Its 74 `0xf00`
  records all set flag bit `0x80`, so they add no faces.
* `BEAR.3DG`: 2446 vertices, 3616 textured faces and 3248 plain faces,
  2304 of them `0xf00`. Those are the pale propeller discs. The same
  chunk draws the discs on `C130.3DG` (1152) and `V22.3DG` (648).
* `120MMB.3DG`: 188 vertices, 308 plain faces that form the gun, 6
  textured faces.
* `BTR6RB.3DG`: 355 vertices, 141 textured faces for the camouflage, the
  grill, the doors and the wheels, and 183 plain faces for the lower hull.
* `LAND01.3DG`: 8 vertices, 4 plain quads, an open box. Each quad sets
  flag bit `0x01` and the file has no section D, so the shade is the
  polygon normal. The u16 at `+8` is 0, 1, 2 and 3, the four plane records.
* `BL02B.3DG`: one textured quad (`CRATR128.PCX`).
* `ICE15.3DG`: one textured pentagon (`Iceberg.pcx`).
* `AEND01B.3DG`: 9 textured quads, the runway end. 56 of its 76 vertices
  are still unused.

A file with 3 or 4 vertices and no face chunk is drawn as one polygon in
vertex order, with the first texture when it has one. `BUCAMELB.3DG` (four
vertices, `SPLAT.PCX`) and `ATAXI10B.3DG` (three vertices) are the only two.
That polygon is a viewer rule for a splat. The loader has no chunk that
says so.

The same check leaves 21 meshes with vertices and nothing to draw. They
stay blank. They are towers, lights and radars, and they have no `0x300`,
`0x301`, `0x8000`, `0x8001` or `0xf00` polygon.

Pictures are PCX (8-bit, one plane, palette marker 12), uncompressed BMP
(8-bit or 24-bit), and uncompressed TGA (24-bit or 32-bit). The viewer
fits them in the window. On an 8-bit PCX, palette index 0 is transparent.
That is the background around a wheel, a crater, and an insignia. The
stored color of that index is not always black.

### Resolved items

The 21 files with vertices and no polygon chunks all start with `0x50000`
LOD nodes containing only `0x100` (lights) and `0x200` (lines):

* 12 `LTGR*B.3DG` files are runway/airport light groups (`0x100` only).
* 9 tower/mast/pylon files (`BURTOW2B`, `BURTOWRB`, `BUSRAD1B`, `BUVOLTB`,
  `RTOWER2B`, `RTOWERB`, `SRAD01B`, `SRAD02B`, `VOLTB`) are wire/antenna
  structures built from `0x200` segments plus beacon lights (`0x100`).

The per-vertex byte multiplier at `0x10bf6f8` is updated by `0x5aa310`:
the input float is clamped to `[0.0, 1.0]` (`0x5f8520..0x5f854c`) and
multiplied by `0.00390625` (`1/256`, `0x5fa60c`).

### Still unknown

The plane-test point is the vec3 at draw-context `+0xb0`. It is written
with the transposed 3×3 basis at `+0xb0` through `+0xd0` by `0x589848`.
The routine's entry was not found, so that vector has no named source.

Also left out of the viewer on purpose:

* Section A on `0x301` and `0x8000`. The table is expanded, and `0xf00`
  uses it. Those two chunks can copy a vector into the emit record as
  well. The viewer does not.
* The per-vertex byte bias (`byte * (clamped / 256)`).
* The light callbacks themselves. `0x5b1bc0` only supplies the stored
  normal. The callback list is filled at runtime and writes the lit
  color. The viewer uses a Lambert shade of that normal, from both sides.
* The texture-record u32 at `+0x14`, and the unit of the floats at `+0x18`
  and `+0x1c`. The `2^-19` scale is in the loader. The unit is not.
* The atlas UV base. When an `0x8000` flag bit `0x04` is set, the corner
  floats are added to a frame stored on the texture record. The viewer
  uses the corner floats alone. Burner sheets on `F18ED.3DG` are this
  chunk, and some of their UVs fall outside 0..1, which repeats.
* Chunk `0x200`. The two file vertices are inputs. The submitted segment
  is computed, so it is not drawn. Chunk `0x504` is a real polygon, and
  it is drawn only in the passes where bit 0 of `0x10bfc88` is clear.
  The viewer does not pick a pass. `0x100` is one vertex and is not
  filled in as a polygon.
* `0x30000`. It carries the same angle words as `0x40000` and no 3×3. It
  is not applied. `0x70000` is runtime part state, not a bind pose.
* The `0x10000` side order and the polygon skip in `0x5b1f00`. The viewer
  follows `+6`, then `+0`, then `+4`, and it draws every face that passes
  the other checks.
* A second pass after the polygon is submitted, taken only when the global
  at `0xc3935c` is set. On an `0x301`, an `0x504` and an `0xf00` it
  transforms the section-C record indexed by the word at `+8`. On an
  `0x8000` the index is the word at `+0x0c`. That record is the one
  `0x5b1f00` tested. The ordinary shade does not use that path.
* The animated limits on a `0x40000` node. The picture is the rest pose.
* 266 vertices of `F18ED.3DG` and 56 of `AEND01B.3DG` belong to no drawn
  polygon. They are not fanned into faces.

## Other files

All other formats in the install (terrain `.SMP`/`.TIL`/`.C1U`/`.C2U`/`.C4U`/`.H4U`/`.RDU`,
instances `.INS`, families `.FAM`, plug-ins `.PLG`, containers `.CMF`/`.MCF`/`.FPF`,
archives `.CMP`/`.RWV`, binary `DBF\0`/`WLF\0`/`FNC\0` tables in `Data/*.DAT`,
sidecars `.WAK`/`.SPN`/`.TWP`/`.FLT`/`.VUE`, fonts `.FNT`, localization `.LNG`/`.MTF`,
movies `.WVE`/`.SMK`, and runtime state) are documented in [formats.md](formats.md).
Note that `Data/FAIRDB.DAT` and the other `F*DB.DAT` files are **not** dBase III;
they use a 20-byte `DBF\0` header followed by fixed-size binary C structs.

## Viewer

`src/view` builds as the `fa18view` package. Drag orbits a mesh, the wheel
zooms, and Left and Right move through the directory. Keys 1, 2 and 3 show
the textured faces, the plain faces, or both. W draws edges. T switches
between both sets and the textured set. Y is up, which is the axis of the
file.
