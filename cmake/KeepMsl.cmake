# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# cmake -DINPUT=<made .msl> -DSOURCE=<the .hlsl> -DOUTPUT=<shaders/msl/...> -P KeepMsl.cmake
# Keeps a shader's Metal version in the source tree, for macOS, headed by the hash of the HLSL it was made from.
file(READ "${SOURCE}" text)
string(REPLACE "\r\n" "\n" text "${text}")
string(SHA256 hash "${text}")
file(READ "${INPUT}" msl)
string(REPLACE "\r\n" "\n" msl "${msl}")
get_filename_component(name "${SOURCE}" NAME)
file(WRITE "${OUTPUT}"
"// SPDX-License-Identifier: GPL-3.0-or-later
// Made from shaders/${name} by the build target vitrine_msl. Do not edit.
// source sha256 ${hash}
${msl}")
