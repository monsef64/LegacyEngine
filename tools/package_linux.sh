#!/usr/bin/env bash
# Package the already-built portable directory; never rebuild engine binaries.
set -euo pipefail
source_dir=$(realpath "${1:?Usage: package_linux.sh PORTABLE_DIRECTORY VERSION OUTPUT}")
version=${2:?Missing version}
output=$(realpath -m "${3:?Missing output directory}")
if [[ ! $version =~ ^([0-9]+\.[0-9]+\.[0-9]+)(-([0-9A-Za-z.-]+))?$ ]]; then
  echo "Invalid package version: $version" >&2
  exit 1
fi
base=${BASH_REMATCH[1]}
suffix=${BASH_REMATCH[3]:-}
# Native package versions sort prereleases before the corresponding final build.
native_version=$base
[[ -z $suffix ]] || native_version+="~$suffix"
mkdir -p "$output"
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/opt/legacyengine" "$stage/usr/bin" "$stage/usr/share/applications"
cp -a "$source_dir/." "$stage/opt/legacyengine/"
for pair in legacyengine:LegacyEngine legacyplayer:LegacyPlayer legacyscriptcheck:LegacyScriptCheck; do
  command=${pair%%:*}
  binary=${pair#*:}
  # Retain the portable layout and a predictable working directory for assets.
  cat > "$stage/usr/bin/$command" <<EOF
#!/bin/sh
cd /opt/legacyengine || exit 1
exec /opt/legacyengine/$binary "\$@"
EOF
  chmod 755 "$stage/usr/bin/$command"
done
cat > "$stage/usr/share/applications/legacyengine.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=LegacyEngine
Comment=3D game engine and editor
Exec=legacyengine
Terminal=false
Categories=Development;IDE;
EOF
common=(--input-type dir --name legacyengine --version "$native_version"
  --iteration 1 --architecture x86_64 --license GPL-2.0-only
  --maintainer 'LegacyEngine contributors'
  --url https://github.com/monsef64/LegacyEngine
  --description 'LegacyEngine 3D game engine, player, script checker and offline documentation'
  --chdir "$stage")
# Runtime floor follows Ubuntu 24.04, the release build host. SDL and the
# C++ runtimes are statically linked; desktop/audio backends are loaded by SDL.
fpm "${common[@]}" --output-type deb \
  --depends 'libc6 (>= 2.39)' --depends libgl1 \
  --package "$output/LegacyEngine-$version-linux-x86_64.deb" .
fpm "${common[@]}" --output-type rpm \
  --depends 'glibc >= 2.39' --depends 'libGL.so.1()(64bit)' \
  --package "$output/LegacyEngine-$version-linux-x86_64.rpm" .
# Arch uses its own prerelease spelling; '~' is not a valid pkgver character.
arch_version=$base
[[ -z $suffix ]] || arch_version+="alpha.${suffix//-/.}"
fpm "${common[@]}" --version "$arch_version" --output-type pacman \
  --pacman-compression zstd --depends 'glibc>=2.39' --depends libglvnd \
  --package "$output/LegacyEngine-$version-linux-x86_64.pkg.tar.zst" .
