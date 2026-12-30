"""pcrecomp's x86-64 lifter, with what this game's code needs besides: calls straight to the function called, GCC's switch
tables, a few more instructions, and a form of each function that keeps its registers in locals."""
import os, re, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'pcrecomp', 'tools', 'lift'))
from capstone.x86 import X86_OP_IMM, X86_OP_MEM, X86_OP_REG, X86_REG_FS, X86_REG_RIP
import lift64_cpu
from lift64_cpu import Lifter

RUNTIME = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'pcrecomp', 'runtime', 'recomp64_cpu')
REGISTERS = 'rax rcx rdx rbx rsp rbp rsi rdi r8 r9 r10 r11 r12 r13 r14 r15'.split()
ARGUMENTS = 'rdi rsi rdx rcx r8 r9 rax r10 rsp'.split() # (rax: how many vectors a variadic call has; r10: a nested function's)
RESULTS = ['rax', 'rdx']
# The register form (registers(), below): what goes in the processor's own registers. rax and r10 still go through the CPU struct.
PASSED, PASSED_VECTORS, BESIDE = 'rdi rsi rdx rcx r8 r9'.split(), 8, ('rax', 'r10')
OUTSIDE = ('syscall', 'cpuid', 'rdtsc', 'int', 'hlt', 'ud2', 'xgetbv')
PLAIN_HELPERS = re.compile(r'^(flags_\w+|op_(shl|shr|sar|rol|ror|inc|dec|neg|bsf|bsr|imul\w*|bt\w?|shld|shrd|adc|sbb)|push64|pop64|sse_compare|dispatch|guest_(trap|rdtsc|cpuid|mxcsr))$')

MMX = set(re.findall(r'(?:LANES\(|mmx_)(p\w+)', open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'runtime', 'mmx.h')).read()))

VECTORS = set(re.findall(r'\bV_(?:TWO|ONE|MIX)\((\w+),', VECTORS_H := open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'runtime', 'vectors.h')).read()))
VECTORS |= {name + p for name in re.findall(r'V_TWO\((\w+)##p,', VECTORS_H) for p in ('ps', 'pd')}

class Unsupported(Exception):
    pass


# Code whose reads and writes need no order between threads: the game's film decoder (libvpx), which has one thread, given its
# work through locks. It reads across 16 bytes all the time, and there an ordered read costs a signal on the headset (unaligned.h).
UNORDERED = [(0x224CE90, 0x22C0000)]

# Calls of the game that the runtime is to see (guest_around), which it does of those through a pointer only: where each comes back to, and whom it calls.
# These two: a level's models_level.bin is not one the game came with (runtime/jump.c).
SEEN = [(0xC311CF, 0x1241270), (0xC311E4, 0x1241270)]

