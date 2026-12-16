# SPDX-License-Identifier: BSD-2-Clause
"""Validate a Woodpecker bundle before running it on its target OS."""
from pathlib import Path
import hashlib
import json
import os
import re
import subprocess
import sys
import zipfile


def require(ok, message):
    if not ok:
        raise SystemExit(message)


def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def git(*args):
    return subprocess.check_output(['git', *args], text=True).strip()


def unpack(archive, digest, sha, number, windows, directory):
    require(re.fullmatch('[a-f0-9]{64}', digest) and
            hashlib.sha256(archive.read_bytes()).hexdigest() == digest, 'Wrong bundle digest')
    with zipfile.ZipFile(archive) as z:
        names = z.namelist()
        require(len(names) == len(set(names)) and 'manifest.json' in names, 'Missing or duplicate entry')
        require(z.getinfo('manifest.json').file_size < 65536, 'Oversized manifest')
        require(sum(m.file_size for m in z.infolist()) < 512*1024*1024, 'Oversized bundle')
        meta = json.loads(z.read('manifest.json'))
        require(meta['repository'] == 'anne-skydancer/neo-j2k' and
                meta['target'] == ('windows' if windows else 'linux') and
                meta['revision'] == sha and meta['pipeline'] == number, 'Wrong build identity')
        allowed = {'LICENSE', 'LICENSE.OpenJPEG', 'NOTICE.md'}
        allowed |= ({'neoj2k.dll','openjp2.dll','standalone/openjp2.dll','neoj2k_static.lib'} if windows
                    else {'libneoj2k.so','libopenjp2.so.7','libneoj2k.a'})
        require(set(meta['sha256']) == allowed and set(names) == allowed | {'manifest.json'},
                'Unexpected artifact layout')
        directory.mkdir(mode=0o700)
        for name in sorted(allowed):
            data = z.read(name)
            require(hashlib.sha256(data).hexdigest() == meta['sha256'][name], 'Corrupt '+name)
            path = directory / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        return meta


def main():
    archive, digest, number = sys.argv[1:]
    windows = os.name == 'nt'
    sha = git('rev-parse', 'HEAD')
    root = Path('verified').resolve()
    meta = unpack(Path(archive), digest, sha, number, windows, root)
    source = Path('.')
    for name in ('LICENSE', 'LICENSE.OpenJPEG', 'NOTICE.md'):
        require((source/name).read_bytes() == (root/name).read_bytes(), 'Licence mismatch')
    dist = Path('dist')
    dist.mkdir(exist_ok=True)
    import ctypes
    core = root / ('neoj2k.dll' if windows else 'libneoj2k.so')
    adapter = root / ('openjp2.dll' if windows else 'libopenjp2.so.7')
    header = Path('include/neoj2k/neoj2k.h').read_text()
    version = '.'.join(re.search(r'#define NJ2K_VERSION_'+k+r' (\d+)', header)[1]
                       for k in ('MAJOR', 'MINOR', 'PATCH')).encode()
    for library, symbol, expected in [(core, 'nj2k_version', version), (adapter, 'opj_version', b'nj2k')]:
        fn = getattr(ctypes.CDLL(str(library)), symbol)
        fn.restype = ctypes.c_char_p
        require(fn() == expected, 'Wrong runtime version for '+symbol)
    if windows:
        adapter = root / 'standalone/openjp2.dll'
        fn = ctypes.CDLL(str(adapter)).opj_version
        fn.restype = ctypes.c_char_p
        require(fn() == b'nj2k', 'Standalone DLL version mismatch')
    run(sys.executable, '-I', 'tools/package_openjp2.py', '--library', adapter, '--out', dist)
    (dist / 'SOURCE_REVISION.txt').write_text(sha+'\n', encoding='ascii')
    print('PASS: target runtime', meta['target'], sha)


if __name__ == '__main__':
    main()
