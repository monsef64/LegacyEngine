#!/usr/bin/env python3
"""Bundle the MinGW Qt runtime for the Windows Qt editor test package.

No downloads and no rebuilds: windeployqt copies Qt's DLLs and the plugins Qt
Widgets needs from the installed MSYS2 package, then every remaining non-system
dependency of the executables is resolved with ldd and copied beside them.
The license files of every deployed package are collected under data/license.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('package', type=Path)
args = parser.parse_args()
root = args.package.resolve()
notices = root / 'data/license/windows-runtime'
notices.mkdir(parents=True, exist_ok=True)


def run(*command):
    return subprocess.check_output(command, text=True, encoding='utf-8',
                                   errors='replace').strip()


deploy = next((shutil.which(name) for name in
               ('windeployqt-qt6', 'windeployqt6', 'windeployqt') if shutil.which(name)), None)
if not deploy:
    raise RuntimeError('windeployqt not found; install the qt6-base package')
# The compiler runtime is copied with the other dependencies below, and the
# shader compiler is a Windows system component.
subprocess.run([deploy, '--release', '--no-translations', '--no-system-d3d-compiler',
                '--no-compiler-runtime', str(root / 'LegacyEngineQt.exe')], check=True)

# The MinGW environment MSYS2 activated for this job owns the Qt runtime.
prefix = Path(os.environ.get('MSYSTEM_PREFIX', '/ucrt64'))
license_root = prefix / 'share/licenses'
copied = {}
queue = sorted(root.glob('*.exe')) + sorted(root.rglob('*.dll'))
while queue:
    binary = queue.pop()
    listing = run('ldd', str(binary))
    if 'not found' in listing:
        raise RuntimeError(f'Unresolved runtime dependency for {binary}:\n{listing}')
    for line in listing.splitlines():
        match = re.match(r'\s*(\S+) => (\S+)', line)
        if not match:
            continue
        name, location = match.groups()
        if '/windows/' in location.replace('\\', '/').lower():
            continue  # Operating system DLLs are never bundled.
        key = name.lower()
        if key in copied:
            continue
        source = Path(location)
        copied[key] = source
        destination = root / name
        if source.resolve() != destination.resolve():
            shutil.copy2(source, destination)
        queue.append(destination)

notices_packages = set()
for source in copied.values():
    owner = subprocess.run(['pacman', '-Qo', str(source)], text=True, encoding='utf-8',
                           errors='replace', stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    if owner.returncode != 0:
        raise RuntimeError(f'No package owns the bundled library {source}')
    # "<path> is owned by <package> <version>"
    fields = owner.stdout.strip().rsplit(' is owned by ', 1)[-1].split()
    package = fields[0]
    if package in notices_packages:
        continue
    notices_packages.add(package)
    folder = license_root / package
    if folder.is_dir():
        shutil.copytree(folder, notices / package, dirs_exist_ok=True)
    else:
        (notices / f'{package}.txt').write_text(
            f'{package} {fields[1] if len(fields) > 1 else ""}\n'
            'Bundled from the MSYS2 package of the same name; its license text ships '
            'with that package.\n', encoding='utf-8')
for required in ('Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll', 'Qt6OpenGL.dll',
                 'Qt6OpenGLWidgets.dll'):
    if required.lower() not in copied:
        raise RuntimeError(f'Missing Qt runtime library: {required}')
if not (root / 'platforms/qwindows.dll').is_file():
    raise RuntimeError('windeployqt did not deploy the Windows platform plugin')
print(f'Bundled {len(copied)} runtime libraries from {len(notices_packages)} packages.')
