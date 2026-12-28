#!/usr/bin/env python3
"""What is heard at MU-TH-UR's console (docs/MOTHER.md), out of the player's own copy of the game: four of its recordings, cut and put into one
file for the app. setup.py runs it; by itself:   python3 mother.py <the game's Linux version> [<its second depot>] <out>/keys.bin

The recordings are Wwise's Vorbis: the usual one, but without the usual headers, and with its codebooks in the game's program instead of the file.
Nothing but Python is needed; all of it takes some seconds."""
import math, os, struct, sys
from operator import mul

PROGRAM, SOUND = 'bin/AlienIsolation', 'share/data/DATA/SOUND/'
BUILD = bytes.fromhex('4ba52f69a9166dedb039c705b7300a9417a8a5f2')
BOOKS, HOW_MANY = 0x3895D20, 598 # in the program: where each codebook begins, and one address more
BANK = 'DYNAMICLOAD_BSP_TORRENS.BNK'
TYPES, NEAR, WAKES, WRITES = 374149970, 309308769, 378122298, 392227353 # Play_Interact_Keyboard, Play_Nostromo_Mother_Approach (two of its), Play_Torrens_Bridge_Computer_04
STROKES = (0.72, 0.985), (1.0, 1.255), (2.23, 2.45), (2.46, 2.67), (2.68, 2.93), (3.11, 3.36) # in the first: single keys, seconds
RATE = 48000 # the app's


class Bits:
    """Bits of Vorbis: the lowest of a byte first."""
    def __init__(self, data): self.all, self.at, self.size = int.from_bytes(data, 'little'), 0, len(data) * 8
    def __call__(self, n):
        x = self.all >> self.at & (1 << n) - 1
        self.at += n
        return x # (past the end: zeros. Vorbis ends packets so)


