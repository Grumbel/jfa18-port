<!--
SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
-->

# Game data formats

Complete inventory of the 1718 files in a Jane's F/A-18 1.01F install,
with header layouts, record sizes, and cross-references verified against
the installed files and `F18.exe`.

For the `.3DG` 3D mesh format and the viewer, see [assets.md](assets.md).

## World units and coordinates

Every 3D position and distance in terrain, instances, wakes, and `.3DG`
meshes uses the same left- or right-handed Y-up "F18 unit":

* `0.17411` world units per foot (`NCAPE.SMP+0x0c`), or `5.7435` ft
  (`1.75062` m) per world unit.
* One `NCAPE.SMP` terrain cell is `285.61329285393253` world units
  (`0x5f8700`), which is `500.000 m` (`1640.42 ft`).
* A full North Cape map is `2880 × 2880` cells = `1440 km × 1440 km`
  (`822566 × 822566` world units).
* Rotations in `.3DG` `0x40000` nodes and `NCAPE.INS` instances are `u16`
  turns of `2π / 65536`.

## Roadmap to a standalone 3D flight renderer

| Layer | Formats | Status |
| --- | --- | --- |
| 3D models & textures | `.3DG`, `.PCX`, `.BMP`, `.TGA` | Parsed, articulated, lit, and rendered by `fa18view` (533/533 clean) |
| Terrain mesh & textures | `NCAPE.SMP`, `NCAPE.TIL`, `NCAPE.RDU`, `LANDPAL.PCX`, `SKYPAL/OVERCAST/STORMY.PCX` | Height, slope shade, UV orientation flags, 4×4 road masks, outer ring, and PCX sky LUTs rendered |
| Moving-map / overview | `.C1U`, `.C2U`, `.C4U`, `.H4U`, `.RDU` | Layout verified; `.RDU` 4×4 LSB row-major road masks rendered |
| Static world objects | `NCAPE.INS`, `NCAPE.FAM`, `Ncape/PLUGIN/*.PLG` | 100% resolved (3237/3237) and rendered on terrain |
| Entity databases | `Data/F*DB.DAT`, `Data/NCAPELAB.DAT`, `Data/FENCE.DAT` | Names, `.3dg` models, loadouts, borders, and 53 theater labels decoded & used |
| Missions & campaigns | `.CMF`, `.MCF`, `.FPF` (`CChunkFile`) | DCL unpacker verified; flights, routes, loadouts, time-of-day & weather (148/148) rendered |
| Effects & sub-parts | `.WAK`, `.SPN`, `.TWP`, `.VUE` | `.WAK` ship wakes rendered; `.SPN`/`.TWP`/`.VUE` verified |
| Audio & video | `SOUNDZ.RWV`, `.WAV`, `.WVE`, `.SMK` | Catalog verified |
| UI & archives | `.CMP`, `.FNT`, `.LNG`, `.MTF`, `.MMF`, `.PRF` | `BBF2` `.FNT` fonts decoded and rendered in HUD overlay |

## Extension census

