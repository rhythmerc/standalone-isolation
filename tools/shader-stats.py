#!/usr/bin/env python3
"""What an Adreno 740's compiler makes of level.frag: how many registers, how many pixels' waves fit at once.

    tools/shader-stats.py --mesa <build> [--source <level.frag>] <name>=<DEFINE+DEFINE...> ...

On the PC, by Mesa's driver for Adreno (Turnip) on its drm-shim, a GPU that is not there; open-ac's docs/PLAN.md, "The
eyes' registers, by Mesa's compiler", says how to build it. Another compiler than Qualcomm's: it says which way a change
goes, not what the headset counts. Columns: waves at once a core, registers (vec4, full and half together),
instructions, conversions between half and full, texture reads.
"""
import argparse, os, pathlib, subprocess, tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SHADERS = ROOT / "src/render/shaders"
COLUMNS = [("Max Waves Per Core", "waves"), ("Registers used", "regs"), ("Instruction Count", "instr"), ("COV Count", "cov"), ("cat5 instructions", "tex")]


def spirv(source, defines, out):
    raw = out.with_suffix(".raw")
    subprocess.run(["glslangValidator", "-V", "--quiet", "--target-env", "vulkan1.1", *[f"-D{d}" for d in defines.split("+") if d], "-o", str(raw), str(source)], check=True)
    subprocess.run(["spirv-opt", "-O", str(raw), "-o", str(out)], check=True)


ap = argparse.ArgumentParser()
ap.add_argument("--mesa", required=True)
ap.add_argument("--source", default=str(SHADERS / "level.frag"))
ap.add_argument("forms", nargs="+")
a = ap.parse_args()
build = pathlib.Path(a.mesa).resolve()
env = dict(os.environ, VK_ICD_FILENAMES=str(build / "src/freedreno/vulkan/freedreno_devenv_icd.x86_64.json"),
           LD_PRELOAD=str(build / "src/freedreno/drm-shim/libfreedreno_noop_drm_shim.so"), FD_GPU_ID="740")
with tempfile.TemporaryDirectory() as tmp:
    t = pathlib.Path(tmp)
    subprocess.run(["cc", "-O1", "-o", str(t / "stats"), str(ROOT / "tools/shader_stats.c"), "-lvulkan"], check=True)
    spirv(SHADERS / "level.vert", "MULTIVIEW", t / "vert.spv")
    print(f"{'form':<20}" + "".join(f"{h:>8}" for _, h in COLUMNS))
    for f in a.forms:
        name, _, form = f.partition("=")
        spirv(a.source, form, t / "frag.spv")
        out = subprocess.run([str(t / "stats"), str(t / "vert.spv"), str(t / "frag.spv"), "1"], env=env, capture_output=True, text=True)
        stats, part = {}, None
        for line in out.stdout.splitlines():
            if line.startswith("== "): part = "FS (fragment)" in line
            elif part and ": " in line: k, _, v = line.strip().rpartition(": "); stats[k] = v
        if not stats: print(out.stderr[-500:])
        print(f"{name:<20}" + "".join(f"{stats.get(k, '?'):>8}" for k, _ in COLUMNS))
