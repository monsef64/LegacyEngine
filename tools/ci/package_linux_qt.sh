#!/usr/bin/env bash
set -euo pipefail
package=LegacyEngineQt-linux-x86_64
mkdir -p "$package"
cp build-qt/LegacyEngineQt build-qt/LegacyPlayer build-qt/LegacyScriptCheck "$package/"
strip --strip-unneeded "$package/LegacyEngineQt" "$package/LegacyPlayer" "$package/LegacyScriptCheck"
cmake -DPLAYER="$package/LegacyPlayer" -P cmake/player_template.cmake
python3 tools/collect_licenses.py build-qt
cp -r data "$package/"
cp LICENSE "$package/"
cp docs/qt-editor.md "$package/qt-editor.md"
cat > "$package/README.txt" <<'README'
Experimental Qt editor test build (not a replacement for the shipping editor).
Requires Ubuntu 24.04 x86_64 or compatible newer Linux, a desktop session,
and a GPU/driver supporting OpenGL 3.3 core.

Install the system Qt runtime before launching:
  sudo apt-get update
  sudo apt-get install libqt6widgets6 libqt6openglwidgets6 qt6-qpa-plugins qt6-wayland

Extract the archive, open its directory in a terminal, then run:
  ./LegacyEngineQt

Qt and graphics drivers are system dependencies, not bundled libraries.
See qt-editor.md for implemented features and remaining migration work.
README
# Report unresolved dynamic dependencies; no GUI or runtime tests are run.
ldd "$package/LegacyEngineQt" | tee build-qt/qt-runtime-dependencies.txt
if grep -q 'not found' build-qt/qt-runtime-dependencies.txt; then
  echo '::error::The Qt executable has unresolved shared libraries'
  exit 1
fi
tar -czf "$package.tar.gz" "$package"
{
  echo '### Qt editor test build'
  echo 'Download the linux-qt-package artifact and extract its tar.gz.'
  echo 'Requires Ubuntu 24.04+ x86_64, system Qt 6 runtime and OpenGL 3.3.'
  echo 'Installation and launch instructions are in README.txt inside the archive.'
  echo 'This workflow compiles and packages; it does not exercise the GUI.'
} >> "$GITHUB_STEP_SUMMARY"
