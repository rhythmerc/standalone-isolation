# Textures, materials and shaders

What `src/formats/materials.cpp` reads. Layout facts from CathodeLib (MIT), checked with `material_check` and `level_view`.

| File | Holds |
|---|---|
| `renderable/level_texture_headers.all.bin` | names, then a record each: format, a small and a streamed picture's size and mips, state (1 sRGB, 2 cube, 16 volume) |
| `renderable/level_textures.all.pak` | big-endian headers, then each picture's mips, the largest first |
| `renderable/level_models.mtl` | 296-byte records: up to 12 texture references (0 the level's, 2 the global pack's), constants' places, the shader |
| `renderable/level_models.cst` | the constants, floats |
| `renderable/level_shaders_dx11.pak` | a shader's family, features, and where each sampler slot and parameter is in a material |

A material's textures are found through its shader: slot -> `samplers[slot]` -> the material's reference (255: none).
Slot 1 is the diffuse texture. For family 17 (solid surfaces) parameter 6 is the diffuse UV scale, 7 its tint.

## Checked (2026-12-23): tech_hub, bsp_torrens, sci_hub, eng_reactorcore

Every picture is exactly as long as its size, mips and format come to; every texture reference and shader index is in
range; every drawn part of family 17 has a diffuse texture. Most textures are BC7, then BC5, BC1 and BC3.

Not read yet: BC6H, CTX1, 16-bit and float formats' texels; blended surfaces, decals, normal and specular maps, lights.
Whether the picture is mirrored (the game's handedness) is not settled.
