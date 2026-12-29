// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Pascal Gervaix
// Derived from: MAME @ 9c3f2240e3 src/mame/hp/hp150.cpp (the keyboard processor's answers, the keys' addresses)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine, with the commands
// that scan, click and reset, from HP's Technical Reference Manual (45625-90001).

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace vitrine::cores::hp150 {

// Each key is on the line of its address's upper four bits.
inline constexpr std::size_t kKeyLines = 16;
[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

// The Intel 8041A that scans the keyboard and the touch screen's beams, by what it answers: its program was never read
// out. A byte for the 8088 comes with four bits that say what it is. Times are in the machine's clocks.
class KeyboardProcessor {
public:
  using Lines = std::array<std::uint8_t, kKeyLines>;
  static constexpr int kTouchRows = 27;
  static constexpr int kTouchColumns = 40;

  explicit KeyboardProcessor(int clock_hz) : clock_hz_(clock_hz) {}

  void power_on();

  [[nodiscard]] std::uint8_t status() const;
  std::uint8_t read_data();
  void command(std::uint8_t value, std::int64_t now);

  void set_keys(const Lines& keys, std::int64_t now);
  // Where a finger breaks the beams, or nowhere (-1, -1).
  void set_touch(int row, int column);
  void run_to(std::int64_t now);
  [[nodiscard]] std::int64_t next_event() const;

  [[nodiscard]] bool interrupt() const { return interrupt_; }
  // It looks at the keys: the program has told it to.
  [[nodiscard]] bool scanning() const { return scanning_; }
  // Ctrl, Shift and Reset together, or the command that does the same: the computer's reset line.
  bool take_reset();
  // The loudspeaker's tone in Hz, or 0.
  [[nodiscard]] int tone() const { return tone_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
  static constexpr std::size_t kQueue = 16;

  enum Kind : std::uint8_t { kKey = 0, kPowerOn = 1, kInitialised = 2, kTouchEnd = 3, kTouchRow = 4, kTouchColumn = 5 };

  void initialise(Kind kind);
  void queue(std::uint8_t value, std::uint8_t kind, bool interrupts);
  void key(int address, bool down, std::int64_t now);
  void sound(int hz, int milliseconds, std::int64_t now);
  [[nodiscard]] std::int64_t after(std::int64_t now, int milliseconds) const {
    return now + std::int64_t{clock_hz_} * milliseconds / 1000;
  }

  const int clock_hz_;
  std::array<std::uint8_t, kQueue> data_{};
  std::array<std::uint8_t, kQueue> kinds_{};
  std::uint8_t waiting_ = 0;
  std::uint8_t idle_kind_ = kPowerOn; // what the status says while nothing waits
  bool interrupt_ = false;
  bool scanning_ = false;
  bool click_ = true;
  bool hard_reset_ = true; // the three keys work
  bool reset_ = false;
  Lines keys_{}; // as reported
  int touch_row_ = -1;
  int touch_column_ = -1;
  int repeating_ = -1;
  std::int64_t repeat_at_ = kNever;
  int tone_ = 0;
  std::int64_t tone_ends_ = kNever;
};

} // namespace vitrine::cores::hp150
