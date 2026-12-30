"""Lifts functions of the player's binary and compares each with the original on this CPU.

  python lift_test.py <bin/AlienIsolation> <out folder> [--calls] [--count 500] [--runs 20] [--seed 1]

Without --calls: functions that call nothing. With it: functions that call others, with everything they call lifted too.
Everything written is derived from the game: it goes to an ignored folder and stays there.
"""
import argparse, collections, concurrent.futures, os, random, re, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from image import Image
from lift import GameLifter, Unsupported, PRELUDE, PASSING, RUNTIME

ap = argparse.ArgumentParser()
ap.add_argument('binary'); ap.add_argument('out')
ap.add_argument('--calls', action='store_true'); ap.add_argument('--most', type=int, default=60, help='functions under one with calls')
ap.add_argument('--count', type=int, default=500); ap.add_argument('--runs', type=int, default=20)
ap.add_argument('--seed', type=int, default=1); ap.add_argument('--min', type=int, default=24)
ap.add_argument('--exact-reciprocals', action='store_true', help="the lifter's own rcpps and rsqrtps")
ap.add_argument('--record', action='store_true', help='what the originals did, for the ARM64 build to replay (record.bin)')
ap.add_argument('--arm64', help="the NDK's clang for it: builds lift_test_arm64 too")
ap.add_argument('--unlisted', action='store_true', help='the hand-written functions, which the unwind tables leave out')
ap.add_argument('--having', help='only functions with x87 instructions that start with one of these (fprem,...)')
ap.add_argument('--part', default='1/1', help='k/n: the k-th of n parts of the sample, each its own out folder')
ap.add_argument('--form', choices=['struct', 'registers', 'leftovers'], default='leftovers', help='how the fast form passes values. leftovers: registers, and what a function without a result happens to leave is handed on as well, so that it compares; to time it: registers')
ap.add_argument('--cc', default='clang', help='for the PC (gcc leaves the vector registers in memory, which the headset\'s build does not: it made the fast form look 1.5 times slower)')
a = ap.parse_args()

image = Image(a.binary)
lifter = GameLifter(image)
print('functions with unwind entries: %d, %.1f MB' % (len(lifter.sizes), sum(lifter.sizes.values()) / 1e6))

def under(va):
    """The function and all it calls, or None."""
    seen, todo = {va}, [va]
    while todo:
        to = lifter.callees(todo.pop())
        if to is None: return None
        todo += to - seen
        seen |= to
        if len(seen) > a.most: return None
    return seen

if a.unlisted:
    from lift_all import add_unlisted
    listed = set(lifter.sizes)
    add_unlisted(lifter)
X87 = re.compile(b'[\xd8-\xdf]')
random.seed(a.seed)
order = [v for v, size in lifter.sizes.items() if a.min <= size <= 4096]
random.shuffle(order)
part, parts = map(int, a.part.split('/'))
order = order[part - 1::parts]
if a.unlisted: order = sorted(set(lifter.sizes) - listed)[part - 1::parts]
if a.having: order = [v for v in lifter.sizes if any(i.mnemonic.startswith(tuple(a.having.split(','))) for i in (lifter.instructions(v) if v != 0x4e4eb0 and X87.search(image.read(v, lifter.sizes[v])) else ()))]
count = a.count // parts
picked, looked = {}, 0
for va in order:
    if len(picked) == count: break
    looked += 1
    tree = under(va)
    if tree and bool(lifter.callees(va)) == a.calls: picked[va] = tree
print('picked %d of %d looked at' % (len(picked), looked))

bodies, bad = {}, {}
for va in sorted(set().union(*picked.values())):
    try: bodies[va] = lifter.body(va)
    except (Unsupported, NotImplementedError) as e: bad[va] = str(e)
table = [va for va, tree in picked.items() if not tree & bad.keys()]
needed = sorted(set().union(*(picked[va] for va in table)))
for va in needed: # (what follows a function's last instruction: never reached)
    bodies[va] = re.sub(r'dispatch\(c, 0x([0-9A-F]+)ull\)', lambda m: m[0] if int(m[1], 16) in bodies else 'abort()', bodies[va])