| Extension | Count | Directory | Format |
| --- | ---: | --- | --- |
| `.3dg` | 533 | `Ncape/OBJECTS` | 3D meshes ([assets.md](assets.md)) |
| `.pcx` | 431 | `Ncape`, `Cockpits` | ZSoft PCX images and palettes (index 0 transparent on 8-bit) |
| `.cmf` | 152 | `Campaign/MISSION`, `Mission`, `Training`, `Data` | `CChunkFile` mission (`0x10`) |
| `.lng` | 148 | `Lng` | Localized mission strings (`LNG\0`) |
| `.plg` | 100 | `Ncape/PLUGIN` | Plug-in world-object groups |
| `.fpf` | 64 | `Resource/PILOTS` | `CChunkFile` pilot profile (`0x20`) |
| `.cmp` | 37 | `.`, `Wrapper`, `Campaign` | `SKUNKCMP` archive catalog |
| `.lot` | 26 | `Data`, `Resource` | 920-byte Instant Action presets |
| `.wve` | 26 | `Movies` | EA `SCHl` movie |
| `.dat` | 25 | `Data`, `Ncape`, `Mission`, `Training`, `Resource` | Binary `DBF\0`/`WLF\0`/`FNC\0` tables, `OBJINIT.DAT`, or CRLF `VITPIT`/`VFRAME` text |
| `.mtf` | 24 | `Lng` | Movie subtitle/text file |
| `.wak` | 24 | `Ncape/OBJECTS` | Ship wake emitter points |
| `.bmp` | 21 | `Data`, `Resource`, `Wrapper` | Windows bitmap |
| `.dll` | 18 | `.` | Win32 engine DLLs (`SKUNK*.DLL`, `WRAPPER.DLL`, etc.) |
| `.txt` | 12 | `Data`, `Resource` | Plain CRLF text catalogs (`VEH.TXT`, `WEP.TXT`, etc.) |
| `.flt` | 12 | `Ncape/OBJECTS` | MultiGen OpenFlight (`db`) source models |
| `.spn` | 10 | `Ncape/OBJECTS` | Sub-part/gear `.3dg` spawn list |
| `.mcf` | 5 | `Campaign` | `CChunkFile` campaign (`0x40`) |
| `.fnt` | 4 | `Cockpits` | `BBF2` bitmap font |
| `.twp` | 4 | `Ncape/OBJECTS` | 16-byte carrier deck/tower ID list |
| `.zip` | 3 | `Joystick` | Joystick profiles |
| `.rsc` | 3 | `Resource` | 39,484-byte squadron/pilot resource table |
| `.ini` | 2 | `.` | Keyboard bindings (`F18KEYS.INI`, `F18KEYSG.INI`) |
| `.ifr` | 2 | `Data`, `Resource` | `ifpr` DirectInput force-feedback presets |
| `.old`, `.bak` | 3 | `Data`, `Ncape/OBJECTS` | Backup copies |
| `.vue` | 2 | `Ncape/OBJECTS` | Camera/view metadata |
| `.smk` | 2 | `Sound` | Smacker video/audio |
| `.wav` | 2 | `Sound` | RIFF WAVE audio |
| `.mmf` | 2 | `Resource` | `SMF\0` mission builder file |
| `.exe` | 1 | `.` | `F18.exe` 1.01F (no-CD) |
| `.c1u`, `.c2u`, `.c4u` | 3 | `Ncape` | Moving-map RGB565 tile pyramids |
| `.h4u` | 1 | `Ncape` | Coarse tiled height + flag grid |
| `.rdu` | 1 | `Ncape` | Road/highway network overlay mask |
| `.smp` | 1 | `Ncape` | Primary 3D terrain height & tile grid |
| `.til` | 1 | `Ncape` | Terrain tile texture atlas (256 px wide) |
| `.fam` | 1 | `Ncape` | Object family/model index |
| `.ins` | 1 | `Ncape` | Static world-object instances |
| `.wbd` | 1 | `Ncape` | World builder metadata (`0xbeef0005`) |
| `.tga` | 1 | `Ncape/OBJECTS` | Uncompressed TGA image (`SPUFF.TGA`) |
| `.rwv` | 1 | `Sound` | `SOUNDZ.RWV` raw PCM catalog |
| `.log`, `.mlf` | 2 | `Resource` | Runtime log and mission log |
| `.prf` | 1 | `Resource` | `BPF\0` map display preferences |
| `.cuf`, `.cgf`, `.mds`, `.mdf`, `.st1` | 5 | `Resource` | Active mission runtime state files |

## Terrain (`Ncape/NCAPE.*`)

All integers are little-endian. Compressed variants swap the last letter
to `z` (`.c1z`, `.c2z`, `.c4z`, `.h4z`, `.rdz`); `F18.exe` at `0x5e3070`
tries the `z` extension first and falls back to `u`.

### Primary height & tile grid (`NCAPE.SMP`, 66,355,300 B)

Loaded by `0x5cffc0` / `0x5cfe00` and sampled by `0x5d00b0`.

Header (40 bytes, `0x00..0x27`), read into `0x1152288`:

| Offset | Type | Meaning |
| --- | --- | --- |
| `0x00` | `u32` | Magic `0xbeefcafe` |
| `0x04` | `u32` | `0` |
| `0x08` | `f32` | Cell size in world units (`285.61328`) |
| `0x0c` | `f32` | World units per foot (`0.17411`) |
| `0x10` | `u32` | Grid width in cells (`2880`), copied to `0x61bfa4` |
| `0x14` | `u32` | Grid height in cells (`2880`) |
| `0x18` | `u32` | Block count X (`960 = 2880 / 3`), copied to `0x61bfa8` |
| `0x1c` | `u32` | Block count Y (`960 = 2880 / 3`) |
| `0x20` | `u32` | Table start offset (`40 = 0x28`) |
| `0x24` | `u32` | Cell data start offset (`100 = 0x64`) |

Bytes `0x28..0x63` (60 bytes) are read into `0x1152f10` (15 `u32` entries:
palette indices in byte 0, flags `0x80000000` / `0x40000000` in byte 3).

Data starts at `0x64` (`66,355,200` bytes = `960 × 960` blocks × `9` cells
× `8` bytes). Cells are stored in **3×3 blocks**, row-major over blocks
and row-major within each 3×3 block:

```
offset(r, c) = 0x64 + (((r / 3) * 960 + (c / 3)) * 9 + (r % 3) * 3 + (c % 3)) * 8
```

Each 8-byte cell:

