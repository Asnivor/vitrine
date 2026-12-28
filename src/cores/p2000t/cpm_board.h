// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::p2000t {

// Philips' CP/M board (MW106) for the P2000: 16 KB of its own and another memory map, in which RAM starts at 0. A second
// kind has the MultiWare board's 256 KB as well, which Nater's CP/M uses for a RAM disk.
//
// From the board's description (MW106), as decoding.md in github.com/ifilot/p2000m-cpm-coboard works it out.
class CpmBoard {
public:
  enum class Kind : std::uint8_t { Cpm, WithRamDisk };

  explicit CpmBoard(Kind kind) : ram_(kRamSize), ram_disk_(kind == Kind::WithRamDisk ? kRamDiskSize : 0) {}

  // What the Z80 sees at an address while the CP/M map is on.
  enum class Chip : std::uint8_t { BaseRam, BoardRam, ExtensionRam, Cartridge, Video };
  struct Place {
    Chip chip;
    std::uint16_t offset; // into the chip; for the extension RAM, into the 24 KB it shows from A000 without the board
  };
  [[nodiscard]] static constexpr Place place(std::uint16_t address) {
    if (address < 0x4000) {
      return {Chip::BaseRam, static_cast<std::uint16_t>(address ^ 0x2000)};
    }
    if (address < 0xA000) { // Philips' cartridge copies itself to C000 and goes on from there at 6000
      return {Chip::ExtensionRam, static_cast<std::uint16_t>(address - 0x4000)};
    }
    if (address < 0xE000) {
      return {Chip::BoardRam, static_cast<std::uint16_t>(address - 0xA000)};
    }
    if (address < 0xF000) {
      return {Chip::Cartridge, static_cast<std::uint16_t>(address - 0xD000)};
    }
    return {Chip::Video, static_cast<std::uint16_t>(address - 0xF000)};
  }

  void reset() {
    on_ = false;
    bank_ = page_ = offset_ = 0;
  }
  [[nodiscard]] bool on() const { return on_; }
  void select(std::uint8_t value) { on_ = (value & 0x80) != 0; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return ram_; }

  // The RAM disk's ports, 95 to 97: its bank, its page (which starts it at the page's first byte), and its bytes.
  [[nodiscard]] bool takes_port(std::uint8_t port) const { return !ram_disk_.empty() && port >= 0x95 && port <= 0x97; }
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    return port == 0x97 ? ram_disk_[next()] : std::uint8_t{0xFF};
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    if (port == 0x95) {
      bank_ = value;
    } else if (port == 0x96) {
      page_ = value;
      offset_ = 0;
    } else {
      ram_disk_[next()] = value;
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("P2000 CP/M board", 1, [&] {
      archive.sync("On", on_);
      archive.sync("Bank", bank_);
      archive.sync("Page", page_);
      archive.sync("Offset", offset_);
      archive.sync_array("RAM", std::span(ram_));
      archive.sync_array("RAM disk", std::span(ram_disk_));
    });
  }

private:
  static constexpr std::size_t kRamSize = 0x4000;
  static constexpr std::size_t kRamDiskSize = 0x40000;

  std::size_t next() {
    return static_cast<std::size_t>(bank_ >> 6) << 16 | static_cast<std::size_t>(page_) << 8 | offset_++;
  }

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> ram_disk_;
  bool on_ = false;
  std::uint8_t bank_ = 0;
  std::uint8_t page_ = 0;
  std::uint8_t offset_ = 0;
};

} // namespace vitrine::cores::p2000t
