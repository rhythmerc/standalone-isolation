# Recompiling the game's code

The lifter under test is pcrecomp's `lift64_cpu.py` (https://github.com/sp00nznet/pcrecomp, MIT), used from its own
checkout (`PCRECOMP`). It turns each x86-64 function into C over a CPU struct. Output is derived from the game: it goes to
`out/` and is never committed.

- `tools/recomp/image.py`: the binary's segments, and its functions from the unwind tables. Checks the BuildID.
- `tools/recomp/leaf_test.py`: picks functions that call nothing, lifts them, builds the harness.
- `tools/recomp/harness.c`: runs each original on this CPU and its lifted C from the same random state, and compares all
  registers and memory (not flags). The image's data is read only and the test memory has unmapped space either side.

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
- ARM64: speed and memory ordering.