class Book:
    """A codebook as Wwise packs it."""
    def __init__(self, data):
        r = Bits(data)
        self.wide, count, lengths = r(4), r(14), []
        if r(1):
            n = r(5) + 1
            while len(lengths) < count: lengths += [n] * r((count - len(lengths)).bit_length()); n += 1
        else:
            size, some = r(3), r(1)
            for _ in range(count): lengths.append(r(size) + 1 if not some or r(1) else 0)
        # Each word gets the lowest code that is still free at its length.
        self.words, free = {}, {}
        for i, n in enumerate(lengths):
            if not n: continue
            if not self.words: code, free = 0, {m: 1 for m in range(1, n + 1)}
            else:
                m = max(m for m in free if m <= n)
                code = free.pop(m) << n - m
                for k in range(m + 1, n + 1): free[k] = (code >> n - k) + 1
            # (kept as it comes in: the code's first bit is the lowest)
            self.words[n, int(format(code, '0%db' % n)[::-1], 2)] = i
        self.longest = max(lengths, default=0)
        self.vectors = None
        if r(1):
            least, step = self.number(r(32)), self.number(r(32))
            bits, adds, each = r(4) + 1, r(1), 1
            while (each + 1) ** self.wide <= count: each += 1
            values, self.vectors = [r(bits) for _ in range(each)], []
            for i in range(count):
                v, before = [], 0.0
                for d in range(self.wide):
                    x = values[i // each ** d % each] * step + least + before
                    v.append(x)
                    if adds: before = x
                self.vectors.append(v)
    @staticmethod
    def number(x): return (-1 if x >> 31 else 1) * math.ldexp(x & 0x1FFFFF, (x >> 21 & 0x3FF) - 788)
    def read(self, r):
        code, words = r.all >> r.at, self.words
        for n in range(1, self.longest + 1):
            i = words.get((n, code & (1 << n) - 1))
            if i is not None:
                r.at += n
                return i
        raise EOFError


def books(program):
    """The codebook of each number."""
    if BUILD not in program[:4096]: raise SystemExit('This is not the build of the game that the codebooks are known of.')
    table, = struct.unpack_from('<Q', program, 32)
    parts = [struct.unpack_from('<IIQQQQQQ', program, table + 56 * i) for i in range(struct.unpack_from('<H', program, 56)[0])]
    def at(address): return next(address - p[3] + p[2] for p in parts if p[0] == 1 and p[3] <= address < p[3] + p[5])
    begins = struct.unpack_from('<%dQ' % (HOW_MANY + 1), program, at(BOOKS))
    had = {}
    def book(i):
        if i not in had: had[i] = Book(program[at(begins[i]):at(begins[i]) + begins[i + 1] - begins[i]])
        return had[i]
    return book


def cosines(x):
    """y[n] = sum of x[k] cos(pi / M (n + 1/2)(k + 1/2)), by a transform of a quarter of the block's size."""
    size = len(x)
    half, turns = size // 2, had_turns.get(size)
    if not turns:
        turns = had_turns[size] = ([complex(math.cos(a), -math.sin(a)) for a in (math.pi * (4 * k + 1) / (4 * size) for k in range(half))],
                                   [complex(math.cos(a), -math.sin(a)) for a in (2 * math.pi * k / half for k in range(half // 2))])
    twist, circle = turns
    def fourier(z, step):
        n = len(z)
        if n == 1: return z
        a, b = fourier(z[::2], step * 2), list(map(mul, fourier(z[1::2], step * 2), circle[::step]))
        return [p + q for p, q in zip(a, b)] + [p - q for p, q in zip(a, b)]
    z = list(map(mul, fourier([complex(x[2 * k], x[size - 1 - 2 * k]) * twist[k] for k in range(half)], 1), twist))
    y = [0.0] * size
    y[::2], y[::-2] = [c.real for c in z], [-c.imag for c in z]
    return y
had_turns = {}


class Floor:
    def __init__(self, r, book):
        kinds = [r(4) for _ in range(r(5))]
        self.kinds = []
        for _ in range(max(kinds, default=-1) + 1):
            wide, bits = r(3) + 1, r(2)
            chooses = book(r(8)) if bits else None
            self.kinds.append((wide, bits, chooses, [r(8) - 1 for _ in range(1 << bits)]))
        self.book, self.parts, self.step, bits = book, kinds, r(2) + 1, r(4)
        self.x = [0, 1 << bits] + [r(bits) for k in kinds for _ in range(self.kinds[k][0])]
        self.order = sorted(range(len(self.x)), key=self.x.__getitem__)
        self.beside = [(max((j for j in range(i) if self.x[j] < self.x[i]), key=self.x.__getitem__), min((j for j in range(i) if self.x[j] > self.x[i]), key=self.x.__getitem__)) for i in range(2, len(self.x))]
    def read(self, r):
        if not r(1): return None
        most = (256, 128, 86, 64)[self.step - 1]
        y = [r((most - 1).bit_length()), r((most - 1).bit_length())]
        for k in self.parts:
            wide, bits, chooses, which = self.kinds[k]
            c = chooses.read(r) if bits else 0
            for _ in range(wide):
                b = which[c & (1 << bits) - 1]
                c >>= bits
                y.append(self.book(b).read(r) if b >= 0 else 0)
        used = [True, True] + [False] * (len(y) - 2)
        for i, (a, b) in enumerate(self.beside, 2):
            across, up = self.x[b] - self.x[a], y[b] - y[a]
            off = abs(up) * (self.x[i] - self.x[a]) // across
            guess = y[a] - off if up < 0 else y[a] + off
            v, over = y[i], most - guess
            if v:
                used[a] = used[b] = used[i] = True
                room = min(over, guess) * 2
                y[i] = (v - guess + guess if over > guess else guess - v + over - 1) if v >= room else guess - (v + 1) // 2 if v & 1 else guess + v // 2
            else: y[i] = guess
        return [(self.x[i], y[i] * self.step) for i in self.order if used[i]]
    @staticmethod
    def curve(points, size):
        line, (x, y) = [], points[0]
        for to, high in points[1:]:
            across, up = to - x, high - y
            base, more = int(up / across), abs(up) - abs(int(up / across)) * across
            v, owed, way = y, 0, -1 if up < 0 else 1
            for _ in range(across):
                line.append(v)
                v += base
                owed += more
                if owed >= across: owed -= across; v += way
            x, y = to, high
            if len(line) >= size: break
        line += [y] * (size - len(line))
        return [LOUD[v] for v in line[:size]]
LOUD = [10 ** (-7 * (255 - i) / 256) for i in range(256)]


class Residue:
    def __init__(self, r, book):
        self.kind, self.begin, self.end, self.part, count, self.sorts = r(2), r(24), r(24), r(24) + 1, r(6) + 1, book(r(8))
        self.count, steps = count, []
        for _ in range(count):
            low = r(3)
            steps.append((r(5) if r(1) else 0) << 3 | low)
        self.books = [[book(r(8)) if s >> k & 1 else None for k in range(8)] for s in steps]
    def read(self, r, silent, size):
        """One spectrum for each channel; of the second kind, they are one after another in each step."""
        channels = len(silent)
        if self.kind == 2: to, size = [None if all(silent) else [0.0] * (size * channels)], size * channels
        else: to = [None if s else [0.0] * size for s in silent]
        end, sorts = min(self.end, size), [[] for _ in to]
        parts = max(end - self.begin, 0) // self.part
        try:
            for k in range(8):
                for p in range(parts):
                    for c, out in enumerate(to):
                        if out is None: continue
                        if k == 0 and p % self.sorts.wide == 0:
                            word, some = self.sorts.read(r), []
                            for _ in range(self.sorts.wide): some.append(word % self.count); word //= self.count
                            sorts[c] += some[::-1]
                        book = self.books[sorts[c][p]][k]
                        if not book: continue
                        at, wide = self.begin + p * self.part, book.wide
                        if self.kind == 0:
                            step = self.part // wide
                            for i in range(step):
                                for d, v in enumerate(book.vectors[book.read(r)]): out[at + i + d * step] += v
                        else:
                            for i in range(at, at + self.part, wide):
                                for d, v in enumerate(book.vectors[book.read(r)], i): out[d] += v
        except EOFError: pass # (a packet may end early: the rest is nothing)
        if self.kind == 2: return [to[0][c::channels] if to[0] else [0.0] * (size // channels) for c in range(channels)]
        return [o or [0.0] * size for o in to]


def decode(wem, book, till=1e9):
    """(samples a second, the samples, of one channel) of a recording; no more than its first `till` seconds."""
    f = wem.index(b'fmt ') + 8
    channels, rate = struct.unpack_from('<HI', wem, f + 2)
    total, setup, audio = struct.unpack_from('<I12xII', wem, f + 0x18)
    sizes = 1 << wem[f + 0x40], 1 << wem[f + 0x41]
    data = wem.index(b'data', f) + 8
    end = data + struct.unpack_from('<I', wem, data - 4)[0]
    r = Bits(wem[data + setup + 2:data + setup + 2 + struct.unpack_from('<H', wem, data + setup)[0]])
    own = [book(r(10)) for _ in range(r(8) + 1)]
    floors = [Floor(r, own.__getitem__) for _ in range(r(6) + 1)]
    residues = [Residue(r, own.__getitem__) for _ in range(r(6) + 1)]
    maps = []
    for _ in range(r(6) + 1):
        count, pairs, bits = r(4) + 1 if r(1) else 1, [], (channels - 1).bit_length()
        if r(1): pairs = [(r(bits), r(bits)) for _ in range(r(8) + 1)]
        r(2)
        of = [r(4) for _ in range(channels)] if count > 1 else [0] * channels
        maps.append((pairs, of, [(r(8), r(8), r(8))[1:] for _ in range(count)]))
    modes = [(r(1), r(8)) for _ in range(r(6) + 1)]
    bits, at, packets = (len(modes) - 1).bit_length(), data + audio, []
    while at + 2 <= end:
        size, = struct.unpack_from('<H', wem, at)
        if size: packets.append(wem[at + 2:at + 2 + size])
        at += 2 + size
    slopes = {n: [math.sin(math.pi / 2 * math.sin(math.pi * (i + 0.5) / n) ** 2) for i in range(n // 2)] for n in sizes} # (rising, for a neighbour of that size)
    out, before, had = [], None, 0
    for p in packets:
        r = Bits(p)
        long_, which = modes[r(bits)]
        size, (pairs, of, parts) = sizes[long_], maps[which]
        half, quarter = size // 2, size // 4
        shapes = [floors[parts[of[c]][0]].read(r) for c in range(channels)]
        silent = [s is None for s in shapes]
        for a, b in pairs:
            if not (silent[a] and silent[b]): silent[a] = silent[b] = False
        spectra = [None] * channels
        for i, (_, residue) in enumerate(parts):
            mine = [c for c in range(channels) if of[c] == i]
            for c, s in zip(mine, residues[residue].read(r, [silent[c] for c in mine], half)): spectra[c] = s
        for a, b in reversed(pairs):
            for i, (m, n) in enumerate(zip(spectra[a], spectra[b])):
                if m > 0: spectra[a][i], spectra[b][i] = (m, m - n) if n > 0 else (m + n, m)
                else: spectra[a][i], spectra[b][i] = (m, m + n) if n > 0 else (m - n, m)
        mixed = [0.0] * half
        for s, shape in zip(spectra, shapes):
            if shape: mixed = [m + x * y for m, x, y in zip(mixed, s, Floor.curve(shape, half))]
        y = cosines(mixed)
        first, second = y[quarter:] + [-v for v in y[:quarter - 1:-1]], [-v for v in y[quarter - 1::-1]] + [-v for v in y[:quarter]]
        if before:
            # The two overlap by the smaller one's half, about the middle of the halves.
            old, lap = before, min(len(before), half)
            slope, a, b = slopes[lap * 2], (len(old) - lap) // 2, (half - lap) // 2
            out += old[:a]
            out += [v * w + x * z for v, w, x, z in zip(old[a:a + lap], reversed(slope), first[b:b + lap], slope)]
            out += first[b + lap:]
        before = second
        if len(out) > till * rate: break
    return rate, [v / channels for v in out[:total]]


def resampled(x, rate):
    """At the app's rate."""
    if rate == RATE: return x
    each, taps, had = rate / RATE, 16, {}
    steps = RATE // math.gcd(rate, RATE)
    padded, out = [0.0] * taps + x + [0.0] * (taps + 1), []
    for i in range(int(len(x) / each)):
        if i % steps not in had:
            off = i * each % 1
            had[i % steps] = [(math.sin(math.pi * d) / (math.pi * d) if abs(d) > 1e-9 else 1.0) * (0.5 + 0.5 * math.cos(math.pi * d / (taps + 1))) for d in (k - taps + 1 - off for k in range(2 * taps))]
        at = int(i * each + 1e-9) + 1
        out.append(sum(map(mul, had[i % steps], padded[at:at + 2 * taps])))
    return out


def loudest(x): return max(map(abs, x))
def louder(x, by): return [v * by for v in x]


def keys(x):
    """Single strokes, out of someone typing; and larger keys, which are the same ones slower."""
    out = []
    for begin, end in STROKES:
        begin, end = round(begin * RATE), round(end * RATE)
        near = [loudest(x[i:i + 48]) for i in range(begin - 1440, begin + 2400, 48)]
        begin += next(i for i, v in enumerate(near) if v > 0.12 * max(near)) * 48 - 1440 - 96
        s, sums = x[begin:end], [0.0]
        for v in [s[0]] * 600 + s + [s[-1]] * 600: sums.append(sums[-1] + v)
        s = [v - 0.8 * (sums[i + 1201] - sums[i]) / 1201 for i, v in enumerate(s)] # (without the rumble under it)
        for i in range(96): s[i] *= i / 95
        for i in range(2160): s[len(s) - 2160 + i] *= math.cos(math.pi / 2 * i / 2159) ** 2
        out.append(s)
    power = [math.sqrt(sum(v * v for v in s[:2400]) / 2400) for s in out]
    middle = sum(sorted(power)[2:4]) / 2
    out = [louder(s, (middle / p) ** 0.6) for s, p in zip(out, power)] # (nearer to each other)
    top = max(map(loudest, out))
    out = [louder(s, 0.34 / top) for s in out]
    def slower(s, by): return [s[int(i * by)] + (s[int(i * by) + 1] - s[int(i * by)]) * (i * by % 1) for i in range(math.ceil((len(s) - 1) / by))]
    return out, [louder(slower(out[i], by), 1.12) for i, by in ((0, 0.80), (2, 0.78), (4, 0.82))]


def ring(x, lap):
    """Its end goes over into its beginning, to be played round and round."""
    turn = [math.pi / 2 * i / (lap - 1) for i in range(lap)]
    return [a * math.sin(w) + b * math.cos(w) for a, b, w in zip(x, x[-lap:], turn)] + x[lap:-lap]


def recordings(find):
    with open(find(SOUND + BANK), 'rb') as f: bank = f.read()
    at, parts = 0, {}
    while at + 8 <= len(bank):
        size, = struct.unpack_from('<I', bank, at + 4)
        parts[bank[at:at + 4]] = at + 8, size
        at += 8 + size
    (index, size), (data, _) = parts[b'DIDX'], parts[b'DATA']
    out = {i: bank[data + o:data + o + n] for i, o, n in struct.iter_unpack('<III', bank[index:index + size])}
    with open(find(SOUND + '%d.WEM' % TYPES), 'rb') as f: out[TYPES] = f.read()
    return out


def make(find, to):
    """find(path): where that file of the game is. to: the file for the app."""
    with open(find(PROGRAM), 'rb') as f: book = books(f.read())
    game = recordings(find)
    def heard(i, till=1e9): return resampled(*decode(game[i], book, till)[::-1])
    small, large = keys(heard(TYPES, 3.6))
    near, wakes = (louder(x, 0.26 / loudest(x)) for x in (heard(NEAR), heard(WAKES)))
    writes = heard(WRITES)[round(0.023 * RATE):round(5.123 * RATE)]
    writes = ring(louder(writes, 0.24 / loudest(writes)), round(0.08 * RATE))
    every = [*small, *large, near, wakes, writes]
    # "KEY3", how many keys, how many large ones, the size of each sound, and the sounds: 16 bits, one channel (src/viewer/mother_sound.cpp)
    with open(to + '.part', 'wb') as f:
        f.write(struct.pack('<4sII%dI' % len(every), b'KEY3', len(small), len(large), *map(len, every)))
        for s in every: f.write(struct.pack('<%dh' % len(s), *(int(max(-1.0, min(v, 1.0)) * 32767) for v in s)))
    os.replace(to + '.part', to)


def main():
    if len(sys.argv) < 3: raise SystemExit(__doc__)
    *places, to = sys.argv[1:]
    def find(path):
        for p in places:
            # (in the case it is in on disk: Steam's has some of its folders so, and some otherwise)
            at = p
            for name in path.split('/'): at = next((os.path.join(at, n) for n in (os.listdir(at) if os.path.isdir(at) else ()) if n.lower() == name.lower()), '')
            if at: return at
        raise SystemExit('Not there: ' + path)
    make(find, to)
    print('%s: %d bytes' % (to, os.path.getsize(to)))


if __name__ == '__main__': main()
