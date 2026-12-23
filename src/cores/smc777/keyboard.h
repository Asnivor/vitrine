// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::smc777 {

// The keyboard and the 8041A behind it, an M5M8041A-077P. The machine sees a port of data and one of control: the
// characters typed, or while it is being set up, a conversation about the repeat's times and the function keys. Its
// program was never read out; this does what the ports are known to do.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, std::int64_t clock_hz);

  void power_on();
  void sample(const emu::InputFrame& input) { matrix_.sample(input); }
  // Scans up to this moment of the machine's clock.
  void catch_up(std::int64_t now);

  [[nodiscard]] std::uint8_t read_data(std::int64_t now);
  [[nodiscard]] std::uint8_t read_status(std::int64_t now);
  void write_data(std::uint8_t value, std::int64_t now);
  void write_control(std::uint8_t value, std::int64_t now);
  [[nodiscard]] bool interrupt() const { return interrupts_ && key_ready_; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] std::vector<std::string> lit_keys() const;
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kLines = 10;
  static constexpr int kKeysPerLine = 8;
  static constexpr int kNoKey = -1;
  static constexpr std::int64_t kNever = INT64_MAX;
  static constexpr std::size_t kFunctionKeys = 6; // F1 to F5 and H
  static constexpr std::size_t kLevels = 3;       // alone, with SHIFT, with CTRL

  enum class Mode : std::uint8_t { kScan, kCommand, kReadFunction, kWriteFunction };

  void scan_line();
  void press(int key);
  void scan_locks();
  [[nodiscard]] bool shift() const { return matrix_.pressed(shift_); }
  [[nodiscard]] bool ctrl() const { return matrix_.pressed(ctrl_); }
  [[nodiscard]] std::uint8_t code_of(int key) const;
  void scan_mode_control(std::uint8_t value);
  void default_settings();
  [[nodiscard]] std::int64_t milliseconds(int count) const { return clock_hz_ * count / 1000; }

  const std::int64_t clock_hz_;
  MatrixKeyboard matrix_;
  std::size_t shift_;
  std::size_t ctrl_;
  std::size_t caps_key_;
  std::size_t kana_key_;

  std::int64_t next_scan_ = 0;
  std::uint8_t line_ = 0;
  std::array<std::uint8_t, kLines> seen_{};
  int key_ = kNoKey; // the one being typed
  std::uint8_t code_ = 0;
  bool key_ready_ = false; // until read
  std::int64_t ready_ends_ = kNever;
  std::int64_t repeats_at_ = kNever;
  bool caps_ = false;
  bool kana_ = false;
  bool caps_held_ = false;
  bool kana_held_ = false;
  bool interrupts_ = false;

  Mode mode_ = Mode::kScan;
  std::int64_t busy_until_ = 0;
  std::uint8_t function_ = 0; // the function key asked about
  std::uint8_t level_ = 0;
  int repeat_start_ = 0;      // in milliseconds
  int repeat_interval_ = 0;
  std::array<std::array<std::uint8_t, kLevels>, kFunctionKeys> functions_{};
};

} // namespace vitrine::cores::smc777
