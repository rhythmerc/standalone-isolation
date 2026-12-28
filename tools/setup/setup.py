"""Makes the headset app of Alien: Isolation's first level from the player's own copy, on their own PC, and puts it on their Quest 3.

What it does: finds the game's Linux version and checks its files, fetches a compiler, recompiles the game for the headset, packs the
app and installs it. Nothing of the game comes with this program, and nothing is sent anywhere. Runs on Windows and Linux.
"""
import argparse, os, re, shutil, subprocess, sys, time, zipfile
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import apk, fetch, game, mother

NAME, PACKAGE = 'Isolation: first level', 'org.standaloneisolation.level1'
RECOMP = os.path.join(HERE, 'recomp')
TARGET = 'aarch64-linux-android29'
OPTIONS = ['--game', '{files}/bundle/game', '{files}/bundle/player']
for s in ['HOME={files}/home', 'ISO_OWNED={files}/bundle/owned.txt', 'ISO_GO_ON=1', 'ISO_PAD=1', 'ISO_FPS=40', 'ISO_ONLY=1']: OPTIONS += ['--game-set', s]
OPTIONS += ['--turn', 'snap', '--turn-step', '30']
PREBUILT = ['libgame.so', 'libplayer.so', 'libopen.so', 'libsteam_api.so'] # (ours and open source; no part of the game)
LIFTED = [('cf', 'libCoreFoundation.so.476'), ('uc', 'libicuuc.so.51'), ('i18n', 'libicui18n.so.51')]


def say(text=''): print(text, flush=True)


def memory():
    """In GB."""
    if os.name != 'nt': return os.sysconf('SC_PAGE_SIZE') * os.sysconf('SC_PHYS_PAGES') / 1e9
    import ctypes
    class Status(ctypes.Structure): _fields_ = [('size', ctypes.c_uint32), ('load', ctypes.c_uint32)] + [('n%d' % i, ctypes.c_uint64) for i in range(7)]
    s = Status(size=ctypes.sizeof(Status))
    ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(s))
    return s.n0 / 1e9


def run(command, what):
    r = subprocess.run(command, capture_output=True, text=True, encoding='utf-8', errors='replace')
    if r.returncode: raise SystemExit('%s failed:\n%s' % (what, (r.stdout + r.stderr)[-3000:]))


