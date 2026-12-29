# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# Vendored third-party code. Never apply vitrine_target_defaults() here.

if(VITRINE_BUILD_GUI)
  find_package(SDL3 CONFIG REQUIRED)
  find_package(SDL3_image CONFIG REQUIRED)
  find_package(RmlUi CONFIG REQUIRED)

  # RmlUi's SDL3 platform layer and SDL_GPU renderer (MIT, RmlUi 6.3 Backends/).
  add_library(vitrine_rmlui_sdl_gpu STATIC
    rmlui_sdl_gpu/RmlUi_Platform_SDL.cpp
    rmlui_sdl_gpu/RmlUi_Platform_SDL.h
    rmlui_sdl_gpu/RmlUi_Renderer_SDL_GPU.cpp
    rmlui_sdl_gpu/RmlUi_Renderer_SDL_GPU.h)
  # SYSTEM: third-party headers must not trip Vitrine's own warning flags.
  target_include_directories(vitrine_rmlui_sdl_gpu SYSTEM PUBLIC rmlui_sdl_gpu)
  target_compile_definitions(vitrine_rmlui_sdl_gpu PUBLIC RMLUI_SDL_VERSION_MAJOR=3)
  target_link_libraries(vitrine_rmlui_sdl_gpu PUBLIC RmlUi::RmlUi SDL3::SDL3 PRIVATE SDL3_image::SDL3_image)
endif()

# Aaron Giles' OPN, OPM and OPL families, built with upstream sources unchanged.
add_library(ymfm STATIC ymfm/ymfm_opn.cpp ymfm/ymfm_opm.cpp ymfm/ymfm_opl.cpp ymfm/ymfm_pcm.cpp
  ymfm/ymfm_adpcm.cpp ymfm/ymfm_ssg.cpp)
target_include_directories(ymfm SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/ymfm")

# Simon Howard's lhasa 0.4.0 LHA/LZH decompressor (lib/ only), built with upstream sources unchanged
# (devices/storage/archive/lha).
file(GLOB VITRINE_LHASA_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/lhasa/*.c")
# These are #included by other sources, not compiled on their own.
list(FILTER VITRINE_LHASA_SOURCES EXCLUDE REGEX "/(bit_stream_reader|lh_new_decoder|pma_common|tree_decode)\\.c$")
add_library(lhasa STATIC ${VITRINE_LHASA_SOURCES})
target_include_directories(lhasa SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/lhasa/public")
if(MSVC)
  target_compile_options(lhasa PRIVATE /w)
  target_compile_definitions(lhasa PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(lhasa PRIVATE -w)
endif()

# Romain Tisserand's libchdr (MAME's CHD format, read only), its sources unchanged, at 72db197 (2026-11-28): with its
# bundled LZMA decoder (public domain) and dr_flac (public domain / MIT-0); zstd and miniz are vcpkg's (miniz through a
# one-line forwarding header in deps/miniz-3.1.2). CD images in CHD (devices/storage/optical/cd_image).
find_package(miniz CONFIG REQUIRED)
find_package(zstd CONFIG REQUIRED)
add_library(chdr STATIC
  libchdr/src/libchdr_bitstream.c
  libchdr/src/libchdr_cdrom.c
  libchdr/src/libchdr_chd.c
  libchdr/src/libchdr_codec_avhuff.c
  libchdr/src/libchdr_codec_cdfl.c
  libchdr/src/libchdr_codec_cdlz.c
  libchdr/src/libchdr_codec_cdzl.c
  libchdr/src/libchdr_codec_cdzs.c
  libchdr/src/libchdr_codec_flac.c
  libchdr/src/libchdr_codec_huff.c
  libchdr/src/libchdr_codec_lzma.c
  libchdr/src/libchdr_codec_zlib.c
  libchdr/src/libchdr_codec_zstd.c
  libchdr/src/libchdr_flac.c
  libchdr/src/libchdr_huffman.c
  libchdr/deps/lzma-26.02/src/LzmaDec.c)
target_include_directories(chdr SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/libchdr/include")
target_compile_definitions(chdr PRIVATE CHDR_SYSTEM_ZSTD)
target_link_libraries(chdr PRIVATE miniz::miniz
  $<IF:$<TARGET_EXISTS:zstd::libzstd_shared>,zstd::libzstd_shared,zstd::libzstd_static>)
if(MSVC)
  target_compile_options(chdr PRIVATE /w)
  target_compile_definitions(chdr PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(chdr PRIVATE -w)
endif()

# Zoltan Herczeg's sljit, which writes a host processor's instructions (devices/cpu/recompiler), its sources unchanged,
# at 763ae05: the parts for x86-64 and ARM64, without its allocators. config/ is ours. In debug builds it checks what it
# is given; that changes its structures, so whoever includes it must know.
if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|X86_64|AMD64|amd64|aarch64|ARM64|arm64)$")
  add_library(sljit STATIC sljit/sljit_src/sljitLir.c)
  target_include_directories(sljit SYSTEM PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/sljit/sljit_src" "${CMAKE_CURRENT_SOURCE_DIR}/sljit/config")
  target_compile_definitions(sljit PUBLIC SLJIT_HAVE_CONFIG_PRE=1
    SLJIT_DEBUG=$<CONFIG:Debug> SLJIT_ARGUMENT_CHECKS=$<CONFIG:Debug>)
  if(MSVC)
    target_compile_options(sljit PRIVATE /w)
  else()
    target_compile_options(sljit PRIVATE -w)
  endif()
endif()
