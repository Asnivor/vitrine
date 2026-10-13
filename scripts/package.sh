#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
#
# Build a Release and package it as a .tar.gz (build/<preset>/packages/): bin/vitrine,
# bin/vitrine-cli, share/vitrine/{ui,firmware} and share/doc/vitrine. Unpack it anywhere and run
# bin/vitrine; the same tree serves as an AppDir's usr/.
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
(cd "build/$preset" && cpack --config CPackConfig.cmake)
