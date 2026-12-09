#!/usr/bin/env python3
"""Bundle the installed Qt runtime and non-driver dependencies for Linux CI.

The host retains glibc, graphics drivers and desktop services. No downloads or
source builds: all deployed libraries come from the runner's installed packages.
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
lib = root / 'lib'
lib.mkdir(exist_ok=True)
notices = root / 'data/license/linux-runtime'
notices.mkdir(parents=True, exist_ok=True)
# Distributor copyright files may refer to these standard license texts.
shutil.copytree('/usr/share/common-licenses', notices / 'common-licenses', dirs_exist_ok=True)

# These are part of the host ABI / driver stack and must not be mixed with the
# runner's graphics implementation. Everything else is resolved recursively.
host = re.compile(
    r'^(?:ld-linux[^/]*|lib(?:c|m|dl|pthread|rt|resolv|util|anl|nss_[^.]+)\.so(?:\..*)?'
    r'|lib(?:GL|EGL|GLX|GLdispatch|OpenGL|GLESv[12]|glapi|drm[^.]*|gbm|vulkan)\.so(?:\..*)?)$'
)
copied = {}
queue = []
license_packages = set()


def run(*command):
    return subprocess.check_output(command, text=True).strip()


def notice(source):
    # Preserve the distributor's complete copyright/license file for every
    # deployed shared object, not only Qt itself (ICU, XCB, font libraries, ...).
    candidates = [str(source), str(source.resolve())]
    for candidate in list(candidates):
        if candidate.startswith('/usr/lib/'):
            candidates.append(candidate[4:])
        elif candidate.startswith('/lib/'):
            candidates.append('/usr' + candidate)
    owner = None
    for candidate in candidates:
        result = subprocess.run(['dpkg-query', '-S', candidate], text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        if result.returncode == 0:
            owner = result.stdout.splitlines()[0].split(': ', 1)[0]
            break
    if not owner:
        raise RuntimeError(f'Cannot identify license package for {source}')
    package = owner.split(':', 1)[0]
    if package in license_packages:
        return
    copyright_file = Path('/usr/share/doc') / package / 'copyright'
    if not copyright_file.is_file():
        raise RuntimeError(f'Missing distributor copyright file: {copyright_file}')
    shutil.copy2(copyright_file, notices / f'{package}.txt')
    license_packages.add(package)


def deploy(source, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source.resolve(), destination)
    notice(source)
    queue.append(destination)


qt = shutil.which('qtpaths6')
if qt:
    plugin_root = Path(run(qt, '--query', 'QT_INSTALL_PLUGINS'))
else:
    qmake = shutil.which('qmake6') or '/usr/lib/qt6/bin/qmake'
    plugin_root = Path(run(qmake, '-query', 'QT_INSTALL_PLUGINS'))
# Include both X11 and Wayland, plus image/icon/style plugins used by Widgets.
# Preserve plugin subdirectories: Qt discovers these by category.
for category in ('platforms', 'platforminputcontexts', 'platformthemes', 'styles',
                 'imageformats', 'iconengines', 'xcbglintegrations',
                 'wayland-decoration-client', 'wayland-graphics-integration-client',
                 'wayland-shell-integration'):
    directory = plugin_root / category
    if directory.is_dir():
        for source in sorted(directory.glob('*.so')):
            deploy(source, root / 'plugins' / category / source.name)
for required in ('platforms/libqxcb.so', 'platforms/libqwayland-generic.so'):
    if not (root / 'plugins' / required).is_file():
        raise RuntimeError(f'Missing required Qt platform plugin: {required}')

# The launcher keeps the original public name; the real ELF stays beside data/.
editor = root / 'LegacyEngineQt'
real_editor = root / 'LegacyEngineQt.bin'
editor.rename(real_editor)
queue.extend([real_editor, root / 'LegacyPlayer', root / 'LegacyScriptCheck'])
initial = list(queue)
for binary in queue:
    result = run('ldd', str(binary))
    if 'not found' in result:
        raise RuntimeError(f'Unresolved runtime dependency for {binary}:\n{result}')
    for line in result.splitlines():
        match = re.match(r'\s*(\S+) => (/\S+)', line)
        if not match:
            continue
        name, filename = match.groups()
        if host.match(name):
            continue
        source = Path(filename)
        if name in copied:
            if copied[name] != source.resolve():
                raise RuntimeError(f'Conflicting runtime libraries named {name}')
            continue
        copied[name] = source.resolve()
        deploy(source, lib / name)

# Use transitive RPATH so dlopen'ed Qt plugins also resolve against this bundle.
# Do not export LD_LIBRARY_PATH: child tools and exported games should not inherit
# an editor-specific library search path.
for binary in queue:
    relative = os.path.relpath(lib, binary.parent)
    rpath = '$ORIGIN' if relative == '.' else '$ORIGIN/' + relative
    subprocess.run(['patchelf', '--force-rpath', '--set-rpath', rpath, str(binary)], check=True)

(root / 'qt.conf').write_text('[Paths]\nPrefix=.\nPlugins=plugins\nLibraries=lib\n')
editor.write_text('''#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
# Ignore system/user plugin paths from unrelated Qt installations.
export QT_PLUGIN_PATH="$here/plugins"
unset QT_QPA_PLATFORM_PLUGIN_PATH
exec "$here/LegacyEngineQt.bin" "$@"
''')
editor.chmod(0o755)

# Static dependency validation only. No GUI/application is launched here.
# Also ensure bundled Qt libraries actually resolve inside this package.
for binary in queue:
    result = run('ldd', str(binary))
    if 'not found' in result:
        raise RuntimeError(f'Unresolved bundled dependency for {binary}:\n{result}')
    for line in result.splitlines():
        if 'libQt6' in line and '=>' in line:
            target = line.split('=>', 1)[1].strip().split()[0]
            if not Path(target).resolve().is_relative_to(root):
                raise RuntimeError(f'Qt dependency escaped the bundle: {line}')
print(f'Bundled {len(copied)} libraries and {len(initial) - 3} plugins into {root}')
