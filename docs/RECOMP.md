# Recompiling the game's code

The lifter is pcrecomp's `lift64_cpu.py` (https://github.com/sp00nznet/pcrecomp, MIT), pinned as the submodule
`tools/pcrecomp`. It turns each x86-64 function into C over a CPU struct. Output is derived from the game: it goes to
`out/` and is never committed.

- `tools/recomp/image.py`: the binary's segments, and its functions from the unwind tables. Checks the BuildID.
- `tools/recomp/lift.py`: what is ours over pcrecomp: calls straight to the function called, GCC's switch tables, the
  instructions that were missing (128-bit `div`/`idiv`, `bswap`, `pmuludq`, `pmaddubsw`, `pmulhrsw`, `cvttpd2dq`), and two
  forms of each function (below).
- `tools/recomp/lift_test.py`: picks functions, lifts them and builds the harness. Functions that call nothing, or with
  `--calls` functions that call others, with all they call lifted too.
- `tools/recomp/lift_all.py`, `runtime/`, `names.py`, `run_pc.sh`: the whole program, below.
- `tools/recomp/harness.c`: runs each original on this CPU and its lifted C from the same random state, and compares. The
  image's data is read only and the test memory has unmapped space either side. With `--record` it writes down what the
  originals did; its ARM64 build (`--arm64 <NDK clang>`) replays that on the Quest. Both time the code.

About a minute each: `lift_test.py <binary> out/leaf$k --count 5000 --part $k/2`, and `--calls --count 2400`.

## Two forms

- **`L_`, plain**: every register read from and written to the CPU struct as it goes. Compared in full: all registers and
  memory (not flags).
- **`M_`, the fast one**: registers in locals. Only what the System V convention passes goes through the struct. Compared on
  what the convention promises: results, saved registers, and memory but for the stack given back. A bool's bits above its
  byte may differ, and are counted.

The helpers must all be inlined (`PRELUDE`): one that is not keeps every register in memory, and made calls 2 to 6 times
slower.

