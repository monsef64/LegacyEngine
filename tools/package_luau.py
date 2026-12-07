#!/usr/bin/env python3
"""Package a separately built, pinned Luau VM/compiler SDK (no engine build)."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tarfile

REVISION = '97b2f4bf9cd935bed666f3e643a3b749b4d22f38'
TARGETS = ('linux-x86_64-gnu', 'windows-x86_64-ucrt', 'windows-x86_64-msvcrt')
LIBRARIES = ('VM', 'Compiler', 'Ast', 'Bytecode', 'Common')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--platform', choices=TARGETS, required=True)
    parser.add_argument('--compiler', default='g++')
    args = parser.parse_args()
    revision = subprocess.check_output(['git', '-C', str(args.source), 'rev-parse', 'HEAD'], text=True).strip()
    if revision != REVISION:
        raise RuntimeError(f'Expected Luau {REVISION}, got {revision}')
    compiler = subprocess.check_output([args.compiler, '-dumpfullversion'], text=True).strip()
    triple = subprocess.check_output([args.compiler, '-dumpmachine'], text=True).strip()
    if not triple.startswith('x86_64'):
        raise RuntimeError(f'Expected x86_64 compiler, got {triple}')
    if ('mingw' in triple) != args.platform.startswith('windows-'):
        raise RuntimeError(f'Compiler target {triple} does not match {args.platform}')
    stage = args.output / args.platform
    if stage.exists():
        shutil.rmtree(stage)
    (stage / 'lib').mkdir(parents=True)
    for name in LIBRARIES:
        matches = list(args.build.rglob(f'libLuau.{name}.a'))
        if len(matches) != 1:
            raise RuntimeError(f'Expected one archive for Luau.{name}, got {matches}')
        shutil.copy2(matches[0], stage / 'lib' / matches[0].name)
    for module in ('VM', 'Compiler', 'Ast', 'Bytecode', 'Common'):
        shutil.copytree(args.source / module / 'include', stage / 'include', dirs_exist_ok=True)
    (stage / 'licenses').mkdir()
    for name in ('LICENSE.txt', 'lua_LICENSE.txt'):
        shutil.copy2(args.source / name, stage / 'licenses' / name)
    manifest = {
        'revision': REVISION, 'package_version': 1, 'platform': args.platform,
        'compiler_id': 'GNU', 'compiler_version': compiler,
        'compiler_major': compiler.split('.')[0], 'compiler_target': triple,
        'build_type': 'Release', 'cxx_standard': 17,
        'extern_c': False, 'vector_size': 3, 'vector_double': False,
    }
    (stage / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    archive = args.output / f'luau-{args.platform}.tar.gz'
    with tarfile.open(archive, 'w:gz') as tar:
        for item in sorted(stage.iterdir()):
            tar.add(item, arcname=item.name)
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    archive.with_name(archive.name + '.sha256').write_text(f'{digest}  {archive.name}\n')
    print(f'{digest}  {archive}')


if __name__ == '__main__':
    main()
