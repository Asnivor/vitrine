// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/nvram/i2c_eeprom/i2c_eeprom.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores {

// A cartridge of the ColecoVision, and of the machines that take them: 32K of the processor's space from 8000h, which
// larger ones show a part at a time. Addresses are counted from the cartridge's start.
class ColecoCartridge {
public:
  enum class Board : std::uint8_t {
    Plain,      // to 32K
    MegaCart,   // the last 16K below; above, 16K chosen by a read of the top 64 bytes
    ManyInOne,  // 32K at a time, chosen by such a read, the last first
    Activision, // the first 16K below; above, 16K chosen by a write to 7F90h, 7FA0h or 7FB0h; perhaps an EEPROM
    SuperGame,  // four pages of 8K, the last three chosen by writes to 7FFCh to 7FFEh
  };
  static constexpr std::size_t kWindow = 0x8000;
  static constexpr std::size_t kLargest = 0x400000;

  // Throws std::runtime_error for what is no cartridge.
  static void check(std::span<const std::uint8_t> image);
  // The board as the contents tell it.
  [[nodiscard]] static Board board_of(std::span<const std::uint8_t> image);

  void insert(std::span<const std::uint8_t> image);
  void reset();

  [[nodiscard]] std::uint8_t peek(std::size_t at) const;
  // The processor's own accesses, which may choose a page.
  std::uint8_t read(std::size_t at) {
    if (at < kFirstSwitch || board_ == Board::Plain) [[likely]] {
      return peek(at);
    }
    return read_switch(at);
  }
  void write(std::size_t at, std::uint8_t value);

  [[nodiscard]] std::size_t size() const { return image_.size(); }
  [[nodiscard]] Board board() const { return board_; }
  [[nodiscard]] std::vector<std::uint8_t>& image() { return image_; }

  // What the cartridge's EEPROM holds; empty where there is none.
  [[nodiscard]] std::span<std::uint8_t> kept() { return eeprom_ ? eeprom_->memory() : std::span<std::uint8_t>{}; }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kFirstSwitch = 0x7F80;
  static constexpr std::size_t kPage = 0x2000;

  std::uint8_t read_switch(std::size_t at);
  // The 16K from 8000h or C000h.
  void show_half(std::size_t half, std::size_t bank);

  std::vector<std::uint8_t> image_;
  Board board_ = Board::Plain;
  std::array<std::uint32_t, kWindow / kPage> pages_{}; // where in the image each is
  std::optional<devices::I2cEeprom> eeprom_;
  bool clock_ = true;
  bool data_ = true;
};

} // namespace vitrine::cores
