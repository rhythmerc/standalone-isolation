# The Quest app

The viewer as an immersive app for a Meta Quest 3 (arm64, OpenXR, both eyes in one pass), in `android/`. It holds none of
the game's files: a level is copied from the player's install to the app's own storage.

## Building

Android SDK 35, NDK 27.0.12077973, CMake 3.22.1, JDK 17 (here: the `melee-xr` distrobox, `xr-toolchain/env.sh`).

    android/fetch-sdl.sh                      # SDL at the engine's commit with the engine's patches
    cd android && ./gradlew assembleDebug

## Running

The headset in developer mode, connected to adb (USB, or `adb connect <address>:<port>` for wireless debugging).

    tools/quest.sh install
    tools/quest.sh push "<install>/share/data/data/env" tech_hub    # 750 MB, only the files the viewer reads
    tools/quest.sh run tech_hub --at 31.3,20.83,-0.9 --heading 90
    tools/quest.sh log

`run` writes the options, the viewer's own, to `args.txt` in the app's files; before them the app takes
`--xr` and `Display`'s own (`viewer/debug_panel.h`: no MSAA, temporal antialiasing at sharpness 12 and 10%, up to 130%
by the load and at least 85%, no sharpening, space warp, foveation high), then what the debug panel was left at (`display.txt`, there too). So a run to compare
settings must name each of them, or start after `adb shell rm` of that file.

In the headset (without the game): the left stick walks, the right one turns and rises. **Y or Menu opens the debug panel** (with the game: Menu held and the right stick clicked): the right
controller points, its trigger or A clicks. It sets MSAA, temporal antialiasing (its sharpness and the new frame's share),
the resolution (taken up as the slider is let go), sharpening, space warp and foveation, all at once and kept.

- **RCAS** is our own pass, with a strength.
- **QSR** is the headset's compositor's filter (Meta Quest Super Resolution), which has two kinds and no strength.
- Temporal antialiasing off still goes through its pass, which space warp and RCAS need: its cost stays.

`--panel` starts with it open; `--check-display` takes up every kind of setting in turn and ends; `panel_check` (PC)
works the panel with a made-up pointer.

Its messages are in `viewer.log` there: every two seconds the frames drawn a second, the GPU's time, the CPU's, the draws.

The GPU's time a drawn frame is the share of time it was busy over the frames drawn, the compositor's work in it. The
runtime's own figure (`App=` in VrApi's log) averages in the frames shown twice and so reads about half.

## The game in the app

`tools/recomp/build_quest.sh` also makes `libgame.so`, the launcher of RECOMP.md as a library. The app loads it, runs the game on
a thread of its own (`src/viewer/game_host.cpp`) and draws what the game's camera sees, the head's movement on top:

    --game <folder of the libraries> <the install> [--game-set NAME=VALUE ...]

An ordinary app may do this: the addresses the game wants are free in its process, and it may load libraries from its own
files. They must be there, not on shared storage.

- The game takes the thread numbered as the process for its main one. In the app that is another thread, so the lifted code is
  told the process's number for the thread that runs its `main` (`guest_tid`). Without it the game asks itself for a window and
  waits for ever.
- The game waits for its own threads by turning on the spot (`pause`). A wait over 0.1 ms now sleeps between looks: the game's
  main thread went from 27 to 15 ms of CPU a frame at 36 a second, with nothing slower.
- `ISO_PAD=1`: a controller is there: the headset's, below. `ISO_KEYS` can push the left stick too (`60:Stick*5`).
- `ISO_FPS` holds the game to a rate (40 for play: a little over what is drawn, so that it is the headset that sets the pace).
  With it set, the debug panel's refresh rate moves it along: 50 at 90 Hz with space warp, where 45 are drawn.
- The game starts its frame when the headset's word on head and hands arrives, and waits for it; `ISO_OWN_PACE=1` turns that off.
  What is shown is 28 ms behind the controller's reading on average, 31 at most (32 and 57 before).
- When it is late: it has 27.4 ms from the headset's word to when we take its scene. Over 1,907 stretches of 2 s of play in the second level's logs (2026-12-24 to 26), its main thread's CPU a frame
  decides it: under 22 ms it was late for most of a stretch in none of them, at 23 to 24 in 21%, from 24 on in half. The GPU's time hardly differs between them. Its frames are said every five seconds ("frame: ..",
  `frame_times.h`): what each works, what of it is waiting for its own threads, when the scene is there, how many began late.
