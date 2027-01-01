// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/sega8/rom.cpp (the boards), copyright-holders Fabio Priuli

#pragma once

#include "devices/nvram/nmc93c46/nmc93c46.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::sms {

// What a controller port may have in it.
enum class PortDevice : std::uint8_t { Pad, Gun, Paddle, Ball, BallJapan, None };

// The boards of Mark III, Master System and Game Gear cartridges.
enum class Board : std::uint8_t {
  Sega,        // three banks of 16K by FFFDh to FFFFh, and RAM by FFFCh
  Codemasters, // the same banks by 0000h, 4000h and 8000h
  Korean,      // Sega's, and the third bank by A000h too
  Zemina,      // four banks of 8K by 0000h to 0003h
  Nemesis,     // the same, starting from the last 8K
  Janggun,     // four banks of 8K, which can come with their bits the other way round
  HiCom,       // several games of 32K
  Korean188,   // the same, by 2000h
  FourPak,     // four games
  SeoJin,      // eleven games, their bits changed
  Unbanked,
  Eeprom, // the Game Gear's baseball games: Sega's banks, and a serial memory at 8000h by FFFCh
};

// What a game needs besides Sega's own board and a control pad: known by its image, or by the maker's checksum.
struct Game {
  std::uint64_t sha1 = 0; // the first eight bytes
  Board board = Board::Sega;
  PortDevice first = PortDevice::Pad;
  bool both = false;          // the second port has the same device
  int gun_delay = 19;         // how many dots later than the light the game expects the counter to stop
  bool master_system = false; // in a Game Gear: it tells the console to be a Master System
};
// By its image, and one for the Game Gear's adaptor by its name's ending.
[[nodiscard]] Game find_game(std::span<const std::uint8_t> image, std::string_view name);

class Cartridge {
public:
  static constexpr std::size_t kLargest = 0x200000;
  static constexpr std::size_t kRamSize = 0x8000;

  // Without an image, none is in.
  void insert(std::span<const std::uint8_t> image, Board board);
  [[nodiscard]] bool present() const { return !rom_.empty(); }
  [[nodiscard]] Board board() const { return board_; }
  void power_on();

  // 0000h to BFFFh.
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);
  // Writes at C000h and above, which the console's RAM takes as well.
  void write_above(std::uint16_t address, std::uint8_t value);

  [[nodiscard]] std::span<const std::uint8_t> rom() const { return rom_; }
  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kPageSize = 0x2000;

  [[nodiscard]] int ram_place(std::uint16_t address) const; // below nought where there is ROM
  void map();
  void map_large(std::size_t bank, int number); // of 16K
  void write_serial(std::uint8_t value);

  Board board_ = Board::Sega;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, 6> banks_{}; // as the program wrote them
  std::uint8_t control_ = 0;            // FFFCh, or the board's own
  devices::Nmc93c46 serial_;            // whose words are the first of the RAM, for the battery's file
  std::uint8_t serial_lines_ = 0;

  // From these: the ROM's place of each 8K, whether its bits are turned round, and of the first 1K.
  std::array<std::size_t, 6> pages_{};
  std::array<bool, 6> turned_{};
  std::size_t first_ = 0;
};

} // namespace vitrine::cores::sms
