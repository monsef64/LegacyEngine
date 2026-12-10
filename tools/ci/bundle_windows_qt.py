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


def main():
    notices = root / 'data/license/windows-runtime'
    notices.mkdir(parents=True, exist_ok=True)


    def run(*command):
        return subprocess.check_output(command, text=True, encoding='utf-8',
                                       errors='replace').strip()


    # This is a native Windows Python inside an MSYS2 shell: /ucrt64 and the other
    # MSYS roots exist only for MSYS programs, so every such path is converted.
    def windows_path(msys_path):
        return Path(run('cygpath', '-w', msys_path))


    def msys_path(path):
        return run('cygpath', '-u', str(path))


    deploy = next((shutil.which(name) for name in
                   ('windeployqt-qt6', 'windeployqt6', 'windeployqt') if shutil.which(name)), None)
    if not deploy:
        import glob
        candidates = glob.glob(str(Path(os.environ.get('MSYSTEM_PREFIX', '/ucrt64')) + '/bin/*deployqt*'))
        raise RuntimeError(f'windeployqt not found on PATH; deploy tools seen: {candidates}')
    # The compiler runtime is copied with the other dependencies below, and the
    # shader compiler is a Windows system component.
    subprocess.run([deploy, '--release', '--no-translations', '--no-system-d3d-compiler',
                    '--no-compiler-runtime', str(root / 'LegacyEngineQt.exe')], check=True)

    # The MinGW environment MSYS2 activated for this job owns the Qt runtime.
    license_root = windows_path(os.environ.get('MSYSTEM_PREFIX', '/ucrt64') + '/share/licenses')
    copied = {}
    queue = sorted(root.glob('*.exe')) + sorted(root.rglob('*.dll'))
    while queue:
        binary = queue.pop()
        listing = run('ldd', msys_path(binary))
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
            source = windows_path(location)
            copied[key] = location  # The MSYS form, for pacman below.
            destination = root / name
            try:
                same_file = os.path.samefile(source, destination)
            except OSError:
                same_file = False  # The destination does not exist yet.
            if not same_file:
                shutil.copy2(source, destination)
            queue.append(destination)

    def pacman_owner(path):
        """The pacman ownership line of an MSYS path, or None."""
        result = subprocess.run(['pacman', '-Qo', path], text=True, encoding='utf-8',
                                errors='replace', stdout=subprocess.PIPE,
                                stderr=subprocess.DEVNULL)
        return result.stdout.strip() if result.returncode == 0 else None

    notices_packages = set()
    prefix = os.environ.get('MSYSTEM_PREFIX', '/ucrt64')
    package_root = msys_path(root)
    for name, location in copied.items():
        # Files windeployqt copied into the package are not owned by any
        # package there; their original in the Qt installation is.
        lookup = location
        if location.startswith(package_root + '/'):
            candidates = [prefix + '/bin/' + name]
            plugin_root = windows_path(prefix + '/lib/qt6/plugins')
            if plugin_root.is_dir():
                candidates += [msys_path(found) for found in plugin_root.rglob(name)]
            lookup = next((candidate for candidate in candidates
                           if pacman_owner(candidate)), location)
        owner = pacman_owner(lookup)
        if owner is None:
            raise RuntimeError(f'No package owns the bundled library {lookup}')
        # "<path> is owned by <package> <version>"
        fields = owner.strip().rsplit(' is owned by ', 1)[-1].split()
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


if __name__ == '__main__':
    try:
        main()
    except Exception as error:  # The traceback goes to the log; the reason to annotations.
        import traceback
        traceback.print_exc()
        reason = ' '.join(str(error).split())[:900]
        print(f'::error title=bundle_windows_qt::{reason}', flush=True)
        raise SystemExit(1)
