# The renderer

`src/render/level_renderer.*` draws a level on revisited-engine's `GpuContext` (SDL_GPU, Vulkan). Forward, with reversed
depth, instanced, in one pass; a `MULTIVIEW` variant of each shader draws both eyes at once.

What follows was read from the game's own compiled shaders (their reflection names and bytecode) in a player's install.
None of that code is here: the shaders in `src/render/shaders` are ours, written to the same rules.

## Surfaces (family 17, CA_ENVIRONMENT)

- **Diffuse**: the texel as stored, squared, times the tint (parameter 7) and the placement's own tint. Textures flagged
  sRGB are not sampled as sRGB. The tint's fourth component is an opacity.
- **Vertex color** (feature 0) multiplies the diffuse, and its alpha what is blended, except where it weighs dirt (features 48, 52)
  or light (34).
- **Dirt** (feature 52; texture 14, UV scale parameter 48): the weight is `w = red + green` of the vertex color, 1 clean. With a
  noise (feature 48; texture 12, scale 39) `n = clamp((2 noise - 1) (1 - 2 |w - 0.5|) strength + w)`, the strength vertex
  parameter 40; without, `n = w`. `clamp(w)` and `1 - 2 |w - 0.5|` are made **per vertex** and carried across the triangle; made
  per pixel, whole edges fill with scrapes.
  - Feature 53, dimming: `d = mix(dirt^2, 1, n w)`; the diffuse times `d`, the reflectance times `d.g ^ (parameter 47)`.
  - Else lying on it: `m = (1 - n)(1 - w) dirt.a clamp(parameter 47)`; the diffuse goes to `dirt^2` by `m`, the reflectance
    times `(1 - m)^3`, the gloss times `1 - 0.3 m`; a pane's alpha goes to 1 by `m`. Parameter 49: how much the occlusion below darkens it.
  - The noise multiplies the alpha too with feature 43, or with 7 and not 52 (scrapes).
  - Decals with 43 and 7: cut at 0.5 by tint alpha x placement alpha x noise (x the diffuse's own alpha, if there is no
    separate one), before the separate alpha and the opacity (38) come in.
- **Occlusion** (feature 34): the vertex color's blue. Diffuse and reflection times `mix(vertex parameter 28, 1, blue)`.
- **Normal map**: x and y in red and green, z from them. The bitangent is `cross(tangent, normal) * position.w`.
- **Specular map**: red is the reflectance (times parameter 14, one number), green the gloss (times parameter 16, at most
  0.996), blue the metalness mask with feature 47. Its UV scale is parameter 15.
- **Metal or not**: with feature 2 (reflective plastic) a dielectric, reflecting white, the diffuse times `1 - F`; with
  feature 47 the mask says; with neither, metal: it reflects the diffuse's hue (`albedo / max component`) and keeps
  1/32 of that hue as its diffuse. No specular map: treated as a dielectric (assumed).
- **How much is mirrored**: the game reads a table, `fresnel_lut` (64 angles x 4 glosses x 32 reflectances `r`): blue squared a
  plastic head-on, green squared one at that angle, red squared a metal; parameter 3 is how much the angle counts. Ours is fitted
  to it, with `t = 1 - cos`: a plastic `r (0.04 + 0.064 gloss) + (0.2 + 0.4 gloss^3) t^4` (0.02 off on average, 0.18 at most, at the
  very edge), a metal `r + 0.49 (1 - r) t^5` (0.01). So a plastic mirrors a tenth of its number at most, seen head-on.
- **The room mirrored** (feature 31): the room's cube (formats/rooms.md), or the material's own (texture 7), in the way of the reflection,
  at the mip `log2(0.75 (1 - gloss) + 1/64) + 5.667`, squared, times parameter 25, the hue and how much is mirrored. It is added to the
  **diffuse color** (the sum held to 2): so it is lit with the surface, and dark where the room is. Parameter 24 says how much of it is light
  by itself: 0 nearly everywhere. A pane gets it whole, and covers more by its brightness.
  The game takes the cube as if it were far away. Ours (`--reflections room`) goes to where the way meets the room's walls and looks there from
  where the cube was taken: with two eyes the other looks endlessly deep. `game` and `off` are there to compare.
  On a Quest 3 (eyes at 1.5, full rate): 13.9 million cycles a frame without and 14.8 with, in the Torrens' corridor; 21.4 and 22.2 in
  tech_hub. The game's way and ours cost the same.
- **Coated plastic** (feature 2): the diffuse to the power `0.5 + 0.5 / sqrt(1 - 0.444 (1 - cos^2))`: deeper, seen aslant.
- **Emissive** (feature 35): diffuse x alpha x tint (30) x strength (29). The tint's fourth component multiplies the
  strength, or replaces it when negative. A negative tint color: the diffuse is its own brightness times that color.
- **Separate alpha** (feature 12): from texture slot 0, its alpha, or its **red** with feature 13. CathodeLib names that
  feature after the green channel.
- **Alpha test** (feature 7): alpha under 0.5 is dropped.
- **Glass** (feature 27 with 6): tint (22), density (20), lightness (21). Light through it is
  `tint ^ (density / (0.255 cos^2 + 0.745))`; blended premultiplied.
- **Decals** (feature 43) blend by alpha and do not write depth. What of the surface under them they cover: its color with feature 44, its normal with 45, its shine with 46. A separate alpha
  (12) has a channel for each: **red** for the color, green for the normal, blue for the shine, with or without feature 13; with feature 14 (a distance to the edge) one for all, its fourth. (Traced through the
  shaders of all 34 levels.) Taken for the fourth, which is solid, the graffiti were plain rectangles. Ours covers all by red. Those without 44 only dent what they lie on: not drawn, as the normals there are drawn by then.
- **A placement's constants**: 0 vertex color scale, 16 diffuse scale, 48 atlas offset and scale, 72 an offset before it.


## Characters

Bent on the GPU: a second build of `level.vert` reads each vertex's four bones from the frame's (`SKINNED`). Only the running game
places them (SCENE.md). Every skinned mesh of the level is loaded with it: 349 parts, 336,000 vertices in the first one.

Families 20 (clothes), 21 (skin), 22 (hair), 23 (eyes) and 60 (from afar) are drawn by the surfaces' rules, with their own textures
and parameters: `kFamilies` in `level_renderer.cpp`. Beside that:

- **Eyes**: the iris lies on the white where the UVs are near their middle; parameter 1 is its size, 3 its edge. Its picture's red,
  green and blue are the shares of three tints (7, 8, 9).
- **Hair** is cut out at half its alpha, both sides drawn.
- **Skin**: the specular picture says where it shines. How much (4% reflected) is our choice, as are the eyes' 4% and gloss.

Fingernails have a ribbed pipe's normal map, at 0.15 of its strength (skin's parameter 10, 1 or so elsewhere): left out, as all that weak are.
Not there: light through skin, hair's own highlight, second layers, the eye's depth, wrinkles.
A part is culled by a sphere about where its character stands.

### Hands

The player's hands are the game's mesh of them (`FP_ARMS` of whatever she wears), bent by us instead of by its animation
(`render/hand_rig.cpp`). Bones of her skeleton, the left hand's (the right's are 23 further on): 5 to 7 the arm, 8 the wrist, 9 the
palm; from 10 the index finger, 13 the middle, 16 the little, 19 the ring, 22 the thumb, three each from the root. A joint is where the
vertices are that two bones share. The arms are cut
straight across 12.5 cm behind the grip as the level loads, and the cut is closed with black, lit by nothing: one looks into a void, as VR's
hands usually have it. A spacesuit's gloves (`FP_GLOVE_STRAP`) end by themselves; their wide cuffs are closed with black 7.5 cm behind the grip.
While a scene has her the game's own hands are drawn on her arms, as it moves them (`scene_hands`); not in the pod. On the floor where the second level begins they are the player's own, in the suit's
gloves, though the view is the game's (`Moments::lies`; `--orders "raise 0.13 -0.1 0.42"` holds both before the eyes).

## Clothes and gear (family 20, CA_CHARACTER)

As family 17, and over it, each by its feature: dirt that dims (18; texture 0, scale parameter 10) with a noise at its edge (21; texture 1, scale 12); a map of where little light
gets (43; texture 10, scale 36, the color there 35); wear (27; texture 4, scale 17, tint 18, its alpha how much); cloth's sheen (39; strength 32, times the specular's blue):
up to three times as bright seen aslant, and with feature 40 brighter from straight ahead, too; and a cube that has what faces up a little brighter (50), which ours
is by a formula. Not drawn: the weave (31; texture 6), which would shimmer. The first two maps take the places of an alpha and a specular map, where there is none.

## Lights

A light is a placement drawn with family 27; `formats/lights.h` has its constants.

- With `p = max(d - begin, 0)` and `x = p / (end - begin)`: `color * (1 - smoothstep(x)) / (p^2 + defocus)`.
- **Spot**: along the placement's third axis; a smoothstep between the outer and inner half angles' cosines.
- **Gobo** (light feature 8): a picture in the beam, the light material's first texture; the light times its square. With a gobo the
  round cone stays. `u = x / (z tan aspect) / 2 + 0.5`, `v = 0.5 - y / (z tan) / 2`; feature 32768 flips it.
- **Square** (512): no cone, a four-sided beam, with its gobo if it has one. 250 of 421 spots in the first level.
  Both read from the game's shaders; which way a gobo faces and the aspect's side are not checked against the game's picture.
  Gobos are kept at 128 x 128 in one picture of 64 (a level has 10 to 32).
- **Strip**: along its first axis, `outer` is half its length; lit by the angle it covers, cut at the surface's horizon.
- **Specular**: GGX with `a = 0.75 - 0.75 * gloss * the light's gloss scale` and no 1/pi.
- **Soft diffuse**: `k = (n.l + s/4) / (1 + s/4)`, then `k * exp(s * (1 - 1/k))`.

