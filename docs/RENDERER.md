# The renderer

`src/render/level_renderer.*` draws a level on revisited-engine's `GpuContext` (SDL_GPU, Vulkan). Forward, with reversed
depth, instanced, in one pass; a `MULTIVIEW` variant of each shader draws both eyes at once.

What follows was read from the game's own compiled shaders (their reflection names and bytecode) in a player's install.
None of that code is here: the shaders in `src/render/shaders` are ours, written to the same rules.

## Surfaces (family 17, CA_ENVIRONMENT)

- **Diffuse**: the texel as stored, squared, times the tint (parameter 7) and the placement's own tint. Textures flagged
  sRGB are not sampled as sRGB. The tint's fourth component is an opacity.
- **Vertex color** (feature 0) multiplies the diffuse, except where it weighs layers (feature 48) or on decals.
- **Normal map**: x and y in red and green, z from them. The bitangent is `cross(tangent, normal) * position.w`.
- **Specular map**: red is the reflectance (times parameter 14, one number), green the gloss (times parameter 16, at most
  0.996), blue the metalness mask with feature 47. Its UV scale is parameter 15.
- **Metal or not**: with feature 2 (reflective plastic) a dielectric, reflecting white, the diffuse times `1 - F`; with
  feature 47 the mask says; with neither, metal: it reflects the diffuse's hue (`albedo / max component`) and keeps
  1/32 of that hue as its diffuse. No specular map: treated as a dielectric (assumed).
- **Fresnel**: the game reads a table of (angle, gloss, reflectance), scaled by parameter 3. Ours is Schlick's (approximate).
- **Emissive** (feature 35): diffuse x alpha x tint (30) x strength (29). The tint's fourth component multiplies the
  strength, or replaces it when negative. A negative tint color: the diffuse is its own brightness times that color.
- **Separate alpha** (feature 12): from texture slot 0, its alpha, or its **red** with feature 13. CathodeLib names that
  feature after the green channel.
- **Alpha test** (feature 7): alpha under 0.5 is dropped.
- **Glass** (feature 27 with 6): tint (22), density (20), lightness (21). Light through it is
  `tint ^ (density / (0.255 cos^2 + 0.745))`; blended premultiplied.
- **Decals** (feature 43) blend by alpha and do not write depth.
- **A placement's constants**: 0 vertex color scale, 16 diffuse scale, 48 atlas offset and scale, 72 an offset before it.

## Lights

A light is a placement drawn with family 27; `formats/lights.h` has its constants.

- With `p = max(d - begin, 0)` and `x = p / (end - begin)`: `color * (1 - smoothstep(x)) / (p^2 + defocus)`.
- **Spot**: along the placement's third axis; a smoothstep between the outer and inner half angles' cosines.
- **Strip**: along its first axis, `outer` is half its length; lit by the angle it covers, cut at the surface's horizon.
- **Specular**: GGX with `a = 0.75 - 0.75 * gloss * the light's gloss scale` and no 1/pi.
- **Soft diffuse**: `k = (n.l + s/4) / (1 + s/4)`, then `k * exp(s * (1 - 1/k))`.

Lights are looked up through a grid of 2 m cells over the world, made once at load. A cell keeps at most 48, the
brightest there. Lights with no color (a script turns them on) are left out.

## Not done yet

The game's indirect light (`radiosity_runtime.bin`; a flat ambient stands in), light shadows and gobos, diffuse bias and
area lights, environment maps, dirt, second layers, parallax, fog, particles, characters' shaders, the game's exposure
and tone curve, winding (nothing is culled by facing), LOD choice.

## Handedness

The world is left-handed, y up. Printed text in tech_hub reads correctly in `viewer`'s pictures, so it is not mirrored.

## Building and running the viewer

Needs a C++20 compiler, CMake and Ninja; `git submodule update --init` for the engine. With VR (`GT3R_XR`) the engine
builds its own SDL.

    cmake -S . -B build-xr -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGT3R_XR=ON
    cmake --build build-xr --target viewer
    build-xr/viewer "<install>/share/data/data/env/production/tech_hub" --at 31.3,20.83,-0.9 --heading 90

In the window: WASD and the mouse, or a gamepad; Space and Ctrl up and down, Shift faster, `-` and `=` the exposure, L the
lights off, P prints where you are. `--shot out.ppm` takes a picture and ends. `--xr` runs in a headset, both eyes in one
pass, at 36 of 72 Hz (`--full-rate` for every refresh).

Without a headset, Monado's simulated one (its standard input must stay open):

    XRT_COMPOSITOR_NULL=1 SIMULATED_ENABLE=1 QWERTY_ENABLE=0 monado-service < <(sleep 1000) &
    GT3R_VR_EYE_SIZE=1680 SDL_VIDEO_DRIVER=offscreen build-xr/viewer <level> --xr --at ... --frames 200 --shot eyes

Shaders: `python3 src/render/shaders/compile_shaders.py` (glslangValidator, spirv-opt) after changing one.

## Measured

tech_hub, RTX 3060 Ti, 1600 x 900, MSAA 4x: 1,350 to 3,800 draws, 1.4 to 4.7 million triangles, 2 to 5 ms a frame with
the CPU and GPU in turn. In stereo (1680 x 1080 an eye, simulated headset): 3,374 draws, 1.9 ms to record. Not measured on
a Quest: that many draws and triangles is likely too much for one, so occlusion and the levels' LODs come first there.
