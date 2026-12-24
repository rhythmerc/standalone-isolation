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

## Next

1. Calls through pointers and into other libraries, thread-local storage. Globals the tests can write and put back.
2. Lift all of it; run the game's own start-up on the PC, lifted code beside the original.
3. The 828 imports on Android. Exceptions. Memory ordering between threads on ARM.
4. How much CPU time a frame of the game takes on the PC, for a forecast.
