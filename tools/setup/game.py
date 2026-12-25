"""The player's own copy of the game: where it is, and that it is whole. Only read, never written to."""
import concurrent.futures, hashlib, os, re

APP, PROGRAM, DATA = 214490, 'bin/AlienIsolation', 'share/data/data/packages'
# The Linux version's two depots (its program; the data), as Steam's console fetches them on any system.
DEPOTS = [(214502, 636245117775294378, '122 MB'), (214503, 3949263265395451999, '22 GB')]


def steams():
    """Folders of Steam's."""
    if os.name == 'nt':
        import winreg
        for root, key, name in ((winreg.HKEY_CURRENT_USER, r'Software\Valve\Steam', 'SteamPath'), (winreg.HKEY_LOCAL_MACHINE, r'SOFTWARE\WOW6432Node\Valve\Steam', 'InstallPath')):
            try:
                with winreg.OpenKey(root, key) as k: yield winreg.QueryValueEx(k, name)[0]
            except OSError: pass
        yield r'C:\Program Files (x86)\Steam'
    else:
        home = os.path.expanduser('~')
        for at in ('.local/share/Steam', '.steam/steam', '.steam/root', '.var/app/com.valvesoftware.Steam/.local/share/Steam', 'snap/steam/common/.local/share/Steam'):
            yield os.path.join(home, at)
            yield os.path.join(home, at, 'ubuntu12_32') # (where its console puts depots on Linux)


def libraries():
    found = []
    for steam in steams():
        some = [steam]
        try:
            with open(os.path.join(steam, 'steamapps', 'libraryfolders.vdf'), encoding='utf-8', errors='replace') as f:
                some += [p.replace('\\\\', '\\') for p in re.findall(r'"path"\s+"([^"]+)"', f.read())]
        except OSError: pass
        for one in some:
            one = os.path.realpath(one)
            if one not in found and os.path.isdir(os.path.join(one, 'steamapps')): found.append(one)
    return found


def find(given):
    """(the folders the game's files are in: one, or one for each depot; what was seen instead)"""
    if given: places = [[os.path.abspath(g) for g in given]]
    else:
        installed = [os.path.join(l, 'steamapps', 'common', 'Alien Isolation') for l in libraries()]
        fetched = [os.path.join(l, 'steamapps', 'content', 'app_%d' % APP, 'depot_%d' % d) for d, _, _ in DEPOTS for l in libraries()]
        places = [[i] for i in installed] + [fetched]
    for place in places:
        if any(os.path.isfile(os.path.join(p, PROGRAM)) for p in place) and any(os.path.isdir(os.path.join(p, DATA)) for p in place): return place, False
    every = [p for place in places for p in place]
    if any(os.path.isfile(os.path.join(p, PROGRAM)) for p in every): return None, 'Its program was, but not its data: the second download below is not there yet.'
    if any(os.path.isdir(os.path.join(p, DATA)) for p in every): return None, 'Its data was, but not its program: the first download below is not there yet.'
    if any(os.path.isfile(os.path.join(p, 'AI.exe')) for p in every): return None, 'The Windows version was: the headset app is made from the Linux one.'
    return None, ''


def wanted(path):
    """What the app takes, by a list made from a copy as Steam has it (release.py): files (path, size, SHA-256) and links (path, to)."""
    files, links = [], []
    with open(path, encoding='utf-8') as f:
        for line in f:
            kind, *rest = line.rstrip('\n').split('\t')
            if kind == 'file': files.append((rest[0], int(rest[1]), rest[2]))
            elif kind == 'link': links.append(tuple(rest))
    return files, links


def check(places, files, jobs):
    """Where each file is, and what is wrong: (path, why)."""
    def look(one):
        path, size, sha = one
        for place in places:
            at = os.path.join(place, *path.split('/'))
            if not os.path.isfile(at): continue
            if os.path.getsize(at) != size: return path, None, 'not the size it should be'
            with open(at, 'rb') as f: right = hashlib.file_digest(f, 'sha256').hexdigest() == sha
            return path, at, None if right else 'changed'
        return path, None, 'missing'
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool: seen = list(pool.map(look, files))
    return {p: at for p, at, _ in seen}, [(p, why) for p, _, why in seen if why]
