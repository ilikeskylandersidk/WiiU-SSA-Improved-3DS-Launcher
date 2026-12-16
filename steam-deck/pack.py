"""Packs the Steam Deck version into one archive: the launcher, and whichever games build.ps1 has built, with the
player's own game files.

  py pack.py [--programs] [--3ds-games FOLDER] [--msys2 FOLDER]

  --programs     without the game files: a small update to unpack over an earlier copy
  --3ds-games    where the launcher installed the 3DS games (%LOCALAPPDATA%\\Programs\\3DS)
  --msys2        where MSYS2 is (C:\\msys64)

The archive holds the player's games: it is for their own Deck and must never go online or into git.
"""
import argparse, atexit, hashlib, os, shutil, struct, subprocess, tarfile, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
SSA = os.path.join(ROOT, 'spyro-wiiu')
TITLE = '0005000010142d00_v0'
PICTURES = os.path.join(os.path.expanduser('~'), 'Documents', 'Skylanders', 'Pictures')
SYSROOT = os.path.join(HERE, 'linux', 'sysroot', 'usr', 'lib', 'x86_64-linux-gnu')
TOP = 'Skylanders'
GAMES = {'ssa': ('Skylanders Spyros Adventure 3DS', '000400000004c000'), 'giants': ('Skylanders Giants 3DS', '00040000000a3500'),
         'sf': ('Skylanders Swap Force 3DS', '00040000000e7f00'), 'tt': ('Skylanders Trap Team 3DS', '000400000013be00'),
         'scr': ('Skylanders SuperChargers Racing 3DS', '000400000016ae00')}
parser = argparse.ArgumentParser(description='Packs the Steam Deck version with your own games.')
parser.add_argument('--programs', action='store_true', help='without the game files (a small update)')
parser.add_argument('--3ds-games', dest='installed', metavar='FOLDER',
                    default=os.path.join(os.environ['LOCALAPPDATA'], 'Programs', '3DS'))
parser.add_argument('--msys2', metavar='FOLDER', default=r'C:\msys64')
options = parser.parse_args()
BIN = os.path.join(options.msys2, 'clang64', 'bin')
programs_only = options.programs
out_dir = os.path.join(HERE, 'out'); os.makedirs(out_dir, exist_ok=True)
out = os.path.join(out_dir, 'Skylanders-SteamDeck-update.tar' if programs_only else 'Skylanders-SteamDeck.tar')
scratch = tempfile.mkdtemp(dir=out_dir); atexit.register(shutil.rmtree, scratch, True)
files = {}      # name in the archive -> (path, executable)


def add(name, path, executable=False):
    if not os.path.isfile(path): raise SystemExit(f'Missing: {path}')
    files[name] = (path, executable)


def add_tree(name, folder, skip=lambda rel: False):
    if not os.path.isdir(folder): raise SystemExit(f'Missing: {folder}')
    for at, _, names in os.walk(folder):
        for n in names:
            rel = os.path.relpath(os.path.join(at, n), folder).replace('\\', '/')
            if not skip(rel): add(f'{name}/{rel}', os.path.join(at, n))


def program(name, path):
    stripped = os.path.join(scratch, f'{len(files)}')
    subprocess.run([os.path.join(BIN, 'llvm-strip.exe'), '-o', stripped, path], check=True)
    add(name, stripped, True)


def needed(path):
    text = subprocess.run([os.path.join(BIN, 'llvm-readelf.exe'), '-d', path], capture_output=True, text=True, check=True).stdout
    return [l.split('[')[1].split(']')[0] for l in text.splitlines() if '(NEEDED)' in l]


# --- programs
def built(name, program): return os.path.join(HERE, 'build', name, program)


SPYRO = "Skylanders Spyro's Adventure"
if not os.path.isfile(built('launcher', 'coreoflight')): raise SystemExit('Build the launcher first: build.ps1 launcher')
spyro = os.path.isfile(built('spyro', SPYRO))
GAMES = {game: names for game, names in GAMES.items() if os.path.isfile(built(game, game))}
print('Packing: the launcher' + (f', {SPYRO} (Wii U)' if spyro else '') + ''.join(f', {folder}' for folder, _ in GAMES.values()))
program('coreoflight', built('launcher', 'coreoflight'))
add_tree('fonts', os.path.join(ROOT, 'fonts'))
for game, (folder, title) in GAMES.items():
    program(f'3DS/{folder}/{game}', built(game, game))
if spyro:
    program(f'SSAPort/build/runtime/{SPYRO}', built('spyro', SPYRO))
    add_tree('SSAPort/build/runtime/fonts', os.path.join(ROOT, 'fonts'))

# --- the shaders each game was seen to need on this PC, so that the Deck prepares them at the start and not while
# playing (runtime/gpu/hwshared.cpp, load_shader_list: a header of two numbers, then each item's length and bytes)
def shader_list(sources):
    header = None; items = {}
    for path in sources:
        if not os.path.isfile(path): continue
        data = open(path, 'rb').read()
        if header is None: header = data[:8]
        if data[:8] != header: continue
        at = 8
        while at + 4 <= len(data):
            n = struct.unpack_from('<I', data, at)[0]
            if at + 4 + n > len(data): break
            items[data[at + 4:at + 4 + n]] = None
            at += 4 + n
    return header, list(items)


