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
its three monitors. On the PC `ISO_FILMS=1` has them drawn too (`pc_films.c`).

## Lockers to hide in

Told of (+0x40, +0x4C of what can be used; icon 0x5DC33E3E) by where the prefab begins: at its left edge, half a metre under the floor. Its handle is 1.6 m above that, and pointed at it was more than 20
degrees off, so A did nothing at a locker's door, in any level; `use_up` in `terminal.c` puts it right.

## The pads of doors in a level of ours

What a door's pad shows is one film for all pads, `KEYPAD_DISPLAY.GFX` (its layer: `keypad_display`), which is bound to the pad she comes near (0xE9F830) and goes dark as
she leaves one (0xE5EB80, then 0xCC8B50). So two pads must not be so near one another that she is at both. Where its parts begin, by frame: 1 locked, 2 low power, 4 a card is
asked for, 19 a code, 34 a card with an override, 50 wrong, 77 right, 110 unlocked, 111 numbers are taken, 121 let in, 154 dark. The films of pads, and what is looked through or cut
open, only begin as the zone they are in is loaded: in a level without a `Zone` they never do.

## Terminals

The terminals with text are one script in every level, `ARCHETYPES\GAMEPLAY\TERMINAL_INTERACTION` (0x985DE9EE; script facts by CathodeLib, MIT).
Used, its icon (0x023A6349) starts the film and also an animation, a camera and the hiding of her weapon; and only the end of the animation
of leaving lets it be used again. `terminal.c` changes seven of its links as a level's `world/commands.bin` is read, so that only the film is left,
and leaving does the last part at once.

`commands.bin`: its size, how many commands, the size of their data (32 bits each); the commands (8 bytes each); the data. The game reads
the data in one `fread`. A link is eight 32-bit numbers there: the script, the link, from which entity, its kind, what of it, to which entity,
its kind, what of it. Names are hashes. In the game's levels a link is at a multiple of four bytes; in the dev room's, which CathodeLib writes, at any, and the kinds are 0.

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

The hand's place on the film (960 by 720) comes with `LiveHead`: `screen` (1: at it, which does nothing; 2: it presses there), `spot`, `roll`. `terminal_step` turns a press into the film's
buttons (another folder: B, down so many times, A) or a digit, and lights only the key that is pressed.
As the film comes on it shows its first folder's page with that folder not open: the page scrolls all the same, and a key or part of it that is pressed opens it first. The film comes on in 3.7 s and
cannot be closed meanwhile, so one she walks away from is closed after that. A film begins only once she has been in its room.

Tried in the original game on the PC, with the same code: started by touch, her own eyes and steps kept, folders, parts, pages, a locked folder,
a code, walked away from as it comes on and later, and used again. In three levels, eight terminals; all levels' scripts have the seven links or no terminal.

## Buttons for a finger

