# Level files

What `src/formats/level.cpp` reads from `data/env/production/<level>`. Layout facts from CathodeLib (MIT, Matt Filer),
checked against the Linux build's files with `level_check`.

| File | Holds |
|---|---|
| `renderable/models_level.bin` | `XMDB`: vertex formats, names, one record a submesh (bounds, LOD range, material, format, counts) |
| `renderable/level_models.pak` | big-endian headers; each submesh's vertex streams (each aligned to 16 bytes), then its 16-bit indices |
| `world/reds.bin` | 23-byte records: a submesh, a material, its lower LODs |
| `world/models.mvr` | 320-byte records: a placement's transform (translation in elements 12-14), at 244 its run in `reds.bin`; at 284 how it glows: a color (sRGB, 3 bytes), flags (1: its picture gives brightness alone, 2: the strength is not times the material's), at 288 how much of that goes round, at 292 how strong it is to the eye. A light's byte 162: how much of it goes round, `(b / 255)^2 x 4` |
| `world/occluder_triangle_bvh.bin` | 16 bytes of counts (triangles, nodes, nodes used, depth), 48-byte triangles in the world (three corners, each padded to 16), 48-byte tree nodes (not read) |
| `world/state_0/nav_mesh` | 8 bytes, then a Detour tile: a 100-byte header, vertices, 36-byte polygons with an area word |

Positions are normalized 16-bit times the submesh's scale; UVs are times 16; `Dec3N` normals are three bytes around 128.

## LODs

A model's first part in `reds.bin` carries a list with the parts of all its lower LODs, one LOD after another. Only a LOD's
first submesh has its range in metres (the others say 0 to 10000); `next_model` leads through the submeshes of one LOD.
Submesh flags 5 and 6 are LODs for bullets and for shadows, not to be drawn.

## Occluders and standing places

The occluder triangles are those of placed surfaces with the material `CA_Occlusion_Culling` (family 42). In a polygon's
area word: bit 0 a link and not ground, bits 20-21 the height (standing, crouched, crawling), bits 22-24 a mask of
normal, backstage (the creature's ways), expensive.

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
