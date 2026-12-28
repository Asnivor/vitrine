// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::channelf {

// What is in the cartridge socket: ROM from 0800h up, and on some boards RAM.
class Cartridge {
public:
  enum class Board : std::uint8_t {
    Plain,   // ROM alone, or nothing in
    Maze,    // Videocart 10: 1024 bits of RAM at ports 24h and 25h
    Hangman, // Videocart 18: the same at ports 20h and 21h
    Memory,  // Saba's chess and today's: 2K of RAM at 2800h and a 3853. Fairchild's other Videocarts never notice it
    Banked,  // Sean Riddle's collection: the same, with banks of ROM chosen at 3000h
  };

  // Throws std::runtime_error for an image that is no cartridge.
  static void check(std::span<const std::uint8_t> image);
  // An empty image takes the cartridge out.
  void insert(std::span<const std::uint8_t> image);

  [[nodiscard]] std::uint8_t read(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);

  // The cartridge's own ports. A port that isn't there reads as 0.
  [[nodiscard]] bool has_port(std::uint8_t port) const;
  [[nodiscard]] std::uint8_t input(std::uint8_t port) const;
  void output(std::uint8_t port, std::uint8_t value);

  void power_on();
  void sync_state(emu::StateArchive& archive);

  [[nodiscard]] Board board() const { return board_; }
  [[nodiscard]] bool has_timer() const { return board_ == Board::Memory || board_ == Board::Banked; }
  [[nodiscard]] bool light_on() const { return light_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

private:
  static constexpr std::size_t kRamSize = 0x800;

  [[nodiscard]] std::uint8_t first_port() const;
  [[nodiscard]] std::size_t bit_address() const;

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{}; // of the boards with a RAM of bits, 1024 bytes of 0 or 1
  Board board_ = Board::Plain;
  std::uint8_t bank_ = 0;
  std::array<std::uint8_t, 2> latches_{};
  bool light_ = false; // on Saba's chess: it is thinking
};

} // namespace vitrine::cores::channelf