The shower's button is an `ARCHETYPES\GAMEPLAY\USE` of the bunk room's script (0x1F30303E). Every such one has the same icon (0x447656CD, a record's +0x58), so which it is
is told by +0x5C, made of where it is among the level's scripts (`by_touch`). Two of its links are changed as a terminal's are: it throws the switch itself, not at the end of
an animation, and the interface is not put away. `own_uses` never offers it, so it has neither a prompt nor the pad's button; `LiveFrame::button` says that it is within 3 m and
can be pressed, and a press comes back as a terminal's touch does (`LiveHead::presses`). Tried in the original game: on at once, and off again, with her own eyes kept.

**A tape recorder** is the same with another prefab: its PLAY is one key of five, cut out of the model (`level_renderer.cpp`), and it can be pressed again once the tape is over.

**The radios** (`AYZ\_PROPS_\DYNAMIC\HABITATION\BOOMBOX`, 0x083CD07F, one prefab in all levels) are switched on and off by the large key on their top, whose three
meshes move as one. Nothing of their script is changed: there is no animation, only the sound and the dial's light, and a second of rest before the next press.
All 65 of the game's are known by their +0x5C (`radios.h`): 56 numbers, as some levels share parts. That number is made of those of the entities from the level
down to the `USE`'s own instance, the innermost first: h = combine(next one out, h), last with 0x4AF05BFE; combine(a, b) takes a as the low half of 64 bits
and b as the high one, and is what CathodeLib has as `ShortGuid.Combine`. It gives those of a radio, a door and the fence that were read in the running game.

**The fence of the second level** (HAB_Airport, across from the first ladder) is lowered by the red button on a switch box. The button is `AYZ\CONTROLS\PUSHBUTTON_A`
(0x77EF54E0) inside a `WALL_CONTROL_PACKAGE`, whose icon is its own (0xA4126B28, +0x5C 0xF0A2581B) and stands at the foot of the box, 1.6 m under the button.

- **Three links** of that button's script are changed: what would put her weapon away and play the animation says "pressed" at once; the interface stays; she is
  not said to be busy. The step before ("bind character") is left, as the sound of the press hangs on it. The same script is in some twenty other places of other
  levels, all untouched so far: it is changed only where the script has that part of the airport (0x48A8EE82).
- **She may go nearer** (`fence_step`, `terminal.c`). An unseen wall keeps her 1.14 m from the box, though the floor goes on for 0.45 m, up to a gutter. In a piece
  1.1 m wide straight before the box she may go on to 0.42 m, over the gutter too. She is moved there as on a ladder (nothing of the game's stops her), and kept in that piece by its bounds alone.

Tried on the PC: pushing on, and to either side, she stays in that piece; the finger's press is heard, the ramp lowers with its sound and alarm, and she walks
through; with a hand tracked the pad's A does nothing there, and the closed fence still stops her.

## Keypads

A door's keypad is `ARCHETYPES\GAMEPLAY\KEYPADKEYCARD` (0x2B7753F2). Three links are changed: its film hears numbers at once, instead of after an animation and a camera, and she is not said to be busy.

- **Two films**, two layers: `keypad_display` on the texture `screen_anim_int_02`, and `keypad_control`, the numbers, on `screen_anim_int_01`.
- **What it waits for** is told by the display's frame: 19 to 33 not begun, 111 to 120 it hears numbers, 50 to 76 wrong, 77 to 110 and 121 to 153 open.
- **A number** is given by the control film's `SelectButton`. It hears none for a while and does not say so (`inputenabled` cannot be read), so it is asked again until the layer's count of them (+0x1A8) changes.
- **Refused**: bit 0x10 of the record's +0xA6 is set until she has found the code. `keypad_step` leaves it out as it begins.

## The prompt's picture

The layer `pickupOverlay` shows a button by the text of `staticPrompt_mc.mc.glyph_txt`: `#use#` is A, `#wpn_rld#` a blue X in every layout of the pad. `prompt_hand` changes the one for the other as the left hand points.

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
4 taken, 1 shown, 2 to be used (of the whole level's: it says nothing of how near, but for some, a terminal's too, 1 and 2 come only as she stands before it), 0x10 refused; +0xA7 bit 0x10: it glows then, if its list at +0x78 has any objects
(+0xC of that: how many; cupboards have none, so `LiveFrame::use` says where they are and the renderer lights them). Each frame 0xC25EE0 (called directly, so `guest_around` does not see it: the step 0xC269F0 that calls it is what we go around) takes the one nearest to the middle of the
picture that the eyes' ray meets (+0x2C088: which that is; not asked when +0x2C098 is set), prompts for it and gives it the button. The rays are 2.5 m
long, go the way the camera in use looks (its +0xC0 and +0xD0) and are answered some frames later. `own_uses` (`own_view.c`) hides all but one from the
game meanwhile, what a hand points at (`LiveHead::hand`, 20 degrees to either side; `points` says which hands do), and turns that way to it for the step; only once the rays have met
it is it chosen. (Without them things behind walls could be begun, and the game was left between two cameras.) What takes her card
is left out until the card is in it. Which one it is comes back in LiveFrame::flags, from bit LIVE_USES on.
`ISO_USES=1` tells all of them every 10 seconds.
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

- **By hand** (`LiveHead::crawls`: 1, she does not walk in; 2, a hand has hold; docs/VR_MOMENTS.md, "Vents"). A held hand counts as walking towards it. Slowly pulled she met the edge before she was over it: so her feet go up as far as each step goes in,
  never down again, until they are at the vent's floor. The icon is usable (`(+0xA6 & 0x47) == 7`) only while she stands on the patch, which a lifted body does not: so `LiveFrame::vent` (1: in one, 2: the nearest is open to her) keeps an opening open while she is
  crouched and within 1.6 m of it.

Measured on the PC, on foot: 2.4 m/s all the way in and out; stopping in the opening, turning back in it, coming at an angle and 0.35 m off its middle all work, the
walls beside it hold, and walking past does not make her crouch.

Fields of the player: `+0x2B3` crouched, `+0x2B8` in a vent, `+0x26B` falls, `+0x26F` climbs, `+0x270` in a climb of the game's own, `+0x70` where her body is.
Its mover: one of 0x4086F80 (0xF8 bytes each): `+0` whose, `+0x18` its Havok body, `+0xD4` the state and shape, `+0xE4` the layer.

## Ladders

All of the game's are one prefab, `ARCHETYPES\TRAVERSAL\LADDER_SCALABLE`: 28 that are climbed, in 11 levels. In the table of what can be used each has two records, for its foot and its top (+0x58 is 0xA66736D8 or 0xAC4C0267), both
with the prefab's own place at +0x40: the foot. Which way it faces and how high it is they do not say.

- **What they look like** is always of the same pieces (`LADDER_1M`, `LADDER_2M`, `LADDER_FILLER`, `LADDER_TOP` ...): 0.54 m wide, a rung every 0.4 m, the middle of the first 0.2 m over a piece's lower end, in a plane 0.31 m behind its middle.
  The top piece's lower end is 0.63 m under the upper floor. `LevelRenderer::find_ladders` puts the columns together from the level's things.
- **She is carried** (`runtime/ladder.c`) as into a vent: "falls" off and "climbs" on while her step goes to where the viewer has her feet, at most 0.3 m a step. Nothing is met in that state, so it is the viewer that keeps her out of walls.
  With both hands open it is over, and she falls as ever.
- The button is not offered for a ladder that is climbed by hand (`own_uses`).
- The prefab tells the level's script when it is climbed (0x7abd7c88 as it begins, among others). Only three ladders have anybody listening; climbing by hand tells nothing, so those are left to the game's button.

## What she carries: flares, and the wheel to choose them

Flares are held, lit and thrown by the player's own hand: `runtime/carried.c` is the game's side of it (LiveFrame::held, LiveHead::ask), `viewer/moments.h` the
hand's (docs/VR_MOMENTS.md, "Flares", "The wheel"). The functions were found with `runtime/pc_probe.c` in the second level on the PC.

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
- **What those who look for her notice of one** (read in the levels' scripts, `commands.pak`, and the program, 2026-12-28; only the last was measured). The flare itself is a script: `EQUIPMENT\FLARE_HELD` and
  `THROWN\FLARE`, the same in every level.
  - In her hand: 3 s after it is lit `FakeAILightSourceInPlayersHand` writes a number, 5, to `*(W+0xB8)+0x320`, and -1 as it ends (`0xEE98F0`, `0xEDEE30`). What sees for the others reads it (`0x103A63C`): over 0 there is a
    light where she is. `HeldItem_AINotifier`, for all its name, only writes the seconds left into the item (+0xAC, +0xB0).
  - Thrown: 2 s after `place_item` its `SUSPICIOUSITEMACTIVEFLARE` begins, a thing worth a look for whoever is within 20 m (up to 3 of them, who then search), at the place of the game's own model of it. It ends as the flare does.
  - So they go to where the game's flare lies, not to where ours is seen. Six thrown at 2 m/s on the PC, in one place: the five that were read lay 0.24, 0.67, 0.74, 1.11 and 1.43 m from ours, two of them 0.65 m lower.
- **For flares of ours** (docs/VR_MOMENTS.md, "Flares"; `carried.c`): one fewer in her pockets with none in her hand is `0xBC15B0` with `I+0x50E0` set to the item for that call; it also clears what is left of
  an empty slot. One that lies burning with nobody having held it: `0xC06550` and `place_item` as for a throw, without a speed. Her light is the number above, written each frame while a hand has a burning one.
- **A flare's fire, our own** (`src/render/flare_fire.h`; `LevelRenderer::fires`). What the game draws of one is a dozen systems of particles, balls of fog and lamps, each a surface of
  the level (`reds.bin`). Which ones the levels' scripts say: `commands.pak` lists, for each script, what it shows, 40 bytes each, with the surface's number (`src/formats/flare.h` reads them on the player's
  machine). The scripts `FLARE_VFX\FX_EMERGENCY_FLARE_HELD` (16), `FLARE_SPARK_VFX` (5), `FLARE_STRIKE` (4) and `WEAPONS\FLARE\BASE` (3) have theirs in the same order in all 36 levels, under other numbers.
  - How they move and shine was written down frame by frame from one of the game's, from being struck to being thrown (2026-12-28). Struck: 3 s of sparks (200 a second) and a weak light. Then flame: 48 puffs a
    second for half a second each, 0.4 to 0.95 m/s; sparks 24 a second, up to 2.3 m/s; the glow, two balls of 0.4 and 0.05 m, there within 0.2 s; the great light, 2 to 3.6 times (1, 0.027, 0.003), 4 m.
  - Ours are records of the same kinds in the same lists, so they are drawn by the same shaders. `--live RECORDING --own-fire` shows one in place of the game's: of a recorded flare the two could hardly be told
    apart, struck, burning and by the glow alone.
  - Sparks are the world's as soon as they are struck; the game's go along with the flare.
- **Seen in the hand.** The held flare is `WEAPONS\FLARE\BASE\BASE_DISPLAY`, two things of five and four surfaces that no level places: how many belong together is in the
  surfaces themselves (`Submesh::next_model`). The one of four is its cap (named CAP), which the game leaves out of the one that is thrown. Its light, haze, sparks and the bits that fall from it (`FLARE_VFX\FLARE_DEBRIS`) are made anew all the time under new names, all within 0.15 m
  of the burning end where the game believes her hand to be. The renderer moves whatever is so near to it to the real hand (`LevelRenderer::along`).
- **The wheel** is the interface's layer `radial_menu` (`0xCAA230(*0x4088C90, name)`): +0x18 it is up, +0x193 it may be, +0x1A0 the name of the entry it is at. B held on the pad has it up, and it closes when B is let
  go. The game goes on meanwhile and she can walk. It is drawn into a texture of its own (1270x619 for a picture of 1280x720), and that onto the picture: on one of 1920x1080 its middle is the picture's, and its entries lie 325
  from there, spread evenly from the top round to the right, as many as there are kinds of things (two: above and below; eight: all round, 45 degrees apart). What stands left and right of the ring (what the
  chosen thing is made of, how many) is beyond 420 from the middle, so a square cut leaves it out.
- **It is worked by the left stick**, not by the one that turns: the entry nearest to where that is pushed is the one it is at. She does not walk by it meanwhile (`doing` stays 0x10). In the middle it stays at the last.
- **What is lit in it**: the film (`RADIALMENU.GFX`, AS3) lights what the stick was last at, already as it opens, and has no state for nothing. `carried.c` (`wheel_light`) puts that one out while the
  hand points at nothing and lights it again after: the film's root (+0xA0) has `radial_menu_mc`, whose `get_last_highlighted_radial_element()` gives the entry, which has `idle()` and `hover()`. They are called as
  `0xD057B0` calls (lock `0x9238E0`, thread, heap; then the value's own interface: 0x28 a member, 0x38 a call, 0x18 let go of).
- **Choosing**: as it closes its film calls `0xD06D70` with "equip" and a name, whatever the stick does then; that finds the slot (`0xBC1940`) and calls `0xC1F860`. `carried.c` (`wheel_says`) makes the word an empty one where the
  hand points at nothing, and the function then does nothing.
- **What to press** ("press X to activate", "hold LT to aim") is in the layer `pickupOverlay`: +0x474 what is to be told (1 activate, 2 aim, 3 throw, 4 nothing), +0x478 what is told; as they differ the film is given the words, and its
  `ShrinkGrenadePrompt` puts them away (`0xD057B0(layer, name)`). For a flare in the player's own hand `carried.c` (`hints`) calls that as soon as they come.

## Her health

- **What it is**: `her+0x344` (16 bits) of `+0x346` times `+0x348` (a float): 1000 of 1000 times 1 as a rule. The interface's layer `weaponstuff` looks at it each frame (`0xCD7280`) and
  tells its film as it changes: `ForceSetPlayerHealthDisplay` or `ReduceHealthTo` with 0 to 100. `LiveFrame::health` is the first over the other two (`own_health`), and her watch shows it (docs/RENDERER.md, "Her watch"). As a level begins it is 0 for a moment.
- **Its bar** is drawn by that film (`WEAPONSTUFF.GFX`, AS3), into a texture from the pool that prompts and containers' rows have theirs from, so that it cannot be told for certain by what is drawn. It comes
  with every change, at a level's start, with a medikit in the hand and after a pause.
- **Never shown.** At the hardest setting (`*(*0x4024F60 + 0x110) + 0x4C` is 3) the game hides it with the film's `setHudDisabled(true)`: the bar's clip then takes no "visible" from anyone. It says so as
  the film begins, in `0xCD8AA0` and `0xCD8AE0` alone; `carried.c` (`health_hidden`) says it after them at every setting. The game's own mark of it (layer `+0x2B3`) is left as it is, since
  at the hardest setting that takes the ammunition's count, too. The torch's battery is in the same clip, and is not shown either. (`forceHideHealthBar`, in the film as well, lasts only until the next change.)

## Sounds

Wwise 2013 is in the game. An event is begun by its name with `0xCA36E0` (at the ears), its number is FNV-1 of the name in small letters. `0x1BEFC30(event, what, object, ms, curve, 0)` does something to all that an event has
begun (what: 0 stop, 1 pause, 2 resume; object -1: any; curve 4: evenly): the game stops its own by that. `0x1BEFF90` goes to another place in a recording; 0.8 s pass until it is heard. What plays is listed at `*0x478F750`
(31 chains; `sounds.c`, `tell`): `ISO_SOUNDS=1` tells each event's number as it begins, and `ISO_AUDIO=disk` has a run on the PC (`tools/recomp/run_pc.sh`) keep all that is heard.

An event is heard only if the bank it is in is loaded, and a mission's script loads its own (`SoundLoadBank`). The epilogue leaves out `M01_Torrens`, where the medical bed's are, so the bed is silent there in the game
itself; `sounds.c` (`bed`) loads it as the game opens `dialogue_m3401.bnk`, which only the epilogue has. All the game's banks are at `*(*0x4099EA0 + 0xC8)`: `0x12D3DD0(banks, number, &bank)` finds one, `0x12D4430(banks, bank, 0, 0, -1)` loads it.
