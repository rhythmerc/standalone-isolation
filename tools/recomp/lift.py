"""pcrecomp's x86-64 lifter, with what this game's code needs besides: calls straight to the function called, GCC's switch
tables, a few more instructions, and a form of each function that keeps its registers in locals."""
import os, re, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'pcrecomp', 'tools', 'lift'))
from capstone.x86 import X86_OP_IMM, X86_OP_MEM, X86_OP_REG
import lift64_cpu
from lift64_cpu import Lifter

RUNTIME = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'pcrecomp', 'runtime', 'recomp64_cpu')
REGISTERS = 'rax rcx rdx rbx rsp rbp rsi rdi r8 r9 r10 r11 r12 r13 r14 r15'.split()
ARGUMENTS = 'rdi rsi rdx rcx r8 r9 rax r10 rsp'.split() # (rax: how many vectors a variadic call has; r10: a nested function's)
RESULTS = ['rax', 'rdx']
OUTSIDE = ('syscall', 'cpuid', 'rdtsc', 'int', 'hlt', 'ud2', 'xgetbv')
PLAIN_HELPERS = re.compile(r'^(flags_\w+|op_(shl|shr|sar|rol|ror|inc|dec|neg|bsf|bsr|imul\w*)|push64|pop64|sse_compare|dispatch)$')


class Unsupported(Exception):
    pass


