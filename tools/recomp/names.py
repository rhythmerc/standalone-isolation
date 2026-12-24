"""names.py <lifted.so> < log: the runtime's trails with the game's function addresses in place of the library's."""
import bisect, re, subprocess, sys
names = sorted((int(l.split()[0], 16), l.split()[2]) for l in subprocess.run(['nm', '--defined-only', sys.argv[1]], capture_output=True, text=True).stdout.splitlines() if l.split()[1] in 'tT')
at = [a for a, _ in names]
def name(m):
    k = bisect.bisect_right(at, int(m[0], 16)) - 1
    return names[k][1] if 0 <= k and int(m[0], 16) < at[-1] + 4096 else m[0]
for line in sys.stdin.read().splitlines(True): print(re.sub(r'0x[0-9a-f]+', name, line) if line.startswith('trail:') else re.sub(r'lifted\.so\+(0x[0-9a-f]+)', lambda m: 'lifted.so+%s = %s' % (m[1], name([m[1]])), line), end='')
