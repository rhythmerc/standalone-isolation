#!/usr/bin/env python3
"""Makes the zip that players get (docs/SETUP.md): python3 -I tools/setup/release.py <the app without a game> <libopen.so> <the install> <the NDK> <out folder>

The zip holds this folder, the lifter, our own runtime built for the headset, and a Python for Windows and for Linux. Nothing of the game: of
the install, which has to be as Steam gives it, only a list is made of what the app takes (names, sizes, hashes), so that setup.py can check
a player's copy. It looks through all of it for what must not be there before it is done.
"""
import hashlib, io, os, re, shutil, struct, subprocess, sys, tarfile, urllib.request, zipfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
NAME = 'isolation-first-level'
PYTHON = 'https://github.com/astral-sh/python-build-standalone/releases/download/20261215/cpython-3.13.18%2B20261215-x86_64-'
FETCHED = { # name -> (from, SHA-256)
    'python-windows.tar.gz': (PYTHON + 'pc-windows-msvc-install_only_stripped.tar.gz', '8eeb270d51cc9cd544cb6c314719f170b251859b61016ec7915494d016ef5932'),
    'python-linux.tar.gz': (PYTHON + 'unknown-linux-gnu-install_only_stripped.tar.gz', 'ff74eb4cbfedf13968cb04545b4626bbcd1c05bf976f7dbaa625cb5143ef44b7')}
CAPSTONE = {'windows': ('win_amd64', '732cedbbb56d42e723f14d7af6387f1454194a820b4b96b56d1e53f865ef85d0'), 'linux': ('manylinux2014_x86_64', '273fd8d747d2e35c88f91450be51a603ecfaafb00d96d9f315dcb8689c86193e')}
NOT_PYTHON = re.compile(r'/(test|tests|idlelib|tkinter|turtledemo|ensurepip|pip|pip-[^/]*|lib2to3|include|Scripts|tcl[^/]*|tk[^/]*|itcl[^/]*|thread[0-9][^/]*|pkgconfig|share|config-[^/]*|__pycache__)/'
                        r'|/(tcl|tk|_tkinter|_test|libtcl|libtk|zlib1)[^/]*$|\.(pdb|lib|a)$')

LEVEL = 'bsp_torrens'
DATA = 'share/data/data/'
BINARIES = ['bin/AlienIsolation', 'lib/x86_64/libCoreFoundation.so.476', 'lib/x86_64/libicudata.so.51', 'lib/x86_64/libicui18n.so.51', 'lib/x86_64/libicuuc.so.51']
FILMS = r'(cutscene_0[01]|[a-z_]*ident|kgcrop|ls_intro)\.'          # the companies', the two around the level
BEHIND_MENU = r'(.*(ex|in)terior.*|landing.*|shuttle.*|nostromo.*|derelict.*)\.webm'  # one of 47 by chance: 6 of them, by all the names
# What of the sounds: the banks but those of other levels; the streams that these banks name. The level has the epilogue as well, which shares a bank with the
# mission before it: of that one's streams only those of the events that the level's script names. The music, too: of its cues the epilogue has 16 and 10.
SHARED = 'm33_showdown.bnk'
MUSIC = {'ms_10.bnk': {134626816, 131745092}}
OTHERS = r'(dynamicload_(?!bsp_torrens)|m(?!01_|33_showdown)\d\d_|dialogue_m(?!01|3401)|mission_dlc|challengemap|dlc|nostromo|bsp_(?!torrens)|ms_(?!10?\.|\d*_)|(eng|hab|sci|tech)_|ambient_(eng|hab|sci|tech)|amb_nostromo|solace|p01)'
LANGUAGES = r'(french|german|italian|spanish|portuguese|russian|polish|czech)'
DLC = r'(^|.*/)(dlc[^/]*(/.*)?)$'                                   # (in depots of their own; the app has none, whoever makes it)


def objects(path):
    """what is in a bank: number -> (kind, the rest of it)"""
    d, at, found = open(path, 'rb').read(), 0, {}
    while at + 8 <= len(d):
        size = struct.unpack_from('<I', d, at + 4)[0]
        if d[at:at + 4] == b'HIRC':
            o = at + 12
            for _ in range(struct.unpack_from('<I', d, at + 8)[0]):
                kind, long, number = struct.unpack_from('<BII', d, o)
                found[number] = kind, d[o + 9:o + 5 + long]
                o += 5 + long
        at += 8 + size
    return found


