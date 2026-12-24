# Recompiling the game's code

The lifter under test is pcrecomp's `lift64_cpu.py` (https://github.com/sp00nznet/pcrecomp, MIT), used from its own
checkout (`PCRECOMP`). It turns each x86-64 function into C over a CPU struct. Output is derived from the game: it goes to
`out/` and is never committed.

- `tools/recomp/image.py`: the binary's segments, and its functions from the unwind tables. Checks the BuildID.
- `tools/recomp/leaf_test.py`: picks functions that call nothing, lifts them, builds the harness.
- `tools/recomp/harness.c`: runs each original on this CPU and its lifted C from the same random state, and compares all
  registers and memory (not flags). It can record what the originals did (`--record`); its ARM64 build (`--arm64 <clang>`)
  replays that on the Quest. Both time the code. The image's data is read only and the test memory has unmapped space either side.

A run in parts, side by side (about 25 s for all six): `leaf_test.py <binary> out/part$k --count 5000 --part $k/6`.

## Known (2026-12-23)

- 134,979 functions have unwind entries, covering 30.8 MB of the 32 MB of `.text`.
- Of 5,000 leaf functions of 24 bytes or more (seed 1), 4,969 lift. The 31 others need `div`/`idiv` with a true 128-bit
  numerator (18), `bswap`, `pmuludq`, `cvttpd2dq`, `pmaddubsw`, or AVX.
- **4,278 of those ran, up to 20 random states each (47,865 runs), and all match.** In 3, a NaN's sign or payload differs:
  x86 picks it by operand order, which C leaves open.
- The other 691 never ran from a random state (they fault, write a global, or do not end), so they are not checked.
- `rcpps` and `rsqrtps` are rough on x86 and exact in the lifter. The test uses the CPU's own so that nothing hides behind
  that; `--exact-reciprocals` shows the difference. ARM's estimates differ again: the game must not depend on them.

## Not known yet

- Functions with calls, indirect jumps, thread-local storage (`fs:`), exceptions.
- ARM64: speed of code that calls, and memory ordering.

## On the Quest (2026-12-23)

The same sample, in two forms: as the lifter writes it, and with each function's registers in locals (`with_locals`), which
the compiler can then keep in real registers. On the PC both forms match in all 4,258 functions that ran.

- ARM64 (NDK 27 clang, `-O2 -ffp-contract=off`), against the originals' record: **4,185 of 4,258 are the same**. 72 use
  `rcpps`/`rsqrtps`, which are exact there, not rough. One differs only in a NaN's sign, moved into a whole register.
- The image maps at its own address (0x400000) in an Android process.
- One call of each function, all summed:

| | time |
|---|---|
| originals, Ryzen 5 5600X | 0.94 ms |
| lifted, registers in locals, same PC | 1.41 ms (1.5x) |
| lifted, as written, same PC | 4.93 ms (5.3x) |
| lifted, registers in locals, Quest 3 | 2.40 ms (2.6x) |
| lifted, as written, Quest 3 | 12.4 ms (13x) |

So registers in locals are needed. A few long loops make up most of these sums, and functions that call others must write
their registers out around each call, so the game as a whole will be slower than this says.

## What the code needs (one function in ten looked at)

13,500 functions, 842,000 instructions: 43,500 calls to known functions, 9,600 to the PLT and other places, 8,400 through
pointers, 3,200 tail calls, 2,100 jumps through a register or table; 700 functions use thread-local storage. x87: about ten
instructions. The binary imports 828 functions and 13 objects.
