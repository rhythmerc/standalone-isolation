# Recompiling the game's code

The lifter under test is pcrecomp's `lift64_cpu.py` (https://github.com/sp00nznet/pcrecomp, MIT), used from its own
checkout (`PCRECOMP`). It turns each x86-64 function into C over a CPU struct. Output is derived from the game: it goes to
`out/` and is never committed.

- `tools/recomp/image.py`: the binary's segments, and its functions from the unwind tables. Checks the BuildID.
- `tools/recomp/leaf_test.py`: picks functions that call nothing, lifts them, builds the harness.
- `tools/recomp/harness.c`: is to run each original on the CPU and its lifted C from the same state, and compare
  registers and memory.

## Known (2026-12-23)

- 134,979 functions have unwind entries, covering 30.8 MB of the 32 MB of `.text`.
- Of 500 leaf functions of 24 bytes or more (seed 1), 496 lift to C that compiles: 21,468 instructions. The other four
  need `bswap` on a 32-bit register, `cvttpd2dq`, and `div` and `idiv` with a true 128-bit numerator.

## Not known yet

- **Whether the lifted C behaves as the originals.** The harness builds but has compared nothing: it stops at its own
  layout check, because its assembly puts the vector registers at byte 192 of the CPU struct and they are at 184.
- Functions with calls, indirect jumps, thread-local storage (`fs:`), exceptions.
- ARM64: speed and memory ordering.
