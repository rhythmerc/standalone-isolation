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
| An object | +0 its place, three rows of four; +0x30 its type (4 bits), bucket (9), place in it; +0x38 its first part, +0x40 how many; +0x50 its constants, as in `models.mvr` at 64; of type 7, +0xAA how it glows: a number in the lists below (0xFFFF: as its material says), +0xA8 how strong its material does, `(n / 65535)^2 x 16` |
| What glows | 36 bytes each: +8 a color (linear), +0x14 how strong, +0x18 how much goes round (times the strength already), +0x1C flags (1: the picture gives brightness alone, 2: the strength is not times the material's, 4: off). The first list at 0x4464E20, 0x4464E28 long; what is beyond, in the one at 0x4464E00 |

Types: 0 lights; 3, 5, 6, 7 and 8 surfaces and what lies on them; 4 the parts of characters (below);
1 a system of particles that the graphics card moves (below); 2 those the processor moves (another layout; not read yet).

An object of type 1 has its place, first part and count as the others do, and from +0x88 24 numbers of its own: when it ends and when it began (by the game's
clock, the double at 0x40254A0), a random number, its shape, how it fades, its sizes, how long a particle lives, its colours and the wind. One that is
turned on ends 100,000 s from now; turned off, it ends now, and began so long ago.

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

### Smoke and steam

Objects of type 1 are systems of particles. Those that the game's processor moves are kept by a manager (`*0x265C058`): the number of emitters at +0x45E4, the emitters at
+0x5770, 0x70 bytes each: +0x40 its particles, +0x48 what it is drawn as (the object's name is that + 8), +0x60 how many. A particle is 52 bytes: place and way (in the emitter's own space),
its random number, age, life, 1, where it began. The step dynamic_effects_update moves them, and runs on the Quest too. They go along as `clouds` (whose, first, count) and `puffs`
(40 bytes each); about 1,700 as the second level opens.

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
its three monitors.

## Terminals

The terminals with text are one script in every level, `ARCHETYPES\GAMEPLAY\TERMINAL_INTERACTION` (0x985DE9EE; script facts by CathodeLib, MIT).
Used, its icon (0x023A6349) starts the film and also an animation, a camera and the hiding of her weapon; and only the end of the animation
of leaving lets it be used again. `terminal.c` changes seven of its links as a level's `world/commands.bin` is read, so that only the film is left,
and leaving does the last part at once.

`commands.bin`: its size, how many commands, the size of their data (32 bits each); the commands (8 bytes each); the data. The game reads
the data in one `fread`. A link is eight 32-bit numbers there: the script, the link, from which entity, its kind, what of it, to which entity,
its kind, what of it. Names are hashes.

| Where | What |
|---|---|
| 0xCAA230(`*0x4088C90`, name) | a layer of the interface: `terminal_interaction`; +0x10 its film, +0x44 shown, +0x18 loaded, +0xA0 the film's root, +0x1B8 its folders, +0x1C0 how many |
| A folder | +0 its code, +8 its name, +0x18 and +0x20 its two parts, +0x30 its lock (0 locked, 1 open, 2 a code), which holds while +0x34 is 1 |
| A part | +0, +1, +4: done once, does something, has done it; +0x10 its title |
| 0xCD4A10(layer, button, down) | a button of the pad for the film; 6 up, 7 down, 8 A, 9 B |
| 0xCD5270, 0xCD5660 | how the pad itself reaches it: these do nothing now, as she walks about with it |
| 0xD000C0 | its step, which hears of the right stick at `*(0x4468320 + 0x1878)` + 0x1688 |
| 0xC13DE0(uses, player, thing) | uses a thing, if the layer `pickupOverlay` has 1 at +0x46C: the button |

The bar along the bottom that tells the buttons is the layer `pickupOverlay`'s: +0x4A0 its text, +0x4AC to be shown, +0x4AD to be hidden, +0x4AA whether it is
(0xCC2F00, 0xCC2F20). `terminal_step` has it hidden while a terminal runs.

The hand's place on the film (960 by 720) comes with `LiveHead`: `screen`, `spot`, `roll`. `terminal_step` finds what is there, has the film's own
functions light it, and turns a press into the film's buttons (another folder: B, down so many times, A) or a digit. It lights only what the ray is at (`ray`), nothing for a finger.
As the film comes on it shows its first folder's page with that folder not open: the page scrolls all the same, and a key or part of it that is pressed opens it first. The film comes on in 3.7 s and
cannot be closed meanwhile, so one she walks away from is closed after that. A film begins only once she has been in its room.

Tried in the original game on the PC, with the same code: started by touch, her own eyes and steps kept, folders, parts, pages, a locked folder,
a code, walked away from as it comes on and later, and used again. In three levels, eight terminals; all levels' scripts have the seven links or no terminal.

## Buttons for a finger

The shower's button is an `ARCHETYPES\GAMEPLAY\USE` of the bunk room's script (0x1F30303E). Every such one has the same icon (0x447656CD, a record's +0x58), so which it is
is told by +0x5C, made of where it is among the level's scripts (`by_touch`). Two of its links are changed as a terminal's are: it throws the switch itself, not at the end of
an animation, and the interface is not put away. `own_uses` never offers it, so it has neither a prompt nor the pad's button; `LiveFrame::button` says that it is within 3 m and
can be pressed, and a press comes back as a terminal's touch does (`LiveHead::presses`). Tried in the original game: on at once, and off again, with her own eyes kept.

## Who hears the pad

`*(*0x4088C90 + 0xE8)` gives the interface its buttons (its step: 0xCD0010). From +0x90, 0x68 bytes for each of 36 buttons: how many
layers asked for it, then 16 bytes for each, the layer first; the last one hears it. 0 to 3 are the left stick past half of its way, which
no menu asked for where looked; 4 to 7 the D-pad (left, right, up, down), held repeated after 0.5 s and then every 0.2 s; 8 A, 9 B, 20 Start.
Eight axes follow from +0x1200. A layer: its class's table first, +0x44 shown, +0x58 its name. Seen in the original game: the main menu
(0x240E730) and the pause menu (0x240F210) hear Up, and nothing does as she walks.

## Next

1. Characters: the game's own rules for skin, hair and eyes; the four parts that are not drawn (skin occlusion); morph targets.
2. Objects that are no placement of the level (5 in the first one, beside characters; what lies there to be taken along has spare places: `LevelRenderer::add_spares`), particles that the processor moves, and the menus.

## What can be used, and glows

One table (0x4024C60) has all that can be used: 1024 records of 0xB0 bytes from +0x78. In each, +0x40 is its icon's place and +0xA6 has bits:
4 taken, 1 shown, 2 to be used (of the whole level's: it says nothing of how near); +0xA7 bit 0x10: it glows then, if its list at +0x78 has any objects
(+0xC of that: how many; cupboards have none, so `LiveFrame::use` says where they are and the renderer lights them). Each frame 0xC25EE0 (called directly, so `guest_around` does not see it: the step 0xC269F0 that calls it is what we go around) takes the one nearest to the middle of the
picture that the eyes' ray meets (+0x2C088: which that is; not asked when +0x2C098 is set), prompts for it and gives it the button. The rays are 2.5 m
long, go the way the camera in use looks (its +0xC0 and +0xD0) and are answered some frames later. `own_uses` (`own_view.c`) hides all but one from the
game meanwhile, what the hand points at (`LiveHead::hand`, 20 degrees to either side), and turns that way to it for the step; only once the rays have met
it is it chosen. (Without them things behind walls could be begun, and the game was left between two cameras.) What takes her card
is left out until the card is in it. Which one it is comes back in LiveFrame::flags, from bit LIVE_USES on.
LiveFrame::pickups are the six nearest things to take along (their icon is always the one numbered 1321FBF7), and LiveHead::picks says which of them a hand takes: those are left out of the search,
and are used by where their icon is, as buttons are (docs/VR_MOMENTS.md, "What she takes along").
LiveFrame::loads counts the times she came to be: a save loaded begins the moments anew, though the level is the same.

What glows the game draws once more over itself (`selection_overlay`, 0x125cb40): the objects with bit 0x100 of the 16 bits at +0x34, told as
LIVE_GLOWS. One color all over, added. The game's own course of it is a power of a sine; its numbers were not found. Ours is `viewer/glow.h`.

## The clock

The game's time goes 0x40254C0 (a double) times as fast as real time while the byte at 0x40254D0 is set; two functions its scripts have for
slowed time set both (0x108c650, 0x108c670). `own_view.c` uses it to get through a scene while the player's eyes are shut. Eight times as fast is well while an animation moves her,
but not once she stands (+0x380 → 0x10): the following camera's height is a spring worked out once a frame, unstable from about seven times at 36
frames a second (it went off to a million metres, and took 1.7 s to come back). From there on it is three times.

## Into a vent, on foot

The game: before a vent's opening in a wall (the prefab `ARCHETYPES\TRAVERSAL\VENT_Y075`) is a patch of floor. Stepping on it puts up a barrier in the opening
and shows an icon; the icon, used, plays an animation that carries her in, at whose end the barrier goes and she is told to be in a vent (`Logic_Vent_Entrance`).
Out again she simply walks. Here (`runtime/terminal.c`):

- **Two links of that script** are changed as it is read: the patch takes the barrier down instead of putting it up, and the box right behind the opening tells
  her that she is in the vent. Nothing else of it is touched; stepping back on the patch says "out", as ever.
- **She crouches** (0xC14390) when she walks towards an open one, within 1.6 m and 35 degrees, and stands (0xC14410) once she is 1.2 m off again.
- **Its floor is 0.4 m over the room's.** Walking against that edge she was caught on it for 0.9 s. So between 1.15 and 0.5 m before it her step also goes up (or
  down, on the way out). The body does not listen to that as long as it falls: `+0x26B` (it falls) is off and `+0x26F` (it climbs, Havok's state 5) on for those
  steps, as in the game's own climbs, and back right after.
- **In that state none of her nine shapes meets anything**: she walked through the wall beside the opening and fell out of the level. The crouched one (2, or 3
  with `+0x2B4`) gets its layer back the way the game does it for the other states.
- Up to 0.45 m off its middle her step bends towards it, by half its length at most.

Measured on the PC: 2.4 m/s all the way in and out; stopping in the opening, turning back in it, coming at an angle and 0.35 m off its middle all work, the
walls beside it hold, and walking past does not make her crouch.

Fields of the player: `+0x2B3` crouched, `+0x2B8` in a vent, `+0x26B` falls, `+0x26F` climbs, `+0x270` in a climb of the game's own, `+0x70` where her body is.
Its mover: one of 0x4086F80 (0xF8 bytes each): `+0` whose, `+0x18` its Havok body, `+0xD4` the state and shape, `+0xE4` the layer.

## What she carries: flares, and the wheel to choose them

Flares are held, lit and thrown by the player's own hand: `runtime/carried.c` is the game's side of it (LiveFrame::held, LiveHead::ask), `viewer/moments.h` the
hand's (docs/VR_MOMENTS.md, "Flares"). The wheel is only looked into. The functions were found with `runtime/pc_probe.c` in the second level on the PC.

`W` = `*0x4024F60`; her inventory `I` = `*(W+0x88)`; the kinds of items `*(W+0x80)`; `0xBEEEB0(items, "flare", 0)` is an item by its name.

| what | where |
| --- | --- |
| slots | 34 of 0x20 from `I+0x68`: the item, +0x10 how many |
| the item in her hand | `I+0x50E0`, and `I+0x5110` until the last of them is lit; `I+0x50E8` its entity in the world. The model is there while `*(*(her+0x1260)+0x48)` is |
| a flare | +0xA8 it burns; +0xAC seconds left (float, from 120; told, not asked: writing it changes nothing); +0x90 what it is once thrown |
| how many she has | `0xBBE500(I, item)` |
| put into her pockets | `0xC20020(I, item, count, ...)` |
| into her hand | `0xC1F860(I, slot)`: the slot's number, not the item's. The wheel calls this one too |
| lit | `0xBC1680(I)`: one fewer, +0xA8 set, sparks and light. What X does on the pad |
| where it is held | `0xBBF550(I, float[3])` |
| into the world, burning | `0xC06550(M, seconds, seconds, M+8+0x18*n, *(item+0x90), rows, velocity)` and then its entity's `place_item`, as `0xC070D0` does; `M` = `*0x4024C80`, 128 of them |

- **A throw is the hand's own.** `0xC06550` takes a place (three rows of four) and a velocity in metres a second, and the game's physics do the rest. The model that
  is thrown lies along its z, the burning end at the entity itself; the one that is held along its y.
- **Taken again.** One in the world cannot be put elsewhere: told a new `start_position_matrix`, `start_position` and `velocity`, `place_item` gives it the speed but leaves it where it is. So
  it is ended (`0xC07FF0(M, name)`, the entity's name by `0x14FBD00(name, entity)`), and one more is added, put into her hand and lit. How long that has burnt already is counted by us
  (`carried.c`, `burnt`), who end it, too. `ACTIVATE_HELD` always strikes a flare from the start: 3 seconds of a weak light and sparks, then its great light (4 m), smoke and glow begin. So the one in
  the world is ended 3.7 s later only (`begins`), and until then its fire is shown in the hand and the new one's is not (`LevelRenderer::Move::shows`). The light of one in the world is weak where she cannot see it: 0.3 m far at the bottom of a shaft, 2.6 m in plain view, 4 m in her hand.
- **Let go of unlit**: `0xBC15B0(I)` takes one off the count, and then it is out of her hand as below. The game has no unlit flare to throw.
- **Out of her hand** without anything dropped by the game: all 128 of `M` are marked as in use, `0xC1EB00(I, item)` (which would drop the burning one), the marks as they were, then
  `0xC1F510(*(her+0x1260), 9, 1)`, and `I+0x5100`, `+0x5110` and `+0x50E0` set to 0. The same for one that is put away unlit.
- **Seen in the hand.** The held flare is `WEAPONS\FLARE\BASE\BASE_DISPLAY`, two things of five and four surfaces that no level places: how many belong together is in the
  surfaces themselves (`Submesh::next_model`). The one of four is its cap (named CAP), which the game leaves out of the one that is thrown. Its light, haze, sparks and the bits that fall from it (`FLARE_VFX\FLARE_DEBRIS`) are made anew all the time under new names, all within 0.15 m
  of the burning end where the game believes her hand to be. The renderer moves whatever is so near to it to the real hand (`LevelRenderer::along`).
- **The wheel** is the interface's layer `radial_menu` (`0xCAA230(*0x4088C90, name)`): +0x18 it is up, +0x193 it may be, +0x1B0 the entry it is at. B held on the pad has it up, and it closes when B is let
  go. The game goes on meanwhile and she can walk. It is drawn into a texture of its own (1270x619 for a picture of 1280x720; 1905x929 for 1080 rows, by that measure) that is
  then drawn onto the picture, as the prompt and the health are (docs/QUEST.md), so it can be shown at the hand the same way. The entries lie about its middle; what is at the left is
  the chosen thing's panel, which a square cut from the middle leaves out. Seen with flares alone in it: where the others lie is not known yet.
- **The hint** ("light it") should go once she has ever lit one. That is known from +0xA8 whichever way it is lit. The game's saves have no room of ours; the viewer's own settings do.
