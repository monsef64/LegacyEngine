#!/usr/bin/env python3
"""Refresh packaged notices from vendored sources and a configured CMake build."""
import argparse
from pathlib import Path
import re
import shutil

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('build', type=Path, help='Configured CMake build containing _deps')
args = parser.parse_args()
sdk_marker = args.build / 'dependency-sdk-root.txt'
dependency_root = Path(sdk_marker.read_text().strip()) if sdk_marker.is_file() else args.build
out = ROOT / 'data/license'
out.mkdir(parents=True, exist_ok=True)


def copy(source, target):
    destination = out / target
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, destination)


def comments(source, target):
    text = source.read_text(encoding='utf-8', errors='replace')
    blocks = [block for block in re.findall(r'/\*.*?\*/', text, re.S)
              if any(term in block.lower() for term in
                     ('permission is hereby granted', 'redistribution and use',
                      'anyone is free to copy', "this software is provided 'as-is'",
                      'alternative a - mit license'))]
    if not blocks:
        raise RuntimeError(f'License comment not found in {source}')
    destination = out / target
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text('\n\n'.join(dict.fromkeys(blocks)) + '\n', encoding='utf-8')


for folder, filename, target in [
    ('fontawesome', 'LICENSE.txt', 'FontAwesome.txt'), ('glad', 'LICENSE', 'glad.txt'),
    ('json', 'LICENSE.MIT', 'nlohmann-json.txt'), ('miniaudio', 'LICENSE', 'miniaudio.txt'),
    ('roboto', 'LICENSE', 'Roboto.txt'), ('robotomono', 'LICENSE', 'RobotoMono.txt'),
    ('texteditor', 'LICENSE', 'ImGuiColorTextEdit.txt'), ('simdjson', 'LICENSE', 'simdjson.txt'),
    ('lz4', 'LICENSE', 'lz4.txt'), ('stb', 'LICENSE', 'stb.txt'), ('monocypher', 'LICENCE.md', 'Monocypher.txt')]:
    copy(ROOT / 'third_party' / folder / filename, target)
copy(ROOT / 'LICENSE', 'LegacyEngine.txt')
luau_sdk = Path((args.build / 'luau-sdk-root.txt').read_text().strip())
copy(luau_sdk / 'licenses/LICENSE.txt', 'Luau.txt')
copy(luau_sdk / 'licenses/lua_LICENSE.txt', 'Luau-Lua.txt')
comments(ROOT / 'third_party/glad/include/KHR/khrplatform.h', 'Khronos.txt')
# simdjson distributes the complete Apache-2.0 text, also referenced by glad.
copy(ROOT / 'third_party/simdjson/LICENSE', 'Apache-2.0.txt')
for folder, filename, target in [
    ('sdl3', 'LICENSE.txt', 'SDL3.txt'), ('jolt', 'LICENSE', 'Jolt.txt'),
    ('imgui', 'LICENSE.txt', 'DearImGui.txt'), ('imguizmo', 'LICENSE', 'ImGuizmo.txt'),
    ('meshoptimizer', 'LICENSE.md', 'meshoptimizer.txt'), ('recastnavigation', 'License.txt', 'RecastNavigation.txt')]:
    copy(dependency_root / '_deps' / (folder + '-src') / filename, target)
copy(dependency_root / '_deps/legacy_mygui-src/COPYING.MIT', 'MyGUI.txt')
copy(dependency_root / '_deps/legacy_mygui_pugixml-src/LICENSE.md', 'pugixml.txt')
copy(dependency_root / '_deps/legacy_mygui_utf8cpp-src/LICENSE', 'utf8cpp.txt')
copy(ROOT / 'data/mygui/DejaVu-LICENSE.txt', 'DejaVu.txt')
# New SDKs keep zlib as a standalone dependency. The checked-in zlib notice
# also covers legacy SDKs whose archive stores the same ABI under a former importer.
zlib_notice = dependency_root / '_deps/zlib-src/LICENSE'
if zlib_notice.is_file():
    copy(zlib_notice, 'zlib.txt')
else:
    copy(ROOT / 'third_party/zlib-headers/LICENSE', 'zlib.txt')
for dependency, subtree in [('sdl3', 'src')]:
    source = dependency_root / '_deps' / (dependency + '-src') / subtree
    for path in sorted(source.rglob('*')):
        if path.is_file() and path.name.lower().startswith(('license', 'unlicense', 'copying', 'notice')):
            copy(path, Path(dependency + '-bundled') / path.relative_to(source))
for name in ('tinyobj_loader_c.h', 'm3d.h', 'vox_loader.h'):
    comments(ROOT / 'third_party/model_loaders' / name, 'model-loaders/' + name + '.txt')
copy(ROOT / 'third_party/ufbx/LICENSE', 'ufbx.txt')
print(f'Refreshed notices in {out}')