rough = {va for va in needed if 'sse_rcp' in bodies[va] or 'sse_rsqrt' in bodies[va]}
print('lifted %d functions to test %d (%d instructions); not lifted %d' % (len(needed), len(table), sum(len(lifter.instructions(v)) for v in needed), len(bad)))
for name, n in collections.Counter(bad.values()).most_common(12): print('  %d: %s' % (n, name))

os.makedirs(a.out, exist_ok=True)
head = PRELUDE
if not a.exact_reciprocals:
    # rcpps and rsqrtps are rough on the CPU and exact in the lifter: the CPU's own here, so that nothing else hides
    # behind their difference.
    head += ('#ifdef __x86_64__\n#include <xmmintrin.h>\n'
             'static inline float cpu_rcp(float v) { return _mm_cvtss_f32(_mm_rcp_ss(_mm_set_ss(v))); }\n'
             'static inline float cpu_rsqrt(float v) { return _mm_cvtss_f32(_mm_rsqrt_ss(_mm_set_ss(v))); }\n'
             '#define sse_rcp cpu_rcp\n#define sse_rsqrt cpu_rsqrt\n#endif\n\n')
head += ''.join('void L_%X(CPU*); void M_%X(CPU*);\n' % (v, v) for v in needed)
if a.form != 'struct':
    summaries = {va: lifter.summary(va, bodies[va]) for va in needed}
    if a.form == 'leftovers': summaries = {va: (reads | {'rax', 'rdx', 0, 1}, calls, True) for va, (reads, calls, _) in summaries.items()}
    signatures = lifter.signatures(summaries)
    head += PASSING + ''.join(lifter.head(va, signatures[va]) + ';\n' for va in needed)
def fast(va): return lifter.local(va, bodies[va]) if a.form == 'struct' else lifter.registers(va, bodies[va], signatures)[0]
FILES = 6 # compiled at once
sources = [os.path.join(a.out, 'lifted%d.c' % k) for k in range(FILES)]
for k, path in enumerate(sources):
    with open(path, 'w') as f:
        f.write(head)
        for va in needed[k::FILES]: f.write(lifter.plain(va, bodies[va]) + '\n' + fast(va) + '\n')
sources.append(os.path.join(a.out, 'cases.c'))
with open(sources[-1], 'w') as f:
    f.write(head + 'typedef struct { uint64_t va; void (*lifted)(CPU*); void (*local)(CPU*); int rough; } Case;\nconst Case cases[] = {\n')
    f.writelines('{%#x, L_%X, M_%X, %d},\n' % (v, v, v, bool(picked[v] & rough)) for v in table)
    f.write('};\nconst int case_count = %d;\n' % len(table))
    f.write('typedef struct { uint64_t va, filesz, memsz, off; int flags; } Segment;\nconst Segment segments[] = {\n')
    f.writelines('{%#x, %#x, %#x, %#x, %d},\n' % s for s in image.segments)
    f.write('};\nconst int segment_count = %d;\n' % len(image.segments))
sources.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'harness.c'))

exe = os.path.join(a.out, 'lift_test')
FLAGS = os.environ.get('ISO_CFLAGS', '').split() + '-O2 -fPIE -fwrapv -fno-strict-aliasing -ffp-contract=off -w'.split()
def compile_one(job):
    compiler, source, to = job
    return subprocess.run([compiler, *FLAGS, '-I', RUNTIME, '-I', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'runtime'), '-c', source, '-o', to]).returncode
targets = [(a.cc, exe)] + ([(a.arm64, exe + '_arm64')] if a.arm64 else [])
jobs = [(cc, s, '%s.%d.o' % (to, k)) for cc, to in targets for k, s in enumerate(sources)]
with concurrent.futures.ThreadPoolExecutor(FILES) as pool:
    if any(list(pool.map(compile_one, jobs))): sys.exit('a build failed')
for cc, to in targets: subprocess.run([cc, '-pie', *(o for c, _, o in jobs if c == cc), '-lm', '-o', to], check=True)
sys.stdout.flush()
code = subprocess.run([exe, a.binary, str(a.runs)] + ([os.path.join(a.out, 'record.bin')] if a.record else [])).returncode
if code < 0: print('the harness itself died, by signal %d: nothing above counts' % -code)
sys.exit(code != 0)
