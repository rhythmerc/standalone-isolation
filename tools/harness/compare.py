# compare.py <run.sh's out folder> <level folder of the install> [--viewer <program>] [-- <more for the viewer>]: draws the same places
# with our viewer, which needs a screen (a hidden one: env -u WAYLAND_DISPLAY gamescope --backend headless -W 1280 -H 720 -- python3 ...), and puts the two side by side: <name>_pair.png (the game left, ours right), and what they have on average.
import argparse, pathlib, subprocess
from PIL import Image, ImageStat

p = argparse.ArgumentParser()
p.add_argument("out", type=pathlib.Path)
p.add_argument("level", type=pathlib.Path)
p.add_argument("--viewer", default="build-xr/viewer")
p.add_argument("more", nargs="*")
a = p.parse_args()

for line in (a.out / "poses.in").read_text().splitlines():
    w = line.split()
    if len(w) < 6 or line[0] == "#" or not (a.out / (w[0] + ".ppm")).exists():
        continue
    theirs, ours = Image.open(a.out / (w[0] + ".ppm")), a.out / (w[0] + "_ours.ppm")
    run = subprocess.run([a.viewer, a.level, "--at", ",".join(w[1:4]), "--heading", w[4], "--pitch", w[5], "--size", "%dx%d" % theirs.size, "--shot", ours, *a.more],
                         capture_output=True, text=True, timeout=120)
    if run.returncode or not ours.exists():
        print(w[0], "ours failed:", (run.stderr or run.stdout)[-400:])
        continue
    mine = Image.open(ours).convert("RGB")
    both = Image.new("RGB", (theirs.width * 2 + 8, theirs.height), "white")
    both.paste(theirs, (0, 0)), both.paste(mine, (theirs.width + 8, 0))
    both.save(a.out / (w[0] + "_pair.png"))
    # the mean of each color, and the brightness (of 255) that a quarter, a half and nine tenths of the picture stay under
    for who, i in (("game", theirs), ("ours", mine)):
        h, n, under = i.convert("L").histogram(), i.width * i.height, []
        for part in (.25, .5, .9):
            at = total = 0
            while total + h[at] < part * n: total += h[at]; at += 1
            under.append(at)
        print("%-12s %s mean %s, under %s" % (w[0], who, " ".join("%5.1f" % m for m in ImageStat.Stat(i).mean), under))
