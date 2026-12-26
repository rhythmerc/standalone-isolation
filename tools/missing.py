#!/usr/bin/env python3
"""What the game shows and we do not draw, over all its levels, from the level files alone (docs/RENDERER.md, "What is not drawn").

    tools/missing.py VIEWER GAME [LEVEL ...]

VIEWER: the built viewer. GAME: the player's own installed copy, only read. Prints one line for each kind, new ones first; ends with 1 if
there are new ones or a level could not be read. A level by itself, or a recording of the running game: viewer LEVEL --missing [--live FILE].
"""
import collections, concurrent.futures, pathlib, re, subprocess, sys

LINE = re.compile(r"^(NEW|to do|settled) +family (-?\d+), (\d+) things(.*)$")


def look(viewer, level):
    try:
        run = subprocess.run([viewer, str(level), "--missing"], capture_output=True, text=True, errors="replace", timeout=200)
    except subprocess.TimeoutExpired:
        return level, None, "took too long"
    told = [LINE.match(x) for x in run.stdout.splitlines()]
    done = any(x.startswith("missing: ") and " kinds, " in x for x in run.stdout.splitlines())
    return level, [m.groups() for m in told if m] if done else None, (run.stderr or run.stdout).strip()[-200:]


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    top = pathlib.Path(sys.argv[2]) / "share/data/data/env/production"
    levels = [top / x for x in sys.argv[3:]] or sorted(p.parent.parent for p in top.rglob("*") if p.name.lower() == "reds.bin")
    if not levels:
        sys.exit(f"no levels under {top}")
    kinds, failed = collections.defaultdict(dict), []
    with concurrent.futures.ThreadPoolExecutor(3) as pool:  # (each holds a level on the graphics card)
        for level, told, why in pool.map(lambda x: look(sys.argv[1], x), levels):
            if told is None:
                failed.append(f"{level.relative_to(top)}: {why}")
            for state, family, count, rest in told or ():
                kinds[state, int(family), rest.strip(" ;:")][str(level.relative_to(top))] = int(count)
    order = {"NEW": 0, "to do": 1, "settled": 2}
    for (state, family, rest), of in sorted(kinds.items(), key=lambda k: (order[k[0][0]], -sum(k[1].values()))):
        most = max(of, key=of.get)
        print(f"{state:8} {family:3} {sum(of.values()):6} things in {len(of):2} levels, most in {most} ({of[most]})  {rest}")
    for x in failed:
        print("NOT READ", x)
    print(f"{len(levels) - len(failed)} of {len(levels)} levels read")
    sys.exit(1 if failed or any(k[0] == "NEW" for k in kinds) else 0)


if __name__ == "__main__":
    main()