def numbers(b): return {struct.unpack_from('<I', b, o)[0] for o in range(len(b) - 3)}


def streams_of_script(path, script):
    """what the events in a bank that a level's script names may play, as numbers"""
    SOUND, ACTION, EVENT = 2, 3, 4
    all_of, named, seen, found = objects(path), set(), set(), set()
    for word in set(re.findall(rb'[A-Za-z][A-Za-z0-9_]{3,70}', open(script, 'rb').read())):
        n = 2166136261
        for c in word.lower(): n = n * 16777619 & 0xffffffff ^ c
        if all_of.get(n, (0,))[0] == EVENT: named.add(n)
    while named:
        one = named.pop()
        seen.add(one)
        kind, b = all_of[one]
        if kind == SOUND: found |= numbers(b); continue
        for n in numbers(b) & all_of.keys() - seen:
            if kind in (ACTION, EVENT) or one in numbers(all_of[n][1]): named.add(n)  # (what is in another names it, and is named by it)
    return found


def banks_and_streams(folder, script):
    names = os.listdir(folder)
    streams = {int(n[:-4]): n for n in names if re.fullmatch(r'\d+\.wem', n)}
    banks = [n for n in names if n.endswith('.bnk') and not re.match(OTHERS, n)]
    found = set()
    for n in banks:
        path = os.path.join(folder, n)
        if n in MUSIC: found |= MUSIC[n]; continue
        if n == SHARED: found |= streams_of_script(path, script) & streams.keys(); continue
        d = open(path, 'rb').read()
        at = 0
        while at + 8 <= len(d):
            size = struct.unpack_from('<I', d, at + 4)[0]
            if d[at:at + 4] == b'HIRC':
                b = d[at + 8:at + 8 + size]
                for o in range(4): found.update(x for x in struct.unpack_from(f'<{(len(b) - o) // 4}I', b, o) if x in streams)
            at += 8 + size
    return set(banks), {streams[x] for x in found}


def chosen(install):
    """(the files the app takes, the films that are links to others)"""
    files, links, behind = [], [], []
    banks, streams = banks_and_streams(os.path.join(install, DATA + 'sound'), os.path.join(install, DATA + 'env/production', LEVEL, 'world/commands.bin'))
    for folder, _, names in os.walk(install):
        for n in names:
            path = os.path.relpath(os.path.join(folder, n), install)
            low = path.lower()
            if path in BINARIES: files.append(path)
            if not low.startswith('share/'): continue
            rest = low[len(DATA):] if low.startswith(DATA) else ''
            if re.match(DLC, rest): continue
            if rest.startswith('env/production/') and rest.split('/')[2] not in (LEVEL, 'frontend'): continue
            if rest.startswith('ui/movies/'):
                if re.fullmatch(BEHIND_MENU, n): behind.append(path)
                elif re.match(FILMS, n): files.append(path)
                continue
            if rest.startswith('sound/'):
                inner = rest[6:]
                if re.match(LANGUAGES, inner): continue
                if inner.endswith('.wem') and '/' not in inner and n not in streams: continue
                if inner.endswith('.bnk') and ('/' not in inner and n not in banks or re.match(OTHERS, inner.split('/')[-1])): continue
            files.append(path)
    behind.sort(key=lambda p: (os.path.getsize(os.path.join(install, p)), p))
    files += behind[:6]
    return sorted(files), [(p, behind[i % 6]) for i, p in enumerate(behind[6:])]


def fetched(cache, name):
    url, sha = FETCHED[name]
    at = os.path.join(cache, name)
    if not os.path.exists(at): urllib.request.urlretrieve(url, at + '.part'), os.replace(at + '.part', at)
    if hashlib.sha256(open(at, 'rb').read()).hexdigest() != sha: raise SystemExit(name + ' is not the one expected')
    return at


