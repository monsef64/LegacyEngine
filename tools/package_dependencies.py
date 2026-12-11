#!/usr/bin/env python3
"""Relocate a CMake build-tree dependency export into a binary/header-only SDK."""
import argparse
import hashlib
import pathlib
import shutil
import tarfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--build', type=pathlib.Path, required=True)
parser.add_argument('--platform', required=True)
parser.add_argument('--luau', type=pathlib.Path, required=True)
parser.add_argument('--output', type=pathlib.Path, required=True)
args = parser.parse_args()
build = args.build.resolve()
cmake_build = (build / 'sdk-build-root.txt').read_text().strip()
out = args.output.resolve()
out.mkdir(parents=True, exist_ok=True)
stage = out / ('dependencies-' + args.platform)
if stage.exists():
    shutil.rmtree(stage)
stage.mkdir()
# Preserve paths within fetched projects; discard implementation sources and build
# products other than headers/libraries. CMake exports point to these same paths.
allowed = {'.h', '.hpp', '.hh', '.hxx', '.inl', '.inc', '.a', '.lib', '.dll', '.so', '.dylib', '.cmake'}
# Limit SDK contents to dependencies in the current engine graph. Reused CMake
# build trees can retain fetched projects after they are no longer configured.
sdk_projects = {
    'freetype', 'imgui', 'imguizmo', 'jolt', 'meshoptimizer', 'recastnavigation',
    'rmlui', 'sdl3', 'zlib', 'zstd',
}
dependency_root = build / '_deps'
for source in dependency_root.rglob('*'):
    relative = source.relative_to(dependency_root)
    project = relative.parts[0].split('-', 1)[0]
    if project not in sdk_projects or not source.is_file():
        continue
    if source.name != 'imgui_impl_opengl3.cpp' and source.suffix.lower() not in allowed and not source.name.lower().startswith(('license', 'copying', 'copyright')):
        continue
    destination = stage / '_deps' / relative
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, destination)
# Engine-owned ImGui and RmlUi backend archives are deliberately outside _deps.
for pattern in (
    '*legacy_imgui_core*.a', '*legacy_imgui_core*.lib',
    '*legacy_rmlui_platform*.a', '*legacy_rmlui_platform*.lib',
    'librmlui*.a', 'rmlui*.lib',
):
    for source in build.rglob(pattern):
        destination = stage / source.relative_to(build)
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, destination)
export = (build / 'sdk-targets.cmake').read_text()
# Export files use forward slashes on both platforms.
export = export.replace(cmake_build, '${CMAKE_CURRENT_LIST_DIR}')
# Protect against accidentally shipping absolute build-machine paths.
if cmake_build in export:
    raise SystemExit('Unrelocated build path in exported target file')
(stage / 'sdk-targets.cmake').write_text(export)
# Relocate SDL's own exports/configuration, retained instead of re-exporting its
# headers into a second export set. Also relocate other copied CMake fragments.
for fragment in (stage / '_deps').rglob('*.cmake'):
    text = fragment.read_text(errors='replace')
    # Each fragment can be nested: derive a relative SDK-root expression.
    relative = pathlib.PurePosixPath(*(['..'] * len(fragment.parent.relative_to(stage).parts)))
    replacement = '${CMAKE_CURRENT_LIST_DIR}/' + str(relative)
    fragment.write_text(text.replace(cmake_build, replacement))

shutil.copy2(build / 'LegacyDependenciesVersion.cmake', stage)
shutil.copytree(args.luau, stage / 'luau')
shutil.copy2(pathlib.Path(__file__).resolve().parent.parent / 'cmake/LuauPrebuilt.cmake', stage / 'LuauPrebuilt.cmake')
(stage / 'LegacyDependenciesConfig.cmake').write_text(
    'include("${CMAKE_CURRENT_LIST_DIR}/_deps/sdl3-build/SDL3Config.cmake")\n' +
    'include("${CMAKE_CURRENT_LIST_DIR}/sdk-targets.cmake")\n' +
    (build / 'sdk-aliases.cmake').read_text() +
    'set(LEGACY_LUAU_ROOT "${CMAKE_CURRENT_LIST_DIR}/luau")\n'
    'include("${CMAKE_CURRENT_LIST_DIR}/LuauPrebuilt.cmake")\n')
archive = out / (stage.name + '.tar.gz')
with tarfile.open(archive, 'w:gz') as package:
    package.add(stage, arcname=stage.name)
digest = hashlib.sha256(archive.read_bytes()).hexdigest()
(archive.with_name(archive.name + '.sha256')).write_text(f'{digest}  {archive.name}\n')
print(archive)
