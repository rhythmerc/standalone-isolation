"""The player's bin/AlienIsolation: its segments, and its functions from the unwind tables."""
import struct

BUILD_ID = '4ba52f69a9166dedb039c705b7300a9417a8a5f2'


class Image:
    def __init__(self, path):
        self.data = open(path, 'rb').read()
        d = self.data
        if d[:5] != b'\x7fELF\x02' or bytes.fromhex(BUILD_ID) not in d[:0x1000]:
            raise SystemExit('not the known build of AlienIsolation (BuildID %s)' % BUILD_ID)
        phoff, = struct.unpack_from('<Q', d, 32)
        size, count = struct.unpack_from('<HH', d, 54)
        self.segments, self.unwind = [], None   # (va, file size, memory size, offset, flags)
        for i in range(count):
            kind, flags, off, va, _, filesz, memsz, _ = struct.unpack_from('<IIQQQQQQ', d, phoff + i * size)
            if kind == 1:
                self.segments.append((va, filesz, memsz, off, flags))
            if kind == 0x6474E550:
                self.unwind = va
        self.low = min(s[0] for s in self.segments)
        self.high = max(s[0] + s[2] for s in self.segments)

    def read(self, va, n):
        for lo, filesz, memsz, off, _ in self.segments:
            if lo <= va < lo + memsz:
                got = self.data[off + va - lo:off + min(filesz, va - lo + n)]
                return got + bytes(min(n, lo + memsz - va) - len(got))
        raise KeyError('%#x is not in the image' % va)

    def functions(self):
        """(start, size) of every function with an unwind entry, by the .eh_frame_hdr table."""
        h = self.unwind
        if self.read(h, 4) != b'\x01\x1b\x03\x3b':
            raise SystemExit('an .eh_frame_hdr in another encoding')
        count, = struct.unpack('<I', self.read(h + 8, 4))
        table = self.read(h + 12, count * 8)
        found = []
        for start, fde in struct.iter_unpack('<ii', table):
            begin, size = struct.unpack('<iI', self.read(h + fde + 8, 8))
            if h + fde + 8 + begin != h + start:
                raise SystemExit('an unwind entry that disagrees with its table')
            found.append((h + start, size))
        return found