class GameLifter(Lifter):
    def __init__(self, image):
        super().__init__(image.high - image.low, image.read, image.low)
        self.image = image
        self.sizes = dict(image.functions())
        self.known = {}

    def instructions(self, va):
        return list(self.md.disasm(self.image.read(va, self.sizes[va]), va))

    def callees(self, va):
        """The functions this one calls or jumps to by address; None if it does something the tests cannot follow: a call
        through a pointer or into another library, thread-local storage, the system."""
        if va in self.known: return self.known[va]
        found, inside = set(), range(va, va + self.sizes[va])
        insns = self.instructions(va)
        if not insns or insns[-1].address + insns[-1].size != va + self.sizes[va]: found = None
        for n, i in enumerate(insns if found is not None else ()):
            if i.mnemonic.startswith(OUTSIDE) or 'fs:' in i.op_str or 'gs:' in i.op_str: found = None
            elif i.mnemonic == 'call' or i.mnemonic[0] == 'j':
                o = i.operands[0]
                if o.type == X86_OP_IMM:
                    if i.mnemonic == 'call' or o.imm not in inside:
                        if o.imm in self.sizes: found.add(o.imm)
                        else: found = None
                elif i.mnemonic == 'call' or not self.table(insns, n): found = None
            if found is None: break
        self.known[va] = found
        return found

    def table(self, insns, n):
        """The targets of a jump through a table of addresses: jmp [r*8 + table], or a mov of that and a jmp r."""
        o = insns[n].operands[0]
        if o.type == X86_OP_REG:
            for p in reversed(insns[max(0, n - 12):n]):
                if p.operands and p.operands[0].type == X86_OP_REG and p.operands[0].reg == o.reg:
                    if p.mnemonic != 'mov': return []
                    o = p.operands[1]
                    break
        if o.type != X86_OP_MEM or o.mem.base or not o.mem.index or o.mem.scale != 8: return []
        starts, targets = {i.address for i in insns}, []
        while len(targets) < 4096:
            try: to = int.from_bytes(self.image.read(o.mem.disp + 8 * len(targets), 8), 'little')
            except KeyError: break
            if to not in starts: break
            targets.append(to)
        return targets

    def translate(self, insn, labels):
        m, ops = insn.mnemonic, insn.operands
        if m in ('div', 'idiv') and ops[0].size == 8:
            sign, kind = ('', '__int128') if m == 'idiv' else ('u', 'unsigned __int128')
            return ['{ %s _n = (%s)(((unsigned __int128)c->rdx << 64) | c->rax); %sint64_t _d = (%sint64_t)(%s);'
                    ' c->rax = (uint64_t)(_n / _d); c->rdx = (uint64_t)(_n %% _d); }' % (kind, kind, sign, sign, self.src(insn, ops[0]))]
        if m == 'bswap':
            return [self.dst_write(insn, ops[0], '__builtin_bswap%d(%s)' % (ops[0].size * 8, self.src(insn, ops[0])))]
        lanes = {
            'pmuludq': ('u64', 2, '(uint64_t)_d.u32[{a}] * _s.u32[{a}]', 2),
            'pmaddubsw': ('i16', 8, 'clamp16((int)_d.u8[{a}] * _s.i8[{a}] + (int)_d.u8[{b}] * _s.i8[{b}])', 2),
            'pmulhrsw': ('i16', 8, '(int16_t)((((int32_t)_d.i16[{a}] * _s.i16[{a}] >> 14) + 1) >> 1)', 1),
        }.get(m)
        if lanes and self._is_xmm(ops[0]):
            field, count, value, step = lanes
            k = self._xi(ops[0])
            return ['{ XMM _d = c->xmm[%d], _s = %s; %s }' % (k, self._xm(insn, ops[1]), ' '.join(
                'c->xmm[%d].%s[%d] = %s;' % (k, field, i, value.format(a=i * step, b=i * step + 1)) for i in range(count)))]
        if m == 'cvttpd2dq':
            k = self._xi(ops[0])
            return ['{ XMM _s = %s; int32_t _a = sse_cvtt_i32(_s.f64[0]), _b = sse_cvtt_i32(_s.f64[1]);'
                    ' c->xmm[%d].i32[0] = _a; c->xmm[%d].i32[1] = _b; c->xmm[%d].u64[1] = 0; }' % (self._xm(insn, ops[1]), k, k, k)]
        return super().translate(insn, labels)

    def body(self, va):
        """The function's statements: labels, and dispatch(c, address) where it calls, followed by return where it jumps."""
        insns = self.instructions(va)
        self.jumptables = {}
        starts = {i.address for i in insns}
        labels = {i.operands[0].imm for i in insns if i.mnemonic[0] == 'j' and i.operands[0].type == X86_OP_IMM} & starts
        tables = {i.address: self.table(insns, n) for n, i in enumerate(insns) if i.mnemonic == 'jmp' and i.operands[0].type != X86_OP_IMM}
        for t in tables.values(): labels.update(t)
        out = []
        for i in insns:
            if i.address in labels: out.append('L_%X:;' % i.address)
            if i.address in tables:
                lines = ['{ uint64_t _ct = %s;' % self._target(i, i.operands[0]), '  switch (_ct) {'] if tables[i.address] else ['{ uint64_t _ct = %s;' % self._target(i, i.operands[0])]
                if tables[i.address]: lines += ['  case 0x%X: goto L_%X;' % (t, t) for t in sorted(set(tables[i.address]))] + ['  }']
                lines += ['  dispatch(c, _ct); return; }']
            else: lines = self.translate(i, labels)
            for line in lines:
                if 'RECOMP_TODO' in line: raise Unsupported('%s %s' % (i.mnemonic, i.op_str))
                line = re.sub(r' ?c->rip = \w+;', '', line)
                out.append('    ' + re.sub(r'goto L_0*([0-9A-F]+);', r'goto L_\1;', line))
        if insns[-1].mnemonic.split()[-1] not in ('ret', 'jmp', 'ud2'):
            out.append('    dispatch(c, 0x%Xull); return;' % (va + self.sizes[va]))
        return '\n'.join(out)

    def plain(self, va, body):
        """L_: every register read from and written to the CPU struct, as it goes."""
        return 'void L_%X(CPU *c)\n{\n%s\n}\n' % (va, re.sub(r'dispatch\(c, 0x([0-9A-F]+)ull\)', r'L_\1(c)', body))

    def local(self, va, body):
        """M_: registers and flags in a CPU of its own, which the compiler takes apart. Through the CPU struct go only what
        the System V convention passes: arguments in, results out. The registers a call may change keep their old values
        here, and those it must keep never leave: what a function saves of them on its stack is 0."""
        used = set(re.findall(r'c->(r\w+)', body)) & set(REGISTERS) | {'rsp'}
        if any(not PLAIN_HELPERS.match(h) for h in re.findall(r'(\w+)\(c[,)]', body)): used = set(REGISTERS) # (one may use others)
        xmm = {int(n) for n in re.findall(r'xmm\[(\d+)\]', body)}
        def copy(to, of, registers, vectors):
            return ' '.join(['%s%s = %s%s;' % (to, r, of, r) for r in registers if r in used] + ['%sxmm[%d] = %sxmm[%d];' % (to, n, of, n) for n in vectors if n in xmm])
        call = lambda to: '{ OUT; %s; BACK; }' % to
        body = re.sub(r'dispatch\(c, 0x([0-9A-F]+)ull\); return;', r'{ OUT; M_\1(cpu); return ; }', body)
        body = re.sub(r'dispatch\(c, _ct\); return;', '{ OUT; dispatch(cpu, _ct); return ; }', body)
        body = re.sub(r'\breturn;', 'goto done;', body)
        body = re.sub(r'dispatch\(c, 0x([0-9A-F]+)ull\);', lambda m: call('M_%s(cpu)' % m[1]), body)
        body = re.sub(r'dispatch\(c, _ct\);', call('dispatch(cpu, _ct)'), body)
        return ('#define OUT %s\n#define BACK %s own.rsp += 8;\nvoid M_%X(CPU *cpu)\n{\n    CPU own = {0}; CPU *const c = &own;\n'
                '    own.mxcsr = cpu->mxcsr; %s\n%s\ndone:;\n    %s\n}\n#undef OUT\n#undef BACK\n'
                % (copy('cpu->', 'own.', ARGUMENTS, range(8)), copy('own.', 'cpu->', RESULTS, range(2)), va,
                   copy('own.', 'cpu->', ARGUMENTS, range(8)), body, copy('cpu->', 'own.', RESULTS + ['rsp'], range(2))))


# The helpers must be inlined, all of them: one call that takes the address of a function's registers keeps them in memory.
# The image is where the original has it, so the distance between them is a constant 0.
PRELUDE = '''#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define inline inline __attribute__((always_inline))
#include "cpu64.h"
#define g_image_delta 0
static inline int16_t clamp16(int v) { return (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }
'''
