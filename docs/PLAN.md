# Plan

standalone-isolation runs the player's own installed copy of Alien: Isolation natively on a Meta Quest 3, in VR.

## Approach

A hybrid:

- **The game's code** is statically recompiled to ARM64 on the player's machine, from their own copy. It is not
  rewritten from scratch.
- **The renderer** is ours, on revisited-engine (shared with open-ac). It takes the scene from the game (objects,
  materials, lights, cameras) rather than translating its Direct3D calls.
- **The repository** holds our runtime, renderer and tools only: no game code, generated code or assets. Copy
  protection and Steam ownership checks are left as they are.

## The target binary

Feral's Linux build, `bin/AlienIsolation`, BuildID `4ba52f69a9166dedb039c705b7300a9417a8a5f2`. Measured 2026-12-23:

| Fact | Value |
|---|---|
| Format | x86-64 ELF, not position independent, stripped |
| `.text` | 32 MB, 8.12M instructions |
| Unwind entries (FDEs) | 134,979: close to a function list |
| Direct and indirect calls | 575,503 in all, 81,753 of them indirect |
| Indirect jumps | 13,172 (includes the PLT's and tail calls) |
| `lock` prefixed | 14,199 |
| x87 / AVX | 543 / 1,065 (a linear disassembly: some may be data) |
| Graphics | Direct3D 11 style engine code over Feral's own layer to desktop OpenGL |

## Phases

Setup on the headset alone and from a PC: `docs/SETUP.md`. How the game's scene reaches our renderer: `docs/SCENE.md`. MU-TH-UR's room: `docs/MOTHER.md`.

| Phase | Work | Done when |
|---|---|---|
| 0. Feasibility | Lift some hundreds of functions and compare them with the originals; find the boundary between engine and renderer; the PC game as a reference | Lifted code matches; the cut is known |
| 1. Map viewer | Level loader, geometry, materials, lights; PC, then Quest | `tech_hub` walked in the headset at 36 fps |
| 2. Headless recomp | The whole binary lifted, renderer stubbed; x86-64 first, then ARM64 | A level loads and ticks on the Quest |
| 3. Joined | Live scene, characters, animation, particles, UI in our renderer | First mission playable on a flat panel |
| 4. MotherVR parity | Stereo, head tracking, gamepad, recentering, comfort, readable UI | Campaign playable start to finish |
| 5. GRAND MotherVR features | Hands and 6DoF aiming, holsters, throwing, room scale | Each behind its own switch |

Phases 1 and 2 can run side by side. The VR mods are Windows DLLs: their features are written anew from how they behave.

## Rendering

- 36 fps drawn, 72 shown, with Application SpaceWarp. open-ac found the GPU full at about 24 ms, not 27.8.
- open-ac's temporal upscaler and steady-edge motion vectors are the starting point. New here: motion for skinned
  characters, doors and hands; smoke and other transparency.

## Risks

1. Memory ordering: x86 code may rely on ordering ARM does not give. Conservative first, relaxed where measured.
2. CPU time of lifted code: small functions take 1.5 to 3 times the PC's own on the Quest (RECOMP.md); a whole frame is unknown.
3. Many small lights, shadows and smoke carry the look, and are expensive on a tiled GPU.
4. Physics and AI at a 36 Hz step.

## Open

- Feral's Android version: its architecture, graphics API and licence checks are not confirmed. Look before phase 2.
- Whether the Quest 3 samples BC textures directly, or they need transcoding to ASTC.
