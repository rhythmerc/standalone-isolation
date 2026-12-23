# Level files

What `src/formats/level.cpp` reads from `data/env/production/<level>`. Layout facts from CathodeLib (MIT, Matt Filer),
checked against the Linux build's files with `level_check`.

| File | Holds |
|---|---|
| `renderable/models_level.bin` | `XMDB`: vertex formats, names, one record a submesh (bounds, LOD range, material, format, counts) |
| `renderable/level_models.pak` | big-endian headers; each submesh's vertex streams (each aligned to 16 bytes), then its 16-bit indices |
| `world/reds.bin` | 23-byte records: a submesh, a material, its lower LODs |
| `world/models.mvr` | 320-byte records: a placement's transform (translation in elements 12-14), at 244 its run in `reds.bin` |

Positions are normalized 16-bit times the submesh's scale; UVs are times 16; `Dec3N` normals are three bytes around 128.

## Checked (2026-12-23)

| Level | Submeshes (with data) | Placements, all resolved | Triangles |
|---|---|---|---|
| tech_hub | 14,031 (12,263) | 36,130 | 5.67M |
| bsp_torrens | 5,577 (4,882) | 5,675 | 2.48M |
| sci_hub | 8,785 (7,752) | 12,717 | 3.65M |
| eng_reactorcore | 8,981 (7,989) | 24,531 | 4.50M |

Triangles are the unique meshes', every LOD counted. In tech_hub all but one of the vertices outside their stored bounds
by over 2 cm belong to skinned meshes (763; the other is a vista, by its 16-bit step). One particle system has indices past
its stored vertices: its vertices are made at run time. Some placements draw light volumes (spheres): lights, not surfaces.
