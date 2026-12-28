// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Intel's 8279 keyboard and display interface: it scans a matrix of eight rows by itself, waits for the contacts to
// settle, and keeps up to eight keys; and it has 16 bytes for a display of lamps or digits. Written from the data sheet.
//
// Time is the chip's own clock input: run_to() before the registers are touched, and often enough for the interrupt.
class I8279 {
public:
  static constexpr std::size_t kRows = 8;
  static constexpr std::size_t kDisplaySize = 16;

  I8279() { reset(); }

  // The RESET pin.
  void reset();
  // The matrix as it is from now on: a set bit for each contact closed, on each row.
  void set_keys(std::span<const std::uint8_t, kRows> rows, bool shift, bool control);
  void run_to(std::int64_t clock);

  // The A0 pin: 0 the data, 1 the status and the commands.
  [[nodiscard]] std::uint8_t read_data();
  [[nodiscard]] std::uint8_t read_status() const;
  void write_data(std::uint8_t value);
  void write_command(std::uint8_t value);

  [[nodiscard]] bool irq() const { return sensors() ? sensor_change_ : count_ > 0; }
  // What the display's lines show, digit by digit, blanked where the program says so.
  [[nodiscard]] std::uint8_t display(std::size_t digit) const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kNoKey = -1;
  static constexpr std::size_t kKeys = kRows * 8;

  enum class Reads : std::uint8_t { kKeyboard, kDisplay };

  [[nodiscard]] bool sensors() const { return (mode_ & 0x06) == 0x04; }
  [[nodiscard]] bool many_keys() const { return (mode_ & 0x06) == 0x02; }
  [[nodiscard]] std::size_t rows_scanned() const { return (mode_ & 0x01) != 0 ? kRows / 2 : kRows; }
  void scan_row();
  void end_scan();
  void enter(std::size_t key);
  void clear_keys();

  std::array<std::uint8_t, kRows> rows_{};
  bool shift_ = false;
  bool control_ = false;

  std::uint8_t mode_ = 0;
  int divider_ = 0;
  std::int64_t next_row_time_ = 0;
  std::size_t row_ = 0;

  std::array<std::uint8_t, kRows> fifo_{}; // or the sensors' last state
  int count_ = 0;
  bool overrun_ = false;
  bool underrun_ = false;
  bool error_mode_ = false; // N-key rollover: two keys within one debounce are an error
  bool error_ = false;
  bool sensor_change_ = false;
  std::size_t sensor_address_ = 0;
  bool sensor_steps_ = false;

  std::array<std::uint8_t, kKeys> held_{}; // for how many scans each key has been down
  int reported_ = kNoKey;                  // with one key at a time, the last one taken while it stays down

  Reads reads_ = Reads::kKeyboard;
  std::array<std::uint8_t, kDisplaySize> display_{};
  std::size_t display_address_ = 0;
  bool display_steps_ = false;
  std::uint8_t blanking_ = 0;
};

} // namespace vitrine::devices
