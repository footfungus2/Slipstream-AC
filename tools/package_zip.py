"""Make one Content Manager mod. Only release files enter the archive."""
import argparse
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build'
MOD = 'MODS/Slipstream/'
APP = 'apps/lua/Slipstream/'
NOTICES = ('COPYING.MinGW-w64-runtime.txt', 'COPYING.MinGW-w64.txt',
           'COPYING.winpthreads.txt', 'LLVM.txt')


def contents():
    app = ROOT / APP
    manifest = (app / 'manifest.ini').read_bytes()
    lua = (app / 'Slipstream.lua').read_bytes()
    version = re.search(rb'(?m)^VERSION\s*=\s*(\d+\.\d+\.\d+)\s*$', manifest)
    if not version or b"installedVersion = '" + version[1] + b"'" not in lua:
        raise ValueError('Manifest and in-game update versions must match')
    description = (
        f"Slipstream {version[1].decode('ascii')} for Assetto Corsa x64\r\n"
        "Frame generation and upscaling. Requires CSP, one SDR display and "
        "non-exclusive fullscreen. Do not combine with another dxgi.dll.\r\n"
        "Close the game and disable Slipstream before updating. Enable the "
        "new version in Content Manager and open Slipstream in the app bar.\r\n"
    )
    notices = '\n\n'.join(name + '\n' + (ROOT / 'notices' / name).read_text('utf-8-sig')
                          for name in NOTICES)
    icon = (app / 'icon.png').read_bytes()
    dll = (BUILD / 'probe/dxgi.dll').read_bytes()
    if (b'Slipstream ' + version[1] + b' / Direct3D 11' not in dll
            or not (ROOT / 'Quick-start.txt').read_bytes().startswith(b'SLIPSTREAM ' + version[1] + b' ')):
        raise ValueError('Rebuild the renderer and match the quick start to the manifest version')
    pe = int.from_bytes(dll[60:64], 'little')
    if (dll[:2] != b'MZ' or dll[pe:pe+6] != b'PE\x00\x00\x64\x86'
            or not int.from_bytes(dll[pe+22:pe+24], 'little') & 0x2000):
        raise ValueError('Expected a Windows x64 renderer DLL')
    # Explicit allowlist. Never ship a user's settings, recovery files or
    # logs, or pick up a stale test program from a previous build.
    return {
        'description.jsgme': description.encode('ascii'),
        'dxgi.dll': dll,
        APP + 'Slipstream.lua': lua,
        APP + 'manifest.ini': manifest,
        APP + 'icon.png': icon,
        APP + 'logo.png': icon,
        'Slipstream/defaults.ini': (ROOT / 'config/settings.ini').read_bytes(),
        'Slipstream/Quick-start.txt': (ROOT / 'Quick-start.txt').read_bytes(),
        'Slipstream/Runtime notices.txt': notices.encode('utf-8'),
    }


def verify(archive, files):
    names = archive.namelist()
    if names != [MOD + name for name in files] or archive.testzip() is not None:
        raise ValueError('Unexpected ZIP layout or corrupt entry')
    for name, data in files.items():
        if ('..' in name.split('/') or '\\' in name or ':' in name
                or name.lower().endswith(('.exe', 'settings.ini'))
                or not data or archive.read(MOD + name) != data):
            raise ValueError(f'Unexpected or invalid ZIP member: {name}')


def probe(archive, scratch):
    # Use the same installation layout as an enabled mod, isolated from AC.
    archive.extractall(scratch)
    game = scratch / MOD
    runner = game / 'SlipstreamProbe.exe'
    shutil.copyfile(BUILD / 'probe' / runner.name, runner)
    settings = game / 'Slipstream/settings.ini'
    subprocess.run([runner], cwd=game, check=True)
    if settings.read_bytes() != (game / 'Slipstream/defaults.ini').read_bytes():
        raise ValueError('First run failed to create settings from defaults')
    saved = settings.read_bytes() + b'\r\n; Previously saved profile\r\n'
    settings.write_bytes(saved)
    subprocess.run([runner, '--classic'], cwd=game, check=True)
    if settings.read_bytes() != saved:
        raise ValueError('Second launch overwrote existing settings')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--test-probes', action='store_true')
    args = parser.parse_args()
    files = contents()
    output = BUILD / 'Slipstream-AC.zip'
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        draft = Path(tmp) / output.name
        with ZipFile(draft, 'w') as archive:
            for name, data in files.items():
                item = ZipInfo(MOD + name)
                item.create_system = 0
                item.external_attr = 0x20  # DOS regular archive file
                archive.writestr(item, data, compress_type=ZIP_DEFLATED, compresslevel=9)
        with ZipFile(draft) as archive:
            verify(archive, files)
            if args.test_probes:
                probe(archive, Path(tmp))
        draft.replace(output)
    print(f'Verified {output.name} ({len(files)} files)')
    print('SHA256', hashlib.sha256(output.read_bytes()).hexdigest())


if __name__ == '__main__':
    main()
