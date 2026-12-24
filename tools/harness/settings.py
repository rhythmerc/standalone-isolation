# settings.py <the game's engine_settings.xml> <to>: the same with one choice left for what is said here, so that the game has no other.
# The result is the game's file: it stays in out/. run.sh lays it over the original in the sandbox, read only.
import re, sys

ONLY = {"Depth of Field": "Off", "MotionBlur": "Off", "ChromaticAberrations": "Off", "FilmGrainIntensity": "0.0", "AntiAliasing": "Off",
        "Full Screen": "Windowed", "Windowed Resolution": "1280x720", "Vertical Sync": "Off", "Level of Detail": "Ultra",
        "Texture Filtering": "Anisotropic 16x", "Streaming Texture Heap Size": "Ultra"}

said, stack, out = set(), [], []
text = re.sub(r"<!--.*?-->", "", open(sys.argv[1], encoding="latin-1").read(), flags=re.S)
skip = False
for line in text.splitlines():
    if skip:
        skip = "</Quality>" not in line
        continue
    if m := re.search(r'<Setting name="([^"]+)"', line):
        stack.append(m[1])
    if m := re.search(r'<Quality name="([^"]+)"', line):
        only = ONLY.get(stack[-1])
        if only and m[1] != only:
            skip = "/>" not in line
            continue
        if only:
            said.add(stack[-1])
    if "</Setting>" in line:
        stack.pop()
    out.append(line)
if missing := set(ONLY) - said:
    sys.exit("not found: " + ", ".join(sorted(missing)))
open(sys.argv[2], "w", encoding="latin-1").write("\n".join(out) + "\n")