- Its OpenGL thread turned on the spot between commands: 470,000 looks a frame for some 1,100 commands (counted on the PC). It looks for 0.1 ms now and then sleeps (`patient.h`, `ISO_PATIENCE`). Naps of 50 us
  instead took the main thread from 9 to 19 ms on the PC: it waits for that thread's answer many times a frame.
- `ISO_FPS` holds only frames that the headset does not lead (loads, films): one that was late by a frame could make up less than 3 ms a frame. `ISO_HELD=1`: all of them, as before.
- It finished everybody's pose each frame, wherever they are: by the vent of the second level, hers and those of five people 90 to 180 m off. Those over 40 m from her take turns now, one a frame (`steps.c`, `ISO_FAR`).
- On the headset, to and fro by that vent for 80 s with a flare lit, one run each, CPU in ms a drawn frame (2026-12-26):

  | | late for most of 2 s | a frame's work | main thread | OpenGL thread | all threads |
  |---|---|---|---|---|---|
  | as it was | 80% | 29.3 | 24.7 | 18.7 | 68.9 |
  | the thread that sleeps, no pace of ours | 83%, again 80% | 27.9, 28.1 | 25.1 | 7.1 | 57.2 |
  | and people far off taking turns | 29% | 26.4 | 23.7 | 6.9 | 54.6 |

  With all of it its steps take 17.6 ms (`ISO_STEPS`): software_z_wait 3.4, entity_manager_tick 2.3, entity_manager 2.0, havok_update_world 1.4, havok_process_raycasts 1.2, dynamic_effects_update 1.1; the two of the poses 0.4.
- **What hides what** (the largest of those, `software_z_wait`) is left out since (`none_hidden`, `steps.c`). Its workers drew the level's occluders in software for the game's own lists of what to draw, and nobody sees
  that picture. The kick (0x1240070) has a way for when it is switched off: each view is told that nothing is hidden (`view + 0x328`, +0xD0 = 0), no work is given out, and the wait finds nothing to wait for. Only those
  lists read it (0x129d700, a test of each object); they double as they fill. On the PC, whose workers are quick, the wait was nothing already, but the lists take less without the test: 0.44 to 0.23 ms
  in TECH_Comms, 0.19 to 0.08 in the shops, 0.07 in the reactor either way. The scene we are handed is the same. On the headset, the walk of the table
  above, two runs each by turns (2026-12-27): a frame's work 22.7 and 22.6 ms against 25.3 and 26.3 with the test, the steps 14.5 to 15.1 against 17.2 to 18.4, the scene handed over after 10.5 ms against 13.6;
  frames begun late 4% and 4% against 17% and 31%. `ISO_LEAVE_OUT` with the other names has it as before.
- The game's own drawing is left out (`tools/recomp/runtime/steps.c`): `ISO_STEPS=1` measures its steps, `ISO_LEAVE_OUT=none` does all.
  One of them did more than draw: radiosity_prepare_common empties the buffer that the next level's bounce light streams through. Left out, the second level's load waited for room in it for ever; so
  that emptying (0x1241720) is still done once a frame.

### The first level as an app

`tools/setup` makes it from the player's own copy (docs/SETUP.md). The app has the game's files in it: it is for the player's own headset, not
to be given to anybody. It is an app of its own (`org.standaloneisolation.level1`), with saves of its own, beside the other.

- It takes the opening films, the main menu, `BSP_Torrens` and what they need: 2991 files, 2.7 GB. The sounds are those the level's banks
  name; of the 47 films behind the menu there are 6, by all the names. No DLC.
- `Bundle.java` puts them into the app's own folder at the first start, in some 10 seconds.
- It turns by steps of 30 degrees; the rest is as ever. What the debug panel is set to comes after that and is kept.
- `ISO_ONLY`: as the game goes on to a level that is not there, it ends.

### Controllers

The Touch controllers are the gamepad the game expects (`src/viewer/touch_pad.h`), with its own default scheme (`input.xml`):

