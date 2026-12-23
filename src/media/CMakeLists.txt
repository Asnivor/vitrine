# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# The media library (docs/media-library.md): what an image is, and the files on it. It must never need a core, the host or
# the frontend, so that a program of its own stays possible.
add_library(vitrine_media STATIC
  contents/archives.cpp
  contents/cartridges.cpp
  contents/contents.cpp
  contents/contents.h
  contents/parts.cpp
  contents/parts.h
  contents/music.cpp
  contents/programs.cpp
  contents/roms.cpp
  contents/snapshots.cpp
  convert/convert.cpp
  convert/disk_convert.cpp
  convert/disk_convert.h
  convert/tape_convert.cpp
  convert/tape_convert.h
  create/blank.cpp
  edit/carry.cpp
  edit/carry.h
  edit/edit.cpp
  edit/edit.h
  edit/tape_edit.cpp
  edit/tape_edit.h
  edit/transfer.cpp
  edit/transfer.h
  look/byte_search.cpp
  look/byte_search.h
  look/compare.cpp
  look/compare.h
  look/disk_map.cpp
  look/disk_map.h
  medium/recorded.h
  sound/tape_sound.cpp
  sound/tape_sound.h
  filesystems/acorn_dfs/acorn_dfs.cpp
  filesystems/adfs/adfs.cpp
  filesystems/amiga_dos/amiga_dos.cpp
  filesystems/amiga_dos/amiga_text.cpp
  filesystems/amiga_dos/amiga_text.h
  filesystems/apple_dos/apple_dos.cpp
  filesystems/archive/archive_files.cpp
  filesystems/archive/archive_files.h
  filesystems/atari_dos/atari_dos.cpp
  filesystems/cbm_dos/cbm_dos.cpp
  filesystems/cpm/cpm.cpp
  filesystems/fat/fat.cpp
  filesystems/mdos/mdos.cpp
  filesystems/microdrive/zx_microdrive.cpp
  filesystems/opus_dos/opus_dos.cpp
  filesystems/lynx_dos/lynx_dos.cpp
  filesystems/disk_basic/disk_basic.cpp
  filesystems/sega_dos/sega_dos.cpp
  filesystems/trs_dos/trs_dos.cpp
  filesystems/qdos/qdos.cpp
  filesystems/filing_system.cpp
  filesystems/filing_system.h
  filesystems/iso9660/iso9660.cpp
  filesystems/mac/mac.cpp
  filesystems/mgt/mgt.cpp
  filesystems/pfs3/pfs3.cpp
  filesystems/prodos/prodos.cpp
  filesystems/sparta_dos/sparta_dos.cpp
  filesystems/tape/machine_tapes.cpp
  filesystems/tape/small_tapes.cpp
  filesystems/tape/tape_files.cpp
  filesystems/tape/tape_list.h
  filesystems/tape/tape_signal.cpp
  filesystems/tape/tape_signal.h
  filesystems/trdos/trdos.cpp
  medium/medium.cpp
  medium/medium.h
  medium/odd_disks.cpp
  medium/odd_disks.h
  registry/formats.cpp
  registry/formats.h
  volume/edit_source.h
  volume/source.cpp
  volume/source.h)
add_library(vitrine::media ALIAS vitrine_media)
target_link_libraries(vitrine_media PUBLIC vitrine::common PRIVATE vitrine::devices xdms)
vitrine_target_defaults(vitrine_media)
