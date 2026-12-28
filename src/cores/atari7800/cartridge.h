// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/a7800/rom.cpp, cpuwiz.cpp, a78_slot.cpp (the boards and the header),
// copyright-holders Fabio Priuli

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::atari7800 {

// What is on a cartridge's board.
struct Board {
  enum class Banks : std::uint8_t {
    None,       // up to 64K
    SuperGame,  // Atari's: 16K at 8000h, the last at C000h and the one before at 4000h
    NineBanks,  // the same with one bank more, which is at 4000h
    Activision, // 16K at A000h, by the address of a write above E000h
    Absolute,   // 16K at 4000h
  };
  Banks banks = Banks::None;
  bool ram = false;          // 16K at 4000h
  bool two_rams = false;     // of which there are two
  bool mirrored_ram = false; // without A8
  bool pokey_at_4000 = false;
  bool pokey_at_440 = false;
  bool pokey_at_450 = false;
  bool pokey_at_800 = false;

  [[nodiscard]] bool pokey() const { return pokey_at_4000 || pokey_at_440 || pokey_at_450 || pokey_at_800; }
};

struct Game {
  Board board;
  bool light_gun = false;
};

// What an image is, by its header, a table of the games or its size; nothing for one that isn't a 7800's.
[[nodiscard]] std::optional<Game> find_game(std::span<const std::uint8_t> image);

class Cartridge {
public:
  static constexpr std::size_t kLargest = 0x100000;
  static constexpr std::size_t kRamSize = 0x8000;

  void insert(std::span<const std::uint8_t> image, const Board& board);
  void eject() { rom_.clear(); }
  [[nodiscard]] bool present() const { return !rom_.empty(); }
  void power_on();

  // 4000h to FFFFh, but for a POKEY there.
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);
  // Whether an address of the bus is the POKEY's.
  [[nodiscard]] bool has_pokey() const { return present() && board_.pokey(); }
  [[nodiscard]] bool is_pokey(std::uint16_t address) const;

  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kBank = 0x4000;

  [[nodiscard]] std::size_t banks() const { return rom_.size() / kBank; }
  [[nodiscard]] std::size_t ram_place(std::uint16_t address) const;

  Board board_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::uint8_t latch_ = 0;
};

} // namespace vitrine::cores::atari7800