| Touch | Gamepad | In the game |
|---|---|---|
| Left stick; its click | left stick; click | walk; in the main and pause menus, the questions over them, brightness and the end screen the D-pad (`tools/recomp/runtime/menu_stick.h`); sprint |
| Right stick; its click | right stick; click | turn (sideways alone, below); crouch |
| Triggers | triggers | left aims, right fires, throws, strikes |
| Grips | shoulders | left peeks; the right one is the hand's alone, a shoulder button only in menus (it brought up the motion tracker each time something was taken hold of; how that comes up is open) |
| A, B, X, Y | the same | use, back, reload, torch |
| B or Y, held in play | B, left stick | the wheel of what she carries, at the right or the left hand (`docs/VR_MOMENTS.md`, "The wheel") |
| Menu, tapped | Start | pause |
| Menu, held 0.4 s | Back | the game's map and items |
| Menu held + right stick | D-pad | left and right change weapon |
| Menu held + right stick's click | (ours) | the debug panel |
| At a terminal's screen: A or X, a tap; right stick | (ours) | click what that hand points at; scroll its page (`docs/VR_MOMENTS.md`) |

### Walking and turning

While the player has control (the game's follow camera is on and nothing is paused) the view is ours, not the game's camera
(`src/viewer/first_person.h`):

- **The eyes** stand 1.49 m over the player's feet, 0.87 m crouched (8 cm less than the game's camera, whose head went through the top of low openings; "Walking" in the debug menu), level: no bob, sway, roll or shake.
- **Walking** has no curve: the stick's push is the speed, from the first frame and to the last. The game walks its player by
  its animation's steps; those are replaced by ours, so its walls, doors and triggers work as ever. The eyes go
  where the body went, to the millimetre, and stop with it (docs/SCENE.md, how she is moved).
  As she walks, the game takes her heading from its camera: that has to be told where the player looks, or she goes on the way she
  first stood (docs/SCENE.md). Turned first and then walked, standing and crouched, she goes where the player looks.
- **Turning** is ours: snap (45 degrees; 15 to 90) or smooth (120 degrees a second; no curve), about the head. The stick never
  pitches. Set in the debug panel, or `--turn snap|smooth --turn-step --turn-speed`.
- The game is told where the head looks, so what is aimed at and used is what is looked at.
- The player's own body is hidden (`--body` or the panel shows it).

Scripted moments still take the game's camera whole (docs/VR_MOMENTS.md). `--trace <file>` writes both views each frame.

A whole gamepad connected to the headset goes to the game as it is. Rumble is not passed on yet. `--press "62:a 66:menu*1.2
66.4:look-down*0.3"` works the controllers by a list (second from the start, name, seconds held), through the same code.

### Menus, films and on-screen text

The game draws its interface with Scaleform, as the last indexed draws onto the finished picture, the one it copies to its window.
Of all it asks of OpenGL, `tools/recomp/runtime/quest_ui.c` does those draws alone (3 for a film, some 15 for a menu), with the
headset's OpenGL ES: the game's own shaders, textures, vertices and constants. State is noted, not passed on, until such a draw.

- They go to an Android surface that is a layer of the headset's own (`xr::Session::add_surface_picture`), 1920x1080, over the
  world and under the debug panel: no copy, and as sharp as its pixels allow.
- The layer hangs 2.4 m ahead, 2.9 m wide, level. It stays while the player looks about, and comes round when they have turned
  40 degrees away (`src/viewer/screen_place.h`). While the game draws no world (films, loading) ours is dark too.
- What the game asks back has to be true: around films it asks which vertex array is bound, to put it back. Told 0, films were
  black.
- The stand-in never freed the buffers the game makes and deletes each frame, nor gave their names again. It does now.
- `ISO_UI=1` says what goes wrong, `ISO_UI_AT="24 66"` keeps pictures (`ui_24.ppm` in the home folder, seconds after the first
  frame) and says what each draw had; a file `ui_ask` put there asks for one now. `ISO_GL_TRACE=<file>` with `ISO_GL_AT="70 150"` writes down every call of two frames.
- The first film, a wheel turning over a green picture for 15 s, loads nothing and is not shown: a fifth of a second of black of our own takes
  its place (`tools/recomp/runtime/nothing_film.h`), as the loading comes after the companies' films behind a screen of its own.
- The companies' two films can be skipped, which the game has no way to do: a button (A, B, X, Y, back or start) makes the picture a
  film is at its last, and the game goes on as it does at its end (`film_step`, `tools/recomp/runtime/quest_run.c`). Ending the file
  itself early does not work: its player goes back to the beginning after the end, and stops the game if it can't. The title is then
  there 17 s after the first film starts, not 77. The story's scenes have the game's own way: A, held.