def lift(binary, out, clang, jobs, what):
    """One of the game's programs as C, and that built for the headset."""
    p = subprocess.Popen([sys.executable, '-I', '-X', 'utf8', os.path.join(RECOMP, 'lift_all.py'), binary, out, '--jobs', str(jobs), '--cc', clang, '--target', TARGET, '--count'],
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace')
    last, shown = [], ''
    try:
        for line in p.stdout:
            m = re.match(r'(lifted|compiled) (\d+) (\d+)$', line)
            if not m: last = (last + [line])[-40:]; continue
            now = '  %s: %s, %d%%' % (what, 'translating' if m[1] == 'lifted' else 'compiling', int(m[2]) * 100 // int(m[3]) // 10 * 10)
            if now != shown and int(m[3]) > 100: say(now); shown = now
    finally:
        if p.poll() is None and sys.exc_info()[0]: p.terminate()
    if p.wait(): raise SystemExit('Recompiling %s failed:\n%s' % (what, ''.join(last)))
    run([clang, '--target=' + TARGET, '-O1', '-fPIC', '-fvisibility=hidden', '-w', '-c', os.path.join(out, 'src', 'table.c'), '-o', os.path.join(out, 'table.o')], 'Compiling')


def recompile(at, work, clang, jobs):
    """lifted.so and the three libraries, in work/libraries."""
    built, libraries = os.path.join(work, 'recompiled'), os.path.join(work, 'libraries')
    os.makedirs(libraries, exist_ok=True)
    os.makedirs(built, exist_ok=True)
    link = [clang, '--target=' + TARGET, '-shared', '-fuse-ld=lld']
    main, quest = os.path.join(built, 'game'), os.path.join(built, 'quest.o')
    lift(at[game.PROGRAM], main, clang, jobs, 'the game')
    run([clang, '--target=' + TARGET, '-march=armv8.4-a', '-O2', '-fPIC', '-fvisibility=hidden', '-w', '-I', os.path.join(HERE, 'pcrecomp', 'runtime', 'recomp64_cpu'), '-I', os.path.join(RECOMP, 'runtime'),
         '-c', os.path.join(RECOMP, 'runtime', 'quest.c'), '-o', quest], 'Compiling')
    lifted = os.path.join(libraries, 'lifted.so')
    run(link + ['-Wl,-Bsymbolic', '-Wl,-soname,lifted.so', quest, os.path.join(main, 'table.o'), '@' + os.path.join(main, 'objects'), '-lm', '-ldl', '-o', lifted], 'Linking')
    for name, file in LIFTED:
        out = os.path.join(built, name)
        lift(at['lib/x86_64/' + file], out, clang, jobs, file)
        run(link + ['-Wl,-soname,lib%s.so' % name, os.path.join(out, 'table.o'), '@' + os.path.join(out, 'objects'), lifted, '-lm', '-o', os.path.join(libraries, 'lib%s.so' % name)], 'Linking')
    return [os.path.join(libraries, n) for n in ['lifted.so'] + ['lib%s.so' % n for n, _ in LIFTED]]


def pack(at, files, links, libraries, work, jobs):
    """The app: ours, with the game's files and libraries in it. Bundle.java puts them in their place at its first start."""
    import hashlib
    # The record the game's own check is answered from (steam/standin.c): written only here, after every file has been found right.
    record = ('app %d\nlanguage english\n' % game.APP).encode()
    whole = [('player/' + p, at[p], size) for p, size, _ in files] + [('game/' + os.path.basename(p), p, os.path.getsize(p)) for p in libraries]
    body = ''.join('file\t%d\t%s\n' % (size, p) for p, _, size in whole) + 'file\t%d\towned.txt\n' % len(record) + ''.join('link\tplayer/%s\tplayer/%s\n' % l for l in links)
    options = '\n'.join(OPTIONS) + '\n'
    seal = hashlib.sha256((body + options).encode() + ''.join(sha for _, _, sha in files).encode())
    for p in libraries:
        with open(p, 'rb') as f: seal.update(hashlib.file_digest(f, 'sha256').digest())
    entries = []
    with zipfile.ZipFile(os.path.join(HERE, 'prebuilt', 'base.apk')) as base:
        for i in base.infolist(): entries.append(apk.Entry(i.filename, data=base.read(i), packed=i.compress_type != zipfile.ZIP_STORED))
    entries += [apk.Entry('assets/bundle/list.txt', data=('id %s\n' % seal.hexdigest() + body).encode()), apk.Entry('assets/bundle/options.txt', data=options.encode()),
                apk.Entry('assets/bundle/files/owned.txt', data=record)]
    entries += [apk.Entry('assets/bundle/files/' + p, path, packed=not re.search(r'\.(webm|wem|pck)$', p)) for p, path, _ in whole]
    to, total, had = os.path.join(work, 'isolation-first-level.apk'), sum(e.size() for e in entries), [0]
    def said(size):
        before, had[0] = had[0], had[0] + size
        if had[0] * 5 // total != before * 5 // total: say('  %d%%' % (had[0] * 100 // total))
    start = apk.write_zip(to + '.part', entries, jobs, said)
    apk.sign(to + '.part', start, apk.Key(os.path.join(work, 'signing-key.json')), jobs)
    os.replace(to + '.part', to)
    return to


def for_mother(at, work):
    """MU-TH-UR's files (docs/MOTHER.md): what is in "mother" beside this program (her cards; her language model, if someone put it there), and what is heard at her console, out of the player's copy. As `files`; `at` gets them too."""
    import hashlib
    heard = os.path.join(work, 'keys.bin')
    mother.make(lambda path: next(q for p, q in at.items() if p.lower() == path.lower()), heard)
    out = []
    for p in [os.path.join(HERE, 'mother', n) for n in sorted(os.listdir(os.path.join(HERE, 'mother')))] + [heard]:
        name = 'mother/' + os.path.basename(p)
        with open(p, 'rb') as f: out.append((name, os.path.getsize(p), hashlib.file_digest(f, 'sha256').hexdigest()))
        at[name] = p
    return out


def install(app, work, device):
    adb = fetch.adb(work, say)
    def call(*args, **more): return subprocess.run([adb, *args], capture_output=True, text=True, encoding='utf-8', errors='replace', **more)
    told = None
    while True:
        lines = [l.split() for l in call('devices', '-l').stdout.splitlines()[1:] if l.strip()]
        seen = [l for l in lines if (l[0] == device if device else 'model:Quest_3' in l or 'model:Quest_3S' in l or l[1] == 'unauthorized')]
        ready = [l[0] for l in seen if l[1] == 'device']
        if len(ready) == 1: break
        now = 'More than one headset is connected: unplug the others, or name one with --device.' if ready else \
              'The headset is there, but has not allowed this PC yet: put it on and choose Allow.' if seen else \
              'Connect the headset by USB, with developer mode on (see the README), and put it on to allow this PC.'
        if now != told: say(now + '  (Waiting. Ctrl+C stops; the app is kept.)'); told = now
        time.sleep(2)
    say('Installing on the headset; a few minutes by USB...')
    r = call('-s', ready[0], 'install', '-r', app)
    if 'Success' in r.stdout: return
    text = (r.stdout + r.stderr).strip()
    if 'INSUFFICIENT_STORAGE' in text or 'No space' in text: text += '\n\nThe headset is short of space: about 7 GB should be free.'
    if 'UPDATE_INCOMPATIBLE' in text: text += '\n\nThere is an app from another PC, or from before the work folder was deleted. Uninstall "%s" in the headset first (its saves go too).' % NAME
    raise SystemExit('The headset did not take the app:\n' + text)


def ask_for_game(other, can_ask):
    say()
    say("The game's Linux version was not found." + (' (%s)' % other if other else ''))
    say('If you own the game, Steam gives it to you on any system. In the Steam app:')
    say('  1. Open its console: type  steam://open/console  in a browser or in Run (Windows key + R).')
    say('  2. In the box at the bottom of it, enter these, one after the other:')
    for depot, manifest, size in game.DEPOTS: say('       download_depot %d %d %d     (%s)' % (game.APP, depot, manifest, size))
    say('  3. Wait for "Depot download complete" for both. The console shows no progress meanwhile.')
    say('Files that are elsewhere can be given with --game <folder>, once for each folder.')
    if not can_ask: raise SystemExit(1)
    input('\nPress Enter when both are complete, or Ctrl+C to stop. ')


def main():
    ap = argparse.ArgumentParser(prog='isolation', description="Makes the Quest 3 app of Alien: Isolation's first level from your own copy of the game, and installs it.")
    ap.add_argument('--game', action='append', metavar='FOLDER', help="where the game's Linux version is (more than once for depots in folders of their own); else it is looked for in Steam's")
    ap.add_argument('--work', default=os.path.join(os.path.dirname(HERE), 'work'), metavar='FOLDER', help='where everything is made (about 4 GB); default: "work", beside this program')
    ap.add_argument('--jobs', type=int, help='how many files to compile at once')
    ap.add_argument('--device', metavar='SERIAL', help='the headset to install on, as "adb devices" names it')
    ap.add_argument('--check', action='store_true', help="only check the game's files")
    ap.add_argument('--no-install', action='store_true', help='only make the app')
    ap.add_argument('--install-only', action='store_true', help='install the app made before')
    a = ap.parse_args()
    began = time.time()
    work = os.path.abspath(a.work)
    jobs = a.jobs or max(1, min((os.cpu_count() or 2) - 1, int(memory() / 1.2), 60))
    app = os.path.join(work, 'isolation-first-level.apk')
    if a.install_only:
        if not os.path.exists(app): raise SystemExit('There is no app yet in ' + work)
        install(app, work, a.device)
        return say('\nInstalled: "%s", under Unknown Sources in the headset\'s library.' % NAME)

    say('1/5  Looking for the game')
    files, links = game.wanted(os.path.join(HERE, 'files.txt'))
    can_ask = sys.stdin is not None and sys.stdin.isatty()
    while True:
        places, other = game.find(a.game)
        if places: break
        ask_for_game(other, can_ask and not a.game)
    for p in places:
        if os.path.isdir(p): say('  ' + p)
    say('2/5  Checking its files')
    while True:
        at, wrong = game.check(places, files, min(jobs, 8))
        if not wrong: break
        say('  %d of the %d files needed are not as Steam has them:' % (len(wrong), len(files)))
        for path, why in wrong[:8]: say('    %s: %s' % (path, why))
        say('  Mods have to be taken out, and a download has to be complete. For an installed game: Properties, Installed Files, Verify, in Steam.')
        if not can_ask: raise SystemExit(1)
        input('Press Enter to check again, or Ctrl+C to stop. ')
    say('  All %d are right.' % len(files))
    if a.check: return
    os.makedirs(work, exist_ok=True)
    if shutil.disk_usage(work).free < 5e9 and not os.path.exists(app): raise SystemExit('About 5 GB have to be free where this works: ' + work)

    say('3/5  Recompiling the game for the headset (this is the long part)')
    clang = fetch.compiler(os.path.join(work, 'compiler'), lambda t: say('  ' + t))
    gnu = os.path.join(work, 'libraries', 'libgnustl_shared.so')
    fetch.gnu_library(gnu)
    lifted = recompile(at, work, clang, jobs)

    say('4/5  Packing the app')
    app = pack(at, files + for_mother(at, work), links, lifted + [gnu] + [os.path.join(HERE, 'prebuilt', n) for n in PREBUILT], work, jobs)
    say('  %s (%.1f GB), %.0f minutes in all' % (app, os.path.getsize(app) / 1e9, (time.time() - began) / 60))
    say("  It has your copy of the game in it: it is for your own headset. Please don't pass it on.")
    if a.no_install: return
    say('5/5  Installing it')
    install(app, work, a.device)
    say('\nDone. In the headset: Library, Unknown Sources, "%s".' % NAME)
    say('Its first start takes a little longer, as it unpacks the game.')


if __name__ == '__main__':
    try: main()
    except (KeyboardInterrupt, EOFError): say('\nStopped. Start it again to go on.'); sys.exit(1)