| Offset | Type | Meaning |
| --- | --- | --- |
| `+0x00` | `u8` | Surface/orientation flags: low 3 bits encode the tile UV transform (`bit 0` = flip U, `bit 1` = flip V, `bit 2` = swap U/V, applied flip-then-swap; cuts coastline edge seam error from `17.21` to `9.68` across 26,833 edges); high nibble encodes surface class (e.g. `0x20` water, `0x50` land, `0xa0` coast/slope) |
| `+0x01` | `u8` | Baked directional slope shade (`0xab..0xff`; `0xe0` flat/ocean, `0xc0` shadowed slopes, `0xff` sunlit slopes) |
| `+0x02` | `i16` | Elevation in terrain units (`0` at sea level, max ~`1069`) |
| `+0x04` | `u16` | Tile index into `NCAPE.TIL` (`0..1023`, 904 max used in North Cape) |
| `+0x06` | `u16` | Local maximum elevation (`>= +0x02` everywhere, max ~`1079`, used for culling/bounds) |

The high nibble (`+0x00 >> 4`, bit 3 is always `0`) classifies the
terrain surface: `0..2` water (`h = 0`), `3..4` lakes/fjords, `5/7/15`
tundra/grassland/forest, `6/9` scrub/urban/beach, `8` highland forest,
`10..11` coastline, `12` rock/mountain, `13` snow (`h_avg = 598`,
bright grey-white), and `14` sea ice/shallow coast.

The normal computation in `0x5d02b4` forms
`(h[c] - h[c+1], 285.61328f, h[r] - h[r+1])`.

### Terrain tile atlas (`NCAPE.TIL`, 1,349,088 B)

Read in full (`0x1495e0` bytes) by `0x5c805a`. Pixels are 8-bit indices
into `Ncape/LANDPAL.PCX`.

* `0x0000..0x15df` (5,600 bytes): skipped by the main loader at `0x5c80a6`;
  holds reduced-resolution mip/lookup data (including 4×4 patterns from
  `0x1200..0x15df`).
* `0x15e0..0x1495df` (1,343,488 bytes = `5248 × 256`): 256-pixel-wide
  8-bit texture atlas.
  * Indices `0..0x41f` (1,056 tiles): `32 × 32` tiles in 8 columns × 132 rows.
    `off = 0x15e0 + ((i & ~7) * 32 + (i & 7)) * 32`, row stride `256`.
  * Indices `0x420..0x45f` (64 tiles): `64 × 64` tiles in 4 columns × 16 rows.
    `off = 0x15e0 + (((i & ~3) - 0x318) * 64 + (i & 3)) * 64`, row stride `256`.

### Moving-map & coarse grids (`.C1U`, `.C2U`, `.C4U`, `.H4U`, `.RDU`)

All five files are **headerless** grids of **`86 × 86` `u16` blocks**
(`85 × 85` payload pixels plus a 1-pixel border, matching the constant
`0x5fc5d0 = 1 / (85 × 285.61329285393253)`):

| File | Grid | Block size | Bytes | Pixel meaning |
| --- | --- | --- | ---: | --- |
| `NCAPE.C1U` | `34 × 34` | `86 × 86` | 17,099,552 | RGB565 moving-map color (1 px = 1 cell) |
| `NCAPE.C2U` | `17 × 17` | `86 × 86` | 4,274,888 | RGB565 moving-map color (1 px = 2 cells) |
| `NCAPE.C4U` | `9 × 9` | `86 × 86` | 1,198,152 | RGB565 moving-map color (1 px = 4 cells) |
| `NCAPE.H4U` | `9 × 9` | `86 × 86` | 1,198,152 | Low 11 bits elevation (`0..2047`), top 2 bits flags (`0xc000`) |
| `NCAPE.RDU` | `34 × 34` | `86 × 86` | 17,099,552 | 4×4 sub-cell 1-bit road mask (LSB row-major: bit `sr*4 + sc` = sub-cell `(sr, sc)`, 125 m resolution; verified 88.3% H / 87.5% V continuity and 93.8% on-land vs 3.1% transposed) |

In `C4U` (`2880/4 = 720`), block column 8 has 40 valid pixels and 46 zero
padding pixels. In `C2U` (`2880/2 = 1440`), block column 16 has 80 valid
pixels and 6 zero padding pixels.

### Terrain palettes & sky backdrops (`Ncape/*.PCX`)

8-bit PCX files storing terrain color lookup tables and sky gradient
palette sheets: `LANDPAL.PCX` (128×128 terrain palette), `FIREPAL.PCX`,
and 800×600 weather sky LUT sheets (`SKYPAL.PCX`, `OVERCAST.PCX`,
`STORMY.PCX`). Each sky sheet stores 6 dithered vertical gradient
columns (centers `x = 190, 260, 326, 396, 464, 536`, rows `y = 115..525`,
horizon at top → zenith at bottom) spanning night/pre-dawn → sunrise/
sunset → morning → midday.

### Virtual cockpit layouts (`Data/VITPIT*.DAT`, `Data/VFRAME*.DAT`)

Plain CRLF text files placing the 3D cockpit MPD screens and clickable
controls in F18 world units:

* `MPD <idx>: UL (x,y,z) LR (x,y,z)` — upper-left and lower-right corners
  of each multi-purpose display quad.
