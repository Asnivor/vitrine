#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
#
# Build a Release, install it into dist/<package name>/ and package that as a .tar.gz
# (build/<preset>/packages/): bin/vitrine, bin/vitrine-media, bin/vitrine-cli, share/vitrine/{ui,sounds,firmware} and
# share/doc/vitrine. Copy the folder or unpack the archive anywhere and run bin/vitrine; the same tree
# serves as an AppDir's usr/. The build folder itself is not portable: it reads ui/ from the sources.
#
#   scripts/package.sh [--no-test] [preset]      (default preset: linux-gcc-release)
#
# Needs VCPKG_ROOT, as for any build.
set -euo pipefail

test=1
if [[ "${1:-}" == "--no-test" ]]; then
  test=0
  shift
fi
preset="${1:-linux-gcc-release}"
cd "$(dirname "$0")/.."

cmake --preset "$preset"
cmake --build --preset "$preset"
if [[ $test == 1 ]]; then
  ctest --preset "$preset"
fi
name=$(sed -n 's/^set(CPACK_PACKAGE_FILE_NAME "\(.*\)")$/\1/p' "build/$preset/CPackConfig.cmake")
dist="dist/$name"
if [[ -d "$dist" ]]; then  # keep any userdata/ from an earlier run
  find "$dist" -mindepth 1 -maxdepth 1 ! -name userdata -exec rm -rf {} +
fi
cmake --install "build/$preset" --prefix "$dist" --strip
echo "Portable folder: $dist"
(cd "build/$preset" && cpack --config CPackConfig.cmake)