DOCS = os.path.join(os.path.expanduser('~'), 'Documents', 'Skylanders', '3DS')
for game, (folder, title) in GAMES.items():
    for ext, name in (('.bin', 'pipelines.bin'), ('.vs.bin', 'vsprograms.bin')):
        header, items = shader_list([os.path.join(DOCS, folder, 'shadercache', title + ext)])
        if not items: continue
        path = os.path.join(scratch, f's{len(files)}')
        with open(path, 'wb') as f: f.write(header + b''.join(struct.pack('<I', len(i)) + i for i in items))
        add(f'Games/3DS/{folder}/resources/game/{name}', path)
        print(f'{folder}: {len(items)} in {name}')

# --- libraries: what SteamOS may not have in lib/, the rest (which it has) in lib/spare, where Skylanders.sh takes a
# missing one from. Never the C++ library or what the graphics driver uses: those must be the Deck's own.
ALWAYS = {'libSDL3.so.0', 'libhidapi-hidraw.so.0', 'libshaderc.so.1'}
SYSTEM = {'libc.so.6', 'libm.so.6', 'ld-linux-x86-64.so.2', 'libdl.so.2', 'libpthread.so.0', 'librt.so.1', 'libresolv.so.2',
          'libstdc++.so.6', 'libgcc_s.so.1', 'libvulkan.so.1', 'libOpenGL.so.0', 'libGLX.so.0', 'libGL.so.1', 'libGLdispatch.so.0',
          'libX11.so.6', 'libxcb.so.1', 'libdrm.so.2', 'libudev.so.1', 'libz.so.1', 'libzstd.so.1', 'libexpat.so.1'}
todo = [p for p, x in files.values() if x]; seen = set()
while todo:
    for lib in needed(todo.pop()):
        if lib in SYSTEM or lib in seen: continue
        seen.add(lib)
        own = os.path.join(HERE, 'linux', 'sdl', 'lib', lib)
        path = own if os.path.isfile(own) else os.path.join(SYSROOT, lib)
        add(f'lib/{lib}' if lib in ALWAYS else f'lib/spare/{lib}', path)
        todo.append(path)
print('libraries:', ', '.join(sorted(seen)))


def text(name, content, executable=False):
    path = os.path.join(scratch, f't{len(files)}')
    with open(path, 'w', encoding='utf-8', newline='\n') as f: f.write(content)
    add(name, path, executable)


if spyro and not programs_only: text('coreoflight.ini', f'ssa = SSAPort/build/runtime\nssa_disc = SSAPort/game/extracted/{TITLE}\n')
# the Deck's screen has 1280x800: the picture at the screen's own size, for 60 frames a second
if spyro and not programs_only: text('SSAPort/settings.toml', '["Game"]\nlanguage = "english"\n\n["Graphics"]\nresolution_scale = 1\nscene_size = "native"\nsharpening = "low"\n')
text('portable-data.txt', 'Games, saves, figures and settings are kept in this folder.\n')
add('Skylanders.sh', os.path.join(HERE, 'Skylanders.sh'), True)
add('READ ME FIRST.txt', os.path.join(HERE, 'READ ME FIRST.txt'))

# --- the player's game files
if not programs_only:
    for game, (folder, title) in GAMES.items():
        add_tree(f'Games/3DS/{folder}/resources/game', os.path.join(options.installed, folder, 'resources', 'game'))
    if spyro:
        add_tree(f'SSAPort/game/extracted/{TITLE}', os.path.join(SSA, 'game', 'extracted', TITLE))
        # the translation mod with the languages chosen in languages.cmd
        add_tree('SSAPort/mods/ssa-translation', os.path.join(SSA, 'mods', 'ssa-translation'))
    if os.path.isdir(PICTURES): add_tree('Skylanders/Pictures', PICTURES)

# --- files that are the same are stored once (the translation mod repeats many of the game's)
sizes = {}
for name, (path, _) in files.items(): sizes.setdefault(os.path.getsize(path), []).append(name)
first = {}; same = {}
for size, names in sizes.items():
    if len(names) < 2 or size < 4096: continue
    for name in names:
        h = hashlib.sha256()
        with open(files[name][0], 'rb') as f:
            while block := f.read(1 << 22): h.update(block)
        key = h.digest()
        if key in first and not files[name][1]: same[name] = first[key]
        else: first.setdefault(key, name)

total = sum(os.path.getsize(p) for n, (p, _) in files.items() if n not in same)
print(f'{len(files)} files, {total / 1e9:.1f} GB ({len(same)} stored once)', flush=True)
folders = set()
with tarfile.open(out + '.part', 'w', format=tarfile.GNU_FORMAT, copybufsize=1 << 22) as tar:
    for name in [n for n in files if n not in same] + list(same):
        path, executable = files[name]
        parts = f'{TOP}/{name}'.split('/')
        for i in range(1, len(parts)):
            folder = '/'.join(parts[:i])
            if folder in folders: continue
            folders.add(folder)
            d = tarfile.TarInfo(folder); d.type = tarfile.DIRTYPE; d.mode = 0o755; d.mtime = int(time.time()); tar.addfile(d)
        info = tarfile.TarInfo(f'{TOP}/{name}'); info.mode = 0o755 if executable else 0o644
        info.mtime = int(os.path.getmtime(path))
        if name in same:
            info.type = tarfile.LNKTYPE; info.linkname = f'{TOP}/{same[name]}'; tar.addfile(info)
        else:
            info.size = os.path.getsize(path)
            with open(path, 'rb') as f: tar.addfile(info, f)
os.replace(out + '.part', out)
print(out, f'{os.path.getsize(out) / 1e9:.1f} GB')