def main():
    base, libopen, install, ndk, out = map(os.path.abspath, sys.argv[1:])
    cache, top = os.path.join(out, 'fetched'), os.path.join(out, NAME)
    os.makedirs(cache, exist_ok=True)
    if os.path.exists(top): shutil.rmtree(top) # (made here)
    app = os.path.join(top, 'app')
    os.makedirs(os.path.join(app, 'prebuilt'))
    def copy(at, to, *names):
        os.makedirs(os.path.join(top, to), exist_ok=True)
        for n in names: shutil.copyfile(os.path.join(ROOT, at, n), os.path.join(top, to, n))

    # This tool, the lifter and what the lifted code is compiled with.
    copy('tools/setup', 'app', 'setup.py', 'game.py', 'fetch.py', 'apk.py')
    copy('tools/setup/readme', '', 'README.txt', 'README-WINDOWS.txt', 'README-LINUX.txt', 'isolation.bat', 'isolation.sh')
    copy('tools/recomp', 'app/recomp', 'lift_all.py', 'lift.py', 'image.py')
    copy('tools/recomp/runtime', 'app/recomp/runtime', *(n for n in os.listdir(os.path.join(ROOT, 'tools/recomp/runtime')) if n.endswith('.h') or n == 'quest.c'))
    copy('tools/pcrecomp/tools/lift', 'app/pcrecomp/tools/lift', *(n for n in os.listdir(os.path.join(ROOT, 'tools/pcrecomp/tools/lift')) if re.fullmatch(r'lift(32|64)\w*\.py', n)))
    copy('tools/pcrecomp/runtime/recomp64_cpu', 'app/pcrecomp/runtime/recomp64_cpu', *(n for n in os.listdir(os.path.join(ROOT, 'tools/pcrecomp/runtime/recomp64_cpu')) if n.endswith('.h')))

    # Ours for the headset, which has nothing of the game in it.
    built, runtime = os.path.join(app, 'prebuilt'), os.path.join(ROOT, 'tools/recomp/runtime')
    cc = os.path.join(ndk, 'toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android29-clang')
    ours = [cc, '-O2', '-fPIC', '-shared', '-s', '-Wl,--no-undefined', f'-ffile-prefix-map={ROOT}/=']
    fast = ['-march=armv8.4-a', '-Wl,-Bsymbolic']
    at = lambda *names: [os.path.join(runtime, n) for n in names]
    subprocess.run([*ours, *fast, '-DISO_LIBRARY', '-Wl,-soname,libgame.so', '-fvisibility=hidden', *at('quest_run.c', 'scene.c', 'own_view.c', 'terminal.c', 'carried.c', 'jump.c', 'sounds.c', 'steps.c', 'film_decoder.c'), '-ldl', '-lm', '-o', built + '/libgame.so'], check=True)
    subprocess.run([*ours, *fast, '-Wl,-soname,libplayer.so', *at('quest_sdl.c', 'quest_ui.c'), '-lEGL', '-lGLESv3', '-landroid', '-laaudio', '-llog', '-lm', '-o', built + '/libplayer.so'], check=True)
    subprocess.run([*ours, '-Wl,-soname,libsteam_api.so', os.path.join(ROOT, 'tools/steam/standin.c'), '-lm', '-o', built + '/libsteam_api.so'], check=True)
    subprocess.run([os.path.join(os.path.dirname(cc), 'llvm-strip'), '-o', built + '/libopen.so', libopen], check=True)
    with zipfile.ZipFile(base) as old, zipfile.ZipFile(built + '/base.apk', 'w') as new: # (without the signature)
        for i in old.infolist():
            if not i.filename.startswith('META-INF/'): new.writestr(zipfile.ZipInfo(i.filename), old.read(i), i.compress_type)

    # What the app takes of the game.
    files, links = chosen(install)
    def listed(p):
        with open(os.path.join(install, p), 'rb') as f: return 'file\t%s\t%d\t%s\n' % (p, os.path.getsize(os.path.join(install, p)), hashlib.file_digest(f, 'sha256').hexdigest())
    with ThreadPoolExecutor(6) as pool, open(os.path.join(app, 'files.txt'), 'w') as f:
        f.writelines(pool.map(listed, files))
        f.writelines('link\t%s\t%s\n' % l for l in links)

    # Python with capstone.
    for system, (platform, sha) in CAPSTONE.items():
        to = os.path.join(top, 'python', system)
        with tarfile.open(fetched(cache, f'python-{system}.tar.gz')) as t:
            for m in t.getmembers():
                if not m.isfile() or NOT_PYTHON.search('/' + m.name): continue
                path = os.path.join(to, *m.name.split('/')[1:])
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, 'wb') as f: shutil.copyfileobj(t.extractfile(m), f)
                os.chmod(path, 0o755 if m.mode & 0o100 else 0o644)
        wheels = os.path.join(cache, platform)
        if not os.path.isdir(wheels):
            subprocess.run([sys.executable, '-m', 'pip', 'download', '-q', '--no-deps', '--only-binary=:all:', '--python-version', '3.13', '--platform', platform, '-d', wheels, 'capstone==5.0.9'], check=True)
        wheel = os.path.join(wheels, os.listdir(wheels)[0])
        if hashlib.sha256(open(wheel, 'rb').read()).hexdigest() != sha: raise SystemExit(wheel + ' is not the one expected')
        packages = os.path.join(to, 'Lib' if system == 'windows' else 'lib/python3.13', 'site-packages')
        with zipfile.ZipFile(wheel) as z: z.extractall(packages, [n for n in z.namelist() if '/include/' not in n])

    # The licences of all that is in it.
    notices = os.path.join(top, 'LICENSES')
    os.makedirs(notices)
    sdl, opened = os.path.join(ROOT, 'android/third_party/SDL-xr'), os.path.join(ROOT, 'out/libs/src')
    for name, path in {'standalone-isolation': 'LICENSE', 'NOTICES': 'THIRD-PARTY-NOTICES.md', 'pcrecomp': 'tools/pcrecomp/LICENSE', 'revisited-engine': 'engine/revisited-engine/LICENSE', 'revisited-engine-parts': 'engine/revisited-engine/THIRD-PARTY-NOTICES.md',
                       'Barlow-font': 'engine/revisited-engine/third_party/fonts/barlow/OFL.txt', 'PromptFont': 'engine/revisited-engine/third_party/fonts/promptfont/OFL.txt',
                       'OpenXR-loader': 'engine/revisited-engine/third_party/openxr/LICENSE', 'bcdec': 'third_party/bcdec/LICENSE', 'SDL3': sdl + '/LICENSE.txt', 'Dear-ImGui': 'build/_deps/imgui-src/LICENSE.txt',
                       'libogg': opened + '/ogg/COPYING', 'libvorbis': opened + '/vorbis/COPYING', 'FreeType': opened + '/freetype/docs/FTL.TXT', 'libjpeg-turbo': opened + '/jpeg/LICENSE.md',
                       'libvpx': opened + '/vpx/LICENSE', 'libvpx-patents': opened + '/vpx/PATENTS',
                       'libjpeg-turbo-IJG': opened + '/jpeg/README.ijg', 'PCRE': opened + '/pcre/LICENCE', 'Python': os.path.join(top, 'python/linux/lib/python3.13/LICENSE.txt')}.items():
        shutil.copyfile(os.path.join(ROOT, path), os.path.join(notices, name + '.txt'))
    packages = os.path.join(top, 'python/linux/lib/python3.13/site-packages')
    shutil.copyfile(next(os.path.join(f, n) for f, _, names in os.walk(packages) for n in names if n == 'LICENSE.TXT'), os.path.join(notices, 'capstone.txt'))

    # Nothing of the game, nothing of whoever builds this: by content for the game's files, by name for the paths.
    of_game = {l.split('\t')[3].strip() for l in open(os.path.join(app, 'files.txt')) if l.startswith('file') and l.split('\t')[2] != '0'}
    private = [os.path.expanduser('~').encode(), os.path.basename(os.path.expanduser('~')).encode(), b'/var/home']
    everything = sorted(os.path.join(f, n) for f, _, names in os.walk(top) for n in names)
    for path in everything:
        d = open(path, 'rb').read()
        bodies = [d]
        if path.endswith('.apk'): bodies += [z.read(n) for z in [zipfile.ZipFile(io.BytesIO(d))] for n in z.namelist()]
        for b in bodies:
            if hashlib.sha256(b).hexdigest() in of_game: raise SystemExit('a file of the game is in it: ' + path)
            if any(p in b for p in private): raise SystemExit('a private path is in it: ' + path)
        if os.path.basename(path) in ('owned.txt', 'lifted.so', 'signing-key.json') or re.search(r'part\d{4}\.', path): raise SystemExit('this must not be in it: ' + path)

    to = os.path.join(out, NAME + '.zip')
    with zipfile.ZipFile(to + '.part', 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for path in everything:
            i = zipfile.ZipInfo(os.path.relpath(path, out), (2026, 1, 1, 0, 0, 0))
            i.compress_type, i.create_system = zipfile.ZIP_DEFLATED, 3
            i.external_attr = (0o100755 if os.access(path, os.X_OK) or path.endswith('.sh') else 0o100644) << 16
            z.writestr(i, open(path, 'rb').read())
    os.replace(to + '.part', to)
    print(f'{to}: {os.path.getsize(to) / 1e6:.0f} MB, {len(everything)} files; the app takes {len(files)} files of the game')


main()
