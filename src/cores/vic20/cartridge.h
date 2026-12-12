// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::vic20 {

// A cartridge in the VIC-20's expansion port: ROM in some of the 8K blocks the port decodes (BLK1 $2000, BLK2
// $4000, BLK3 $6000, BLK5 $A000; and RAM1-3 at $0400-$0FFF). A cartridge at $A000 with "A0CBM" at $A004 starts
// itself: the KERNAL's reset looks there.
//
// The files (docs/vic20.md §6):
// - a PRG-style image: its load address, then 2K, 4K, 8K or 16K (or 32K) of ROM from there;
// - a raw image (a multiple of 2K, no address): at $A000 (VICE's default), or where its name says ("-2000",
//   "[6000]", ".a0" and the like);
// - VICE's VIC20 CRT ("VIC20 CARTRIDGE "): its CHIP packets, each with its load address (the generic type);
// - several of the above merged into one (a zip of a cartridge's parts, through merge_parts).
// A part of less than 8K is mirrored through its block (the ROM's upper address lines aren't decoded), unless
// another part fills the rest.
class Cartridge {
public:
  // Throws std::runtime_error for a file that is none of these.
  [[nodiscard]] static Cartridge from_image(std::span<const std::uint8_t> image, std::string_view name);
  // Whether the file looks like a cartridge part (by its size and address or header).
  [[nodiscard]] static bool is_part(std::span<const std::uint8_t> image, std::string_view name);
  // The parts as one VIC20 CRT, if they fit together (different blocks); empty if not.
  [[nodiscard]] static std::vector<std::uint8_t> merge_parts(std::span<const emu::NamedFile> files);

  // The ROM in the 8K block (the address >> 13), or null.
  [[nodiscard]] const std::uint8_t* block(int index) const {
    const auto& b = blocks_[static_cast<std::size_t>(index & 7)];
    return b.empty() ? nullptr : b.data();
  }
  [[nodiscard]] bool has_block(int index) const { return !blocks_[static_cast<std::size_t>(index & 7)].empty(); }
  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] std::size_t rom_bytes() const { return rom_bytes_; }
  // the blocks it fills, as the cartridge panel lists them ("$A000-$BFFF", ...)
  [[nodiscard]] std::string map_text() const;

private:
  void add(std::uint16_t address, std::span<const std::uint8_t> data);
  void finish();

  std::array<std::vector<std::uint8_t>, 8> blocks_;
  std::array<std::uint8_t, 8> filled_{};  // per block, which 2K quarters a part filled (bit n: the nth 2K)
  std::string name_;
  std::size_t rom_bytes_ = 0;
};

} // namespace vitrine::cores::vic20
