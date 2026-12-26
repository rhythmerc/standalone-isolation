# Light that goes round

The game works bounced light out as it runs, from a table its makers made for each level: what each texel of a small lightmap
sees of the level, and how much of its light comes from there. Read by `src/formats/bounce.*`; checked on the 18 levels
that have one (two have it empty).

`renderable/radiosity_runtime.bin`:

| | |
|---|---|
| `rrdt`, 44, 256 | then 256 x 64 bytes, not known |
| a count, offsets | the level's slices: 1 to 15 parts, each lit by itself |
| a count, numbers | by instance: its slice |

A slice: `rrds`, 10003, then 22 offsets into the file, each of a list that starts with its length. Those we read, all 16,384 long
but the pairs and what glows (empty places are zeros):

| List | An entry | |
|---|---|---|
| 0 | 32 x (x, y), bytes | a receiver's sources: clusters, as places in 256 x 64 |
| 1 | 32 bytes | how much of each: `exp2(b / 255 * 22.6096) * 1.48436e-7 - 1.48437e-7` |
| 2 | 4 floats | a receiver's place, and a size: 0 where there is none |
| 3 | 4 half floats | a patch of a surface: its place, its size (0.56 m or 1.13, mostly) |
| 4 | 4 bytes | its normal, **z, y, x**, 127 for 0 |
| 5 | 4 bytes | its color, **blue, green, red** |
| 6 | 4 half floats | a cluster: its place, how many patches it has |
| 7 | two 16 bit numbers | the pairs: a cluster, a patch of it |
| 10 | 40 bytes, then 8 each | light in the open, for what moves: the box (least, most: 3 floats each), its cells (3 numbers), one about every 2 m; then receivers: their texel's x and y (two 255s: none), 6 bytes not known |
| 11 | 16 bytes | what glows, a patch each: the patch (2 bytes), how much it gives (2 bytes, 1024: 1; the game writes there), the root of the material's color (3 bytes), its strength in sixteenths, how much of the patch it takes in (4 bytes, `s`: `4 (s / 255)^2`), the root of the placement's tint (3 bytes; the game writes there), its flags |
| 14 | 4 bytes | by lightmap texel (x + 128 y): its receiver, as in list 0. And, by patch, apart from that: x, y of the texel it lies in |
| 18 | 3 numbers | what glows, a placement each: its first record in list 11, the placement's number (byte 252), how many (the lower 16 bits) |

The rest looks like what the moving things' light and the game's own steps need; not looked into.

- **A slice's lightmap** is 128 x 128 texels, of half a meter or so; the game keeps four slices in one picture of 256 x 256.
- **Where a surface is in it**: `renderable/radiosity_instance_map.txt` has lines of an instance and a number, which is the one at
  byte 252 of a placement in `models.mvr` (not its index). Bytes 160 to 175 of the placement: a scale and an offset. The
  texel is the mesh's third set of coordinates (usage 6, index 2, as they are, not times 16) x scale + offset.
- **A frame**: each patch gets the lights' light (times a number of each light's own, 0 to 4), what glows on it (8 x tint x bounce, docs/formats/level.md, x share x the material's color, unless flag 1, x its strength, unless flag 2), and the lightmap's from last time at its texel;
  times its color that is what it passes on. A cluster is its patches' sum (not their mean: measured, the middle of the texels within 1% or so). A texel adds up its 32 clusters by their weights, the
  color and the ways it comes from.

- **A light on a patch** (`radiosity_direct_cs`; a patch is a disc of radius r = 0.564, as large as 1 m2): no shadows, no pictures in
  the beams. Falling off as everywhere (docs/formats/level.md). A point light: from the patch's point nearest it (within r), times
  the cosine. A strip: from its nearest point, whatever the patch faces. A spot: from the patch's point nearest where the middle of its beam meets
  the patch's plane (within 2 r), times the cosine, its cone's soft edge there and how much of the patch it covers: for either way over
  the patch 2/pi (sin(pi/2 b) - sin(pi/2 a)), a and b being where the cone begins and ends there / 2 r, from -1 to 1. (So 1.62 for all of it.)
- **On surfaces**: the lightmap is kept 2.574 times as strong as the sum, and that is what surfaces take; patches take the sum.

What says that this is right: worked out from the game's own patches and lights, its light on 385 patches comes out within 2% for nine in ten, and the renderer's
lightmap about the second level's beginning matches the game's within a tenth where there is light to speak of; and all 5,472 placements in list 18 that were found in two levels have a glowing material, 0.6 m from their patches
in the middle case; a patch's color is its surfaces' albedo (as it is, no root), by the materials' means over 180,000 patches; a vertex's texel leads to a receiver 0.42 m away in the middle case, 0.75 m for nine in ten (4.6
million vertices, four levels); every patch lies 0.3 m from its texel's receiver; 95% of the sources that count face their
receiver; and no texel's weights add up to more than 0.98.
