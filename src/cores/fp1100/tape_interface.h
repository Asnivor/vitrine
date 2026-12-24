// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::fp1100 {

// The logic between the cassette recorder and the second processor's serial port, clocked at 76.8 kHz. A 1 on the tape
// is a wave of 2400 Hz and a 0 one of 1200 Hz, at 1200 baud or at 300. It tells them apart by how long after the
// signal's last rise the next comes, and makes the serial port's clock from the signal; for saving it divides its own.
class TapeInterface {
public:
  static constexpr int kClockHz = 76'800;

  // The second processor's port A.
  void set_control(std::uint8_t value) { control_ = value; }
  void reset();

  // One period of its clock, with the recorder's signal.
  void tick(bool signal);

  // What the serial port gets.
  [[nodiscard]] bool data() const { return is_one_; }
  [[nodiscard]] bool clock() const { return clock_; }
  // What the recorder gets while the port sends `bit`.
  [[nodiscard]] bool output(bool bit) const { return (time_ >> (bit ? 4 : 5) & 1) != 0; }
  [[nodiscard]] bool saving() const { return (control_ & kSaving) != 0; }
  // The bell's tone, 2400 Hz.
  [[nodiscard]] bool tone() const { return (time_ >> 4 & 1) != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t k300Baud = 0x40;
  static constexpr std::uint8_t kSaving = 0x80;

  std::uint8_t control_ = 0;
  std::uint32_t time_ = 0;
  bool signal_ = false;
  bool restart_ = false;   // the signal rose: count from here
  std::uint8_t since_ = 0; // periods since it did, to 48
  bool is_one_ = false;
  std::uint8_t waves_ = 0; // counts the signal's falls
  bool clock_ = false;
};

// Some tapes were recorded with the signal upside down, which this machine can't read: where a wave of 1200 Hz follows
// one of 2400 Hz, the time between two rises would be that of neither. Turns such a tape over.
void turn_upright(std::vector<devices::TapeBlock>& blocks);

} // namespace vitrine::cores::fp1100
