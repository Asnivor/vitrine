// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/nec/pc88_kbd.cpp (the matrix and the key codes)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::pc88va {

// The PC-88VA's keyboard: a PC-8801FH's, read in two ways. Ports 0 to F give the PC-8801's matrix, and port 1C1 the
// codes of a PC-9801's keyboard, one for a key that goes down and the same with bit 7 for one that comes up, each with
// an interrupt. The BIOS takes both kinds (its interrupt routine is at F000:738C in the VA2's ROM). Time is master ticks.
class Keyboard final : public emu::OnScreenKeyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset(std::int64_t time);
  void update(const emu::InputFrame& input);

  [[nodiscard]] std::uint8_t read_matrix(int row) const { return rows_[static_cast<std::size_t>(row & 15)]; }
  std::uint8_t read_code();
  // Port 197.
  void command(std::uint8_t value);

  // Moves on to the next code; true when it interrupts.
  bool run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }

  void sync_state(emu::StateArchive& archive);

  static std::map<std::string, std::string> bindings();
  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override;
  [[nodiscard]] emu::KeyboardStyle keyboard_style() const override { return {"pc88va"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override;

private:
  static constexpr std::size_t kKeys = 128; // a key's number is its place in the matrix: the row times 8, plus the bit
  static constexpr int kQueueSize = 64;

  void push(int code);

  std::array<int, kKeys> buttons_{};
  std::array<bool, kKeys> down_{};
  std::array<std::uint8_t, 16> rows_{};
  std::array<std::uint8_t, kQueueSize> queue_{};
  int queue_head_ = 0;
  int queue_count_ = 0;
  std::uint8_t code_ = 0xFF;
  bool taken_ = true; // the program has read the last code
  bool repeats_ = false;
  int repeating_ = -1;
  std::int64_t repeat_time_ = 0;
  std::int64_t code_time_ = 0;
  std::int64_t next_event_ = 0;
  bool caps_ = false;
  bool kana_ = false;
};

} // namespace vitrine::cores::pc88va