* `Button var <id> Center (x,y,z) Radius <r> States <s0 s1 ...>` —
  interactive cockpit button/switch sphere and valid state indices.

### World builder metadata (`NCAPE.WBD`, 5,399 B)

Header: `u32 magic = 0xbeef0005`, `u32 0`, `u32 width = 130`,
`u32 height = 97`. Remaining bytes store source build paths and editor
flags (not needed at runtime).

## World objects (`NCAPE.INS`, `NCAPE.FAM`, `Ncape/PLUGIN/*.PLG`)

### Instances (`NCAPE.INS`, 372,258 B)

A stream of length-prefixed records terminated by `u32 0`:
`u32 payload_len`, followed by `payload_len` bytes. North Cape contains
4,235 records (`3952` × 82 B, `281` × 110 B, `2` × 170 B), ending at
offset `372,254`.

Common fields of an 82-byte payload:

| Offset | Type | Meaning |
| --- | --- | --- |
| `0x00` | `u32` | `0` |
| `0x04` | `u32` | `0` |
| `0x08` | `u32` | Instance ID (even sequence `2, 4, 6, ...`) |
| `0x0c` | `u32` | Sub-count / flag (`0` or `1`) |
| `0x10` | `u32` | Kind/flags (`0x1000` group, `0x12` concrete object, `0x1800` extended 110 B) |
| `0x14` | `f64 × 3` | World position `(x, y, z)` in F18 units |
| `0x2c` | `u16 × 3` | Euler angles (`2π / 65536` turns): `(pitch_X, roll_Z, yaw_Y)` |
| `0x32` | `u16` | Tile/cell X index |
| `0x34` | `u16` | Tile/cell Y index |
| `0x36` | `u16` | Model ID indexing `NCAPE.FAM` (verified **3,237 / 3,237** concrete objects) |
| `0x38` | `u16` | `0` |
| `0x3a` | `u32 × 6` | Links / next IDs and flags |

### Families (`NCAPE.FAM`, 66,988 B)

Starts with 256-byte family group blocks (`char name[15]`, `u8 count`,
48-byte `.3dg` slots), followed at **`0x0fa0`** by a stream of
length-prefixed model records (`u32 payload_len`, then `payload_len`
bytes) terminated by `u32 0` at `0x105a8`:

* **404** records in North Cape (`len` = `138`..`242`).
* `+0x00`: `u32 kind` (`0` normal, `1` runway/taxiway with polygon)
* `+0x04`: `char description[48]`
* `+0x34`: `u32 id` (matches `NCAPE.INS` `+0x36`)
* `+0x38`: `u32 rflag` (`0`, `2`, `3`, or `4`)
* `model_off = 0x66 + (8 if rflag in (2, 3) else 0x68 if rflag == 4 else 0)`:
  * `model_off + 0`: `char model_name[21]` (intact `.3dg` stem)
  * `model_off + 21`: `char wreck_name[11]` (destroyed `.3dg` stem)

`NCAPE.FAM` `rflag` values are `0` (322 normal static objects), `2` (20
radar / command vehicles such as `SA10RDRR`, `SA11RDRR`, `HAWKUSR`,
`COMBNKB`), `3` (29 SAM/AAA launchers such as `SA10RR`, `SA11RR`, `HAWKUS`,
`AAA23B`, `AAA85B`), and `4` (33 runway/taxiway slabs).

Both `NCAPE.INS` and the embedded `SMF\0` `INS` block share four
length-prefixed record types sharing the header `+0x08 u32 id`,
`+0x0c u32 type`, `+0x10 u32 flags`, `+0x14 f64 x,y,z`,
`+0x2c u16 rx,ry,rz`, and `+0x36 u16 fam_id`:

* `len == 82` (`type == 0`): standalone object (`NCAPE.INS` has 3,952; all
  3,237 non-`0x1000` records resolve to existing `.3dg` files).
* `len == 110` (`type == 1`): plug-in / group container header (`f64 x,y,z`
  center at `+0x14`, bbox at `+0x4a`; `NCAPE.INS` has 281).
* `len == 170` (`type == 2`): radar / command node linking child launcher
  IDs at `+0x58` (`NCAPE.INS` has 2).
* `len == 90` (`type == 3`): child weapon / launcher referencing its parent
  radar/command ID at `+0x46`.

Top placed static models in `NCAPE.INS` include `WARE01B.3DG` (150),
`BUNKER3B.3DG` (107), `SMBLDB.3DG` (92), `LTGRS01B.3DG` (91), `FUEL3B.3DG`
(88), and `ARUN01B.3DG` (71).

### Plug-ins (`Ncape/PLUGIN/*.PLG`, 100 files)