Seen working, from the start to the first level by controller presses alone: the opening films, the title, the main menu, a new game,
calibration, the pause menu over the world and back. The menu on Back opens to bars and static; whether that is all it has so
early is not known.

Prompts and the HUD ("Ⓐ SIGN IN", objectives) are first drawn into small textures, and those onto the finished picture
by draws without indices. Of such draws only those that show a texture the interface drew into are done: the rest are the game's
own picture. The buttons shown are the pad's once it has been used.

The prompt (736x64) is shown at her hand. The surface has 64 rows more over and under the game's 1080, and it is drawn there instead, by the
game's own means; the viewer shows that piece as a layer of its own (`at_hand`, viewer.cpp). It is known by its texture's size and by covering
the corner where it is known to be, worked out for each draw from its constants. (Not by the texture: the game has these from a pool and swaps
them about.) The bar of her health, which was the other such piece, is never drawn: docs/SCENE.md, "Her health".

Monitors in the world show films of the same kind, drawn here too and shown by the level's renderer (docs/SCENE.md).

### Measured

First level (`bsp_torrens`, the opening, headset lying still; 2026-12-24): the game and the view both at 36 a second; the GPU
19 to 22 ms a drawn frame; the CPU, all threads together, 32 to 34 ms a frame, of them the game's main thread 15, its OpenGL
thread 12 and ours 2.4. Following the scene takes 0.03 ms, the lights 0.2 ms. Memory: 3.2 GB in all. The level is reached 97 s after the start, most of
it films and menus stepped through by a script.

## Measured (Quest 3, 2026-12-23)

tech_hub at `--at 31.3,20.83,-0.9 --heading 90`, 1680 x 1760 an eye, 36 frames a second wanted (27.8 ms), about 900 draws
and 430k triangles. One view, the headset lying as it was: not the worst of the game.

| | Drawn a second | GPU, a drawn frame |
|---|---|---|
| MSAA 4x, everything culled off | 13 | not measured |
| MSAA 4x, culling | 23 | 40 ms |
| and foveation 2 | 31 | 29 ms |
| and a light's distance tested before the rest of it is read, spots only in cells they reach | **36** | **19.5 ms** |
| the same, MSAA 2x | 36 | 18.7 ms |
| the same, MSAA 4x, eyes at 0.8 | 36 | 17 ms |
| the same, MSAA 4x, no lights at all | 36 | 11 ms |

With temporal antialiasing, at 1680 x 1760 (these a little later, the clocks at 545 to 640 MHz):

| | Drawn a second | GPU, a drawn frame |
|---|---|---|
| MSAA 4x, foveation 2, no temporal antialiasing | 36 | 20 to 22 ms |
| MSAA 2x, foveation 2, temporal antialiasing | 36 | 21 to 22 ms |
| the same without foveation | 36 | 22 to 23 ms |
| the same with foveation 2 and space warp | 36, shown at 72 | 22 to 23 ms |
| MSAA 2x, no foveation, temporal antialiasing, space warp (640 MHz) | 36, shown at 72 | 23 to 25 ms |
| **no MSAA, no foveation, filtered temporal antialiasing, space warp (640 MHz; the app's own setting)** | 36, shown at 72 | 23 ms |

- Recording a frame takes 4.6 ms of the CPU, 2.7 of it culling.
- The GPU reads the game's BC textures as they are (632 of tech_hub's 687; the others are not in blocks we read so).
- Not tried: other levels, heat over a long session, memory with the game's own code beside it.

The chosen setup by resolution (tech_hub, the view above, one short run each). The headset moves its GPU's clock between
545 and 640 MHz by itself, so the last column is the time at 545, worked out:

| Resolution | GPU, a drawn frame | Clock, MHz | At 545 |
|---|---|---|---|
| 100% | 22.4 ms | 545 | 22.4 |
| 110% | 22.5 | 599 | 24.7 |
| 120% | 24.1 | 640 | 28.3 |
| 130% | 26.4 | 640 | 31.0 |
| 100%, no foveation | 23.7 | 640 | 27.8 |
| 100%, no lights | 16.0 | 545 | 16.0 |

A drawn frame has 27.8 ms at 36 a second.

With dynamic resolution the same view moves between 115% and 130%, at 36 a second and the GPU 94% busy.
Smaller frames are upscaled to the size chosen (RENDERER.md, Temporal upscaling).
