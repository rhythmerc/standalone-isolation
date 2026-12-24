"""The player's bin/AlienIsolation: its segments, and its functions from the unwind tables. Or one of the libraries it comes with
(LIBRARIES), as if loaded at an address of ours."""
import os, struct

BUILD_ID = '4ba52f69a9166dedb039c705b7300a9417a8a5f2'
# In lib/x86_64: Core Foundation for Linux and the ICU it uses. The last is data only. Where each is put (runtime/quest.c).
LIBRARIES = {'libCoreFoundation.so.476': 0x10000000, 'libicuuc.so.51': 0x11000000, 'libicui18n.so.51': 0x12000000, 'libicudata.so.51': 0x13000000}


class Image:
    def __init__(self, path):
        self.data = open(path, 'rb').read()
        d = self.data
        self.base = LIBRARIES.get(os.path.basename(path), 0)
        if d[:5] != b'\x7fELF\x02' or (not self.base and bytes.fromhex(BUILD_ID) not in d[:0x1000]):
            raise SystemExit('not the known build of AlienIsolation (BuildID %s)' % BUILD_ID)
        phoff, = struct.unpack_from('<Q', d, 32)
        size, count = struct.unpack_from('<HH', d, 54)
        self.segments, self.unwind = [], None   # (va, file size, memory size, offset, flags)
        for i in range(count):
            kind, flags, off, va, _, filesz, memsz, _ = struct.unpack_from('<IIQQQQQQ', d, phoff + i * size)
            va += self.base
            if kind == 1:
                self.segments.append((va, filesz, memsz, off, flags))
            if kind == 0x6474E550:
                self.unwind = va
        if self.base: # its own pointers, as the loader makes them
            at, length = self.section('.rela.dyn')
            patched = bytearray(d)
            for i in range(0, length, 24):
                where, info, to = struct.unpack('<QQq', self.read(at + i, 24))
                for lo, filesz, _, off, _ in self.segments:
                    if info & 0xffffffff == 8 and lo <= where + self.base < lo + filesz: struct.pack_into('<Q', patched, off + where + self.base - lo, self.base + to)
            self.data = bytes(patched)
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

    def section(self, name):
        """(address, size) of a section, by its header."""
        d = self.data
        off, = struct.unpack_from('<Q', d, 40)
        size, count, names = struct.unpack_from('<HHH', d, 58)
        text, = struct.unpack_from('<Q', d, off + names * size + 24)
        for i in range(count):
            n, _, _, va, _, length = struct.unpack_from('<IIQQQQ', d, off + i * size)
            if d[text + n:d.index(b'\0', text + n)].decode() == name: return va + self.base, length
        raise KeyError(name)

    def symbols(self):
        """(name, address, type) of the dynamic symbols; address 0: imported."""
        at, length = self.section('.dynsym')
        names, _ = self.section('.dynstr')
        for i in range(0, length, 24):
            n, info, _, _, va, _ = struct.unpack('<IBBHQQ', self.read(at + i, 24))
            yield self.text(names + n), va and va + self.base, info & 15

    def text(self, va):
        got = b''
        while b'\0' not in got: got += self.read(va + len(got), 64)
        return got[:got.index(b'\0')].decode()

    def imports(self):
        """The PLT's stubs: address -> (the slot it jumps through, the import's name)."""
        rela, length = self.section('.rela.plt')
        names = [n for n, _, _ in self.symbols()]
        by_slot = {}
        for i in range(0, length, 24):
            slot, info, _ = struct.unpack('<QQq', self.read(rela + i, 24))
            by_slot[slot + self.base] = names[info >> 32]
        plt, length = self.section('.plt')
        found = {}
        for va in range(plt + 16, plt + length, 16):
            slot = va + 6 + struct.unpack('<i', self.read(va + 2, 4))[0]
            found[va] = slot, by_slot[slot]
        return found
