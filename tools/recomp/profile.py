"""profile.py <profile.txt> [lifted.so] [binary]: runtime/frames.c's samples added up, by thread, by file and by function. A lifted
function has the original's address in its name (M_...); the original's own samples are put to functions by the unwind list."""
import bisect, collections, os, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
rows = [l.rstrip('\n').split(' ', 2) for l in open(sys.argv[1])]
names = {}
def table(path):
    if path not in names:
        out = subprocess.run(['nm', '--defined-only', path], capture_output=True, text=True).stdout or subprocess.run(['nm', '-D', '--defined-only', path], capture_output=True, text=True).stdout
        names[path] = sorted((int(l.split()[0], 16), l.split()[2]) for l in out.splitlines() if len(l.split()) == 3 and l.split()[1] in 'tTwWi')
    return names[path]
if len(sys.argv) > 3:
    from image import Image
    names['game'] = sorted((va, 'M_%X' % va) for va, _ in Image(sys.argv[3]).functions())
def name(path, at):
    t = names['game'] if path.endswith('AlienIsolation') and 'game' in names else table(sys.argv[2]) if path.endswith('lifted.so') else table(path) if os.path.exists(path) else []
    k = bisect.bisect_right(t, (at, '~')) - 1
    return t[k][1] if k >= 0 else hex(at)
total = len(rows) or 1
def show(title, counter, most): print(title), [print('  %5.1f%%  %s' % (100 * n / total, k)) for k, n in counter.most_common(most)]
print(len(rows), 'samples')
show('threads', collections.Counter(r[0] for r in rows), 8)
show('files', collections.Counter(os.path.basename(r[2]) for r in rows), 8)
show('functions', collections.Counter(name(r[2], int(r[1], 16)) + '  ' + os.path.basename(r[2]) + '  ' + r[0].split(':')[0] for r in rows), 25)
