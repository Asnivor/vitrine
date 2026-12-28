// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Ignacio Sanchez
// Derived from: Gearlynx @ 142b5004f6 src/media.h, src/media.cpp, src/media_inline.h, src/game_db.h
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/nvram/nmc93c46/nmc93c46.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices {

// An Atari Lynx card: up to two banks of ROM that are read a byte at a time. Eight bits shifted in on a line of their
// own choose one of 256 pages, and a counter goes through it. A few cards hold an EEPROM, whose lines hang on the
// counter, or RAM with a battery in the second bank.
class LynxCartridge {
public:
  static constexpr std::size_t kLargest = 0x100000;
  static constexpr std::uint16_t kLoaderAddress = 0x0200;

  enum class Rotation : std::uint8_t { None, Left, Right }; // which way the console is turned for the game

  // A program that goes into the memory by itself, as the tools for the Lynx make them (".o", with "BS93" in its head).
  struct Program {
    std::uint16_t address = 0;
    std::vector<std::uint8_t> bytes;
  };

  // Throws std::runtime_error for what can't be a card.
  static void check(std::span<const std::uint8_t> image);
  void insert(std::span<const std::uint8_t> image);
  void remove();
  void power_on();

  [[nodiscard]] bool present() const { return !rom_.empty() || program_.has_value(); }
  [[nodiscard]] Rotation rotation() const { return rotation_; }
  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }
  // What a battery or an EEPROM keeps; an EEPROM's bits are upside down in it, so that an empty one is all noughts.
  [[nodiscard]] std::span<std::uint8_t> kept_memory() { return kept_; }
  [[nodiscard]] const std::optional<Program>& program() const { return program_; }

  // What the console's first program does with a card: it deciphers the loader that the card begins with. The card is
  // left where that leaves it. Nothing if there is no such loader.
  [[nodiscard]] std::optional<Program> decipher_loader();
  // And what it does for a loader that wants more: the same, from where the card is, for this place in the memory.
  [[nodiscard]] std::optional<Program> read_loader(std::uint16_t address);
  // Prototypes begin with noughts, and the loader after them; the console's own program doesn't start those.
  [[nodiscard]] bool is_prototype() const { return loader_at_ != 0; }

  // ---- its lines ----
  void set_strobe(bool high); // the page's shift register; high also holds the counter at nought
  void set_page_bit(bool bit) { page_bit_ = bit; }
  void set_spare_line(bool output, bool high); // the contact that some cards use for more ROM or for the EEPROM's data
  [[nodiscard]] bool spare_line() const { return !has_eeprom_ || eeprom_.output(); }
  [[nodiscard]] std::uint8_t read(int bank);
  [[nodiscard]] std::uint8_t peek(int bank) const;
  void write(int bank, std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  struct Bank {
    std::size_t offset = 0; // in the ROM
    std::size_t page = 0;   // bytes; 0 if there is no such bank
  };

  void read_head(std::span<const std::uint8_t> image);
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> decipher(std::span<const std::uint8_t> cipher) const;
  void look_up();
  void lay_out(std::size_t first_page, std::size_t second_page);
  [[nodiscard]] std::size_t address(std::size_t page) const { return shift_ * page + counter_ % page; }
  void count();
  void update_eeprom();

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> kept_;
  std::optional<Program> program_;
  std::array<Bank, 4> banks_{}; // the last two are those with the spare line high
  Rotation rotation_ = Rotation::None;
  std::size_t loader_at_ = 0;
  bool has_spare_banks_ = false;
  bool has_battery_ram_ = false;
  bool has_eeprom_ = false;
  Nmc93c46 eeprom_;
  bool eeprom_selected_ = false;

  std::uint32_t shift_ = 0;
  std::uint32_t counter_ = 0;
  bool strobe_ = false;
  bool page_bit_ = false;
  bool spare_output_ = false;
  bool spare_high_ = false;
};

} // namespace vitrine::devices
