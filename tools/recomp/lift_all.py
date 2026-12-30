"""Lifts all of the player's binary into C and builds it: lifted.so, which the runtime (runtime/pc.c) runs in its place.

  python lift_all.py <bin/AlienIsolation> <out folder> [--jobs 10] [--cc clang]

Or, for the headset, one of the libraries it comes with (image.py: LIBRARIES).

Everything written is derived from the game: it goes to an ignored folder and stays there.
"""
import argparse, bisect, collections, concurrent.futures, multiprocessing, os, pickle, re, shutil, struct, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from capstone.x86 import X86_OP_IMM
from image import Image
from lift import GameLifter, PASSING, PRELUDE, RUNTIME
HERE = os.path.dirname(os.path.abspath(__file__))
PC_OWN = ('pc_own.c', 'pc_probe.c', 'pc_films.c', 'own_view.c', 'terminal.c', 'ladder.c', 'carried.c', 'scene.c', 'steps.c', 'jump.c', 'sounds.c') # (the headset's side of it, for work without one)
EACH = 32768 # bytes of the original's code a file: by address, so that a function more or less leaves the others' files as they are
FLAGS = '-O2 -fPIC -fvisibility=hidden -fwrapv -fno-strict-aliasing -ffp-contract=off -fno-stack-protector -w'.split()