Pre-built object clusters (SAM sites, AAA batteries, airbases). A 40-byte
header (`u32[2] = 0`, `f64`, `f64`, `u32`, `u32`, `u32`, `u32`) followed at
`0x28` by a `u32 0`-terminated stream of length-prefixed instance records
in the exact same format as `NCAPE.INS` (`82`, `90`, `110`, and `170`
bytes). Verified **100/100** `.PLG` files end-to-end with zero leftover
bytes. When a `.CMF` mission is saved, each placed `.PLG` is baked directly
into the `SMF\0` embedded `INS` block (`Iron Hand.cmf`: 6 × `110B` headers,
9 × `170B` radars/cmd, 24 × `90B` launchers, 15 × `82B` static objects;
`1A01AE.CMF`: 60 × `110B`, 100 × `170B`, 337 × `90B`, 209 × `82B`).

## Chunked containers (`CChunkFile`: `.CMF`, `.MCF`, `.FPF`)

Missions (`.CMF`), campaigns (`.MCF`), and pilot files (`.FPF`) share a
single container format managed by `SKUNKCMP.DLL`'s `CChunkFile`:

Header (`0x110` = 272 bytes):

| Offset | Type | Meaning |
| --- | --- | --- |
| `0x00` | `u32` | Format ID: `0x10` = `.CMF` mission, `0x20` = `.FPF` pilot, `0x40` = `.MCF` campaign |
| `0x04` | `u32` | Version (`1` for `.CMF`/`.MCF`, `0` for `.FPF`) |
| `0x08` | `u8[256]` | Fixed header data / thumbnail |
| `0x108` | `u32` | Chunk count |
| `0x10c` | `u32` | Offset to trailing directory table |

Chunk payloads start at `0x110`. The directory at `table_offset` holds
`chunk_count` × 32-byte records:

| Offset | Type | Meaning |
| --- | --- | --- |
| `0x00` | `u32` | Chunk ID |
| `0x04` | `u32` | Data offset from start of file |
| `0x08` | `u32` | `1` if PKWARE DCL implode compressed, `0` if raw |
| `0x0c` | `u32` | Uncompressed size |
| `0x10` | `u32` | Stored size |
| `0x14` | `u32` | Flags |
| `0x18` | `u32 × 2` | Reserved (`0`) |

Known `.CMF` chunk IDs (all verified with PKWARE DCL `explode` on
`DEFAULT.CMF`, `INSTANT2.CMF`, and `1A01AE.CMF`):

* `0x0010`: core mission state, an embedded **`SMF\0`** file:
  * `+0x00`: `char magic[4] = "SMF\0"`, `u32 version = 0x2194`, `u32 = 2`, `u32 = 1`
  * `+0x10`: `u32 ins_block_size` (length of embedded mission object block)
  * `+0x14`: `u32 header_tail` (`4`), followed at `+0x18` by `ins_block_size` bytes of length-prefixed instance records (same layout as `NCAPE.INS`)
  * After `ins_block`:
    * Map bounding box (`tail+0x08..+0x1f`): 6 × `u32` in **feet** (`min_x, min_z, max_x, max_z, world_max_x, world_max_z`; default `0x47fd17` = 4,717,847 ft). Note: 62 campaign missions insert an extra block before `tail`; searching for the `(0x47fd17, 0x47fd17)` pair locates `tail+0x18` reliably across all **148/148** `.CMF` files.
    * Briefing text/header, including environment fields (verified **148/148** `.CMF` files):
      * `tail+0x90`: `u16` start time as `(hour << 8) | minute` (`u8 minute` 0..59 at `+0x90`, `u8 hour` 0..23 at `+0x91`; e.g. `0x0c05` = `12:05`, `0x021e` = `02:30`, `0x172d` = `23:45`)
      * `tail+0x94`: `u32` weather preset (`0` = Clear, `1` = Fair/Scattered, `2` = Overcast, `3` = Foul, `4` = Heavy/Storm)
      * `tail+0x98`: `u32` cloud/wind/visibility parameter (`0..8`)
    * Followed by `u32 n_aircraft`
    * **Aircraft array** (`n_aircraft` × `156`-byte slots, verified on `INSTANT2.CMF`, `Sink Rebel Destroyer.cmf`, `Iron Hand.cmf`, `Alpha Strike.cmf`, and `1A01AE.CMF`):
      * `+0x04`: `u32 altitude_ft`
      * `+0x10`: `u32 speed_kts` (e.g. `450` fighters, `300` Bear, `250` E-2C, `200` A-50U, `0` deck/parked)
      * `+0x14`: `u32 fairdb_id` (matches `FAIRDB.DAT` `+0x00` record ID, e.g. `61` = F/A-18E → `f18ed.3dg`)
      * `+0x20`: `u32 side` (`0` red, `1` blue, `2` neutral)
      * `+0x24`: `u32 flight_size` (`1..8` on lead slot, `0xffffffff` on wingmen)
      * `+0x28`: `u32 route_idx`
      * `+0x60`: `u32 loadout_idx` (indexes the preset array in `Data/FNLOADDB.DAT` via `FAIRDB.DAT+0x84`)
    * **Plug-in array**: `u32 n_plugins`, followed by `n_plugins` × `68`-byte (`0x44`) records naming `Ncape/PLUGIN/*.PLG` files at `+0x08` (e.g. `SA18.PLG`, `SA10B.PLG`, `HAWKMED.PLG`, `GCI_SML2.PLG`)
    * **Mobile unit array** (ships & vehicles): `u32 n_mobile`, followed by `n_mobile` variable-length records:
      * `+0x00`: `u32 index`, `+0x04`: `u32 side`, `+0x08`: `u32 db_id` (`FSHIPDB.DAT` when `kind == 2`, `FVEHIDB.DAT` when `kind == 1`), `+0x0c`: `u32 count`
      * `+0x1c`: `u32 kind` (`1` = vehicle, `2` = ship)
      * `+0x20`: `char name[32]` (`"CVN-76 USS Reagan"`, `"DD1"`, `"SA-8"`, ...)
      * `+0x94`: `u32 n_wp`
      * `+0x9c`: `n_wp` × `80`-byte (`0x50`) waypoints (`+0x1c`: `i32 x_ft, i32 y_ft, i32 z_ft`)
    * **Route table**: `u32 n_routes`, followed by `n_routes` × `12`-byte records (`u32 lead_ac_idx, u32 first_wp, u32 wp_count`). Verified `last.first_wp + last.wp_count == n_wp` across `INSTANT2.CMF` (4), `Sink Rebel Destroyer.cmf` (4), `Iron Hand.cmf` (8), `Alpha Strike.cmf` (33), and `1A01AE.CMF` (76).
    * **Aircraft waypoint table**: `u32 n_wp`, followed by `n_wp` × `76`-byte (`0x4c`) waypoints (`i32 x_ft, i32 alt_ft, i32 z_ft, i32 speed_kts, ...`; multiply feet by `0.17411` for F18 world units)
    * Debriefing summary and condition strings (`"Summary"`, `"Debrief Statement"`)
