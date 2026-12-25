"""Makes an app for the headset: its files packed and aligned as Android wants them, and signed (APK Signature Scheme v2) with a key
made here, so that no Java is needed. https://source.android.com/docs/security/features/apksigning/v2"""
import collections, concurrent.futures, hashlib, json, mmap, os, random, struct, zlib

ALIGN, ALIGN_LIBRARY = 4, 16384
DATE = (1 << 5 | 1) << 16  # (1980-01-01: the same files give the same app)


class Entry:
    """A file to be: from `path`, or `data`. packed: deflated."""
    def __init__(self, name, path=None, data=None, packed=True):
        self.name, self.path, self.data, self.packed = name, path, data, packed

    def size(self): return len(self.data) if self.data is not None else os.path.getsize(self.path)

    def read(self):
        if self.data is not None: raw = self.data
        else:
            with open(self.path, 'rb') as f: raw = f.read()
        crc, size = zlib.crc32(raw), len(raw)
        if self.packed:
            c = zlib.compressobj(1, zlib.DEFLATED, -15)
            raw = c.compress(raw) + c.flush()
        return crc, size, raw


def write_zip(to, entries, jobs, said=lambda done: None):
    """The app without its signature. Returns where the list of its files starts."""
    listed, waiting, left, held = [], collections.deque(), collections.deque(entries), 0
    with open(to, 'wb') as f, concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        while left or waiting:
            while left and (not waiting or (len(waiting) < 4 * jobs and held + left[0].size() < 400_000_000)): # (what may be in memory)
                held += left[0].size()
                waiting.append((left[0], pool.submit(left.popleft().read)))
            entry, work = waiting.popleft()
            crc, size, body = work.result()
            held -= entry.size()
            name, at = entry.name.encode(), f.tell()
            to_align = ALIGN_LIBRARY if name.endswith(b'.so') else ALIGN
            extra = b''
            if not entry.packed: # (Android's own way to fill up: a field with the alignment and zeros)
                fill = -(at + 30 + len(name) + 6) % to_align
                extra = struct.pack('<HHH', 0xd935, 2 + fill, to_align) + bytes(fill)
            fields = struct.pack('<HHHIIIIH', 20, 0x800, 8 if entry.packed else 0, DATE, crc, len(body), size, len(name))
            f.write(b'PK\3\4' + fields + struct.pack('<H', len(extra)) + name + extra)
            f.write(body)
            listed.append(b'PK\1\2' + struct.pack('<H', 20) + fields + struct.pack('<HHHHII', 0, 0, 0, 0, 0, at) + name)
            said(size)
        start = f.tell()
        f.write(b''.join(listed))
        size = f.tell() - start
        if f.tell() >= 1 << 32 or len(listed) >= 65535: raise SystemExit('the app would be too large')
        f.write(b'PK\5\6' + struct.pack('<HHHHIIH', 0, 0, len(listed), len(listed), size, start, 0))
    return start


def prime(bits):
    pick = random.SystemRandom()
    small = [p for p in range(3, 2000, 2) if all(p % q for q in range(3, int(p ** .5) + 1, 2))]
    while True:
        n = pick.getrandbits(bits) | 3 << bits - 2 | 1
        if any(n % p == 0 for p in small) or n % 65537 == 1: continue
        d, r = n - 1, 0
        while d % 2 == 0: d, r = d // 2, r + 1
        for _ in range(40): # Miller-Rabin
            x = pow(pick.randrange(2, n - 1), d, n)
            if x in (1, n - 1): continue
            for _ in range(r - 1):
                x = x * x % n
                if x == n - 1: break
            else: break
        else: return n


def der(tag, *parts):
    body = b''.join(parts)
    n = len(body)
    length = bytes([n]) if n < 128 else bytes([0x80 | (n.bit_length() + 7) // 8]) + n.to_bytes((n.bit_length() + 7) // 8, 'big')
    return bytes([tag]) + length + body


def number(n): return der(2, n.to_bytes(n.bit_length() // 8 + 1, 'big'))


SHA256_RSA = der(0x30, bytes.fromhex('06092a864886f70d01010b'), der(5))


class Key:
    """Kept in a file of the player's: an app only updates one signed with the same key."""
    def __init__(self, path):
        if os.path.exists(path):
            with open(path) as f: self.n, self.d = (int(x, 16) for x in json.load(f))
        else:
            while True:
                p, q = prime(1024), prime(1024)
                if p != q and (p * q).bit_length() == 2048: break
            self.n, self.d = p * q, pow(65537, -1, (p - 1) * (q - 1))
            with open(os.open(path + '.part', os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), 'w') as f: json.dump([hex(self.n), hex(self.d)], f)
            os.replace(path + '.part', path)
        self.public = der(0x30, der(0x30, bytes.fromhex('06092a864886f70d010101'), der(5)), der(3, b'\0', der(0x30, number(self.n), number(65537))))
        name = der(0x30, der(0x31, der(0x30, bytes.fromhex('0603550403'), der(12, b'Made on this PC'))))
        body = der(0x30, der(0xa0, number(2)), number(1), SHA256_RSA, name, der(0x30, der(23, b'200101000000Z'), der(23, b'491231000000Z')), name, self.public)
        self.certificate = der(0x30, body, SHA256_RSA, der(3, b'\0', self.sign(body)))

    def sign(self, data):
        digest = bytes.fromhex('3031300d060960864801650304020105000420') + hashlib.sha256(data).digest()
        padded = b'\0\1' + b'\xff' * (256 - 3 - len(digest)) + b'\0' + digest
        return pow(int.from_bytes(padded, 'big'), self.d, self.n).to_bytes(256, 'big')


def sign(path, start, key, jobs):
    """Puts the signature before the list of files, which starts at `start`."""
    long = lambda b: struct.pack('<I', len(b)) + b
    with open(path, 'r+b') as f:
        with mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as whole:
            size, end = len(whole), len(whole) - 22
            pieces = [(a, min(a + (1 << 20), hi)) for lo, hi in ((0, start), (start, end), (end, size)) for a in range(lo, hi, 1 << 20)]
            def digest(piece): return hashlib.sha256(b'\xa5' + struct.pack('<I', piece[1] - piece[0]) + whole[piece[0]:piece[1]]).digest()
            with concurrent.futures.ThreadPoolExecutor(jobs) as pool: digests = list(pool.map(digest, pieces))
            tail = whole[start:]
        top = hashlib.sha256(b'\x5a' + struct.pack('<I', len(digests)) + b''.join(digests)).digest()
        rsa = 0x0103 # RSASSA-PKCS1-v1_5 with SHA2-256
        signed = long(long(struct.pack('<I', rsa) + long(top))) + long(long(key.certificate)) + long(b'')
        signer = long(signed) + long(long(struct.pack('<I', rsa) + long(key.sign(signed)))) + long(key.public)
        pair = struct.pack('<I', 0x7109871a) + long(long(signer))
        pairs = struct.pack('<Q', len(pair)) + pair
        length = struct.pack('<Q', len(pairs) + 24)
        block = length + pairs + length + b'APK Sig Block 42'
        if start + len(block) >= 1 << 32: raise SystemExit('the app would be too large')
        f.seek(start)
        f.write(block + tail[:-6] + struct.pack('<I', start + len(block)) + tail[-2:])
