"""Lifts leaf functions of the player's binary and compares each with the original on this CPU.

  PCRECOMP=<checkout> python leaf_test.py <bin/AlienIsolation> <out folder> [--count 500] [--runs 20] [--seed 1]

Everything written is derived from the game: it goes to an ignored folder and stays there.
"""
import argparse, collections, os, random, re, subprocess, sys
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
ap.add_argument('--record', action='store_true', help='what the originals did, for the ARM64 build to replay (record.bin)')
ap.add_argument('--arm64', help="the NDK's clang for it: builds leaf_test_arm64 too")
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

REGISTERS = 'rax rcx rdx rbx rsp rbp rsi rdi r8 r9 r10 r11 r12 r13 r14 r15'.split()
PLAIN_HELPERS = re.compile(r'^(flags_\w+|op_(shl|shr|sar|rol|ror|inc|dec|neg|imul\w*)|push64|pop64)$')

def with_locals(body, va):
    """The lifted function with its registers and flags in a CPU of its own, which the compiler takes apart: only the
    registers it uses are read at the start and written at the end. No flag outlives a function (the ABI)."""
    used = set(re.findall(r'c->(r\w+)', body)) & set(REGISTERS) | {'rsp'}
    if any(not PLAIN_HELPERS.match(h) for h in re.findall(r'(\w+)\(c[,)]', body)): used = set(REGISTERS) # (one may use others)
    xmm = sorted({int(n) for n in re.findall(r'xmm\[(\d+)\]', body)})
    copy = lambda to, of: ' '.join(['%s%s = %s%s;' % (to, r, of, r) for r in REGISTERS if r in used] + ['%sxmm[%d] = %sxmm[%d];' % (to, n, of, n) for n in xmm])
    head, rest = body.split('{', 1)
    rest = re.sub(r'^    c->rip = \w+;\n', '', rest, flags=re.M)
    rest = re.sub(r'\breturn;', 'goto done;', rest[:rest.rindex('}')])
    # (a label may not end a block without a statement)
    return ('void M_%012X(CPU *cpu)\n{\n    CPU own; CPU *const c = &own; own.mxcsr = cpu->mxcsr; own.cf = own.zf = own.sf = own.of = own.pf = own.af = 0;\n    %s\n%s\ndone:;\n    %s\n}\n'
            % (va, copy('own.', 'cpu->'), rest, copy('cpu->', 'own.')))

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
    bodies.append(body); bodies.append(with_locals(body, va)); table.append((va, 'sse_rcp' in body or 'sse_rsqrt' in body))
print('lifted %d (%d instructions); with an instruction not translated %d, lifter errors %d'
      % (len(table), instructions, sum(todo.values()), sum(errors.values())))
for name, n in (todo + errors).most_common(12): print('  %d: %s' % (n, name))

with open(os.path.join(a.out, 'lifted.c'), 'w') as f:
    f.write('#include "cpu64.h"\n\n')
    if not a.exact_reciprocals:
        # rcpps and rsqrtps are rough on the CPU and exact in the lifter: the CPU's own here, so that nothing else hides
        # behind their difference.
        f.write('#ifdef __x86_64__\n#include <xmmintrin.h>\n'
                'static inline float cpu_rcp(float v) { return _mm_cvtss_f32(_mm_rcp_ss(_mm_set_ss(v))); }\n'
                'static inline float cpu_rsqrt(float v) { return _mm_cvtss_f32(_mm_rsqrt_ss(_mm_set_ss(v))); }\n'
                '#define sse_rcp cpu_rcp\n#define sse_rsqrt cpu_rsqrt\n#endif\n\n')
    f.write('\n\n'.join(bodies) + '\n\n')
    f.write('typedef struct { uint64_t va; void (*lifted)(CPU*); void (*local)(CPU*); int rough; } Case;\nconst Case cases[] = {\n')
    f.writelines('{%#x, L_%012X, M_%012X, %d},\n' % (v, v, v, rough) for v, rough in table)
    f.write('};\nconst int case_count = %d;\n' % len(table))
    f.write('typedef struct { uint64_t va, filesz, memsz, off; int flags; } Segment;\nconst Segment segments[] = {\n')
    f.writelines('{%#x, %#x, %#x, %#x, %d},\n' % s for s in image.segments)
    f.write('};\nconst int segment_count = %d;\n' % len(image.segments))
exe = os.path.join(a.out, 'leaf_test')
flags = '-O2 -fPIE -pie -fwrapv -fno-strict-aliasing -ffp-contract=off -w'.split()
subprocess.run(['gcc', *flags, '-I', os.path.join(PCRECOMP, 'runtime', 'recomp64_cpu'), '-I', a.out,
                os.path.join(os.path.dirname(os.path.abspath(__file__)), 'harness.c'), os.path.join(a.out, 'lifted.c'),
                '-lm', '-Wl,--unresolved-symbols=ignore-all', '-o', exe], check=True)
if a.arm64:
    subprocess.run([a.arm64, *flags, '-I', os.path.join(PCRECOMP, 'runtime', 'recomp64_cpu'), '-I', a.out,
                    os.path.join(os.path.dirname(os.path.abspath(__file__)), 'harness.c'), os.path.join(a.out, 'lifted.c'),
                    '-lm', '-Wl,--unresolved-symbols=ignore-all', '-o', exe + '_arm64'], check=True)
code = subprocess.run([exe, a.binary, str(a.runs)] + ([os.path.join(a.out, 'record.bin')] if a.record else [])).returncode
if code < 0: print('the harness itself died, by signal %d: nothing above counts' % -code)
sys.exit(code != 0)
