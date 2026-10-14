// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/filesystems/plus3dos/plus3dos.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::zx {

// Making a bootable +3 disk from a Spectrum tape (docs/tape-disk-panels-and-tape-to-disk.md, part 3).
// This is the file-copy route, for tapes that load through the ROM: each header-and-data pair
// becomes a +3DOS file, and the tape's BASIC is rewritten so each LOAD "" loads the next file from
// disk by name. The first program becomes DISK, which the +3's Loader runs. Tapes with turbo or
// headerless blocks (custom loaders, protection) need the snapshot route instead.

struct TapeFile {
  std::string tape_name;  // the header's 10-character name, trailing spaces removed
  devices::plus3dos::FileType type = devices::plus3dos::FileType::Code;
  std::vector<std::uint8_t> data;  // without the flag and checksum bytes
  std::uint16_t param1 = 0;
  std::uint16_t param2 = 0;
  int header_block = -1;  // in the tape's block list
  int data_block = -1;
  bool checksum_ok = true;
  std::string disk_name;  // as it goes on the disk ("DISK" for the first program)
};

struct TapeToDiskPlan {
  std::vector<TapeFile> files;
  // The file copy works: every data block is a ROM-loaded file with its header.
  bool standard = false;
  std::vector<std::string> notes;  // what was found, and why the route is (not) possible
  std::optional<int> screen;       // the files[] index of a 6912-byte CODE file at 16384
  std::vector<std::string> listing;  // the DISK program after rewriting, as text, line by line
};

// Reads the tape (TAP or TZX) and plans the disk.
[[nodiscard]] TapeToDiskPlan plan_tape_to_disk(std::span<const std::uint8_t> tape);
// The disk, as an extended .dsk. Throws std::runtime_error if the plan isn't standard or doesn't fit.
[[nodiscard]] std::vector<std::uint8_t> make_tape_disk(const TapeToDiskPlan& plan);

// BASIC, for the rewrite and the listing (exposed for tests).
// A program with every LOAD/MERGE "..." given the next file's disk name, in program order: `files`
// is consumed from `next` on, each statement taking the next file of the type it asks for (none:
// a program; CODE or SCREEN$: code; DATA: an array).
[[nodiscard]] std::vector<std::uint8_t> rewrite_loads(std::span<const std::uint8_t> program, const std::vector<TapeFile>& files,
                                                      std::size_t& next);
// The program as text ("10 LOAD "SCREEN" SCREEN$ : ..."), line by line.
[[nodiscard]] std::vector<std::string> basic_listing(std::span<const std::uint8_t> program);
// The loading screen in a tape's own blocks, as screen-extracting tools find it: a block of a
// screen's 6912 bytes (with its flag and checksum, or one byte short as some loaders leave the
// last attribute), or a 6144-byte bitmap followed by its 768 bytes of attributes (Speedlock's
// way), standard, turbo or pure-data alike, or the screen's part of a CODE file loaded over it. The
// first that looks like a picture. nullopt if there is none: a screen a loader stores encrypted or
// compressed (Speedlock's, Alkatraz's) can't be found this way.
struct TapeScreen {
  std::vector<std::uint8_t> screen;  // 6912 bytes
  int block = -1;                    // where it is (the bitmap's block, for two)
};
[[nodiscard]] std::optional<TapeScreen> find_loading_screen(std::span<const std::uint8_t> tape);

// A Spectrum screen (6912 bytes: the bitmap, then the attributes) as 256 x 192 pixels, 0xAARRGGBB,
// FLASH shown in its first phase.
[[nodiscard]] std::vector<std::uint32_t> render_screen(std::span<const std::uint8_t> screen);

} // namespace vitrine::cores::zx
