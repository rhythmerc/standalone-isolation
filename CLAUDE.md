# standalone-isolation: notes for Claude

- **What this is**: a runtime, renderer and tools that run the player's own installed copy of Alien: Isolation on a
  Meta Quest 3. Read `docs/PLAN.md` first.
- **Hybrid**: the game's code is statically recompiled on the player's machine from their own copy; the renderer is
  ours, on revisited-engine. The game itself is not rewritten from scratch.
- **Never commit** the game's files, anything extracted from them, or generated code (lifter output, disassembly,
  decompiler output). Outputs go to `out/` or `generated/`, both ignored. Tests build their own small files.
- **Copy protection and Steam ownership checks** are left as they are.
- **Target binary**: Feral's Linux build, `bin/AlienIsolation`, x86-64 ELF, BuildID
  4ba52f69a9166dedb039c705b7300a9417a8a5f2. Tools check the BuildID before using addresses.
- **Formats**: CathodeLib (MIT) is the reference; keep its notice where code is ported. Facts go in `docs/formats`.
- **Reference copies**: the install is read only. Never write to it.
