// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) S. Smith, David Haywood, Fabio Priuli
// Copyright (c) cam900
// Copyright (c) 2022-2026 Rupert Carmichael
// Derived from: MAME @ db241df3f0 src/devices/bus/neogeo/prot_sma.cpp, src/devices/bus/neogeo/prot_pvc.cpp,
// src/devices/bus/neogeo/prot_kof98.cpp, src/devices/bus/neogeo/prot_mslugx.cpp,
// src/devices/bus/neogeo/prot_fatfury2.cpp, src/devices/machine/alpha_8921.cpp Derived from: Geolith @ bb25aaaa35
// src/geo_neo.c, src/geo_m68k.c, src/geo_sma.h Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/snk_lspc/snk_lspc.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::neogeo {

// What the cartridge's boards do besides holding ROMs. Most choose the megabyte at 200000h.
enum class Board : std::uint8_t {
  Plain,
  Linkable,   // a socket for a cable between two consoles
  Brezza,     // BrezzaSoft's, with RAM
  Serializer, // the game asks the graphics' own chip for answers
  Kof98,      // the first words can be covered
  Mslugx,     // answers a question with bits of the program
  Sma,        // with the SMA chip
  Pvc,        // with the PVC chip and its RAM
};

class Cartridge {
public:
  // `ram` is the console's, which one board looks at.
  explicit Cartridge(std::span<const std::uint16_t> ram) : ram_(ram) {}

  // A ".neo" file, which has to stay where it is, or nothing.
  void insert(std::span<const std::uint8_t> image);
  void power_on();

  [[nodiscard]] bool is_there() const { return !program_.empty(); }
  [[nodiscard]] std::span<const std::uint8_t> characters() const { return characters_; }
  [[nodiscard]] std::span<const std::uint8_t> graphics() const { return graphics_; }
  [[nodiscard]] std::span<const std::uint8_t> sound_program() const { return sound_program_; }
  [[nodiscard]] std::span<const std::uint8_t> samples_a() const { return samples_a_; }
  [[nodiscard]] std::span<const std::uint8_t> samples_b() const { return samples_b_; }
  [[nodiscard]] devices::SnkLspc::FixBanks fix_banks() const { return fix_banks_; }
  // Made for the controller of a Mahjong game.
  [[nodiscard]] bool wants_mahjong() const { return wants_mahjong_; }
  // What a battery keeps, if there is one.
  [[nodiscard]] std::span<std::uint8_t> kept() {
    return board_ == Board::Brezza ? std::span(own_ram_) : std::span<std::uint8_t>{};
  }

  // By the word's address: the megabyte at 0, and the one at 200000h. `lanes` has a bit for each byte strobed: 2 the
  // even, upper one, 1 the odd.
  [[nodiscard]] std::uint16_t read_fixed(std::uint32_t address) const;
  [[nodiscard]] std::uint16_t read_bank(std::uint32_t address, int lanes);
  void write_bank(std::uint32_t address, std::uint16_t value, int lanes);
  // Without what a read does.
  [[nodiscard]] std::uint16_t peek_bank(std::uint32_t address) const { return word(bank_ + (address & 0xFFFFE)); }

  void sync_state(emu::StateArchive& archive);

private:
  struct SmaBoard;
  static const std::array<SmaBoard, 6> kSmaBoards;
  static constexpr std::uint32_t kBank = 0x100000;
  static constexpr std::size_t kOwnRam = 0x2000;

  void find_board(std::uint32_t number, std::span<const std::uint8_t> program);
  [[nodiscard]] std::uint16_t word(std::uint32_t address) const {
    return address / 2 < program_.size() ? program_[address / 2] : std::uint16_t{0xFFFF};
  }
  [[nodiscard]] unsigned program_bit(std::uint32_t number) const;
  [[nodiscard]] std::uint16_t own_word(std::uint32_t address) const;
  void put_own_word(std::uint32_t address, std::uint32_t value);
  void choose_bank(std::uint32_t number);
  std::uint16_t next_random();
  [[nodiscard]] std::uint16_t read_serializer(std::uint32_t address) const;
  void write_serializer(std::uint32_t address, std::uint16_t value);
  void write_pvc(std::uint32_t address, std::uint16_t value, int lanes);

  std::span<const std::uint16_t> ram_;
  std::vector<std::uint16_t> program_;
  std::span<const std::uint8_t> characters_;
  std::span<const std::uint8_t> graphics_;
  std::span<const std::uint8_t> sound_program_;
  std::span<const std::uint8_t> samples_a_;
  std::span<const std::uint8_t> samples_b_;
  Board board_ = Board::Plain;
  devices::SnkLspc::FixBanks fix_banks_ = devices::SnkLspc::FixBanks::None;
  bool wants_mahjong_ = false;
  std::size_t sma_ = 0;

  std::array<std::uint8_t, kOwnRam> own_ram_{}; // words with the low byte first
  std::uint32_t bank_ = 0;                      // where it starts in the program
  std::uint32_t shifted_ = 0;                   // the serializer's dots
  std::uint16_t random_ = 0;
  std::uint16_t command_ = 0;
  std::uint16_t counter_ = 0;
  std::uint8_t cover_ = 0; // 1: Kof98's first words are others; 2: they are "NEO-"
  bool link_line_ = false;
};

} // namespace vitrine::cores::neogeo