* `0x0050`: mission summary/strings (e.g. `1a01ae.bmp`, briefing audio `.wav`, short description)
* `0x0060`: 10,924-byte fixed block (`u32 31` followed by 10,920 zero bytes on `Iron Hand.cmf`, `Alpha Strike.cmf`, and `1A01AE.CMF`)
* `0x0070`: mission metadata/text (`1A01AE` + summary)
* `0x0102`: 276,534-byte 384×240 24-bit BMP briefing map (optional)
* `0x0118`: 132-byte mission config (matches `Resource/F18Mission.cgf`)
* `0x0120`: 276,534-byte 384×240 24-bit BMP target image (optional)

Known `.MCF` chunk IDs (verified on `GRAND.MCF`):

* `0x0122`: 91,232-byte 174×174 24-bit BMP campaign map/image
* `0x0124`: 91,232-byte 174×174 24-bit BMP campaign overlay/image
* `0x0126`: campaign definition (`"Grand Campaign"`, briefings, resources, node/phase graph)

Known `.FPF` chunk IDs: `0x0000`, `0x0005`, `0x0011`, `0x0012`.

## Archives (`SKUNKCMP` `.CMP` and `Sound/SOUNDZ.RWV`)

### `.CMP` catalogs (37 files)

Used by `CREDITS.CMP`, `Wrapper/*.CMP`, and `Campaign/*.CMP`.

* `0x00`: `u32 count`
* `0x04`: 16 zero bytes
* `0x14`: `count` × 92-byte (`0x5c`) directory records:
  * `+0x00`: `char name[64]` (NUL-terminated)
  * `+0x40`: `u32 uncompressed_size`
  * `+0x44`: `u32 compressed_size`
  * `+0x48`: `u32 data_offset`
  * `+0x4c`: `u32 crc_or_hash`
  * `+0x50`: `u32 index`
  * `+0x54`: `u32 0`
  * `+0x58`: `u32 flags` (`1` = PKWARE DCL implode compressed)

Verified on `CREDITS.CMP` (9 entries): entry 0 starts at `4 + 16 + 9 × 92 = 848`
and entry 8 ends at `1,883,342`, the exact file size. Payloads start with
`0x01 0x06` (PKWARE Data Compression Library 1.11 binary implode, 4 KB
dictionary).

### `Sound/SOUNDZ.RWV` (181,242,399 B)

Signed raw PCM catalog (`SKUNKSND.DLL`).

* `0x00`: `u32 magic = 0xcffccffc`
* `0x04`: `u32 version = 0x3d01`
* `0x08`: `u32 0x4400`
* `0x0c`: `u16 count1 = 3808`, `u16 count2 = 3808` (actual `.wav` table
  contains **15,633** consecutive 84-byte entries starting at `0x10`)

Each 84-byte (`0x54`) entry:

* `+0x00`: `char name[32]` (NUL-terminated, padded with `0xff` or `0x00`)
* `+0x20`: `u32 × 5` (index, link/next, flags)
* `+0x34`: `u32 data_offset` (first payload at `1,462,288`)
* `+0x38`: `u32 data_size`
* `+0x3c`: `u32 × 2` (checksum/timestamp, flags)
* `+0x44`: `WAVEFORMATEX` (tag `1` PCM, `1` channel, `11025` Hz, `8`-bit)

Sample data is headerless unsigned 8-bit PCM (`0x80` = silence).

## Binary database tables (`Data/*.DAT`)

NOT dBase III. All `DBF\0`, `WLF\0`, and `FNC\0` files share a 20-byte
header: `char magic[4]`, `u32 date_mmddyy` (`71697` = 07/16/97,
`101097` = 10/10/97, `102897` = 10/28/97), `u32 major = 1`, `u32 minor = 0`,
`u32 count`, followed by `count` fixed-size C structs:

| File | Magic | Count | Record bytes | `.3dg` match | Key offsets |
| --- | --- | ---: | ---: | --- | --- |
| `FAIRDB.DAT` | `DBF\0` | 88 | 596 | 60/88 | `+4` name, `+132` (`0x84`) `FNLOADDB` id, `+140` `.3dg`, `+172` stem, `+204` shadow, `+576` short code |
| `FSHIPDB.DAT` | `DBF\0` | 22 | 972 | 22/22 | `+4` name, `+96` model, `+128` wreck |
| `FVEHIDB.DAT` | `DBF\0` | 62 | 260 | 49/62 | `+4` name, `+88` model, `+120` wreck |
| `FRADDB.DAT` | `DBF\0` | 73 | 140 | — | `+4` name (radar specs) |
| `FWEAPDB.DAT` | `DBF\0` | 200 | 300 | 200/200 | `+4` name, `+120` (`0x78`) `.3dg` stem |
| `FLOADDB.DAT` | `DBF\0` | 42 | 3440 | — | Weapon loadouts (standard) |
| `FNLOADDB.DAT` | `DBF\0` | 46 | 18640 | — | `+0` id, `+4` name, `+0x24` `n_presets`, `+0x28` + `p*0x26c` (`+0` label, `+0x20` `n_stations`, `+0x2c + s*28`: `+0` station, `+20` `FWEAPDB` id, `+24` count) |
| `NCAPELAB.DAT` | `WLF\0` | 53 | 376 | — | `+0` label[280], `+0x118` `i32 x_ft`, `+0x11c` `i32 y_ft (-1)`, `+0x120` `i32 z_ft`, `+0x124..+0x138` display metrics, `+0x13c` kind (`0` country, `1` airbase, `2` city/town, `5` sea/fjord) |
| `WLDLAB.DAT` | `WLF\0` | 1 | 376 | — | Same `WLF\0` layout (`Mike International`) |
| `FENCE.DAT` | `FNC\0` | 4 | 804 | — | `+0` `u32 n_pts (<=100)`, `+4` `100 x (i32 x_ft, i32 z_ft)` |
| `FENCE2.DAT` | `FNC\0` | 5 | 804 | — | Same `FNC\0` layout (`n_pts` = 32, 0, 0, 13, 21) |

Missing entries in `FAIRDB.DAT` (28) and `FVEHIDB.DAT` (13) are leftover
F-15E entries whose `.3dg` files are not shipped (e.g. `f111b.3dg`,
`camel2b`). Every ship (`22/22`) and weapon (`200/200`) resolves cleanly.

## Object sidecars (`Ncape/OBJECTS/`)

* **`.WAK`** (24 files, 252 B): ship waterline hull/wake profile.
  `u32 n_segs` (`1..7`), `f32 z_bow` (waterline bow offset along `-Z`),
  `f32 max_half_beam`, followed by `n_segs` triples of
  `(f32 seg_len, f32 x_port_end, f32 dx_per_dz)` describing the port
  waterline half-hull (mirrored for starboard `+X`), zero-padded to
  252 bytes. Verified on `NITB5.WAK` (`n_segs=6`, `z_bow=-87.05`,
  `max_half_beam=10.45`, running to stern `z=+67.55`, total waterline
  length `154.61` with `x_port_end[i] = x_port_end[i-1] + seg_len * dx_per_dz`).
* **`.SPN`** (10 files): sub-part `.3dg` spawn list (landing gear,
  break-apart fuselage chunks, default pylon stores). Repeated
  `(u32 len, char name[len])` where `len` includes the trailing NUL and
  `0` marks an empty slot; e.g. `F18ED.SPN` lists `F18efgr4.3dg` (nose
  gear) and `F18egr03.3dg` (main gear), while `F15E*.SPN` list fuselage
  chunks and stores (`waim120b.3dg`, `wgbu12d.3dg`, `wsidewb.3dg`,
  `wfuelb.3dg`).