Lights are looked up through a grid of 2 m cells over the world, made once at load. A cell keeps at most 48, the
brightest there. Lights with no color (a script turns them on) are left out. A cell's list has, light after light, the ball that
holds all it lights (a narrow spot's is about its beam, not its lamp): most are turned away by that alone, before the light itself
is read from elsewhere in memory. With the lists as mere numbers the loop took 7.5 of a frame's 17.6 million cycles.

### Registers

The surfaces' shader (`level.frag`) is held by registers and memory on the Quest, not by arithmetic:

- Colors and shares are in half precision; places, coordinates, distances, normals and the highlight's curve in full. Normals in half
  made highlights grainy. Some lamps' color is over 65504, half's most: it is multiplied by its fall in full first.
- Two forms: everyday surfaces, and `WHOLE` with the panes' and the eyes' code. 2% of the frame. A form for each set of
  features would be 115 to 144 a level.
- `tools/shader-stats.py` counts registers by Mesa's compiler on the PC. Qualcomm's own counts and times went other ways more than
  once: only a time on the headset decides. The GPU's clock follows the load, so compare under full load (`--full-rate --eye-scale
  1.5`), in cycles.

| The corridor, 1.5, `--full-rate`, 2026-12-24 | GPU ms | Million cycles |
|---|---|---|
| Before beams and the plastics' law | 25.2 | 16.1 |
| With them | 28.6 | 18.3 |
| Half precision, two forms | 27.5 | 17.6 |
| Balls in the lists | 22.6 | 13.5 |
| Normals in full again | 23.7 | 14.3 |

What half precision broke, seen only on the headset: a normal that arrives in half shows as bands on polished glass; a number that
overflows is not to be made at all, holding it down afterwards is not enough; and one over more than 16,384 is 0 (the tone curve's lower
half at a color of 100: red spots in white highlights. It ended at 50 then; what stands in its place now, below, is a picture).

## Light that goes round

From the game's own table (docs/formats/bounce.md), worked out on the GPU in four small steps (`src/render/bounce_light.*`,
`bounce_*.comp`), an eighth of the level a frame (`--bounce-parts`), all of it four times over when a level starts:

1. **Patches**: each lit by the lights of its cell (the same grid as the surfaces'), and by the lightmap at its texel as it was; times its
   color, taken a tenth of the way to as bright as it can be. A light counts by a number of its own (`Light::bounce`, 0 to 4: byte 98 of its
   constants), and here has neither shadow nor gobo, as in the game's shader. What glows adds its own by `Emits::bounce` (below).
2. **Clusters**: the mean of their patches.
3. **Texels**: their 32 clusters by weight: a color, and the way most of it comes from. 512 x 512, up to 16 slices.
4. **Things** in no lightmap (loose ones, what moves, characters): a texel each in 64 rows below, from the eight receivers in the open about it
   (docs/formats/bounce.md, list 10), by nearness. The game keeps for them how much comes from each way: 2.18 of a light from straight ahead, 0.47 of it on
   the average of all ways; ours is one way and how sure it is, which comes to the same for one light. All of the player, her helmet too, takes it at her eyes.

A surface reads both pictures once: diffuse `mix(sat(n.d), 0.4 n.d + 0.6, w)`, a highlight at 0.85 of its gloss and 0.12 all around, as the
game's shader has it. Then there is no flat ambient (`--bounce-ambient` adds some); `--bounce 0` or the panel's switch brings it back.
Patches farther than the lights' grid stay as they were. Not done: the game's blur over neighbors, ambient occlusion on it.

Quest 3 at 1.5, all of the frame at 640 MHz, million cycles: the corridor 15.0 to 15.6, the hub 22.5 to 23.8 (0.5 and 0.7 of that the
surfaces', the rest the steps). In the running game's first room: 36 frames/s at 1.3, 83% busy.

## What glows

A material that glows has a color (parameter 30) and a strength (29); a placement has its own in place of the first, which a script
or the lamp it is tied to changes: `Emits` (docs/formats/level.md, docs/SCENE.md). Two numbers in it are apart: how strong it is to the eye, and how
much of it goes round. A warning lamp's bulb is bright and lights nothing; the light it seems to give is a lamp's beside it. Before
these were read, every bulb and panel lit its room at full strength, in its material's color: the second level's first room was
amber, where the game's is brown and then cold.

To the eye all of it is 8 times as strong (the game's constant 28 of its pixel shaders). The picture has no room for that: what is over white is kept as a little more
than 1 (`tone.glsl`, `BEYOND`), and where smoke lies over it both are taken back to light, mixed, and shown again (`temporal.frag`). So a tube burns through smoke, and a sign's face does.

An instance carries it in one number (`packed()`), which the fragment shader takes apart only for what glows.

Checked against the running game (2026-12-25), in the second level's first room: its bounce's patch colors are ours to the last digit (39,621 patches),
its lamps' numbers for the light that goes round come out of the byte, what it adds for things that glow comes out of the rule in docs/formats/bounce.md within the steps of its bytes.

## The game's grade

The game's last shader (family 35), read from its running copy:

1. The picture over the exposure, and a glare (not drawn here: it adds about 0.001).
2. **The curve**, on the brightness alone: Mike Day's, black 0, knee 0.25, white 10, shoulder 0.95, toe 0.2, times 5.5. The color comes back
   as `t (c / L)^(1 - t^2)`.
3. **A cube of colors**, 32 to a side, looked up by square roots, half of it mixed in: `ayz\lut\instagram_g_gamma_2_0`, the same in both levels looked at.
   Every level has more of them; which one a script chooses is not followed.
4. To the screen's own scale, 1/2.2 (in the game: the player's brightness), then grain, a small color shift at the edges and a vignette, left out here.

All of it is baked into one 32^3 picture at a level's load (`src/render/grade.h`, `tone.glsl`), looked up by `sqrt(x / (x + 1))`: 99% of colors are within 0.31 of a step of 255.
One read a pixel, in place of the formula there was.

**The factor in its shaders** (`cb2[40].z`) scales all that is drawn, by what the first step takes out again: the lamps' own shader has it (family 27), so what an effect multiplies by it follows the exposure as all light does. (It was
once taken for one over the exposure here, and lamp housings and the planet were made as bright whatever that was.)

**Exposure**: the game's measure of the eye, from the mean of the darkest 90% of a histogram, eased over half a second, through Irawan's adaptation. Ours is the
same, over 64 x 64 places in the middle of the left eye's picture (`meter.*`), read back four frames later. `--exposure N` holds it still; `--grade plain`, or
"Colours" in the panel, brings the old look back. Checked: the game's three numbers to five digits, its final picture from its unprocessed one
to 0.7% (`tests/test_grade.cpp` has the numbers).

## Where it differs on purpose

The original's picture is what is aimed at, not a limit. What is kept though the original has it otherwise:

- Rooms far from the player stay lit. The original leaves them dark: the second level's gas flame burns there in a black room; here its fire lights the pipes and the steam about it.
- A helmet that is worn is dark inside: lamps get in by its window, and dimmed (`--no-helmet-shade`: without; "The visor" below). In the original the lamp over the suit's locker, which has
  no shadows, lights the panels below the eyes right through the shell and her head, evenly, whichever way she faces.
- No glare of the lens, grain or darkened corners: they belong to a camera, not to eyes.
- Particles that hang before the camera wherever it looks are not drawn: not for a headset.
- Smoke that is stopped finishes: what is in the air lives out its time and no more comes. The original takes all of it away at once, as under a sliding door that has opened.
- A card of smoke keeps the way it faced as it began (`--no-smoke-stays`: without; "How cards face" below). The original turns every card to the camera all the time, which on a screen nobody sees.
- A flare's smoke, while a hand has it, where cards do not stay so: each of its cards faces the eyes by itself. All of them facing one way, as elsewhere, they were seen edge on from the hand that holds it. Out of the hand it turns as all smoke does.
- What moves by the game's clock (smoke, flames, sparks, the dust in beams) goes evenly from picture to picture (`--no-steady-smoke`: without; "Smoke that goes evenly" below).
- That smoke is off to begin with (`--flare-smoke`, the panel's "Smoke, fog" page): white and at arm's length it took most of the view. Its flame, sparks and glow are always there.
- A flare's flame is made by eye, from a picture of the original: short (about 4.5 times as tall as the flare is wide), white hot, orange only at its tips. In this build's data its material has a strength of 0 in
  every level, by which the game's own shader multiplies, and its own renderer on the PC shows none. Its puffs grow broad and dark red as they age, so only the first 0.35 of each one's life is seen (`kBurns`, `particles.cpp`).
- A flare's smoke and flames rise. The game has them go along the flare, whichever way that points, and swing with it. Here each puff leaves the way the burning end points, bends up and stays in the world
  where it is (`LevelRenderer::set_free`); sparks fly from where they were struck.
- Amanda has no watch on until she is dressed. The game gives her one from the pod on; in her first body (`RIPLEY_NAKED_FP`) it is a part of its own and is left out, so that getting dressed is seen on the arms.
- A flare burns the same wherever it is (`render/flare_fire.h`): thrown and lying it keeps its great light and its flame. The original's light of one in the world is weak where the camera
  does not see it, 0.3 m far at the bottom of a shaft and 2.6 m in plain view, against 4 m in the hand. Each hand can have one that burns.

## Particles

`render/particles.cpp`. The systems that the game's own vertex shader moves (the shower's water, its splashes and drips): one mesh of a thousand cards, each with a random
number, from which and the time all of a particle's way follows: where it starts, how it is thrown, its weight and drag, its turning, its pictures one after
another, and how it fades. Nothing is kept from frame to frame. Its lamps are summed at each corner, with their shadows (asked once a corner, from the maps
the surfaces have; `--no-smoke-shadows`, or "In shadow" in the panel: without) and the pictures in their beams; how much of that light it takes
(`kLight`) was set by eye against the original.

They are kept out of the temporal smoothing, which turned falling water to haze. Drawn onto the finished picture they were far too dear on the Quest: always as
large as what is shown, so that dynamic resolution fell to its least and gained nothing by it. So they have a picture of their own (`SmoothingOptions::particles`, of
the size shown, a side; the panel's "Water"), whose depths are first filled from the frame's, so that what is hidden is not shaded; the smoothing's
shader adds it to what is shown and not to the history. The original draws these small as well (its shaders' LowRes), and looks as coarse. At 1 they go right onto the picture.

On the Quest, the shower from a fixed place (`--still`), million cycles a frame over the same without water: whole 7.9; half 3.0 (3.7 with the picture added by a draw
of its own); 40% 2.6. With dynamic resolution, from within the water: whole 50% at 32 frames/s, half about 110% at 36.

The systems that the game's processor moves (feature 27: nearly all smoke and steam) come laid out from the running game (SCENE.md, "Smoke and steam"): each
particle's place, way, random number and age; size, turning, picture and fading follow from those by the same rules (`particles.vert`, LAID).

**How cards face.** A card that turns to the eyes is seen to turn as soon as the head moves, and a cloud whose cards all lie one way turns like a blind. So each card of what the
processor moves faces where the eyes were as it began (`Effects::smoke_stays`, `stays_facing` in `particles.vert`; the renderer keeps the eyes' places of the last two minutes, a system is
told eight of them over its longest life): while it is looked at it lies still in the world, as a thing does; the cards of a cloud, begun at different times, lie each a little otherwise; and
what comes new faces the eyes as they are now. Only one that the eyes have gone far round comes after them, and stays aside by up to 0.8 rad (`kAside`; little by little, by a tanh, so nothing
begins to turn at a line); nearer than 0.6 m by up to 1.35, and what is seen nearly from its edge fades out. Right over the head a card stands about an upright of its own, where the
world's would have it spin. Cards along their way turn about that way by the same rule. What the GPU moves by itself (water, drips) and the beams of light go on as before: all of a
system one way, towards a place that follows the eyes on a leash of 0.35 m, at most 0.9 rad/s, not at all nearer than 0.6 m. Seen on the PC with the game running, standing and
walking, a flare's flame and smoke in the hand among them; what a moving head sees of it is to be judged in the headset.

Two ways to blend: what adds its light (feature 20, water), and what hides what is behind it (feature 18, smoke). So the small picture's alpha says how much is hidden,
and the systems are drawn the farthest first; within one, in the game's order. Smoke also gets the light that goes round, at its system's place: with lamps alone it
was nearly black and blue where the original's is brown. The game has each system's light in a small part of one picture (its families 47 to 49), lamps and what goes round
together. Read from its running copy: a lamp counts in full (at its brightest 2.74, 3.03, 2.90 for a lamp of 0.98, 1.08, 1.03 there), and in the second level's first room the light
that goes round is 0.021, 0.009, 0.010. Without shadows and the beams' pictures, steam behind a wall was lit by the lamp on its other side. Against walls it fades by its softness (feature 52).

What each feature does was read from pairs of the game's shaders that differ by it alone (the first two levels need all of these):

| Feature | What it does |
|---|---|
| 24, 29 | nothing: the shaders are the same with it and without |
| 11, 13 | faces the eyes but stands upright; lies level |
| 15, 16 | along its way: as long as its size says; as long as it is fast |
| 8 | not seen from ahead or behind (only along its way, or flat with 10) |
| no 3 | all begin at once, and only once |
| 31 | three speeds: as it begins, at half its life, as it ends |
| 34, 35 | begins on the surface of its area; is thrown out from it |
| 40, 41 | its color as it begins and as it ends; and one between, at a time of its own |
| 52, 53 | fades near what is behind it, and far from it (10 times the parameter, in metres) |
| 54 | beside its place, and swaying |
| 55 | only a band of the picture's strengths is seen, which moves with its age: flames that are eaten away |
| 56, 57, 58 | its color is picked from another picture by the first's strength; how solid it is too; by how far down the picture it is |
| 19, 21 | seen wholly or not at all; its picture is as strong as it is to be already |
| 60 | against the sky: only which way it is counts |

Left out: what hangs before the camera wherever it looks (feature 9: not for a headset), what bends the light behind it, and ribbons (family 13). What it costs on the Quest is under "What each effect costs on the Quest".

All that adds light is worked out in full precision (`TONE highp`; `particles.*`, `shaft.*`, `fog.*`, the visor, the part of `temporal.frag` that adds them). In half of it a flame's light went past what
that holds, or a faint one below it, and patches turned black or one pure colour: on the headset only, as a PC works out all of it in full. And a colour too faint for the curve's table to tell its hue keeps its own (`as_light.glsl`).

Two hard edges in strong light had other causes. How bright the frame is behind smoke is read back from its colours, and what is over white counts as a lamp (`light_behind`, `curve.glsl`): a deep red whose
red had just passed 1 was taken for one, twelve times too bright, in speckled patches; it now goes over little by little. And smoke under 0.4% was left out, which next to a flare is seen: it now begins from nothing there.

The small picture holds light, not yet toned: what lies in it is mixed with the frame as light and toned once, together (`curve.glsl`, `temporal.frag`).
Light of a strong colour keeps its own hue on the way there (`as_light.glsl`). It was toned, which cuts its strongest part at 1, and made as bright again as it had been, which gave what was cut to the other parts, and
once more over the frame: a flare's glow, (1, 0.12, 0) in the game, was yellow. Against toning the sum once, 60,000 colours over greys: deep ones were off by 4.0 of 255 (95% under 23, at most 100) and are by 0.2 (2.1, 5.6);
greys by 0.3 both ways. It is 37 instructions of 458 in `particles.frag`, with as many registers. Not timed on the headset.

### Smoke that goes evenly

The game's frames do not come one to each of ours. On the Quest one is now and then late (from the headset's word to the game's frame in hand: 27 ms, or 57), so one picture has none and the
next has two. Hands, head and what is held move by our own time and never showed it; smoke moved by the game's stood still for a picture and then went twice as far. Seen in the headset, where it filled much of the view.

`render/steady_clock.h` goes by the time between the pictures shown and is led towards the game's clock, by 4% of what they differ a frame. It stands where the game's does (paused), goes at its
speed (scripts slow it), and starts anew where that jumps. Each puff the game last told is moved to that time along its way, each picture; what the GPU moves by itself is told that time.

On the PC, where the game is never late, `--late-scenes` holds a third of its frames back by one of ours. How far puffs went from picture to picture, of how far they should have (one: as they should), over 181 pictures:

| | Off by (rms) | Pictures they stood still in | Went twice as far in |
|---|---|---|---|
| A flare's smoke in the hand, by the game's frames | 0.88 | 58 | 46 |
| - by the steady clock | 0.03 | 0 | 0 |
| The room's smoke, by the game's frames | 0.82 | 57 | 44 |
| - by the steady clock | 0.08 | 0 | 0 |

The log says it every two seconds of a game that runs ("smoke: a step ..").

### Smoke as soft balls

An option (`--round-smoke`, the panel's "Smoke, fog" page), off: cards are what is drawn.

A card turns towards the eyes, which on a screen nobody sees; with a head that moves it is seen to turn. So a puff of smoke is a ball here (`ROUND` in `particles.vert`, `.frag`): each pixel
works out how much of its sight lies in it, cut short by what stands in it, and one look into a 64^3 picture of noise (`make_wisps`), which lies still in the world, eats its edges away.
Its color and how much it hides are its card's, from about the middle of the picture. What is long along its way is a long ball; what lies beside its place does so by the world, not by the view.

Which: by the names of their pictures (`smoke`, `dust_explosion`), 8 cm and over, facing the eyes or along their way. Drops, glass, paper and insects are cards still, and so are
flames, what lies flat (it does not turn), and what has feature 19, 21, 53, 55 to 58 or 60. The balls of fog below were ones already.

What only adds light and is under 8 cm (sparks) is drawn onto the whole picture, not the small one, where it was in steps. And where the small picture is laid over the frame,
of its four nearest pixels those count whose depth is like the frame's there (`added_at`, `temporal.frag`): no steps around what stands in smoke.

## Fog and beams of light

`render/haze.cpp`, into the particles' small picture (always, whatever its size), before them. The original draws both at half size as well.

**Balls of fog** (family 32). Read from the running game's shaders: a ball of radius R that the sight goes through from t0 to t1, cut short by what stands in it, is

    density = D / (1 + q)^16      q: how near the sight comes to the middle, of R
    hides   = (1 - exp(-(t1 - t0) density)) * opacity * fades

and adds as much of its colour. Two fades by the distance to it (features 9, 10), and one where it meets a surface (6). By that 16th power nearly all of
a ball is near its middle, so ours is drawn only as large as there is a 0.0003 of white to see in it. Its far side is what is drawn, without a depth test: one may stand in it.
A live object's constants (type 8): colour, strength, opacity, density, -, softness, the two fades (all of it, none of it), radius. The level's file does not hold them:
a level looked at without the running game has no fog. Left out: those that lamps light (features 7, 8; 27 of 1637 in the second level).

**Beams of light** (family 31). Sheets with a picture (slot 2) times a moving dust (slot 0, green, squared), which only add. They fade near the eye, far
from it, seen along their plane, and where they meet a surface. Constants (type 5): how the material's start, distance and angle are changed, -, -, colour, opacity,
softness, the dust's speed and size; lamps that flicker change them as they go. What is seen from both sides has a sheet for each. Those with feature 0 are turned
about their length to the eye here; where the game does it is not known. Left out: planes of fog without pictures, some twenty in a level.

Both are cut by the view and by the walls that hide things, and drawn up to 64 of a kind at a time. Checked against the original's pictures: a lamp's beam in the second level.

### Lamps' beams

A few spotlights have their light in the air as a part of their own (family 62, CA_VOLUME_LIGHT: 15 lamps in the second level, one of them over the ladder that is climbed there). `air.vert` lays the pyramid that
holds the beam, `air.frag` finds where the sight enters the beam and where it leaves it or meets something, and adds up the light in between: the lamp's own falling off, its rim, the picture in its beam and its
shadow map, times how thick the air is (constants 16 to 19: the colour and that). Two of the lamp's numbers are 0 in all that the running game says: how far the beam has come on (12) and how dark the shadows are
(3). The game counts them up itself as it draws the lamp's shadow map (0x11C5607), which here it never does, so both are taken as whole. Its setting "Volumetric Lighting", off for a graphics card it does not know, asks
for nothing here either. The game takes 24 samples a pixel, spread by noise; here it is nine (six where there is nothing with an edge), at other places in each pixel and each frame, and the smoothing over time makes
one of them. "Lamps' beams" on the panel's page "Smoke, fog", `--no-air`. They go the fog's way, so a still shows them with `--taa --upscale` only.

### What each effect costs on the Quest

GPU time of a drawn frame at 640 MHz, of the 27.8 ms there are at 36 frames; each effect turned off by itself. Steps are 0.1 ms, and the same view read twice differs by up to 0.2.

| Effect | Costs (ms) | Where |
|---|---|---|
| Smoke, steam, flames | 0.7; about 0.5 to 2 with the head inside the flame's steam | the second level's flame, eyes at 1.3 |
| the lamps' shadows in them | 0 to 0.2 | the same |
| Fog | none seen | the second level's first room, the game running, eyes at 1.1 |
| Beams of light | none seen there; 1.4 where they fill the view | the same; a corridor at 1.3 |
| Bounce light | 0.6; 1.4 | the first level's pods; the second's first room, eyes at 1.1 |
| Reflections | 0.7; 0.8 | the same two |
| Light on what moves (probes) | 0; 0.3 | the same two |
| The game's grade, mixed | none seen | the second level's first room |

That table was made in light rooms with nobody in them. In a heavy one, the first level's bridge fully lit and somebody of the crew at arm's length, eyes at 1.0 (26 ms):

| What | Costs (ms) |
|---|---|
| **The picture enlarged to 130%, drawn at 75%** | **8.2** |
| Shadows | 1.5 to 1.9 |
| Space warp's motion and depth | 1.3 |
| Bounce light | 0.8 to 0.9 |
| Reflections | 0.7 |
| Worn clothes | 0.1 to 0.4 |
| All effects off together | 3.8 |

Enlarging costs by what is shown, not by what is drawn, so it did not shrink as the load made the eyes smaller: a heavy place was drawn at 50 to 60% to pay for it. What is shown is
now 120% (`--eye-scale`), which is enough to the eye. Work at 640 MHz, drawn at 75%, of 15.7 million cycles: 120% in place of 130% takes 6.7% off.

For a day the picture was also enlarged to at most 1.5 (or 1.2) times what is drawn, 7.5% (26%) less work. That was seen as artifacts in the headset, and is gone. The pictures themselves were right
(`--check-sizes DEGREES`: a view that turns, its size stepping and TAA and the enlarging switched on the way, each frame against 16 added up: nothing is worse after a change than well after it).
What differed was that the size handed to the headset went up and down with the load, with space warp between the frames; open-ac hands over one size, and so does this again. Any switch of
TAA, enlarging, dynamic resolution, RCAS, MSAA or the size makes all of the pictures anew and takes nothing over from the last frames.

The headset is told how large the eyes are really drawn (`Session::set_drawn_size`) and trades a CPU level for a GPU level (the manifest), as open-ac does; `viewer.log` has the clock beside each time.
Times are only to be compared at the same clock: it went from 492 to 640 MHz between tests here.

For smoke that fills the view, the panel's size for particles is there: at half it cost nothing that could be seen.
A flare in that room, on the Quest at 0.75 a side (million cycles a frame, give or take 0.5): 11 to 11.5 without, 12.1 with an unlit one in the hand, 12.9 once it burns. Holding a thing has the lamps' shadows about it
drawn anew each frame (1.1 for shadows without, 1.75 with it, 2 lit); its smoke and fire are about 0.8. A smaller picture for the smoke saves 0.1 to 0.5 of it: the layers are many, but they are not what costs most.
The flame and the corridor were measured without the game running (`--try-particles` starts every system at once).

### The heavy room, pass by pass

The second level's first room with the gas flame, before the vent (2026-12-26, Quest 3, 599 MHz; the GPU's own count by `ovrgpuprofiler`, a pass at a time, the compositor's interruptions left out).
All of it drawn at 1.0 of the headset's own size (`--dynamic-least 1.0`: 1680 x 1760 of the 2016 x 2112 that is shown), so that every setting is compared at one size; million cycles a frame.
In play about 13 to 14 of them fit into a frame at 36 a second, and dynamic resolution makes the room's pass as small as that takes: only the room's pass, less its binning, shrinks with it.

| | empty hands | a flare lit in the hand |
|---|---|---|
| The room (a part of 0.46 to 0.5 is binning, which does not shrink) | 8.0 | 8.9 |
| Enlarging to what is shown, nothing laid over it | 3.8 | 3.9 |
| - smoke, fog and sparks laid over it | 0.1 to 0.9, by how much of the view they cover | 1.8 |
| Smoke, fog and beams, their own pass (binning 0.35) | 1.8 to 2.0 | 2.6 |
| Bounce light | 0.67 | 0.67 |
| The lamps' shadows | 0.3 | 0.33 |
| What moved, the meter, space warp's motion | 0.6 | 0.6 |
| All | 15.4 | 18.8 |
| In play it settles at, of the headset's size a side | 0.77 to 0.85 | 0.53 |

Of the flare's 3.4, about: its light on all of the room 0.85; its flame, sparks and the rest 0.7; the rest is the ball of glow about its end (0.4 m, and the hand holds it 0.45 m from the eyes,
so it is over nearly all of the view), half in its own pass and half where it is laid over the frame. The ball's share depends on what else is there: without particles all fog gone saves 1.7, with
them only 0.7 to 0.8 (two runs), as they cover the same pixels. So 0.7 to 0.8 is the most that a smaller ball can give back in play. Without any fog or particles the same room is 13.7, and 14.9 with
the flare.

What was found, and what follows from it:

- The smoke's pass is not held up by how many pixels it has: at 706 x 740 it took as long as at 1008 x 1056 (3.5 ms each). Nor by its lamps (one a cell: the same) or their shadows.
  What it waits for is the look into the frame for what is behind a pixel, layer over layer: the frame is four times its pixels, of four numbers each, and such a look is a miss
  each time. With that look made only where a card's own picture shows something (`--smoke-depths 1`), 0 against 1, four pairs and three: 15.65 to 15.39 with empty hands, 19.24 to
  18.81 with the flare, and every pair the same way. So a smaller picture for smoke buys next to nothing here, as `--least-smoke` had shown already, and is no way to go.
- A small picture of the depths alone (`--smoke-depths 2`) takes a third off the smoke's pass again (2.4 to 1.8 ms) but making it costs 0.7 ms, a pass of one look a pixel: all in
  all the same as 1 (15.48, and 18.77). Off. What lays the smoke over the frame was no faster for reading its four depths in one look there.
- The depths the smoke's pass has itself (`--smoke-depths 3`) save nothing either. 1 against 3, two pairs each, in millions of cycles: the smoke's pass 2.34 and 2.37 with empty hands, 2.85 and 2.85
  with the flare; all in all 16.63 and 16.67, 18.34 and 18.38. The pairs differ among themselves by more than that. Why 2 makes that pass shorter and 3 does not is not known. Off.
- Lamps: from 48 a cell down to 16 or 8 changes next to nothing (one run each). Fewer takes lamps away that are seen: with the flare 4 a cell saves about 0.6 of the room's pass and 2 about 1.2 (one run
  each). With one a cell the room's pass goes from 8.0 to 6.8 and 8.4 to 7.6 with empty hands, from 9.0 to 6.3 and 8.9 to 7.1 with the flare (two traces of each; why they differ is not known). So
  tighter lists are no way to go, but lamps are 0.7 to 1.2 of that pass, and 1.8 to 2.6 with the flare: what one lamp costs a pixel is worth a look, as is the rest, which is the larger part.
- The same room measured in another run of the game differs by up to a tenth in the passes that depend on where exactly the eyes are (the laying over: 5.7 and 6.5 ms); only
  settings alternated within one run are compared here. And in play the size wanders by 0.04 for one setting: what is under that is given in cycles, not in size.
- The clock was 599 MHz in all of this, the headset on its charger at 42 degrees; 640 has been seen (above), which is 7% more of everything.

### Faint lamps by turns: tried, and taken out

For a day (2026-12-27) a pixel worked out every other one of its cell's faint lamps, twice as strong, and its neighbors the rest, the other way round in another frame, for the smoothing over time to put together. It saved
0.3 million cycles of the room's 8.75 in the heavy room and 0.57 of 9.62 with a flare lit. In the headset lights flickered and had a checkerboard. Two reasons in the code, neither of which the shimmer check
(0.02 to 0.1 of 255 more) could show: what was faint went by the middle of a cell, so where the strong lamps do not reach, in their shadow or beside a spot's cone, the faint ones were all the light there is, and one
pixel had none of it and the next twice; and where foveation shades blocks of 2 x 2, `gl_FragCoord` is the same way round in every block, so all of them changed over at once. Whatever goes by a pixel's place has to
be thought through for the second, which only the headset has.

### A flare, and frames that are missed

What a lit flare did to the frame rate in that room was three things (2026-12-26, builds 67 to 69, the headset at 599 MHz, walks of 14 s to and fro):

- Lighting it stood still for about a third of a second (22 to 26 frames a second over the two seconds about it, three runs of three). The pipeline that draws sparks onto the finished picture was made with the first
  spark there was. All those for smoke, sparks, fog and visors are now made as a level begins (`Smoothing::make_ready`; half a second to one), and lighting a flare stayed at 35.6 and 36.0 (two builds, once each). A frame that
  takes over 50 ms to record says so in `viewer.log`, and which part of it did.
- Its sparks, few and small, cost 1.3 ms in every frame. The pass that enlarges the frame is drawn straight into memory by the Quest's driver as long as it is one triangle; with anything drawn over that, it goes by
  tiles, 35 of them, each copied out at the end. In a pass of their own after it (`--sparks 1`) they take 0.1 ms, as sharp as before; into the smoke's small picture (`--sparks 2`) would be no cheaper. All passes together,
  million cycles: 16.93 before, 16.25 (two alternations). This goes for drops of water, too.
- Dynamic resolution filled 95% of the time there is, so whatever came at once, a turn towards the fire with the flare in hand, missed frames before it could answer. It now leaves a tenth free (`--dynamic-room 0.1`, before
  0.05). With the sparks' pass that is 1.4 and 1.8 frames missed in a walk where it was 8 and 6.4 (0.4 to 3.4 in three more with build 70), at about the same size of picture (0.5 to 0.65 both ways): the one pays for the other.

What a lit flare still has over empty hands, by leaving out one part at a time (`--flare-parts`, three alternations, before the sparks' own pass): its sparks 0.6 of 16.8, its light 0.25 (0.65 of the room's pass, less what else
moved), its glow 0.2, its flame nothing that could be told from chance; all four together 2.0. The rest is the thing in the hand itself: its shadows are drawn anew in every frame.

Two savings on what is not seen, for all rooms:

- A flare's glow in the hand is cut short at 0.75 of its ball (`--glow`, below): 17.74 to 17.39, four alternations; 0.6 gave nothing more, and no fog at all 16.89.
- What the lenses do not show is not drawn (`--no-lenses`): the corners of each eye's picture, 8% of it with a margin. 14.28 to 13.99 with empty hands, 17.38 to 17.09 with a flare, four alternations each. The runtime is asked
  for their shape (XR_KHR_visibility_mask), but the Quest 3's gives an empty one, so for its eyes the shape is measured: striped pictures (`chart K`) as the headset's own screenshots show them, read by
  `tools/lens_area.py`. It is used only if the eyes' angles are the ones it was measured at; for any other headset without a mask all is drawn.

## What else the engine has

Looked at for this game (2026-12-30; four levels: tech_hub, hab_airport, bsp_torrens, eng_towplatform), none of it used yet:

- `render/weld.h` (an index buffer for a mesh without one): no use. The game's meshes are indexed, and only 5 to 6% of their vertices are there twice.
- `render/simplify.h` (fewer triangles for what is far off): there is something to be had. Only 18 to 23% of the placed triangles are of things with coarser models of the game's own. Of the others, meshes of over 300
  triangles have 55 to 62% of all; in cells of 1% of their radius those come to about three quarters, of 3% to under half. What that is worth on the Quest after culling is not known: time it first.
- `render/density.*` (density maps for the part of a picture that is drawn): would have foveation follow dynamic resolution exactly, where a smaller part now gets less of it. To be timed on the Quest.
- Ambient occlusion: on hold.

## What can be turned off

The panel's pages "Light", "Smoke, fog" and "Speed", to see what each costs (`render/effects.h`):

| | Option |
|---|---|
| Water, smoke | `--no-particles` |
| Fog | `--no-fog` |
| Light shafts | `--no-shafts` |
| All three mixed as light, else as the display has them | `--no-mixed` |
| Fog and beams smoothed over time with the frame, else laid on after | `--fog-first 0` |
| Smoke, too | `--smoke-first 0` |
| Clothes: their dirt, wear, folds and fuzz | `--no-clothes` |
| Things and people lit by the walls about them | `--no-probes` |
| A card of smoke keeps the way it faced as it began; without, a cloud turns after the eyes | `--no-smoke-stays` |
| Smoke of a flare in the hand (off to begin with) | `--flare-smoke` |
| Parts of a burning flare: the sum of 1 its light, 2 its glow, 4 its flame, 8 its sparks (not in the panel) | `--flare-parts 15` |
| The part of the view the lenses show, alone | `--no-lenses`: all of it |
| Smoke as soft balls (off to begin with) | `--round-smoke` |

Where smoke and fog find what is behind them (`--smoke-depths`, `SmoothingOptions::depths`; the same picture each way, to the pixel for 0 and 1): 0 in the frame, before all else, as it was;
1, what is used, there too, but only once a card's own picture has something to show at that pixel; 2 in a picture of the frame's depths alone that is as small as the smoke's;
3 ("Depths at hand" in the panel) in the depths the smoke's pass has itself: the frame's are laid there first anyway, to test by, and with the engine's patch to SDL the same pass then reads them
as an input attachment, from the tile (`depth_input.h`). No look into memory and no pass more: what 2 saved, without what it cost, was the hope. Timed on the headset it saves nothing, so it stays off.
On the PC 0, 1 and 3 are the same to the byte in four still views with smoke, and Vulkan's validation has nothing on it, for one eye or two. "The heavy room, pass by pass" has what each takes.

**Where fog and beams end at a thing** (`--fog-first 1`, `SmoothingOptions::fog_first`; "Fog smoothed" in the panel). They are drawn in the smoke's pass, into a second picture of their own
(`haze.glsl`, LAID), and go onto each of the frame's samples before those are blended with the last frames'. Laid over what the smoothing had made, as the smoke is, they ended
in the frame's own steps: on the Quest that is drawn at 0.5 to 0.65 and shown at 1.2, so steps two pixels large and more along an edge that is smooth without fog. (Seen best at the lit
window high up in the second level's hall, behind the door by the ladder's top.) Two cheaper ways were not enough: the depths of five samples weighed by how near they were taken, and
how much of a pixel is the near thing's read from the smoothed colours, which says nothing where both sides are dark. With the smoke stay: a flare's glow in a hand, which moves, and all of it
if the picture is sharpened (RCAS). A sample takes the fog's texel that it
lies in: that one looked behind itself at that sample, or at one beside it. At first the depths of the four about it were compared too, which took 24 registers in place of 13 and cost this pass 1.6 to 1.9
million cycles, with `--fog-first 0` as well. Timed on the headset in the heavy room (2026-12-27, four rounds by turns, at 1.0): this pass 5.3 against 4.5 with it off, 6.0 against 5.2 with a flare lit, and 0.1 to 0.2
more in the smoke's own.

Mixing them as light was three quarters of what that step cost (780 of 900 instructions, five times for each pixel shown), so it is done where they are drawn (`haze.glsl`, LAY; `over_toned` in `curve.glsl`): the look into the
frame for its depth has its colour, too. Their picture then has what is to be added to the frame and how much of it that hides, and the smoothing multiplies and adds: 1377 instructions in place of 2199, one register
fewer; fog.frag 71 to 181, shaft.frag 19 to 202. (Counted for the Adreno 740 by Mesa's compiler.) On the headset, two rounds by turns as above, whose times
are from before it: the smoothing pass 4.9 million cycles against 4.4 with `--fog-first 0`, 5.1 against 4.8 with a flare lit; so fog on the frame's samples takes 0.5 and 0.35 of it in place of 0.9 and 0.95, and about 0.1 of
the smoke's pass as before. Of several over each other each is mixed with the frame
alone, so they are a little too bright together. Worked out for random colours, of 255: one 0.1 off, two thin ones 0.4, four 1.3, eight 3.4; two strong ones 5, four 13. `--fog-first 0` has it exact.

Fog in the room's own pass, reading colour and depth out of the tile's memory, was looked into first: what lies over each other would have to be read and written in order, and the headset's driver has no
VK_EXT_rasterization_order_attachment_access (nor has NVIDIA's on the PC).

**Where smoke ends at a thing** (`--smoke-first 1`, `SmoothingOptions::smoke_first`; "Smoke smoothed" in the panel). Smoke had the same steps as the fog above, for the same reason. Too many of its cards lie over each other to mix
each with the frame alone. So smoke, fog and beams are kept as light in the small picture's second one, and a pass of its own (`particles_under.frag`, LAY), as large as the frame is drawn, lays all of it onto the frame's
samples at once, exactly mixed. What smooths then reads that picture instead of the frame and has nothing of theirs to do; where nothing else lies over the view it is the plain shader again.

- **What stays after the smoothing**: flames, water, sparks, the visor, marks, and the glow and smoke of a flare in a hand. A flame behind smoke is still hidden by it: smoke takes its share off the first picture, too.
- **Moving smoke**: with the trust that a still surface has, jets of steam became a blur; with none, they showed the frame's own pixels. Where smoke can be seen (the laid picture's depth is below 0 there) the new frame counts
  twice as much, and 35% of the trust stays (`wafts`).
- **Not** with RCAS, nor with `--smoke-depths 3`: there it goes on as before.

Seen on the PC at the headset's settings, in the room with the great flame: the steps where steam passes behind the pipes are gone, and the jets keep their shape. Its time on the headset is not measured yet.

## The visor

`render/visor.cpp`: the glass of a helmet that is worn (family 64, CA_SPACESUIT_VISOR), drawn after the particles into the same small picture. Dirt where
no glove has wiped it, by the original's own rule: how much hides what is behind is picture 5's red x 6's alpha x the vertices' blue squared, and its colour is 6's squared, times
that blue, in the light of the lamps and what goes round. The original's camera takes the whole picture down under a lamp near by; ours does not, so strong light counts for less on the
glass (`visor.vert`). Drops (1 and 2, by the vertices' red), each a lens that shows the frame
behind it the other way up. Not drawn: what the glass mirrors (0 and the frame the room; 3 the inside of the helmet, the pale bars that go with the head in the original). The helmet itself is ordinary surfaces, but for the lamps.

A helmet on the player's head has no shadow, so lamps would shine through it. A suit's (names with SPACESUIT; five placements made in one place) has them by its window instead
(`level.frag`, `let_in`, in pipelines of its own, `inside_`): an ellipse that leans, flat, though the opening is curved. Its numbers are fitted to 5500 rays through the helmet's own triangles. With a sharp edge it
is wrong for about half as much light as gets in; without it, for 1.6 times as much. A lamp in it gives 0.07 of its light, with a soft edge, and elsewhere 0.012, for what goes about
inside. At 0.045 all round it looks as the original does, whose picture is far less bright there than its lamps' numbers make it; why is not known.
To see it: `--try-moves wear,940 --live <a recording>` (N: the first of the five placements; 940 is the yellow one in `hab_airport`), or `wear,940,casts` with the shadow it has when it lies about.
How it sits about the head: VR_MOMENTS.md, "The helmet".

## The place to step to

`render/landing.cpp`: where letting go at a ladder's top leads. A ring of 36 cm on the floor, faintly filled, and 24 lines up from it that have faded out by 1.3 m, three quarters of a person (or by the ceiling, if that is lower), in the green of the terminals, seen through. It is drawn with
the visor and the particles, over everything solid and out of the smoothing over time. A line is 9 mm wide but never thinner than a pixel: it gets fainter instead, so it does not flicker.

## Her watch

`src/render/watch_face.h`. The lower of the two dials shows her health: a heart, and over a line a bar of 18 steps, in an LCD of 31 x 10 dots, dark on cream, with a light behind.

- **Its picture** is made by the processor from the game's own (`watch[d]`, the same for both dials): 256 x 512, one dial over the other, with the screens drawn anew, and smaller ones down to a
  texel, so that the dots become plain shapes with distance and do not shimmer. It is made again only as the bar goes a step (seldom, and some 700 KB to send, twice). The dials are one mesh of 48 vertices;
  as the level loads, its texture coordinates are moved to the one half or the other.
- **The light behind** is the picture's alpha and what the material gives by itself: no shader knows of it, and nothing more is drawn than before. Green from 85 %, yellow at half, red from 25 %
  down. As a real one it is on all the time: the exposure makes it fill the screen in the dark and only tint it in a lit room.
- **The heart blinks**, to half as dark and back: once in 1.2 s at full health, in 0.72 s at half, in 0.36 s from 25 % down, and in between by how much there is. There are two pictures, with it and with it faint, and the one or the
  other is drawn. (At first the red light flashed instead: in a lit room that was hardly to be seen. The ink is.) The smoothing over time would show it in between
  all the time at the fastest, and no blink: as it changes, what it covers is told as a mover that is new, as a terminal's screen is while its film changes (a small mesh of its own, or all of the
  dial would twitch).
- **The upper dial** is a blank cream one for now.
- `--no-watch`, and "Her watch" on the panel's page Hands: the dials as the game has them. For a look at it: `--hands --try-hands 0,0,0,40,2 --health 0.2,0.3` (how much, at which moment of the heart's beat, 0..1; it is faint from 0.65 on; a third number: so much on with each frame),
  and the order `watch SECONDS` in a running game.
- **Differs on purpose**: in the game her watch shows nothing, and her health is a bar on the screen (hidden here: docs/SCENE.md, "Her health").

## A hand's silhouette

`render/landing.cpp`, `shaders/ghost.vert`: where a hand is to go, at a vent's front and on its floor. Her own hands' mesh drawn once more, bent by bones of its own and seen through, in the blue of what is gripped, brighter at its rim; the wrist, and the watch on it, fade
7 to 9 cm from the hand's middle. Drawn with the ring above, so only where her hands are.

## Shadows

Only spots cast them, those the level says do (light feature 4): 25 of the first level's lamps, 28 of tech_hub's, and the player's
torch, which is the one that waits at the level's origin. `render/shadow_maps.h` has the maps, `render/shadow_casting.cpp` what is
drawn into them.

- **Maps**: 512 a side, 16 bits, 64 of them in one picture; a lamp keeps its map while it is lit. The torch's is apart, 512, 1024
  or 2048 a side. The beam's sides, not its cone, are the map's: a square lamp's too.
- **Drawn again** only when something in the beam has moved, come, gone or bent since; at most 4 a frame, new ones first, then the
  nearest in sight. A lamp not yet drawn lights as if nothing were in its way. The torch's is drawn every frame.
- **What casts**: what is solid or cut out, at the detail the lamp's distance asks for, but not what the game marks as casting none
  (placement flag 1; 64: none in the torch's light), nor what is seen through. Faces turned from the lamp cast nothing, as they are not
  drawn either: a lamp set in a ceiling lights the room below. The player's body casts when it is shown, never in the torch's light.
- **Asked** after a light's ball, cone and facing have let the pixel through: four places, each four texels mixed, with the surface
  moved off itself by its map's texels at that distance. Light that goes round asks the same maps, once a patch.
- The debug panel's Light tab: shadows on or off, the torch's on or off and its map's size, edges sharp or soft; and the torch itself, lit in
  the right hand until the game's own is there. The viewer: `--shadows 0|1`, `--torch`, `--torch-shadows 0|1`, `--torch-map 512|1024|2048`,
  `--shadow-filter sharp|soft`.

On a Quest 3 (2026-12-24, the first level, full load, 640 MHz), a frame's millions of GPU cycles: the build before 15.7 and 21.3 at two places, this one
16.3 and 22.1 with shadows off, 16.3 and 22.2 with them on. The maps cost next to nothing; that the surfaces' shader can ask them costs 4%.
In the running game the torch takes 1.6 ms more at 1.3 a side, its shadows, their map's size and their edges nothing that shows.

With space warp and dynamic resolution, the size a side each refresh rate settles at:

| | 72 (36 drawn) | 80 (40) | 90 (45) |
|---|---|---|---|
| Cryo room, a pod's glass across the view | 0.98 | | 0.58 |
| Corridor | 1.15 | 0.98 | 0.83 |
| Corridor, torch lit | 1.08 | | 0.73 |
| Its doorway | 0.98 | | 0.63 |

At 120 the first of these does not keep up at 0.5 (48 of 60 drawn). The game's own frames keep pace at 90.

Against the game's own picture (tools/harness, tech_hub): desks and a wall that ours lit through a ceiling are now dark, as there.

## Culling

Done on the CPU in `LevelRenderer::prepare`, for all views at once; a part is drawn if any eye may see it.

- **Walls** (`render/occlusion.*`): the level's occluder triangles are drawn into a 256 x 256 depth picture an eye, and
  boxes tested against it: first those of 4 m cells of parts, then the parts'. Where it is unsure it draws. There is no
  reading back from the GPU, so nothing appears a frame late.
- **LODs**: each model shows the LOD whose range holds its distance from the point between the eyes
  (`docs/formats/level.md`). `--lod-scale 2` changes them at half the distance. A switch is a hard one; the game's own
  blend, if it has one, is not looked at yet.
- **Back faces** are culled except on two-sided materials (feature 3). The front is clockwise in our pictures.
- See-through parts are drawn one by one, farthest first, so that their order does not depend on what else is in view.

`--no-occlusion`, `--no-lods` and `--no-face-culling` turn each off. `--check-culling 60` stands at 60 places of the
navigation mesh, draws each with every kind on and off, and prints the draws, the triangles and the pixels that changed.

What changes, looked at in pictures:

- Walls: 0.1% of the pixels or less at every spot, but for four levels. In bsp_lv426_pt02 the occluders stand behind terrain
  that we do not draw yet. In challengemap9 and tech_muthrcore the eye was inside a wall, centimetres from an occluder. In
  hab_airport the game has an occluder across a door's window, with something visible behind it.
- Faces: from inside a cabinet or a door its shell is gone, and panes and grilles lose their far side. The rest is right.
- LODs: edges, mostly.

## Temporal antialiasing

The engine's `render/temporal.*` (its `docs/dev/RENDERING.md`, "Temporal upscaling"), at the picture's own size: `--taa`. Each frame is drawn a part of a pixel off
the last and blended into the frames before it. It began as open-ac's (MIT), then ours; now there is one, and what is made better there comes with the submodule.

**What is ours** is `render/smoothing.*`, over it: the small pictures of smoke, fog, sparks and water, and how they go onto the frame or onto what is shown. For the last of these the engine's
pass takes code of an app's own, `shaders/temporal_added.glsl`; `compile_shaders.py` makes the two into `spirv/temporal_added.h`, which does not build once the engine's shader is another: run it again then.
The engine's too: `render/lenses.*`, `dynamic_resolution.*`, `gpu_timer.*`, `moving_parts.*`, and the shaders `movers.frag`, `temporal_motion.frag` and `temporal_sharpen.frag`.

- **Only where something moves** does the pass look for things that move: the view is in 24 x 24 cells, and those that a ball around a mover touches, now or in the last frame, get that shader (`LevelRenderer::moving_balls`,
  `Temporal::moving_share`), the others a cheaper one. A thing has one ball, a character one for each bone: a single one about all of them was the whole view where they were a quarter of it. The viewer says what share it was;
  `--moves-everywhere` takes all of the view to move, for comparison: 26 pictures of hands, thrown things, characters and the bird are the same both ways, but for single steps of 255 (both eyes at once too, but for the very edge of what the lenses show). Not timed on the Quest yet.
- **Where smoke was in the last frame and is not now**, the engine has the new frame count for more, so that sparks drawn into a frame leave no trail (`laid_goes`). Ours are drawn after it, and the faint edges of
  smoke come and go with the jitter: there the picture changed about twice as much from frame to frame. So it is off here.

- **Where a pixel was** follows from its depth, since the world stands still: the frame is drawn in half floats with the
  depth in its alpha (what is blended leaves the depth behind it). No motion pass. Things that move on their own
  (characters, doors) will need their motion added.
- **The history has its depth too.** Where it is the same surface it may differ far from the new frame (4 standard
  deviations and 0.1), so an edge or a glint one frame misses stays; elsewhere 1.25, and the new frame counts 0.4.
- **The new frame's share** is 0.1 where nothing moves in the picture and 0.2 from 2 pixels a frame on. Each look at a
  moved history blurs it a little, and a long one adds that up.
- **The new frame is filtered**: the nine samples around weighed by how far from the pixel's middle each was really taken
  (`TemporalOptions::fall`; the weights are the same for every pixel, so made once a frame). This softens the picture and
  is what steadies it.
- **No MSAA** with it: each pixel then has one surface's depth and not a mean of two, and the jitter covers all of it.
- The matrix from a frame to the last is worked out in double.

`--sharpen rcas --rcas 0.5` sharpens what is shown, not the history (`temporal_sharpen.frag`, after AMD's RCAS).

`--check-shimmer 1` measures it. Crawl is how much what is shown changes from a frame to the next, each pixel followed to
where its surface was (root mean square, of 255). A sharp picture crawls even if every pixel is exactly right, as edges
step from pixel to pixel, and a headset's lenses show that. The other figures are against the true picture (32 frames drawn
off the pixels' middles); sharp is the share of its detail. One run takes 4.5 GB of memory: one at a time. Crawl at 17
pixels a degree, tech_hub `--at 31.3,20.83,-0.9 --heading 90`:

| | Still | Looking about | Walking | Turning | Sharp, looking about |
|---|---|---|---|---|---|
| Nothing | 4.3 | 7.8 | 9.1 | 8.4 | 115 |
| The true picture | 1.7 | 3.2 | 4.3 | 3.9 | 100 |
| MSAA 2x, unfiltered | 1.1 | 2.1 | 2.4 | 2.2 | 99 |
| One sample, unfiltered | 1.3 | 2.5 | 2.7 | 2.6 | 94 |
| One sample, filtered, fall 1 | 0.6 | 1.1 | 1.6 | 1.2 | 73 |
| The same, fall 2.3 | 0.7 | 1.5 | 1.9 | 1.6 | 83 |
| The same, fall 6 | 1.0 | 2.0 | 2.3 | 2.0 | 91 |
| **The same with RCAS at 50% (the default until 2026-12-23)** | **1.2** | **2.2** | **2.6** | **2.3** | 100 |
| MSAA 2x, filtered | 0.4 | 0.9 | 1.4 | 1.0 | 73 |

The default since is fall 12 with no RCAS, chosen in the headset; it is not in this table yet.

The check has no foveation and no space warp. Tried without gain: highlights widened by the normal's turning, cut-outs by
coverage, sharpening, a 3 x 3 box for the clamp, keeping thin things a frame's samples missed.

### What moves, and no trails

Trails came from places where a mover's pixel did not find its motion and was taken to stand still, and from what a mover had just left:

- An edge's pixel takes the depth of the nearest around it, and looks in the movers' picture where that one is, not where it is itself.
- A point there is known by its depth within 3% (1% missed slanted sides: that picture is half as large and has no jitter).
- A terminal's screen stands still while its picture changes, and nothing said so: a page smeared as it was scrolled. It is drawn among the movers with
  how much of the new frame it wants instead of a motion: all of it for 0.12 s after its film changed (more than 1 in 400 of its texels), else 0.3.
  `--try-screen 480,360,0.7 --try-scroll 7` pictures it: against the same picture at rest, 0.67 of 255 off in green before, 0.11 now.
- What the world hides of a mover is left out of its picture (`movers.frag` asks the frame's depths). With it there, a hand sunk into a desk took the desk
  along wherever that was about as deep, and left a chain of itself.
- The last frame's picture of movers is kept. Where one was seen at a pixel that stands still, the history is not this surface's: the new
  frame counts for 0.8. (Once only where it was 2% nearer than the surface: what lay on the floor, or cut it, stayed there as it moved on.) As
  `--try-moves throw,CUP,1.5,3,1.3,1.53` and `table,0.45,0.78,0.5` picture them, off by more than 30 of 255: 169 to 33, and 871 to 22 pixels. A mover's own history must be as deep within about 1%: an arm passes close before a coat.
- The same where what is uncovered moves too: a palm as the fingers leave it, a hand behind the card. The card's blade is seen through and has no
  depth of its own, so only the movers' picture tells that it was there; without that its print stayed on the hand.
- **What was just uncovered counts its frames** (`aged`, `temporal.frag`): the first is one coarse sample, and with a tenth of each new one its steps stayed for half a second, a rough wake in the hand's shape. Now each
  of the first seven weighs as much as those before it. The count is in the history's depth: its sign and its half float's last two bits (0.2% of it at most). Only what a mover uncovers is ever young: the still world is as it was.
- **What glows by our doing** (a button's green, a keypad's numbers, a generator's lamps) is drawn among the movers, as a terminal's screen, wanting 0.3 of the new frame, in frames in which its glow changes. It pulses, the history lagged behind,
  and what the finger uncovered had the brightness of now: a finger's print stayed on the button. So do the orange of what is pointed at and the blue and violet
  of what a hand takes, as they lie there and beat.
- **A thing whose glow changes as it moves**, or at a jump (taken: its violet goes out; let go: it comes on), had its old light carried along with it. In the picture of movers the last bit of the motion's y says so (`Mover::through` + 4): 0.3 of the new frame,
  and none of the trust in the history that the same surface has.
- The faster a thing moves by itself, the less its history is trusted (`OWN_MOVES`): its light changes as well.

- What is seen through and moves (the nodding bird's glass, the ID card, hair; the card also as it waits, or it smears as the head moves) is in that picture too, its depth below 0 and behind all that is
  solid there: where nothing solid moves, the pixel moves with it. (Laid over the solid ones it dragged skin and badges along.)

All of it only where something moves or just did; a still view is as before (5 of 1.2 million pixels one step of 255 off). In a made-up
test before a wall in the first room, pixels off by more than 12 of 255 from the same moment held still: a character walking 1536 to 881,
slowly 954 to 382, turning 2221 to 1504; the bird rocking 4573 (solid parts' motion alone) to 1111. On the Quest: 15.55 to 15.76 million cycles a
frame where nothing moves.

`--try-moves prod,FRAMES A SECOND,M/S`: a finger pushes the nearest button and goes back out, pictured at nine moments as it moves and held still. The generator's button in the dev room at 36 a second and 0.6 m/s, drawn at 0.7, off by more than 12 of 255 in
1000 x 1000, the seven moments from 28 ms on together: 94614 to 43484 by the two above (72555 by the first alone); the radio's 18243 to 11681; `wave` 34471 to 26423, `over` 28527 to 26447. `--check-shimmer` is the same to 0.01 of crawl. What is left is the edge of the hand itself.
`--try-moves toss,X,Y,Z,FRAMES A SECOND,M/S`: the hand takes the pickup whose icon is there, lifts it and throws it to the left, at eleven moments. In the dev room, all together: glue 32701 to 25163, battery 128002 to 50019, whisky 137814 to 58587.
Left: its edges; its shadow, which the table keeps for a few frames, up to some 16 of 255 (the trust in what stands still allows for that much); a line one pixel high where a lower rim was. For the line both a finer step in depth for
what is an edge (1% where the nearer one moves) and marking the pixels beside a mover were tried, to no effect.
Not timed on the Quest yet (2026-12-29).

`--try-moves grip|wave|over` moves the hands before the eyes, and `grip,held` is how that ends, held still. Off by more than 12 in 900 x 900 when
the two rules for movers came: fingers opening 5979 to 3944, the card taken past the other hand 22793 to 16715.

## Dynamic resolution

The engine's `render/dynamic_resolution.*` and `gpu_timer.*` (after open-ac's): each frame's own time on the GPU says how large the next may
be, between the panel's least and the resolution chosen. Nothing is made again; a part of the same pictures is drawn
(`SDL_UseGPURenderPassArea`), and the history carries over.

open-ac had to leave out foveation, whose density map is made for the whole picture. Here the part drawn is in the middle
of the picture (`Temporal::part`), so the map stays about where the eyes look, only wider for what is drawn: a smaller part
gets less foveation. What is shown and the history are at the top left, as the compositor and the filter want them.

Drawing a part adds next to nothing of its own: `--part 0.7` in a whole picture against a plain 0.7 one differs by 0.03 of
255 on average, a few edge pixels by up to 45 (`--made-head`, the simulated headset, which caps the eyes at 100%).
The engine's tests have the controller's.

## Quality

What was made cheaper for the Quest is to be a setting, so that a PC need not have it: `viewer/quality.h` has where each begins on either, `--quality quest` or `pc`
chooses the other's. The panel's Light tab changes between the two as it runs (anisotropy: from the next start).

| | Option | Quest | PC |
|---|---|---|---|
| Water and the like: their picture's size, a side | `--particles` | 0.5 | 1 |
| Smoke: how many times over it may cover the view before the two below begin (the second level's first room: 26 by its steam and flame, 28 with a flare lit) | `--smoke-cover` | 8 | 0: never |
| - that picture made smaller, to so much a side at the least | `--least-smoke` | 1: never, it was seen in fire and beams | 1 |
| - so many of its puffs drawn at the least (flames and soft balls; never cards of smoke, nor a flare's), each the stronger for it; one keeps its place all its life, so none goes out before its time | `--puffs` | 0.5 | 1: all |
| How far out a flare's glow in a hand is drawn, of its ball | `--glow` | 0.75 | 1 |
| Lamps' shadows with something moving in them, drawn anew every other frame, half of them in each | `--lamp-turns` | 1 | 0 |
| Enlarging, fewer pixels worked out towards the view's edges, as the foveation of the frame itself has it. Off: the shading falls from 3.7 to 2.7 ms, but it is then done in tiles, whose copying out takes 0.9, and dynamic resolution settled lower with it, twice of two | `--coarse-edges` | 0 | 0 |
| Anisotropy | `--anisotropy` | 4 | 16 |
| Lamps in a cell of the grid, the brightest there | `--cell-lamps` | 48 | 128 |
| A side of the lamps' shadow maps | `--lamp-map` | 512 | 1024 |
| The frame's samples for a pixel shown, enlarging | `--samples` | 5 | 9 |
| The smallest thing drawn: its radius, of how far off it is | `--smallest` | 0.002 | 0.0005 |
| The pictures of what moved, a side | `--movement` | half | whole |

Three of these have a box of their own on the panel's "Speed" page. With no setting, for nothing is lost by them: a puff out of an eye's sight is not lit (three in four, before the
vent in the second level), and the frame's pass is over all of its picture even where dynamic resolution draws a part: with an area given, the headset's GPU first loaded what lay outside it, 0.7 ms.

The PC's have not been timed in play. Settings of their own already, not in there: the eyes' size, dynamic resolution, upscaling, foveation, space warp, MSAA, bounce light, reflections, shadows and the
torch's map.

## Temporal upscaling

On by default (`--upscale`; the panel's box beside TAA). What is shown and the history stay at the resolution chosen, and only
what is drawn gets smaller. Each pixel shown takes the frame's five samples around it, where the jitter put them (the idea is
open-ac's `temporal_upscale.frag`), and the new frame counts for less the farther its nearest sample is. The jitter has 16
places or more, about 8 for each pixel shown, and the pictures are read finer by the enlargement. Off, the smaller picture is
shown as it is and the compositor stretches it.

`--check-shimmer 1 --part p` compares the two at the size shown. Tech hub, two places; the range over still, looking about,
walking and turning (error against the true picture, of 255; detail kept, percent; crawl):

| Drawn, of a side | stretched: error | detail | crawl | upscaled: error | detail | crawl |
|---|---|---|---|---|---|---|
| 92% | 2.3-3.4 | 73-85 | 0.7-2.9 | 1.6-2.8 | 84-93 | 0.9-3.3 |
| 85% | 2.7-3.8 | 69-82 | 0.7-3.0 | 1.7-2.9 | 83-92 | 0.9-3.3 |
| 75% | 3.1-4.3 | 64-79 | 0.7-3.0 | 1.9-3.1 | 80-90 | 0.9-3.3 |
| whole | | | | 1.4-2.6 | 86-95 | 1.0-3.2 |

It crawls more than the stretched picture, whose blur hides it, and as much as one drawn whole. On the Quest (GPU work a
frame, million cycles; RCAS on, foveation high): 130% whole 16.6, 100% shown at 130% 14.8, 85% shown at 130% 13.4, 85%
stretched 10.0. So the pass costs about 3.4 more than the stretched picture's; for the same time about 92% stretched or 85%
upscaled can be had, and the second is better by every figure but crawl. Nine samples in place of five looked the same.

**A smaller final size in place of a smaller drawn one** (`--check-shimmer 1 --part p --shown q`; not built). Enlarging takes about 1.6 to 1.8 million cycles less to 100% than to 120%, for which the room can be drawn
larger. Pairs that by that reckoning cost the same (2026-12-27; of the 120%, a side; the range over still, looking about, walking and turning; the 100% stretched as a compositor would):

| | drawn, shown | error | detail | crawl |
|---|---|---|---|---|
| tech_hub, at the least size | 0.42, 1 | 1.88-2.47 | 68-72 | 0.92-2.60 |
| | 0.57, 0.83 | 1.92-2.44 | 64-68 | 0.49-1.83 |
| the second level's hall | 0.42, 1 | 0.59-0.76 | 74-76 | 0.61-1.21 |
| | 0.57, 0.83 | 0.60-0.74 | 73-75 | 0.32-0.95 |
| tech_hub, a room of the usual sort | 0.6, 1 | 1.36-1.85 | 76-81 | 0.68-2.24 |
| | 0.71, 0.83 | 1.79-2.26 | 66-71 | 0.40-1.70 |
| the second level's hall | 0.6, 1 | 0.45-0.56 | 82-84 | 0.40-1.07 |
| | 0.71, 0.83 | 0.56-0.68 | 75-78 | 0.33-0.83 |

So the enlarging is worth what it costs. At the least size the two are alike but for the crawl, and elsewhere 120% is better. What is left for it is time where even the least size is too much, at the price of a size that changes,
which was seen in the headset once (above: enlarged to at most 1.5 times what is drawn).

## Space warp

`--space-warp` (with temporal antialiasing): the headset's runtime makes every other frame, from each pixel's motion and
depth. `Temporal::motion` makes both from the frame's depths in one pass over the runtime's small pictures; each texel
takes the nearest thing within a texel around, so that what is behind an edge is stretched and not the edge. Glass moves
with what is behind it.

What is seen through and moves (the ID card's blade) has no depth in the frame: the warp is given it with that of the picture of what moved, as
if it were solid. With the depth of what is behind, that was smeared along.

Things thrown through the air: the frames drawn have no trail of them (`--try-moves throw,CUP,3,8`, M/S and RADIANS/S, against `,held`; with `--part 0.75 --upscale`,
too): what still trails there is in the runtime's frames. What is
around a moving thing is not taken along with it: a margin of 0.75 texels, from open-ac, was no better in the headset, and is gone. `--shot-motion FILE.pgm`, with
`--shot`, writes what the runtime is given. Meta's advice to leave out
the motion of what spins very fast is for wheels and fans: nothing in the first level comes near that. Meta says nothing of hands but that rendered controllers, near and
fast, are the hard case, above all seen through; that plain backgrounds show it most; and that motion and depth larger than asked for add nothing.

## The planet

`render/planet.cpp`: the gas giant outside the first two levels' windows, its glow and its sun (family 55, CA_PLANET). The running game places them within 10 m of the middle of the world and its shader
throws them five million times as far, so here they are drawn infinitely far, the way they lie from that middle, behind all that is solid and before the first thing that is seen through. Two pictures lie over
each other, to the fourth power, and a third says which way they flow; one side is lit, from where the game says its sun is; light gathers at the rim, more on the lit side and against the light. A glow whose strength is 0 (as both are in the first level until a script lights them) is not drawn: the game lays it down black. The first level's sun had its corona from the particles
already. The exponents and places are the game's; the order (sun, glow, planet) is ours, as it sorts them by places that are a metre apart. "Planet" on the panel's page Surfaces, `--no-planets`.

## Faces and the dead

The dark about eyes and mouths (family 24, SKIN_OCCLUSION) is laid on the skin as something seen through, by the square of the shader's own opacity: "Face shade" on the page Surfaces, `--no-face-shade`. The dead's hair (22) and
how bodies look from afar (60) are drawn as plain surfaces.

## Not done yet

Diffuse bias and
area lights, true mirrors (feature 11: the first room's floor), occlusion maps (feature 32), second layers (features 16, 20, 24), parallax, terrain and its blends (family 52), the rest of the characters' shaders' rules,
the glare about what is bright, the colors a script chooses.

## What is not drawn

`render/missing.cpp` holds each thing the running game shows against what was made for it, part by part, and keeps a list of what nothing draws. Three states: **new**
(nobody has looked at it), **to do** and **settled** (left out for good); the last two come from the table at the top of that file. A thing the game made as it went,
for which no place was left, is always new: that is how the second level's pickups were missed.

- `viewer LEVEL --missing --live FILE`: all that a recording shows, with models, features and how near she came to it. Ends with 2 if there is something new.
- `viewer LEVEL --missing`: the same of what the level's files place. The game may never show some of it (blood for every wound there could be, say).
- `tools/missing.py VIEWER GAME`: that over all levels, a line for each kind.
- `--orders`, "record FILE SCENES": the game's scenes from then on, for `--live`.
- In play, on the headset too, a line "missing: ..." goes to the log for each new model.

A small lamp's light on its own housing (family 61, LIGHT_DECAL) adds the surface's color x its picture (not squared) x the thing's color (its first three constants). The game takes the surface's color from the frame (which keeps the root of half of it, hence a 2 in its shader); ours has none to read
back, so `find_housings` asks once, as the level is loaded, what solid surface is nearest under each, and takes its picture's mean. Added after the curve, not before it. That
color is black for all of them in the first level and for the floor lamps of the second, and those are not drawn at all. It is not for 25 of the game's 36 levels: first for
the second's nine warning lights, which its opening never shows lit. "Lamp housings" on the panel's page Surfaces, `--no-housings`.

What it cannot see: what is drawn but looks wrong; a lamp that is left out; what the runtime does not pass on (`tools/recomp/runtime/scene.c`); the whole picture's effects
(lens glare, grain); and a family that is "to do" hides news within itself, so read its models and features too.

## Handedness

The world is left-handed, y up. Printed text in tech_hub reads correctly in `viewer`'s pictures, so it is not mirrored.

## Building and running the viewer

Needs a C++20 compiler, CMake and Ninja; `git submodule update --init` for the engine. With VR (`GT3R_XR`) the engine
builds its own SDL.

    cmake -S . -B build-xr -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGT3R_XR=ON
    cmake --build build-xr --target viewer
    build-xr/viewer "<install>/share/data/data/env/production/tech_hub" --at 31.3,20.83,-0.9 --heading 90

In the window: WASD and the mouse, or a gamepad; Space and Ctrl up and down, Shift faster, `-` and `=` the exposure (it stays where it is put), L the
lights off, P prints where you are. `--shot out.ppm` takes a picture and ends. `--xr` runs in a headset, both eyes in one
pass, at 36 of 72 Hz (`--full-rate` for every refresh).

Without a headset, Monado's simulated one (its standard input must stay open):

    XRT_COMPOSITOR_NULL=1 SIMULATED_ENABLE=1 QWERTY_ENABLE=0 monado-service < <(sleep 1000) &
    GT3R_VR_EYE_SIZE=1680 SDL_VIDEO_DRIVER=offscreen build-xr/viewer <level> --xr --at ... --frames 200 --shot eyes

Shaders: `python3 src/render/shaders/compile_shaders.py` (glslangValidator, spirv-opt) after changing one.

## Measured

RTX 3060 Ti, 30 places in each of 33 levels (all but the menu's), means a level, all culling off and on:

| | Off | On | Most, on |
|---|---|---|---|
| Draws | 2,307 | 393 | 678 (eng_towplatform) |
| Triangles | 2.03M | 0.22M | 0.49M (eng_towplatform) |
| Culling on the CPU | | 0.55 ms | 1.4 ms (sci_androidlab) |

In stereo (tech_hub, a wide view, 1680 x 1080 an eye, simulated headset): 5,060 draws and 4.5M triangles become 781 and
0.36M; recording a frame 2.7 ms becomes 1.9, of which culling is 1.5. On a Quest 3: `docs/QUEST.md`.

## What moves, and what changes

In the running game, what moved by itself since the last frame and is in view is drawn once more, with how far it moved: its
place then and now, or its bones then and now (`movers.vert`, `movers.frag`). The temporal pass and the headset's space warp
read that. It costs 0 to 0.7 ms on the headset; `--no-movers` leaves it out. What is seen through does not say how it moves.

Scripts give parts of the level other materials (docs/SCENE.md). A surface the level did not place is made, and its pictures
read, the first time it is asked for: in the frame itself, so a large picture can cost one. Such parts are drawn one by one.
Not there: screens that scroll or flip through pictures stand still, on the first.
