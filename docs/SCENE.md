# The running game's scene

How our renderer gets what the game wants drawn. Addresses are the Linux build's (PLAN.md has its BuildID); layouts were read
from its code and checked against the first level's memory on the Quest, 2026-12-24.

## The game's frame

`0xbd5fc0` registers every step of a frame with its name and its function: `CALCULATE_POVS` (0xb99e50), `BUILD_MAIN_RENDER_LIST`
(0xb99f00), `SORT_MAIN_RENDER_LIST` (0xb99fa0), `RENDER_SOLIDS_MAIN_POV` (0xb9a0d0) and some eighty others. They are called
through pointers, so ours can go after one (`guest_after`). We read the scene after `SORT_MAIN_RENDER_LIST`.

## Layouts

| What | Where |
|---|---|
| World | 0x4468320; at +0xF2B0 the views, at +0x1A50 the level's parts |
| Level's folder | 0x402CCE0: `data\env\Production\BSP_Torrens\` |
| Views | +0x10 pointers, +0x110 how many (a byte) |
| A view | +0 the world to its space, +0x40 the projection (both for row vectors, near plane 0.05 m), +0xC0 the eye, +0xF0 its list (count, then at +8 the entries), +0x330 its kind (2: the main one), +0x393 flags (0x80 main, 0x10 in use) |
| A list's entry | 40 bytes: object, submesh, material, function that draws it, sort byte |
| Parts | 32 bytes each, in the order of `reds.bin`: submesh, material, LODs, their count; how many at the world's +0x1A58 |
| Materials | the world's +0x1900, how many at +0x1908: 200 bytes each, in the order they are drawn in, not the file's; +0x88, +0x90, +0x98 its constants, +0xB6 its shader |
| Constants | the world's +0x1888: `level_models.cst` as it is in the file |
| Buckets of objects (zones) | 0x455E2C0 pointers, 0x45602C0 how many |
| A bucket | +4 in use, +0x10 count, +0x18 objects, +0x30 culling (8 bytes each; byte 6 & 0x19: not shown, 2: always), +0x60 last matrices (80 bytes each), +0x78 bounds (64 bytes each) |
| An object | +0 its place, three rows of four; +0x30 its type (4 bits), bucket (9), place in it; +0x38 its first part, +0x40 how many; +0x50 its constants, as in `models.mvr` at 64 |

Types: 0 lights; 3, 5, 6, 7 and 8 surfaces and what lies on them; 4 the parts of characters (below);
1 and 2 are laid out in another way (particles; not read yet).

Of the 5,761 objects in the first level's memory 5,200 were in the very place, with the very parts, of a placement in `models.mvr`.

A script that turns a screen on, or makes one say something else, writes another material into the parts. A material does not say
which of the file's it is; its shader and where its constants lie do (all 5,275 that parts use were found so). `scene.c` looks at a
quarter of the parts each frame and tells those that changed: signing in at the first console changes three.

## Characters

Their parts are objects of type 4, whose own place says only where the character stands. What bends them is a list of bones.

| What | Where |
|---|---|
| Characters | pointer at 0x4024F60, there +0xF8: pointers at +8, how many at +0x10 |
| A character | +0x150 its bones, 4 x 4 each for row vectors; +0x130 how many; +0x114 where they go in the frame's one buffer, in bytes of 48 a bone |
| A character's part | +0xD0 where its character's bones are in that buffer, +0xD4 the last frame's, +0xD8 how many (a byte) |

- The bones are ready to use: from the mesh at rest to the world. The game copies them, three rows of four each, in
  `CHARACTER_TRANSFER_COPY` (0xb99c20, through 0x114f230). We read them at the same moment as the rest.
- A skinned mesh has four bones and four weights a vertex, adding up to 255; a vertex's bone is a place in the submesh's own list
  of the skeleton's (nearly always all of them in order: 17,488 of 17,771 submeshes).