Not covered by the fast form yet: hand-written assembly that passes values in other registers (OpenSSL's, if it is there).

## Results (2026-12-23)

Seed 1, up to 20 random states a function. The rest never ran from a random state (they fault, write a global, or do not
end) and so are not checked.

| | picked | lifted | ran | same on the PC | on the Quest |
|---|---|---|---|---|---|
| Calling nothing | 5,000 | 4,999 | 4,285 | all | 4,212; 72 rough reciprocals, 1 a NaN's sign |
| Calling others | 2,400 | 2,396 | 1,319 | all | 1,289; 29 rough reciprocals, 1 a NaN's sign |

- Rough reciprocals: `rcpps` and `rsqrtps` are rough on x86 and exact in the lifter. The test uses the CPU's own on the PC.
  They differ between makers of CPUs, so the game must not depend on their last bits.
- Not lifted: AVX (1), `fnstcw`, `emms`.
- The image maps at its own address (0x400000) in an Android process.

Time against the original on the PC (Ryzen 5 5600X), the middle function of those of 5 ns or more:

| | plain | fast |
|---|---|---|
| Calling nothing, PC | 2.9x | **1.3x** |
| Calling nothing, Quest 3 (big core, 2.2 GHz) | 5.7x | **1.5x** |
| Calling others, PC | 7.7x | **1.1x** |
| Calling others, Quest 3 | 8.8x | **3.0x** |

The last row leaves out 124 lookups that end in the same long chain of comparisons, 4.7x (half of the set; with them 4.4x).
These are small functions in a loop, with everything in the cache: not a forecast for the game's frame.

## What the code needs (one function in ten looked at)

134,979 functions have unwind entries, 30.8 MB of the 32 MB of `.text`. In 13,500 of them, 842,000 instructions: 43,500
calls to known functions, 9,600 to the PLT and other places, 8,400 through pointers, 3,200 tail calls, 2,100 jumps through
a register or table (nearly all tail calls through pointers; few are switches); 700 functions use thread-local storage.
x87: about ten instructions. The binary imports 828 functions and 13 objects.

## The whole program on the PC (2026-12-23)

`lift_all.py <binary> out/game` lifts all 135,191 functions (213 of them hand-written ones that the unwind tables leave out,
found by symbol, call and pointer), compiles 947 files and links `lifted.so`, 105 MB: about 4 minutes from nothing, 1 after a
change to the lifter. `run_pc.sh` runs it.

- **How**: `lifted.so` is preloaded into the player's own game (`runtime/pc.c`). The system's loader does what it always did.
  Before the first instruction all of the game's code is made not executable, so that what enters it, the entry point or a
  library's callback, faults and is sent to the lifted function. None of the original can run unseen.
- Two stacks a thread: the game's own, which libraries it calls run on too, and one for the C functions.
- An instruction that is not translated traps with its address. They are AVX, which the game does not use when `cpuid` says
  there is none (ours does), and a few of the system's.
- **So far**: without Steam, the original starts, writes its preferences, finds no Steam and leaves. The lifted game does the
  same: the same messages and exit code, `preferences` the same byte for byte, five runs of five. A run goes out to
  libraries 1.86 million times (128 different functions) and back in 25,000 times. 0.86 s against 0.81.

Found on the way, wrong before without a word: `fs:` was read without the thread's base, and `lock add`, `lock sub` and the
like and `xchg` were not atomic.

### To the main menu (2026-12-23)

With the stand-in for Steam's library (`tools/steam/standin.c`, SETUP.md) the lifted game plays its opening films, makes its
save and shows the main menu, on a screen of its own (Xvfb, Mesa's software OpenGL): 50 threads, no crash in runs of 100 s.
The original does the same there. The sandbox: `ISO_STEAM=<folder of the stand-in and a record> run_pc.sh ...`; the
game's warning about the graphics card is answered with Return.

What it took:

- **x87** (`runtime/x87.h`): 543 instructions, nearly all an inlined `fmod`. The remainder is the processor's own on 20
  million pairs. The control word is kept for each thread.
- **MMX** (`runtime/mmx.h`) and psadbw, palignr, mpsadbw: libvpx's hand-written code, for the films. `lift_test.py --unlisted`
  tests those functions: of 203, 118 ran from a random state, and all did the same as the original. They are about 26
  times slower than the original's (built by gcc -O2 in the test), so films ran slow. On the headset libvpx's own ARM
  code does it (Open libraries, below).
- One known difference: MXCSR's note that a result was rounded is not kept.

### Into the first level (2026-12-24)

On a hidden screen of the graphics card (`gamescope --backend headless`) both versions start a new game, play its opening and
come to the waking in the pod. Every shader the lifted game had made in 20 s was one of the original's, by the hash of its text.

- `malloc` and `free` had been entering by a fault: the program's import stubs are those functions' addresses for every
  library, the graphics driver too. The stubs' own pages, which have nothing else, may now be run. The first loading screen: 65 s
  before, 13 s after.
- `runtime/frames.c` (`ISO_FRAMES=1`): CPU time a frame by thread, pictures, and a sampling profiler that `profile.py` adds up.
- Both reach the first room with the player in control, and walk there. No crash in 182 s.
- CPU time a frame there, standing still (Ryzen 5 5600X, one version at a time, one run each, no limit on the frame rate):

| ms a frame | original | lifted | |
|---|---|---|---|
| Main thread | 1.86 | 5.25 | 2.8x |
| Three workers, each | 0.98 | 3.15 | 3.2x |
| OpenGL's two threads | 5.23 | 7.99 | 1.5x |
| All threads | 10.4 | 23.3 | 2.2x |
| Frames a second | 305 | 135 | |

- About two fifths of the samples in the main thread and the workers are at the way in (`on_fault`, `iso_enter`): libraries calling
  back into the game's code, a fault each time. That is this PC harness's cost; the ARM64 build has no such faults. Without
  it the game's own threads would be near 1.9x the original (from the samples, not measured).
- For the Quest, a rough forecast: at 3 to 6 times the PC original, the main thread and then a worker take 9 to 17 ms of the
  27.8 ms a frame has at 36 fps. OpenGL's threads go, as the renderer is ours, and its own time comes on top. This room is a small
  one, with no other characters; heavier levels are not measured.

## On the headset (2026-12-24)

`build_quest.sh` lifts and builds all of it for ARM64: 947 files, about 5 minutes with 11 jobs on a Ryzen 5 5600X. Run from a shell so far:
`quest_run <folder with what it built> <the player's folder> [arguments]`, with `ISO_GO_ON=1` to go on past missing imports.
All 1,134 constructors of the game's globals run, in 83 ms, then `main`. On the headset it now plays its opening films, goes through its menu,
loads the first level (`bsp_torrens`, about 5 s) and runs it, with keys pressed by themselves (`ISO_KEYS`). Nothing is drawn yet.

- **The original's code addresses** (`runtime/quest.c`): the binary is mapped where it wants to be, for its data. Its x86 code is
  never run: an ARM jump is written over the start of each function, so a callback out of a library comes to the lifted function
  with no fault. 2,883 of 144,210 starts have no room or alignment for one, and come in by a fault.
- **Memory order** (`runtime/memory.h`): x86 shows each thread's reads and writes to the others in order, ARM does not. Lifted
  whole-number reads are acquires and writes releases, but for a function's own stack and what is never written. Cost on the
  Quest, middle function of the samples: 6% (calling others) and 9% (calling nothing). They fault where they cross 16 bytes,
  which `runtime/unaligned.h` finishes. 1,500 sampled functions: 0 differ.
- **Libraries**: the C++ library is GCC's 4.9 for ARM64, as the NDK had it until r17: the same names and layouts as the game was
  built with. The game's copies of its data are made the library's own. Core Foundation and ICU 51, which come with the game,
  are lifted like the game. What differs between glibc and Android's C library is in `runtime/quest_run.c`.
- **Open libraries**: Vorbis, FreeType, libjpeg (version 8's layout) and PCRE from their releases, checked by hash
  (`libraries.sh`): 10 s to build. libvpx, too, for the films: the game calls its VP8 decoder through a table (0x2BD6B40), and `runtime/film_decoder.c`
  puts the headset's own there, four threads, without the smoothing afterwards that the game asks for. 300 pictures each of two films: the same bytes as ffmpeg's. `runtime/quest_sdl.c` stands in for SDL 2, SDL_image, Fontconfig, curl and OpenGL: a window
  in front, Android's font, no network, and a graphics card that takes every call and
  draws nothing but the interface (`runtime/quest_ui.c`, QUEST.md).
- **What had to be told apart** between x86-64 glibc and Android, beyond names: numbers of system calls, asynchronous reads
  (Android has none), `regex_t`, the type of a mutex made by an initialiser, tags in the top byte of heap pointers (turned off).
- **Accesses across 16 bytes** cost a signal each, 21 million in three minutes. The first one now turns its instruction into a
  jump to the same access beside a barrier (`runtime/unaligned.h`): 1,900 signals. Tested with six threads on the same instructions
  while they change: 0 wrong of 21.6 million. The film decoder is lifted without order (`lift.py`, `UNORDERED`).
- **To follow a run**: `ISO_CALLS=1` (each call out of the game), `ISO_FILES=1`, `ISO_EXIT=1`, `ISO_FAULTS=1`, `ISO_GL=1`.

### The first level's CPU time on the Quest 3

From a shell, no limit on the frame rate, not in a headset session, so its clocks may differ from an app's. One run, 5 s at a time,
after the opening film. No picture to say what is on the screen, so it may not be the same moment as the PC's table above.

| ms a frame | at first | accesses settled | vectors, and no thread-local lookups |
|---|---|---|---|
| Main thread | 18 to 23 | 15 to 19 | 11.5 to 12.8 |
| OpenGL's thread (goes with our renderer) | 14 to 18 | 12 to 14 | 9.7 to 10.7 |
| Busiest worker | 4 to 8 | 2 | 1.3 to 1.5 |
| Frames a second | 41 to 54 | 51 to 64 | 74 to 82 |

The first two were timed for longer than the last, whose first 20 s in the level had 14.6 to 16.3 ms before the change. A frame at 36 fps has 27.8 ms.

- **Vectors** (`runtime/vectors.h`): SSE's operations on whole registers are the compiler's vectors, NEON on the Quest, in place
  of four single ones each. The game's test of what is in view alone had been 29% of the main thread's samples.
- **A thread's own values** are found from the game's stack pointer: its stack is at a multiple of its size. Android finds a
  library's thread-local variables by a call each time, three for each call out of the game.
- Sampled functions against the original after both: 5,000 on the PC and 1,499 on the Quest, 0 differ. The whole game on the PC
  has not been built again since.
- On the PC three workers share this load, here one takes a little. Saying there are 12 processors changes nothing
  (`ISO_CPUS`); why is not known yet.

### Sound

The game's mixer, Wwise, knows where each sound is, how high up as well, and mixes them for the speakers its sound card says it has: Feral's
stand-in for XAudio2 always says two. The debug panel's "Sound" has it as two speakers would, or (Spatial, how it starts) for two ears:

- **Eight speakers** (`runtime/quest_run.c`): what `GetDeviceDetails` (`0x1D07F50`) and `CreateMasteringVoice` (`0x1D08080`) give is changed around
  the call, in either mode, so that one can go over to the other as the game runs. All eight are at ear height: nothing would come from above.
- **Each sound by itself** (`runtime/quest_room.c`): four functions of the mixer tell of their calls (`lift_all.py`, `WATCHED`): a sound into its bus
  (`0x1C7F8F0`), a bus into the next (`0x1C7F690`, `0x1C7C3B0`), and the end (`0x1CAD120`). The loudest sixteen that are at one place are taken out of the
  mix and kept beside it, with every loudness they go through, so what the game turns down stays turned down. (An effect on a bus itself would not reach them; whether the game has any
  there has not been looked at.) What is wide, as the game
  makes a thing that is near, stays in the speakers, unless it is more than 15 degrees above or below. Which piece of the mix they belong to is written
  in the eighth channel, for a low loudspeaker, which the game as good as never uses.
- **The walls** (`runtime/own_view.c`): six of the game's own rays from her eyes, six times a second, to what stands still. Each wall is a mirror to each
  sound, and what the walls give back goes on between them, duller each time (`runtime/quest_ears.c`).
- **Two ears** (`runtime/quest_ears.c`): each sound through the response of an ear from its direction, 19 heights by 36 around
  (`quest_ears_table.h`, made by `ears_table.py`). What is heard was mixed 80 to 100 ms ago, so it is turned back by how far the head has turned and nodded
  since. Its roll is not made up for, the game's ears have none.
- **What suits one player and not another**, or saves time, is an option of the viewer's (`args.txt`, QUEST.md) and not in the panel: `--sound-ears 100` (their
  size, in percent of the pitch of those measured: 80 large, 126 small; how well up and down are heard hangs on it), `--sound-walls 100` (percent of what they
  give back; 0: none, and no rays), `--sound-singly 16` (sounds at a time by themselves; fewer cost less).

Measured on a Quest 3 in the first level, for each 10.67 ms of sound, on the sound's thread: 0.28 ms for the ears, at most 0.34, with up to 13 sounds by
themselves, 2.6% of one core; no gaps. Two speakers' worth takes next to nothing. Since then a fifth has gone from the ears on the PC (0.30 to 0.23 ms, 24 sounds);
not measured again on the headset. `viewer.log` has both, and the time taken within the mixer, every ten seconds. The rays, on the main thread, are not measured by themselves.

## Next

1. Why the workers do so little on the Quest.
2. The game's scene to our renderer: what to draw, from where, with what.
3. C++ exceptions: throwing through lifted functions is not done yet.
4. An app in place of the shell; libvpx's own ARM code for the films.
5. On the PC, the same jumps in place of faults at the way in.

## Seen once

A crash as the first level loaded (2026-12-24, one start of many): `0xCEE8F0` stores what it found at +8 of its object, waits for a
lock, and reads it back empty: another thread had let it go meanwhile. The gap is there in the game's own code; whether
our threads make it wider is not known.

## The whole port on the PC, without a headset

`lift_all.py` also links what the Quest's build has of ours (`PC_OWN`: her own steps, terminals, the scene) into `lifted.so`, by `runtime/pc_own.c`. With
`ISO_LIVE=<path of a socket>` it takes the place in the viewer that the libraries have in the headset: `runtime/pc_live.c`, built as `libgame.so`, is what
`viewer --game <folder>` loads, and the two speak through that socket. The game's own drawing is left out (`ISO_DRAWS` brings it back), so it needs no graphics
card: Xvfb with Mesa's software drawing, 1280x720. The viewer runs in Monado with its null compositor and simulated headset, takes orders from a file
(`--orders`: go here, pull that lever) and writes where she is each frame (`--trace`). From nothing to the second level's first vent takes 85 s.
The game has a controller there too: the viewer's pad (`press` among the orders) through SDL's functions, which `pc_own.c` answers itself.

`ISO_PROBE=<file>` (`runtime/pc_probe.c`) reads the game's memory and calls its functions while it runs, by lines written to that file; `watch:N` says what moves near her, `draws:N` what
is drawn into what (and keeps the radial menu's picture beside that file: the game's art, not for the repository).
