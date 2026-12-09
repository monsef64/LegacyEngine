#!/usr/bin/env bash
# Runs inside the MSYS2 UCRT64 shell of the Windows Qt workflow.
set -euo pipefail
set -x # The step log names the failing command.
# The job log is not readable from every network, so failures also become
# annotations through workflow commands.
trap 'status=$?; echo "::error title=package_windows_qt::Failed ($status): $BASH_COMMAND (line $LINENO)"' ERR
package=LegacyEngineQt-windows-x86_64
mkdir -p "$package"
cp build-qt/LegacyEngineQt.exe build-qt/LegacyPlayer.exe build-qt/LegacyScriptCheck.exe "$package/"
strip --strip-unneeded "$package/LegacyEngineQt.exe" "$package/LegacyPlayer.exe" "$package/LegacyScriptCheck.exe"
cmake -DPLAYER="$package/LegacyPlayer.exe" -P cmake/player_template.cmake
python tools/collect_licenses.py build-qt
cp -r data "$package/"
cp LICENSE "$package/"
cp docs/qt-editor.md "$package/qt-editor.md"
python tools/ci/bundle_windows_qt.py "$package"
cat > "$package/README.txt" <<'README'
Experimental Qt editor test build (not a replacement for the shipping editor).
Requires 64-bit Windows 10 or newer and a GPU/driver supporting OpenGL 3.3 core.

Qt libraries, the Windows platform plugin, the MinGW runtime and the engine's
other dependencies are bundled; no Qt installation is needed. Keep the whole
folder together when moving it.

Extract the archive, then run LegacyEngineQt.exe.
Bundled library notices are in data/license/.
See qt-editor.md for implemented features and remaining migration work.
README
# Report unresolved dynamic dependencies; no GUI or runtime tests are run.
for binary in "$package"/*.exe; do
  ldd "$binary" | tee -a build-qt/qt-runtime-dependencies.txt
done
if grep -i 'not found' build-qt/qt-runtime-dependencies.txt; then
  echo '::error::The Qt executable has unresolved shared libraries'
  exit 1
fi
{
  echo '### Qt editor Windows test build'
  echo 'Download the windows-qt-package artifact and extract its zip.'
  echo 'Requires 64-bit Windows 10 or newer and OpenGL 3.3; the Qt runtime is bundled.'
  echo 'This workflow compiles and packages; it does not exercise the GUI.'
} >> "$GITHUB_STEP_SUMMARY"
