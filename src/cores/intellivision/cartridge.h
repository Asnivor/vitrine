// SPDX-License-Identifier: MIT AND BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// copyright-holders:Fabio Priuli
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Consoles/Intellivision/Cartridge.cs, Intellicart.cs
// Derived from: MAME @ db241df3f0 src/devices/bus/intv/slot.cpp, ecs.cpp; the addresses in hash/intv.xml and
// intvecs.xml (CC0-1.0) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew.

#pragma once

#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::intellivision {

// Which page each 4K of the address space has: a write of sA5p to the last address of segment s chooses page p. The
// Entertainment Computer System's ROMs and one cartridge share it.
class Pages {
public:
  void reset() { pages_.fill(0); }
  void write(std::uint16_t address, std::uint16_t value);
  [[nodiscard]] int of(std::uint16_t address) const { return pages_[address >> 12]; }
  void sync_state(emu::StateArchive& archive) { archive.sync_array("pages", std::span(pages_)); }

private:
  std::array<std::uint8_t, 16> pages_{};
};

// A cartridge. Where its ROMs go isn't in a plain file, so it is known for the published ones, comes from a .cfg beside
// the file, or from the file itself (.rom, the Intellicart's), and is otherwise the usual place.
class Cartridge {
public:
  // Throws std::runtime_error for what can't be a cartridge.
  static void check(std::span<const std::uint8_t> image);
  // Whether it is one of the programs for the Entertainment Computer System.
  static bool needs_computer(std::span<const std::uint8_t> image);
  // A .bin and its .cfg, or a set of files that are named by their addresses (.50, .d0), as one image.
  static std::optional<std::vector<std::uint8_t>> merge(std::span<const emu::NamedFile> files);

  Cartridge() { remove(); }
  void insert(std::span<const std::uint8_t> image);
  void remove();

  [[nodiscard]] bool reads(std::uint16_t address, const Pages& pages) const {
    const std::uint8_t use = uses_[address >> 8];
    return (use & kRead) != 0 || ((use & kPaged) != 0 && paged(address, pages) != nullptr);
  }
  [[nodiscard]] std::uint16_t read(std::uint16_t address, const Pages& pages) const {
    if ((uses_[address >> 8] & kPaged) != 0) {
      if (const std::uint16_t* word = paged(address, pages); word != nullptr) {
        return *word;
      }
    }
    return words_[address];
  }
  void write(std::uint16_t address, std::uint16_t value) {
    const std::uint8_t use = uses_[address >> 8];
    if ((use & kWrite) != 0) {
      words_[address] = (use & kNarrow) != 0 ? static_cast<std::uint16_t>(value & 0xFF) : value;
    }
  }
  void clear_ram();

  void sync_state(emu::StateArchive& archive);

private:
  // Of 256 words.
  enum Use : std::uint8_t { kRead = 1, kWrite = 2, kNarrow = 4, kPaged = 8 };
  static constexpr std::uint32_t kWords = 0x10000;
  static constexpr std::size_t kBlocks = 256;
  static constexpr std::uint32_t kBlockWords = 256;

  struct Page {
    int segment = 0;
    int number = 0;
    std::array<std::uint8_t, 16> present{}; // by blocks
    std::vector<std::uint16_t> words;
  };

  struct Region {
    std::uint32_t first = 0;
    std::uint32_t last = 0;
    int page = -1;
  };
  struct Map {
    struct Rom {
      std::uint32_t offset = 0; // in words
      Region at;
    };
    struct Ram {
      Region at;
      bool narrow = false;
    };
    std::vector<Rom> roms;
    std::vector<Ram> rams;
  };

  static Map parse_map(std::span<const std::uint8_t> text);
  static Map map_of(std::span<const std::uint8_t> image);

  [[nodiscard]] const std::uint16_t* paged(std::uint16_t address, const Pages& pages) const;
  void insert_mapped(std::span<const std::uint8_t> image, const Map& map);
  void insert_segments(std::span<const std::uint8_t> image);
  void place(const Region& at, std::span<const std::uint8_t> bytes);
  void allow(const Region& at, std::uint8_t use);

  std::vector<std::uint16_t> words_;
  std::array<std::uint8_t, kBlocks> uses_{};
  std::array<bool, kBlocks> filled_{}; // by the file, though it may be memory
  std::vector<Page> pages_;
};

} // namespace vitrine::cores::intellivision