* **`.TWP`** (4 files, 16 B): four `u32` vertex indices into the
  companion carrier `.3dg` marking the four **arresting wires** along
  the angled landing deck. Verified on `NITB5.TWP` (`1422..1425`):
  `(-0.37, 11.19, 62.58)`, `(-1.33, 11.19, 55.69)`,
  `(-2.30, 11.19, 48.79)`, `(-3.27, 11.19, 41.89)` — all at exact deck
  height `y = 11.19`, spaced `6.96` world units (`40.0` ft) apart along
  an `8°` angled deck.
* **`.FLT`** (12 files): standard MultiGen OpenFlight (`db`) files
  (source models left in the tree; runtime loads `.3DG`).
* **`.VUE`** (2 files): legacy F-15 view/camera metadata (`F15CB.VUE`,
  `F15EB.VUE`).
* **`OBJINIT.DAT`** (69 B): default object initialization flags/float.

## UI, text, preferences, and media

* **`Cockpits/*.FNT`** (4 files: `MESS.FNT`, `NHUDLG.FNT`, `NHUDSM.FNT`,
  `NLCD.FNT`): `BBF2` 1-bpp bitmap fonts. Verified `0x868 + bitmap_size ==
  file_size` on all 4 files:
  * `0x00`: `char magic[4] = "BBF2"`, `u32 0`, `u32 0`, description string
  * `0x44`: `u32 glyph_count (256)`, `u32 bpp (1)`, `u32 max_width`,
    `u32 line_height`, `u32 spacing_x`, `u32 spacing_y`, `u32 0`,
    `u32 bitmap_size`
  * `0x064`: `u8 width[256]`, `0x164`: `u8 height[256]`, `0x264`: `u8 box_w[256]`,
    `0x364`: `u8 box_h[256]`
  * `0x464`: `u32 offset[256]` (relative to `0x868`), 4-byte pad
  * `0x868`: 1-bpp MSB-first row-major packed glyph bitmaps (stride `(w + 7) / 8`)
* **`Lng/*.LNG`** (148 files): `LNG\0` header (`u32 "LNG\0"`,
  `u32 version`, `u32 major = 1`, `u32 minor = 0`, 256-byte mission name
  at `+0x10` e.g. `1a01ae.cmf`), `u32 n_entries` at `+0x114` (`45` in
  `1A01AE.lng`), followed by localized briefing/radio string records.
* **`Lng/*.MTF`** (24 files): movie text/subtitle files.
* **`Data/*.IFR`**, **`Resource/*.IFR`** (2 files): `ifpr` DirectInput /
  Immersion Force Feedback effect presets (GUID-keyed periodic/buffet
  effects).
* **`Data/*.LOT`**, **`Resource/*.LOT`** (26 files, 920 B): F/A-18E/F
  weapons loadout templates (verified on `IA0.LOT`..`IA5.LOT` against
  `FWEAPDB.DAT`): `+0x00 u32 flags (0)`, `+0x04 u32 fuel_lbs`
  (`14400`/`12000`/`8000`/`7200`), `+0x08 u32 = 0`, `+0x0c` 13 ×
  `(u32 fweapdb_id, u32 count)` hardpoint slots (stations `0..10`
  wingtip/wing/fuselage/centerline, `11` = AN/ALE-47 chaff/flare,
  `12` = PGU-28 20 mm gun), and `+0x84` ASCII loadout label
  (e.g. `"IA 0"`, `"IA 1"`, `"IA 2"`).
* **`Data/VEH.TXT`**, **`Data/WEP.TXT`**: CRLF text catalogs listing
  display name, encyclopedia `.txt` filename, and `.3dg` model name.
* **`Data/VFRAME*.DAT`**, **`Data/VITPIT*.DAT`**: CRLF text describing
  virtual cockpit MFD (`MPD 0: UL (x,y,z)...`) quad coordinates.
* **`Resource/builder.mmf`** (2 files): `SMF\0` mission builder file
  (`u32 0x2194`, `u32 2`, `u32 1`, embedding `0x6e = 110`-byte instance
  records with `f64 x, y, z`).
* **`Resource/map.prf`** (824 B): `BPF\0` map preferences (`u32 0x16631`,
  `u32 1`, `u32 0`, followed by byte toggle flags).
* **`Resource/TEMPLATE.RSC`** (3 files, 39,484 B): squadron/pilot
  resource template.
* **`Resource/F18Mission.{cuf,cgf}`**, **`mission.{mds,mdf,st1}`**:
  active mission state passed between the wrapper and `F18.exe` (`.mds`
  and `.mdf` are plain text success/failure messages; `.cgf` is the 132-byte
  chunk `0x0118`).
* **`Movies/*.WVE`** (26 files): EA `SCHl` video (readable by FFmpeg).
* **`Sound/*.SMK`** (2 files): Smacker video/audio.
* **`Sound/*.WAV`** (2 files): standard RIFF WAVE.
* **`F18KEYS.INI`**, **`F18KEYSG.INI`**: keyboard maps (see
  [keyboard.md](keyboard.md)).