class GameLifter(Lifter):
    def __init__(self, image):
        super().__init__(image.high - image.low, image.read, image.low)
        self.image = image
        self.sizes = dict(image.functions())
        self.whole = False # lifting all of it: what cannot be translated becomes a trap, and calls may go anywhere
        self.known = {}

    def addr_expr(self, insn, op):
        at = super().addr_expr(insn, op)
        return '(guest_fs(c) + (uint64_t)(%s))' % at if op.mem.segment == X86_REG_FS else at

    def atomic(self, insn):
        """Read, change and write in one step: what has a lock prefix, and xchg with memory. xadd and cmpxchg are pcrecomp's."""
        m, ops = insn.mnemonic.split()[-1], insn.operands
        d = ops[0] if ops[0].type == X86_OP_MEM else ops[1]
        bits, at = d.size * 8, self.addr_expr(insn, d)
        if m == 'xchg':
            r = ops[1] if d is ops[0] else ops[0]
            return ['{ uint%d_t _t = __atomic_exchange_n((uint%d_t*)(uintptr_t)(%s), (uint%d_t)(%s), __ATOMIC_SEQ_CST); %s }'
                    % (bits, bits, at, bits, self.src(insn, r), self.dst_write(insn, r, '_t'))]
        ways = {'add': ('add', 'flags_add(c, _t, _v, %d)'), 'sub': ('sub', 'flags_sub(c, _t, _v, %d)'), 'or': ('or', 'flags_logicz(c, _t | _v, %d)'),
                'and': ('and', 'flags_logicz(c, _t & _v, %d)'), 'xor': ('xor', 'flags_logicz(c, _t ^ _v, %d)'),
                'inc': ('add', 'op_inc(c, _t, %d)'), 'dec': ('sub', 'op_dec(c, _t, %d)')}
        if m not in ways: raise Unsupported('%s %s' % (insn.mnemonic, insn.op_str))
        how, flags = ways[m]
        value = self.src_ext(insn, ops[1], d.size) if len(ops) > 1 else '1'
        return ['{ uint%d_t _v = (uint%d_t)(%s), _t = __atomic_fetch_%s((uint%d_t*)(uintptr_t)(%s), _v, __ATOMIC_SEQ_CST); %s; }'
                % (bits, bits, value, how, bits, at, flags % d.size)]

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
        """The targets of a jump through a table: of addresses (jmp [r*8 + table], or a mov of that and a jmp r), or of
        distances from the table (lea t, [table]; movsxd r, [t + r*4]; add r, t; jmp r)."""
        o = insns[n].operands[0]
        if o.type == X86_OP_REG:
            for p in reversed(insns[max(0, n - 12):n]):
                if p.operands and p.operands[0].type == X86_OP_REG and p.operands[0].reg == o.reg:
                    if p.mnemonic == 'add': return self.distances(insns, n, p)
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

    def distances(self, insns, n, add):
        regs = {o.reg for o in add.operands if o.type == X86_OP_REG}
        load = next((p for p in reversed(insns[max(0, n - 24):n]) if p.mnemonic == 'movsxd' and p.operands[0].reg in regs
                     and p.operands[1].type == X86_OP_MEM and p.operands[1].mem.scale == 4 and p.operands[1].mem.base), None)
        if not load: return []
        # Where the table is: the nearest before that gives one (it may be set far above, outside a loop), else any.
        base, places = load.operands[1].mem.base, []
        for p in insns:
            if p.mnemonic in ('lea', 'mov') and p.operands[0].type == X86_OP_REG and p.operands[0].reg == base:
                o = p.operands[1]
                if o.type == X86_OP_IMM: places.append((p.address, o.imm))
                elif p.mnemonic == 'lea' and o.mem.base == X86_REG_RIP: places.append((p.address, p.address + p.size + o.mem.disp))
        starts = {i.address for i in insns}
        for _, table in sorted(places, key=lambda x: (x[0] > load.address, abs(x[0] - load.address))):
            targets = []
            while len(targets) < 4096:
                try: to = table + int.from_bytes(self.image.read(table + 4 * len(targets), 4), 'little', signed=True)
                except KeyError: break
                if to not in starts: break
                targets.append(to)
            if targets: return targets
        return []

    def translate(self, insn, labels):
        m, ops = insn.mnemonic, insn.operands
        if (m.startswith('lock ') and m.split()[-1] not in ('xadd', 'cmpxchg')) or (m == 'xchg' and any(o.type == X86_OP_MEM for o in ops)): return self.atomic(insn)
        if self.whole and m == 'stmxcsr': return [self.dst_write(insn, ops[0], 'guest_getcsr()')]
        if m in ('mfence', 'sfence', 'lfence'): return ['__atomic_thread_fence(__ATOMIC_SEQ_CST);']
        if self.whole and m in ('rdtsc', 'cpuid', 'syscall'): return ['guest_%s(c);' % m]
        if self.whole and m == 'ldmxcsr': return super().translate(insn, labels) + ['guest_mxcsr(c);']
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
        if m == 'emms' or any(self.is_mm(insn, o) for o in ops): return self.mmx(insn)
        if m == 'pause': return ['guest_pause();']
        if m in VECTORS and len(ops) == 2 and self._is_xmm(ops[0]):
            k = self._xi(ops[0])
            return ['c->xmm[%d] = v_%s(c->xmm[%d], %s);' % (k, m, k, self._xm(insn, ops[1]))]
        if m in ('shufps', 'shufpd', 'pshufd') and self._is_xmm(ops[0]):
            k = self._xi(ops[0])
            return ['c->xmm[%d] = v_%s(c->xmm[%d], %s, %d);' % (k, m, k, self._xm(insn, ops[1]), ops[2].imm & 255)]
        if m in ('movmskps', 'movmskpd') and self._is_xmm(ops[1]): return [self.dst_write(insn, ops[0], 'v_%s(c->xmm[%d])' % (m, self._xi(ops[1])))]
        if m in ('psadbw', 'palignr', 'mpsadbw'):
            k, how = self._xi(ops[0]), ', %d' % (ops[2].imm & 255) if len(ops) > 2 else ''
            return ['c->xmm[%d] = sse_%s(c->xmm[%d], %s%s);' % (k, m, k, self._xm(insn, ops[1]), how)]
        if m[0] == 'f' and (m in ('fprem', 'fnstsw', 'fnstcw', 'fldcw', 'fld1', 'fldz') or m in ('fld', 'fst', 'fstp', 'fxch')): return self.x87(insn)
        return super().translate(insn, labels)

    def is_mm(self, insn, op): return op.type == X86_OP_REG and re.fullmatch(r'mm\d', insn.reg_name(op.reg)) is not None

    def mmx(self, insn):
        m, ops = insn.mnemonic, insn.operands
        if m == 'emms': return ['/* emms */']
        mm = lambda o: 'mm64[%s]' % insn.reg_name(o.reg)[2:]
        def value(o):
            if o.type == X86_OP_IMM: return str(o.imm & 255)
            if o.type == X86_OP_MEM: return 'mm_load(%s, %d)' % (self.addr_expr(insn, o), o.size)
            return mm(o) if self.is_mm(insn, o) else '(uint64_t)(%s)' % self.src(insn, o)
        d, s = ops[0], ops[1]
        if m in ('movq', 'movd'):
            if self.is_mm(insn, d): return ['%s = %s;' % (mm(d), value(s))]
            if d.type == X86_OP_MEM: return ['mm_store(%s, %s, %d);' % (self.addr_expr(insn, d), mm(s), d.size)]
            return [self.dst_write(insn, d, mm(s))]
        if m == 'movdq2q': return ['%s = c->xmm[%d].u64[0];' % (mm(d), self._xi(s))]
        if m == 'pshufw': return ['%s = mmx_pshufw(%s, %s);' % (mm(d), value(s), value(ops[2]))]
        if m == 'pextrw': return [self.dst_write(insn, d, '(uint16_t)(%s >> %d)' % (mm(s), 16 * (ops[2].imm & 3)))]
        if m not in MMX or not self.is_mm(insn, d) or len(ops) != 2: raise Unsupported('%s %s' % (m, insn.op_str))
        return ['%s = mmx_%s(%s, %s);' % (mm(d), m, mm(d), value(s))]

    def x87(self, insn):
        m, ops = insn.mnemonic, insn.operands
        st = lambda i: 'x87.st[(x87.top + %s) & 7]' % i
        place = lambda: re.sub(r'\D', '', insn.reg_name(ops[-1].reg)) or '0' # st(n)
        if m == 'fprem': return ['x87_prem(&x87);']
        if m == 'fnstsw': return [self.dst_write(insn, ops[0], 'x87_status(&x87)')]
        if m == 'fnstcw': return [self.dst_write(insn, ops[0], 'guest_x87_control')]
        if m == 'fldcw': return ['guest_x87_control = (uint16_t)((%s) | 0x40);' % self.src(insn, ops[0])]
        if m in ('fld1', 'fldz'): return ['x87_push(&x87, %s);' % m[-1].replace('z', '0')]
        if m == 'fxch': return ['x87_swap(&x87, %s);' % place()]
        pop = [' x87_pop(&x87);'] if m == 'fstp' else []
        if ops[0].type == X86_OP_REG:
            if m == 'fld': return ['{ const long double _v = %s; x87_push(&x87, _v); }' % st(place())]
            return ['%s = %s;' % (st(place()), st(0))] + pop
        at, kind = self.addr_expr(insn, ops[0]), {4: 'float', 8: 'double'}.get(ops[0].size)
        if m == 'fld':
            if not kind: return ['x87_push(&x87, x87_load80(%s));' % at]
            return ['{ %s _v; memcpy(&_v, (const void*)(uintptr_t)(%s), %d); x87_push(&x87, _v); }' % (kind, at, ops[0].size)]
        if not kind: return ['x87_store80(%s, %s);' % (at, st(0))] + pop
        return ['{ const %s _v = (%s)%s; memcpy((void*)(uintptr_t)(%s), &_v, %d); }' % (kind, kind, st(0), at, ops[0].size)] + pop

    def body(self, va):
        """The function's statements: labels, and dispatch(c, address) where it calls, followed by return where it jumps."""
        insns = self.instructions(va)
        self.jumptables, self.traps = {}, []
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
            else:
                try: lines = self.translate(i, labels)
                except Exception as e:
                    if not self.whole: raise
                    lines = ['RECOMP_TODO']
            if self.whole and any('RECOMP_TODO' in l for l in lines):
                self.traps.append('%s %s' % (i.mnemonic, i.op_str))
                lines = ['guest_trap(c, 0x%Xull, "%s %s");' % (i.address, i.mnemonic, i.op_str)]
            for line in lines:
                if 'RECOMP_TODO' in line: raise Unsupported('%s %s' % (i.mnemonic, i.op_str))
                line = re.sub(r' ?c->rip = \w+;', '', line)
                out.append('    ' + re.sub(r'goto L_0*([0-9A-F]+);', r'goto L_\1;', line))
        if insns[-1].mnemonic.split()[-1] not in ('ret', 'jmp', 'ud2', 'hlt'):
            out.append('    dispatch(c, 0x%Xull); return;' % (insns[-1].address + insns[-1].size))
        if any('mm64[' in line for line in out): out.insert(0, '    uint64_t mm64[8] = {0};')
        if any('x87' in line for line in out): out.insert(0, '    X87 x87 = {0};')
        never_written = max(va + size for va, size, _, _, flags in self.image.segments if not flags & 2)
        everywhere = any(lo <= va < hi for lo, hi in UNORDERED) and not self.image.base
        text = re.sub(r'\b([rw])[dr](8|16|32|64)\((?=\(*c->rsp\b)' if not everywhere else r'\b([rw])[dr](8|16|32|64)\(', r'\1s\2(', '\n'.join(out))
        return re.sub(r'\brd(8|16|32|64)\((?=\(*GVA\(0x([0-9A-F]+)\)\)*[,;)])', lambda m: m[0] if int(m[2], 16) >= never_written else 'rs%s(' % m[1], text)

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

    # ---- the register form ----
    # N_: a function called straight by another gets its arguments and gives its results in the processor's own registers, in
    # place of a store and a load of each. M_ is then a small way in from the CPU struct, for calls through pointers, hooks,
    # callbacks and the tests. What cannot be known to need less (a call through a pointer, an import) still gets everything.

    def after(self, to, state):
        """What of its arguments a function may still count on after a call: nothing, by the System V convention."""
        return frozenset()

    def summary(self, va, body, imports={}, whole=False):
        """What the form needs to know of a function: (what it may read of what it was passed, the calls it makes: whom, or None if that is not
        known, and what of what it was passed may still be there then, and whether it touches the vectors that come back)."""
        lines, at = body.split('\n'), {}
        for n, line in enumerate(lines):
            m = re.match(r'L_([0-9A-F]+):;$', line)
            if m: at[m[1]] = n
        everything = frozenset([*PASSED, *BESIDE, *range(PASSED_VECTORS)])
        seen, todo, reads, calls = {}, [(0, everything)], set(), {}
        while todo:
            n, state = todo.pop()
            while n < len(lines):
                had = seen.get(n)
                if had is not None and state <= had: break
                state = seen[n] = state | had if had else state
                line = lines[n]
                n += 1
                if not state and not ('goto' in line or 'dispatch' in line or 'return' in line): continue
                d = line.find('dispatch(c, ')
                known = line if d < 0 else line[:d]
                # a whole register written, by what does not read it
                w = re.match(r' *SET(?:64|32)\(c->(r\w+), (.*)\);$', known) or re.match(r' *c->xmm\[(\d+)\] = (.*);$', known)
                gone = None
                if w:
                    k = int(w[1]) if w[1].isdigit() else w[1]
                    zero = re.fullmatch(r'flags_logicz\(c, R32\(c->(\w+)\) \^ R32\(c->(\w+)\), 4\)', w[2]) or re.fullmatch(r'v_p?xor\w*\(c->xmm\[(\d+)\], c->xmm\[(\d+)\]\)', w[2])
                    if zero and zero[1] == zero[2] == w[1]: known = ''
                    elif not re.search(r'c->%s\b' % k if isinstance(k, str) else r'xmm\[%d\]' % k, w[2]): known = w[2]
                    gone = k
                reads |= state & ({r for r in re.findall(r'c->(r\w+)', known)} | {int(x) for x in re.findall(r'xmm\[(\d+)\]', known)})
                if any(not PLAIN_HELPERS.match(h) for h in re.findall(r'(\w+)\(c[,)]', known)): reads |= state
                if gone is not None: state = state - {gone}
                for t in re.findall(r'goto L_([0-9A-F]+);', line): todo.append((at[t], state))
                if d >= 0:
                    m = re.match(r'dispatch\(c, 0x([0-9A-F]+)ull\);', line[d:])
                    to = self.straight(int(m[1], 16), line, imports, whole) if m else None
                    calls[to] = calls.get(to, frozenset()) | state
                    if 'return;' in line[d:]: break
                    state = self.after(to, state)
                elif re.match(r' *(goto L_\w+|return|c->rsp \+= \d+; return);', line) or 'abort()' in line: break
        return frozenset(reads), calls, bool(re.search(r'xmm\[[01]\]', body))

    def straight(self, to, line, imports, whole):
        """The function a call is to, if it can go straight there."""
        if to in imports or (whole and to not in self.sizes): return None
        if not self.image.base and any('push64(c, 0x%Xull);' % back in line and to == whom for back, whom in SEEN): return None
        return to

    @staticmethod
    def signatures(summaries, struct=()):
        """{function: (what it is passed, whether vectors come back)}, from everyone's summary. `struct`: those kept in the old form."""
        everything = frozenset([*PASSED, *range(PASSED_VECTORS)])
        passed, vectors, callers = {}, {}, {}
        for va, (reads, calls, back) in summaries.items():
            passed[va] = everything | set(BESIDE) if va in struct else set(reads) | set(calls.get(None, ()))
            vectors[va] = back or None in calls or va in struct
            for to in calls:
                if to is not None: callers.setdefault(to, []).append(va)
        todo = list(summaries)
        while todo:
            to = todo.pop()
            for va in callers.get(to, ()):
                more = passed[to] & summaries[va][1][to]
                if more <= passed[va] and vectors[to] <= vectors[va]: continue
                passed[va] = passed[va] | more
                vectors[va] = vectors[va] or vectors[to]
                todo.append(va)
        return {va: (frozenset(p), vectors[va]) for va, p in passed.items()}

    @staticmethod
    def head(va, signature):
        passed, vectors = signature
        return 'PASSING %s N_%X(CPU *cpu, uint64_t rsp%s%s)' % ('Vectors' if vectors else 'Numbers', va, ''.join(', uint64_t ' + r for r in PASSED if r in passed),
                                                              ''.join(', VF x%d' % n for n in range(PASSED_VECTORS) if n in passed))

    def way_in(self, va, signature, keep=False):
        """M_, for a function in the register form; or for one kept in the old form N_, around its M_."""
        passed, vectors = signature
        if keep:
            return ('%s\n{\n    cpu->rsp = rsp; %s\n    M_%X(cpu);\n    return (Vectors){cpu->rax, cpu->rdx, as_vf(cpu->xmm[0]), as_vf(cpu->xmm[1])};\n}\n'
                    % (self.head(va, signature), ' '.join(['cpu->%s = %s;' % (r, r) for r in PASSED] + ['cpu->xmm[%d] = as_xmm(x%d);' % (n, n) for n in range(PASSED_VECTORS)]), va))
        return ('void M_%X(CPU *cpu)\n{\n    const uint64_t rsp = cpu->rsp;\n    const %s b = N_%X(cpu, rsp%s%s);\n    cpu->rax = b.rax; cpu->rdx = b.rdx;%s cpu->rsp = rsp + 8;\n}\n'
                % (va, 'Vectors' if vectors else 'Numbers', va, ''.join(', cpu->' + r for r in PASSED if r in passed), ''.join(', as_vf(cpu->xmm[%d])' % n for n in range(PASSED_VECTORS) if n in passed),
                   ' cpu->xmm[0] = as_xmm(b.x0); cpu->xmm[1] = as_xmm(b.x1);' if vectors else ''))

    def registers(self, va, body, signatures, imports={}, whole=False):
        """(N_ and M_, the functions it names)."""
        passed, vectors = signatures[va]
        called = {va}
        has = set(re.findall(r'c->(r\w+)', body)) & {*PASSED, *BESIDE} | {r for r in passed if isinstance(r, str)}
        if any(not PLAIN_HELPERS.match(h) for h in re.findall(r'(\w+)\(c[,)]', body)): has = {*PASSED, *BESIDE}
        lanes = {int(n) for n in re.findall(r'xmm\[(\d+)\]', body)} | {n for n in passed if isinstance(n, int)}
        out = ' '.join(['cpu->%s = own.%s;' % (r, r) for r in (*PASSED, *BESIDE) if r in has] + ['cpu->rsp = own.rsp;'] + ['cpu->xmm[%d] = own.xmm[%d];' % (n, n) for n in range(PASSED_VECTORS) if n in lanes])
        back = 'own.rax = cpu->rax; own.rdx = cpu->rdx; own.xmm[0] = cpu->xmm[0]; own.xmm[1] = cpu->xmm[1];'
        def call(m):
            to, line = int(m['to'], 16), (m['push'] or '') + m[0]
            leave = 'goto done;' if m['leave'] else 'own.rsp += 8;'
            push = m['push'] or ''
            if self.straight(to, line, imports, whole) is None:
                how = 'call_import(cpu, 0x%X)' % imports[to][0] if to in imports else 'dispatch(cpu, 0x%X)' % to
                return '%s{ %s %s; %s %s }' % (push, out, how, back, leave)
            called.add(to)
            takes, gives = signatures[to]
            beside = ''.join('cpu->%s = own.%s; ' % (r, r) for r in BESIDE if r in takes and r in has)
            args = ''.join(', own.' + r for r in PASSED if r in takes) + ''.join(', as_vf(own.xmm[%d])' % n for n in range(PASSED_VECTORS) if n in takes)
            return ('%s{ %sconst %s _b = N_%X(cpu, own.rsp%s); own.rax = _b.rax; own.rdx = _b.rdx;%s %s }'
                    % (push, beside, 'Vectors' if gives else 'Numbers', to, args, ' own.xmm[0] = as_xmm(_b.x0); own.xmm[1] = as_xmm(_b.x1);' if gives else '', leave))
        body = re.sub(r'(?P<push>push64\(c, 0x[0-9A-F]+ull\); ?)?dispatch\(c, 0x(?P<to>[0-9A-F]+)ull\);(?P<leave> return;)?', call, body)
        body = re.sub(r'dispatch\(c, _ct\); return;', lambda m: '{ %s dispatch(cpu, _ct); %s goto done; }' % (out, back), body)
        body = re.sub(r'dispatch\(c, _ct\);', lambda m: '{ %s dispatch(cpu, _ct); %s own.rsp += 8; }' % (out, back), body)
        body = re.sub(r'\breturn;', 'goto done;', body)
        begin = ' '.join(['own.%s = %s;' % (r, r) for r in PASSED if r in passed] + ['own.%s = cpu->%s;' % (r, r) for r in BESIDE if r in passed] + ['own.xmm[%d] = as_xmm(x%d);' % (n, n) for n in range(PASSED_VECTORS) if n in passed])
        give = 'return (Vectors){own.rax, own.rdx, as_vf(own.xmm[0]), as_vf(own.xmm[1])};' if vectors else 'return (Numbers){own.rax, own.rdx};'
        return ('%s\n{\n    CPU own = {0}; CPU *const c = &own;\n    own.mxcsr = cpu->mxcsr; own.rsp = rsp; %s\n%s\ndone:;\n    %s\n}\n%s'
                % (self.head(va, signatures[va]), begin, body, give, self.way_in(va, signatures[va]))), called

    def keeps_struct(self, body, imports):
        """Whether a function stays in the old form: it calls setjmp, which keeps its registers in the CPU struct."""
        return any('dispatch(c, 0x%Xull);' % s in body for s, (_, name) in imports.items() if name == '_setjmp')

    def for_whole(self, va, body, imports):
        """(the fast form, the functions it names) for all of the program: imports called through their slots, and what is not a
        function's start by its address. A function that calls setjmp keeps its registers in the CPU struct throughout."""
        called = {va}
        jumps = [s for s, (_, name) in imports.items() if name == '_setjmp']
        sets = any('dispatch(c, 0x%Xull);' % s in body for s in jumps)
        text = self.local(va, body)
        if sets:
            keep = 'GuestJump *_j = guest_jump(cpu); _j->saved = own; if (__builtin_setjmp(_j->at)) { own = _j->saved; own.rax = cpu->rax; } else own.rax = 0; own.rsp += 8;'
            for s in jumps: text = text.replace('{ OUT; M_%X(cpu); BACK; }' % s, '{ OUT; %s }' % keep)
            text = text.replace('CPU own = {0};', 'volatile CPU held; held = (CPU){0};\n#define own (*(CPU*)&held)\n', 1) + '#undef own\n'
        if not self.image.base:
            for back, to in SEEN: text = text.replace('push64(c, 0x%Xull); { OUT; M_%X(cpu);' % (back, to), 'push64(c, 0x%Xull); { OUT; dispatch(cpu, 0x%X);' % (back, to))
        def target(m):
            to = int(m[1], 16)
            if to in imports: return 'call_import(cpu, 0x%X)' % imports[to][0]
            if to in self.sizes: called.add(to); return m[0]
            return 'dispatch(cpu, 0x%X)' % to
        return re.sub(r'M_([0-9A-F]+)\(cpu\)', target, text), called


# The helpers must be inlined, all of them: one call that takes the address of a function's registers keeps them in memory.
# The image is where the original has it, so the distance between them is a constant 0.
PRELUDE = '''#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define inline inline __attribute__((always_inline))
#include "memory.h"
#include "vectors.h"
#define g_image_delta 0
#include "x87.h"
#include "mmx.h"
static inline int16_t clamp16(int v) { return (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }
'''

# The register form's: up to two numbers and two vectors come back in registers, which C's own convention does for one kind at a time only. Swift's
# convention, as clang has it for C, does it for both, on x86-64 and ARM64.
PASSING = '''#define PASSING __attribute__((swiftcall))
typedef struct { uint64_t rax, rdx; } Numbers;
typedef struct { uint64_t rax, rdx; VF x0, x1; } Vectors;
static inline __attribute__((always_inline)) VF as_vf(XMM x) { VF v; memcpy(&v, &x, 16); return v; }
static inline __attribute__((always_inline)) XMM as_xmm(VF v) { XMM x; memcpy(&x, &v, 16); return x; }
'''