- Of a part's constants only the two tints' colors are its own.
- What is hidden (collision shapes, one of Ripley's two pairs of arms) is hidden by the same culling bits as the rest.

In the first level: 697 bones, 65 parts drawn as characters', all but four of type 4.

## The player

Read and written by `tools/recomp/runtime/own_view.c`. The game object is at `*0x4024F60`:

| At | What |
|---|---|
| +0x10 | the characters: list +0x100, count +0x108; the first is the player |
| +0xB0 | the camera manager: +0x348 the camera in use, +0x350 the first-person one (the same: the player has control) |

| In the player | What |
|---|---|
| +0x70 | where she stands |
| +0x174, +0x178, +0x180 | heading, radians, `atan2(x, z)` |
| +0x268 | 1: the step below moves her, turned by the heading (standing); 0: her animation does, the way her body stands (walking) |
| +0x470, +0x490 | her body's right and ahead in the world |
| +0x380 | what she does: its id at +0x32 (0x10 stands, 0x2E walks, 0x12 the wake-up), its speed at +0x60 |
| +0x830, +0x838 | this frame's step from the animation, in her own space: right, ahead |

- The first-person camera has its behaviors at +0x80; the following one's pitch is at +0x22C and +0x234, as -pitch / 90 degrees,
  its yaw at +0x238 and +0x23C, radians. As she walks the camera's yaw is written over the player's heading: without it her body
  never turns, and she walks the way she first stood.
- Walking, it is her animation that moves her: the shift is at (+0x380) +0x40 and +0x48, taken if the flags at +0x30 have 0x20
  and not 0x40. The asked position goes to +0xC0 (the last to +0xB0), and Havok gets `(C0 - B0) / dt`, with the animation's
  velocity (+0x80, +0x88) on top: that is zeroed, or she slides on after stopping.
- The step is written before `0xC28C30` moves the body by it; the heading and pitch before the player's camera is made (`0xB99A60`).
- Paused: `*(0x4024F40) + 4 & 0x179FF`. The frame's time: a double at 0x40254C8.
- The game has a VR camera of its own (`0x2620E10`, for the Rift DK1), its device functions stubbed out. Not used.

An object that leaves the main view's list and comes back unchanged is told again: without that, rooms stayed empty when re-entered.

## Handing it over

`tools/recomp/runtime/scene.c` reads the camera and the objects of the buckets in use, and passes on those that changed since the
last frame and those that are gone (`src/scene/live.h`). In the first level: 1,134 objects, about 25 changed a frame,
0.44 ms on the Quest, characters' bones with them.

`LevelRenderer` made with `live` shows nothing of the level until it is told to. `follow` finds the placement each object is
(the same parts, the nearest), and from then on moves, hides and tints that. Lights are the game's alone: a grid of
96 x 32 x 96 m about the eye is made again each frame (75 lights lit: under 0.1 ms on the PC, 0.17 ms on the Quest).

To work on it without the headset: `ISO_SCENE=<file>` with `quest_run` records a run, and
`viewer <level> --live <file> --live-at <frame> --shot <picture>` draws a moment of it from the game's own camera. `--live-run <n>` draws its last n frames one after
another, for what moves.

On the headset, `--go "x,z x,z*seconds"` walks by itself, `--press "own+2:a*0.5"` presses from when the player has control, and
`--orders <file>` takes both while it runs (`go`, `press`, `look`, `movers`), looked at twice a second.

## Films on monitors

A monitor's picture is a texture of the level (`screen_anim_...`) that the game swaps for one it draws a Flash film into.

| Where | What |
|---|---|
| 0x4468320 | +0x1948 the textures' table, 128 bytes each; +0x1950 how many, +0x195C how many of them the level's own (the shared ones follow) |
| A texture | +0x5C its own number (16 bits), +0x5E the one shown instead, 0xFFFF: none |
| `*0x4786DE8` + 0x267278 + 32 x number | the texture, its views; the shader view's +0xD0 is OpenGL's name for it |

`scene.c` finds which textures are swapped, `quest_ui.c` draws the film (it is the game's interface, into an sRGB target) and reads it
back without waiting, `LevelRenderer::film` shows it on every surface with that texture. Seen: the sign-in at Ripley's console on
its three monitors. The other levels' monitors are made the same way; none has been tried.

## Next

1. Characters: the game's own rules for skin, hair and eyes; the four parts that are not drawn (skin occlusion); morph targets.
2. Objects that are no placement of the level (5 in the first one, beside characters), particles, and the menus.

## What can be used, and glows

One table (0x4024C60) has all that can be used: 1024 records of 0xB0 bytes from +0x78. In each, +0x40 is its icon's place and +0xA6 has bits:
4 taken, 1 shown, 2 to be used (of the whole level's: it says nothing of how near); +0xA7 bit 0x10: it glows then, if its list at +0x78 has any objects
(+0xC of that: how many; cupboards have none, so `LiveFrame::use` says where they are and the renderer lights them). Each frame 0xC25EE0 (called directly, so `guest_around` does not see it: the step 0xC269F0 that calls it is what we go around) takes the one nearest to the middle of the
picture that the eyes' ray meets (+0x2C088: which that is; not asked when +0x2C098 is set), prompts for it and gives it the button. The rays are 2.5 m
long, go the way the camera in use looks (its +0xC0 and +0xD0) and are answered some frames later. `own_uses` (`own_view.c`) hides all but one from the
game meanwhile, what the hand points at (`LiveHead::hand`, 20 degrees to either side), and turns that way to it for the step; only once the rays have met
it is it chosen. (Without them things behind walls could be begun, and the game was left between two cameras.) What takes her card
is left out until the card is in it. Which one it is comes back in LiveFrame::flags, from bit LIVE_USES on.
LiveFrame::loads counts the times she came to be: a save loaded begins the moments anew, though the level is the same.

What glows the game draws once more over itself (`selection_overlay`, 0x125cb40): the objects with bit 0x100 of the 16 bits at +0x34, told as
LIVE_GLOWS. One color all over, added. The game's own course of it is a power of a sine; its numbers were not found. Ours is `viewer/glow.h`.

## The clock

The game's time goes 0x40254C0 (a double) times as fast as real time while the byte at 0x40254D0 is set; two functions its scripts have for
slowed time set both (0x108c650, 0x108c670). `own_view.c` uses it to get through a scene while the player's eyes are shut.
