"""Makes the dev room (docs/DEV_ROOM.md) from the player's own copy of the game: out/devroom/over, the level alone, which is laid over the game's data; and
out/devroom/install, that copy by links with the level in it, for the viewer. The copy itself is only read, and what is made stays in out/.

  python make.py <the player's game folder>

What it needs is fetched the first time: .NET's SDK, from Microsoft, and CathodeLib (MIT), which knows the game's formats. Both go to out/.
"""
import os, shutil, subprocess, sys, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__)); OUT = os.path.abspath(os.path.join(HERE, '../../out')); ROOM = os.path.join(OUT, 'devroom')
SDK, LIBRARY, COMMIT = os.path.join(OUT, 'dotnet/sdk'), os.path.join(OUT, 'CathodeLib'), '69ef3a8eda686865b7b8d4ff461d8afea0354916'
DATA, LEVELS = 'share/data/data', 'share/data/data/env/production'
NAME = 'bsp_torens' # in the game's own list of levels, where it has none: so no list has to be changed

def fetch():
    if not os.path.exists(SDK + '/dotnet'):
        os.makedirs(SDK, exist_ok=True); script = os.path.join(OUT, 'dotnet/dotnet-install.sh')
        urllib.request.urlretrieve('https://dot.net/v1/dotnet-install.sh', script)
        subprocess.run(['bash', script, '--channel', '8.0', '--install-dir', SDK, '--no-path'], check=True)
    if not os.path.exists(LIBRARY):
        subprocess.run(['git', 'clone', '--filter=blob:none', '--no-checkout', 'https://github.com/OpenCAGE/CathodeLib', LIBRARY], check=True)
        subprocess.run(['git', '-C', LIBRARY, 'checkout', '--quiet', COMMIT], check=True)
        subprocess.run(['git', '-C', LIBRARY, 'submodule', 'update', '--init', '--depth', '1'], check=True)

def dotnet(*what, net=False): # 6 GB of memory at most; with the whole disk to read only, but for where it builds
    writes = [x for d in (ROOM, os.path.join(OUT, 'dotnet'), LIBRARY) for x in ('--bind', d, d)]
    env = dict(os.environ, DOTNET_ROOT=SDK, DOTNET_CLI_TELEMETRY_OPTOUT='1', DOTNET_GCHeapHardLimit='0x180000000', DOTNET_GCConserveMemory='5', DOTNET_CLI_HOME=os.path.join(OUT, 'dotnet'), NUGET_PACKAGES=os.path.join(OUT, 'dotnet/nuget'))
    subprocess.run(['bwrap', *([] if net else ['--unshare-net']), '--die-with-parent', '--ro-bind', '/', '/', '--dev', '/dev', '--proc', '/proc', '--tmpfs', '/tmp', *writes, '--chdir', ROOM, SDK + '/dotnet', *what], env=env, check=True)

def stage(game): # the game's data by links, by the upper-case names CathodeLib asks for
    at = os.path.join(ROOM, 'stage')
    if os.path.exists(at): return at
    def links(of, to):
        os.makedirs(to)
        for e in os.scandir(of):
            if e.is_dir(): links(e.path, to + '/' + e.name.upper())
            else: os.symlink(e.path, to + '/' + e.name.upper())
    links(os.path.join(game, DATA), at + '/DATA'); return at

def lay(game, made): # by the game's own names; what the library does not make is the front end's, which the level began as
    over, install = os.path.join(ROOM, 'over'), os.path.join(ROOM, 'install')
    for d in (over, install): shutil.rmtree(d, ignore_errors=True) # (links are not followed)
    level = os.path.join(over, 'env/production', NAME)
    for d, _, files in os.walk(made):
        to = level + d[len(made):].lower(); os.makedirs(to)
        for f in files: os.link(d + '/' + f, to + '/' + f.lower())
    shutil.copyfile(level + '/world/reds.bin', level + '/renderable/reds.bin')
    for k in [subprocess.Popen([sys.executable, HERE + '/havok.py', game, 'convert', f'{level}/world/{f}.hkx64', f'{level}/world/{f}.hkx']) for f in ('physics', 'collision')]:
        if k.wait(): raise SystemExit('the collision could not be written')
    with open(HERE + '/room.txt') as room, open(level + '/labels.txt', 'w') as names: names.writelines(l for l in room if l.startswith(('label ', 'tag '))) # (src/viewer/labels.h)
    front = os.path.join(game, LEVELS, 'frontend')
    for d, _, files in os.walk(front):
        for f in files:
            to = level + d[len(front):] + '/' + f
            if os.path.isdir(os.path.dirname(to)) and not os.path.exists(to): shutil.copyfile(d + '/' + f, to)
    part = ''
    for e in ['', *LEVELS.split('/')]:
        part = os.path.join(part, e); os.makedirs(os.path.join(install, part), exist_ok=True)
        for x in os.listdir(os.path.join(game, part)):
            if not (LEVELS + '/').startswith(os.path.join(part, x) + '/'): os.symlink(os.path.join(game, part, x), os.path.join(install, part, x))
    os.symlink(level, os.path.join(install, LEVELS, NAME))

if __name__ == '__main__':
    game = os.path.realpath(sys.argv[1])
    if os.path.exists(os.path.join(game, LEVELS, NAME)): raise SystemExit('the game has a %s of its own' % NAME)
    os.makedirs(ROOM, exist_ok=True); fetch()
    project = HERE + '/devroom.csproj'
    if not os.path.exists(ROOM + '/obj/project.assets.json'): dotnet('restore', project, net=True)
    dotnet('build', project, '-c', 'Release', '--no-restore', '-v', 'q', '-clp:ErrorsOnly', '-nologo')
    at = stage(game); dotnet('bin/devroom.dll', at, HERE + '/room.txt', NAME.upper())
    lay(game, os.path.join(at, 'DATA/ENV/PRODUCTION', NAME.upper()))
