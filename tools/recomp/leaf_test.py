"""Lifts leaf functions of the player's binary and compares each with the original on this CPU.

  PCRECOMP=<checkout> python leaf_test.py <bin/AlienIsolation> <out folder> [--count 500] [--runs 20] [--seed 1]

Everything written is derived from the game: it goes to an ignored folder and stays there.
"""
import argparse, collections, os, random, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
PCRECOMP = os.environ['PCRECOMP']
sys.path.insert(0, os.path.join(PCRECOMP, 'tools', 'lift'))
from image import Image
from capstone import Cs, CS_ARCH_X86, CS_MODE_64
from capstone.x86 import X86_OP_IMM
from lift64_cpu import Lifter

ap = argparse.ArgumentParser()
ap.add_argument('binary'); ap.add_argument('out')
ap.add_argument('--count', type=int, default=500); ap.add_argument('--runs', type=int, default=20)
ap.add_argument('--seed', type=int, default=1); ap.add_argument('--min', type=int, default=24)
ap.add_argument('--exact-reciprocals', action='store_true', help="the lifter's own rcpps and rsqrtps")
ap.add_argument('--part', default='1/1', help='k/n: the k-th of n parts of the sample, each its own out folder')
a = ap.parse_args()

image = Image(a.binary)
functions = image.functions()
print('functions with unwind entries: %d, %.1f MB' % (len(functions), sum(s for _, s in functions) / 1e6))
md = Cs(CS_ARCH_X86, CS_MODE_64); md.detail = True
OUTSIDE = ('syscall', 'cpuid', 'rdtsc', 'int', 'hlt', 'ud2')

def leaf(va, size):
    end, at = va + size, va
    for i in md.disasm(image.read(va, size), va):
        at = i.address + i.size
        if i.mnemonic == 'call' or i.mnemonic.startswith(OUTSIDE) or 'fs:' in i.op_str or 'gs:' in i.op_str:
            return False
        if i.mnemonic[0] == 'j' and (i.operands[0].type != X86_OP_IMM or not va <= i.operands[0].imm < end):
            return False
    return at == end

random.seed(a.seed)
order = [f for f in functions if a.min <= f[1] <= 4096]
random.shuffle(order)
picked, looked = [], 0
for f in order:
    if len(picked) == a.count: break
    looked += 1
    if leaf(*f): picked.append(f)
print('leaves of %d bytes or more: %d of %d looked at' % (a.min, len(picked), looked))

part, parts = map(int, a.part.split('/'))
picked = picked[part - 1::parts]
os.makedirs(a.out, exist_ok=True)
lifter = Lifter(image.high - image.low, image.read, image.low)
bodies, table, todo, errors, instructions = [], [], collections.Counter(), collections.Counter(), 0
for va, size in picked:
    try:
        body = lifter.lift_function(image.read(va, size), va)
    except Exception as e:
        errors[str(e).split(' at ')[0]] += 1
        continue
    lines = [l for l in body.splitlines() if 'RECOMP_TODO' in l]
    if lines:
        todo[lines[0].split('"')[1] if '"' in lines[0] else lines[0].strip()[:60]] += 1
        continue
    instructions += sum(1 for _ in md.disasm(image.read(va, size), va))
    bodies.append(body); table.append(va)
print('lifted %d (%d instructions); with an instruction not translated %d, lifter errors %d'
      % (len(table), instructions, sum(todo.values()), sum(errors.values())))
for name, n in (todo + errors).most_common(12): print('  %d: %s' % (n, name))

with open(os.path.join(a.out, 'lifted.c'), 'w') as f:
    f.write('#include "cpu64.h"\n\n')
    if not a.exact_reciprocals:
        # rcpps and rsqrtps are rough on the CPU and exact in the lifter: the CPU's own here, so that nothing else hides
        # behind their difference.
        f.write('#include <xmmintrin.h>\n'
                'static inline float cpu_rcp(float v) { return _mm_cvtss_f32(_mm_rcp_ss(_mm_set_ss(v))); }\n'
                'static inline float cpu_rsqrt(float v) { return _mm_cvtss_f32(_mm_rsqrt_ss(_mm_set_ss(v))); }\n'
                '#define sse_rcp cpu_rcp\n#define sse_rsqrt cpu_rsqrt\n\n')
    f.write('\n\n'.join(bodies) + '\n\n')
    f.write('typedef struct { uint64_t va; void (*lifted)(CPU*); } Case;\nconst Case cases[] = {\n')
    f.writelines('{%#x, L_%012X},\n' % (v, v) for v in table)
    f.write('};\nconst int case_count = %d;\n' % len(table))
    f.write('typedef struct { uint64_t va, filesz, memsz, off; int flags; } Segment;\nconst Segment segments[] = {\n')
    f.writelines('{%#x, %#x, %#x, %#x, %d},\n' % s for s in image.segments)
    f.write('};\nconst int segment_count = %d;\n' % len(image.segments))
exe = os.path.join(a.out, 'leaf_test')
flags = '-O1 -g -fPIE -pie -fwrapv -fno-strict-aliasing -ffp-contract=off -w'.split()
subprocess.run(['gcc', *flags, '-I', os.path.join(PCRECOMP, 'runtime', 'recomp64_cpu'), '-I', a.out,
                os.path.join(os.path.dirname(os.path.abspath(__file__)), 'harness.c'), os.path.join(a.out, 'lifted.c'),
                '-lm', '-Wl,--unresolved-symbols=ignore-all', '-o', exe], check=True)
code = subprocess.run([exe, a.binary, str(a.runs)]).returncode
if code < 0: print('the harness itself died, by signal %d: nothing above counts' % -code)
sys.exit(code != 0)