def add_unlisted(lifter):
    """Code without unwind entries, all of it hand-written: from each address it is known by (a symbol, a call or jump to it) to the next."""
    image = lifter.image
    listed = sorted(lifter.sizes.items())
    plt, plt_size = image.section('.plt')
    lifter.sizes.pop(plt, None)
    end = sum(image.section('.fini'))
    gaps = [(a + s, b) for (a, s), (b, _) in zip(listed, listed[1:]) if b - (a + s) > 15] # (less is padding)
    gaps.append((image.section('.fini')[0], end))
    gaps.append((image.section('.init')[0], sum(image.section('.init'))))
    inside = lambda va: next((g for g in gaps if g[0] <= va < g[1]), None)
    entry = struct.unpack_from('<Q', image.data, 24)[0] or image.section('.init')[0]
    if image.base: entry = image.section('.init')[0]
    starts = {va for _, va, kind in image.symbols() if va and inside(va)} | {entry, image.section('.init')[0], image.section('.fini')[0]}
    # Calls and jumps into the gaps: every four bytes that would be the distance to one, then the function around it read to be sure.
    text, text_size = image.section('.text')
    code = image.read(text, text_size)
    listed_at, around = [va for va, _ in listed], set()
    low, high, distance = gaps[-1][0], end, struct.Struct('<i').unpack_from
    for m in re.finditer(rb'[\xe8\xe9\x80-\x8f]', code[:-4]):
        to = text + m.end() + 4 + distance(code, m.end())[0]
        if low <= to < high and inside(to): around.add(listed[bisect.bisect_right(listed_at, text + m.start()) - 1])
    for va, size in around:
        if va == plt: continue
        for i in lifter.md.disasm(image.read(va, size), va):
            if (i.mnemonic == 'call' or i.mnemonic[0] == 'j') and i.operands[0].type == X86_OP_IMM:
                if not va <= i.operands[0].imm < va + size and inside(i.operands[0].imm): starts.add(i.operands[0].imm)
    # Pointers to it in what the program can write (the lists of what runs at the start and the end among them).
    for lo, size, _, off, flags in image.segments:
        if flags & 2: starts.update(p for p, in struct.iter_unpack('<Q', image.data[off:off + size // 8 * 8]) if low <= p < high and inside(p))
    # And what it calls itself, until nothing new turns up.
    while True:
        order = sorted(starts)
        for va, after in zip(order, order[1:] + [end]):
            lifter.sizes[va] = min(after, inside(va)[1]) - va
            for i in lifter.instructions(va):
                if (i.mnemonic == 'call' or i.mnemonic[0] == 'j') and i.operands and i.operands[0].type == X86_OP_IMM:
                    to = i.operands[0].imm
                    if (i.mnemonic == 'call' or not va <= to < va + lifter.sizes[va]) and inside(to): starts.add(to)
        if len(starts) == len(order): break
    return len(order)

def begin(args, by_file, sizes, by_hand):
    """In each process that writes: what it works from (they are started afresh, as Windows has no other way)."""
    global a, groups, lifter, imports, CLAMP, unlisted
    a, groups, unlisted = args, by_file, by_hand
    lifter = GameLifter(Image(a.binary))
    lifter.whole, lifter.sizes = True, sizes
    imports = lifter.image.imports()
    CLAMP = PRELUDE.splitlines()[-1] + '\n'

def bodies_at(k): return os.path.join(a.out, 'bodies', '%04d' % k)

def lift(k):
    """First, each function's statements, left in a file; what those that call it have to know of it is handed back."""
    bodies, traps, summaries, struct = [], collections.Counter(), {}, []
    for va in groups[k]:
        body = lifter.body(va)
        for trap in lifter.traps: traps[trap.split()[0]] += 1
        bodies.append((va, body))
        summaries[va] = lifter.summary(va, body, imports, True)
        if va in unlisted or lifter.keeps_struct(body, imports): struct.append(va)
    with open(bodies_at(k), 'wb') as f: pickle.dump(bodies, f)
    return traps, summaries, struct

def write(k):
    """Then the C, once it is known what every function is passed."""
    with open(os.path.join(a.out, 'bodies', 'signatures'), 'rb') as f: signatures, struct = cached(f)
    with open(bodies_at(k), 'rb') as f: bodies = pickle.load(f)
    out, needed, old = [], set(), set()
    for va, body in bodies:
        if va in struct:
            text, called = lifter.for_whole(va, body, imports)
            old |= called
            needed.add(va)
            text += lifter.way_in(va, signatures[va], keep=True)
        else:
            text, called = lifter.registers(va, body, signatures, imports, True)
            needed |= called
            old.add(va)
        out.append(text)
    path = os.path.join(a.out, 'src', 'part%04d.c' % k)
    uses = any(w in t for t in out for w in ('mm64[', 'sse_psadbw', 'sse_palignr', 'sse_mpsadbw'))
    text = '#include "guest.h"\n' + ('#include "mmx.h"\n' if uses else '') + CLAMP + PASSING + ''.join('void M_%X(CPU*);\n' % v for v in sorted(old)) + ''.join(lifter.head(v, signatures[v]) + ';\n' for v in sorted(needed)) + '\n'.join(out)
    if not os.path.exists(path) or open(path).read() != text: # (else its object stands)
        with open(path, 'w') as f: f.write(text)

known = None
def cached(f):
    global known
    if known is None: known = pickle.load(f)
    return known

def compile_one(k):
    source, to = os.path.join(a.out, 'src', 'part%04d.c' % k), os.path.join(a.out, 'obj', 'part%04d.o' % k)
    with open(source) as f: text = f.read()
    includes = ['guest.h', 'memory.h', 'vectors.h'] + ['x87.h'] * ('X87 ' in text or 'guest_x87' in text) + ['mmx.h'] * ('"mmx.h"' in text)
    newest = max(os.path.getmtime(p) for p in [source, *(os.path.join(HERE, 'runtime', h) for h in includes)])
    if os.path.exists(to) and os.path.getmtime(to) > newest: return 0
    if not a.count: print('.', end='', flush=True)
    return subprocess.run([a.cc, *TARGET, *FLAGS, '-I', RUNTIME, '-I', os.path.join(HERE, 'runtime'), '-c', source, '-o', to]).returncode

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('binary'); ap.add_argument('out')
    ap.add_argument('--jobs', type=int, default=10); ap.add_argument('--cc', default='clang')
    ap.add_argument('--target', help='what the compiler is to build for, where its name does not say')
    ap.add_argument('--count', action='store_true', help='say how many files are done, on a line of its own each time')
    ap.add_argument('--only-files', type=int, help='stop after so many files, to time them')
    a = ap.parse_args()
    TARGET = ['--target=' + a.target] if a.target else []
    arm64 = 'aarch64' in (a.target or os.path.basename(a.cc)) # for the headset: its CPU has cheap ordered reads and writes, and atomics
    if arm64: FLAGS += ['-march=armv8.4-a']
    began = time.time()
    for d in ('src', 'obj', 'bodies'): os.makedirs(os.path.join(a.out, d), exist_ok=True)
    lifter = GameLifter(Image(a.binary))
    lifter.whole = True
    imports = lifter.image.imports()
    listed = set(lifter.sizes)
    extra = add_unlisted(lifter)
    by_hand = frozenset(lifter.sizes) - listed
    order = sorted(lifter.sizes)
    first = lifter.image.base // EACH
    groups = [[] for _ in range(order[-1] // EACH - first + 1)]
    for va in order: groups[va // EACH - first].append(va)
    files = [k for k, g in enumerate(groups) if g][:a.only_files]
    largest = sorted(files, key=lambda k: -max(lifter.sizes[v] for v in groups[k])) # (these first: the others fill in beside them)
    print('%d functions (%d not in the unwind tables), %d files, %.0f s' % (len(order), extra, len(files), time.time() - began), flush=True)
    def counted(results, what, before=0, of=len(files)):
        for n, one in enumerate(results, before + 1):
            if a.count: print('%s %d %d' % (what, n, of), flush=True)
            yield one
    with multiprocessing.get_context('spawn').Pool(a.jobs, begin, (a, groups, lifter.sizes, by_hand)) as pool:
        traps, summaries, struct = collections.Counter(), {}, set()
        everything = largest if not a.only_files else sorted((k for k, g in enumerate(groups) if g), key=lambda k: -max(lifter.sizes[v] for v in groups[k]))
        for some, theirs, kept in counted(pool.imap_unordered(lift, everything), 'lifted', of=len(everything) + len(largest)): # (and written, below)
            traps += some
            summaries.update(theirs)
            struct.update(kept)
        signatures = lifter.signatures(summaries, struct)
        with open(os.path.join(a.out, 'bodies', 'signatures'), 'wb') as f: pickle.dump((signatures, struct), f)
        print('%d functions keep the old form, %.0f s' % (len(struct), time.time() - began), flush=True)
        del summaries
        for _ in counted(pool.imap_unordered(write, largest), 'lifted', len(everything), len(everything) + len(largest)): pass
    shutil.rmtree(os.path.join(a.out, 'bodies'))
    print('lifted, %.0f s; not translated (each traps if it is reached): %s' % (time.time() - began, dict(traps.most_common())), flush=True)
    table = os.path.join(a.out, 'src', 'table.c')
    with open(table, 'w') as f:
        f.write('#include <stdint.h>\ntypedef struct CPU CPU;\n')
        f.writelines('void M_%X();\n' % v for v in order)
        f.write('const uint32_t guest_count = %d;\nconst uint32_t guest_at[] = {%s};\n' % (len(order), ','.join('%#x' % v for v in order)))
        f.write('void (*const guest_lifted[])() = {%s};\n' % ','.join('M_%X' % v for v in order))
        text = lifter.image.section('.init')[0], sum(lifter.image.section('.fini'))
        f.write('const uint64_t guest_text[2] = {%#x, %#x}, guest_plt[2] = {%#x, %#x};\n' % (*text, imports and min(imports), max(imports) + 16))
    with open(table, 'a') as f: # (how runtime/quest.c finds it, in this library or another)
        f.write('typedef struct { uint32_t count; const uint32_t* at; void (*const* lifted)(); const uint64_t *text, *plt; } GuestImage;\n'
                '__attribute__((visibility("default"))) const GuestImage guest_image = {%d, guest_at, guest_lifted, guest_text, guest_plt};\n' % len(order))
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool: failed = sum(1 for r in counted(pool.map(compile_one, largest), 'compiled') if r)
    print('compiled, %.0f s; %d files failed' % (time.time() - began, failed), flush=True)
    if failed or a.only_files: sys.exit(failed != 0)
    objects = ['"%s"' % os.path.join(a.out, 'obj', 'part%04d.o' % k).replace(os.sep, '/') for k in files] # (as compilers read such a list, spaces and all)
    with open(os.path.join(a.out, 'objects'), 'w') as f: f.write('\n'.join(objects))
    if arm64: sys.exit() # (runtime/quest.c is linked with them by itself)
    subprocess.run([a.cc, *FLAGS, '-g', '-shared', '-I', RUNTIME, '-I', os.path.join(HERE, 'runtime'), table, *(os.path.join(HERE, 'runtime', f) for f in ('pc.c', *PC_OWN)),
                    '@' + os.path.join(a.out, 'objects'), '-Wl,-z,noexecstack', '-lm', '-ldl', '-lpthread', '-o', os.path.join(a.out, 'lifted.so')], check=True)
    print('linked, %.0f s' % (time.time() - began))
