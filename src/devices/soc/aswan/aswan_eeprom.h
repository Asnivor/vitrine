// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Sour
// Derived from: Mesen2 @ b9fa69ddc6 Core/WS/WsEeprom.{h,cpp}
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The serial EEPROM as the chip and its cartridges show it: a word to write, a word that was read, a command with an
// address in it, and a port that starts it. Of 64, 512 or 1024 words of sixteen bits.
class AswanEeprom {
public:
  // `data` is as large as the part; none if there is no such part. The console's own can lock its last words.
  explicit AswanEeprom(bool internal) : internal_(internal) {}
  void set_data(std::span<std::uint8_t> data) { data_ = data; }
  [[nodiscard]] bool present() const { return !data_.empty(); }

  void power_on();
  // As the console's program leaves its own: locked, and open to writes elsewhere.
  void skip_boot();

  // The part in the later consoles acts as the first one's small one while they do. `now` counts the chip's clocks.
  [[nodiscard]] std::uint8_t read(unsigned port, std::int64_t now, bool small = false);
  void write(unsigned port, std::uint8_t value, std::int64_t now, bool small = false);
  // Does what has become due, so that the memory is right to look at.
  void catch_up(std::int64_t now, bool small = false);

  void sync_state(emu::StateArchive& archive);

private:
  enum class Command : std::uint8_t { None, Read, Write, Erase, WriteAll, EraseAll, Open, Shut };

  static constexpr std::size_t kSmall = 128;
  [[nodiscard]] bool is_small(bool small) const { return small || data_.size() <= kSmall; }
  [[nodiscard]] Command command(bool small) const;
  [[nodiscard]] std::size_t address(bool small) const;
  void put(std::size_t word, std::uint16_t value);
  void put_all(std::uint16_t value);

  std::span<std::uint8_t> data_;
  bool internal_;
  std::uint16_t to_write_ = 0;
  std::uint16_t was_read_ = 0;
  std::uint16_t command_ = 0;
  bool open_ = false;
  bool read_done_ = true;
  bool locked_ = false;
  std::int64_t due_ = 0; // 0: idle
};

} // namespace vitrine::devices
