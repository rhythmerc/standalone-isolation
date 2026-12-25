"""What the setup fetches from Google: a compiler (the few files of the Android NDK that are needed, out of its zip) and adb. All of it is
checked against what is noted here."""
import hashlib, io, os, shutil, ssl, sys, time, urllib.request, zipfile

FROM = 'https://dl.google.com/android/repository/'
WINDOWS = os.name == 'nt'
LLVM = 'android-ndk-r27/toolchains/llvm/prebuilt/' + ('windows-x86_64/' if WINDOWS else 'linux-x86_64/')
# The zip, how many files of it, and the SHA-256 of their list (name, size, CRC-32).
NDK = ('android-ndk-r27-windows.zip', 1854, '4c8a45d3cf03d5f1527532e1ef783f04289776f6626de3f97798ab8de22597a1') if WINDOWS else ('android-ndk-r27-linux.zip', 1861, 'c3bc9fe395ce01ff9beb2b3cf79b817b9635a7bcb760f5262dd780fcd4db018e')
PROGRAMS = {'bin/clang.exe': 'bin/clang.exe', 'bin/ld.lld.exe': 'bin/ld.lld.exe', 'bin/libwinpthread-1.dll': 'bin/libwinpthread-1.dll', 'bin/libxml2.dll': 'bin/libxml2.dll'} if WINDOWS else \
           {'bin/clang-18': 'bin/clang', 'bin/lld': 'bin/ld.lld', 'lib/libxml2.so.2': 'lib/libxml2.so.2'}
FOLDERS = ('lib/clang/18/include/', 'lib/clang/18/lib/linux/aarch64/', 'lib/clang/18/lib/linux/libclang_rt.builtins-aarch64-', 'sysroot/usr/include/', 'sysroot/usr/lib/aarch64-linux-android/29/')
NOT = ('/c++/', 'lldb-server', 'libFuzzer', 'libomp')
# The C++ library the game was built for, which later NDKs have no more.
GNU = ('android-ndk-r17c-linux-x86_64.zip', 'android-ndk-r17c/sources/cxx-stl/gnu-libstdc++/4.9/libs/arm64-v8a/libgnustl_shared.so', 'b47b545dc6415a7aafb8a6808812e93ac52f722be8e88ae19b4aa2ba5f9fc0af')
ADB = ('platform-tools_r37.0.4-win.zip', '1f41bf0a29e264e62226a9800c7e5b7c0f2b39e8') if WINDOWS else ('platform-tools_r37.0.4-linux.zip', 'ea47cb02c83c6194957d618fe62c3d68bccd7f38')


def context():
    c = ssl.create_default_context()
    if not WINDOWS and not c.cert_store_stats()['x509_ca']: # (our Python does not know where every Linux keeps them)
        for at in ('/etc/ssl/certs/ca-certificates.crt', '/etc/pki/tls/certs/ca-bundle.crt', '/etc/ssl/ca-bundle.pem', '/etc/ssl/cert.pem', '/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem'):
            if os.path.exists(at): c.load_verify_locations(at); break
    return c


def ask(url, headers={}, method='GET'):
    """(headers, body); three times, as networks are."""
    for again in range(3):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers=headers, method=method), timeout=60, context=context()) as r:
                body = r.read()
                if 'Range' in headers and r.status != 206: raise OSError('no part of the file was given')
                return r.headers, body
        except OSError as e:
            if again == 2: raise SystemExit('Could not download %s: %s\nCheck the connection and start this again: it goes on from here.' % (url, e))
            time.sleep(2 + 3 * again)


class Remote(io.RawIOBase):
    """A file on a server, read in parts."""
    def __init__(self, url):
        self.url, self.at = url, 0
        self.size = int(ask(url, method='HEAD')[0]['Content-Length'])
    def readable(self): return True
    def seekable(self): return True
    def tell(self): return self.at
    def seek(self, to, whence=0):
        self.at = (0, self.at, self.size)[whence] + to
        return self.at
    def readinto(self, into):
        n = min(len(into), self.size - self.at)
        if n <= 0: return 0
        _, got = ask(self.url, {'Range': 'bytes=%d-%d' % (self.at, self.at + n - 1)})
        into[:len(got)] = got
        self.at += len(got)
        return len(got)


def remote_zip(name): return zipfile.ZipFile(io.BufferedReader(Remote(FROM + name), 4 << 20))


def put(path, data, program=False):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f: f.write(data)
    if program: os.chmod(path, 0o755)


def compiler(to, said=print):
    """clang, lld and Android's headers and libraries, in `to`. Returns clang."""
    clang, done = os.path.join(to, 'bin', 'clang.exe' if WINDOWS else 'clang'), os.path.join(to, 'done')
    if os.path.exists(done) and open(done).read() == NDK[2]: return clang
    if os.path.exists(to): shutil.rmtree(to)
    said('Fetching the compiler from Google (about 85 MB)...')
    with remote_zip(NDK[0]) as z:
        wanted = []
        for i in z.infolist():
            if i.is_dir() or not i.filename.startswith(LLVM): continue
            rest = i.filename[len(LLVM):]
            if rest in PROGRAMS: wanted.append((i, PROGRAMS[rest]))
            elif rest.startswith(FOLDERS) and not any(n in i.filename for n in NOT): wanted.append((i, rest))
        listed = hashlib.sha256('\n'.join(sorted('%s %d %08x' % (i.filename, i.file_size, i.CRC) for i, _ in wanted)).encode()).hexdigest()
        if (len(wanted), listed) != NDK[1:]: raise SystemExit("Google's compiler is not the one expected (%d files, %s)." % (len(wanted), listed))
        total, had = sum(i.compress_size for i, _ in wanted), 0
        for i, rest in sorted(wanted, key=lambda w: w[0].header_offset):
            put(os.path.join(to, *rest.split('/')), z.read(i), rest.startswith('bin/')) # (its CRC is checked by zipfile)
            before, had = had, had + i.compress_size
            if had * 10 // total != before * 10 // total: said('  %d%%' % (had * 100 // total))
    put(done, NDK[2].encode())
    return clang


def gnu_library(to):
    if os.path.exists(to) and hashlib.sha256(open(to, 'rb').read()).hexdigest() == GNU[2]: return
    with remote_zip(GNU[0]) as z: data = z.read(GNU[1])
    if hashlib.sha256(data).hexdigest() != GNU[2]: raise SystemExit("Google's C++ library is not the one expected.")
    put(to, data)


def adb(to, said=print):
    """The player's own adb if there is one, else Google's in `to`."""
    name = 'adb.exe' if WINDOWS else 'adb'
    found = shutil.which('adb') or os.path.join(to, 'platform-tools', name)
    if os.path.exists(found): return found
    said('Fetching adb from Google (about 10 MB), which installs apps on the headset...')
    _, data = ask(FROM + ADB[0])
    if hashlib.sha1(data).hexdigest() != ADB[1]: raise SystemExit("Google's adb is not the one expected.")
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        for i in z.infolist():
            if not i.is_dir() and '..' not in i.filename: put(os.path.join(to, *i.filename.split('/')), z.read(i), True)
    return found
