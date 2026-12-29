// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "devices/io/kr2376/kr2376.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores {

// The LX387 alphanumeric keyboard: its keys in the real rows (the Italian layout of the magazine and z80ne.com's
// pages) wired into the eight lines of eleven contacts of a General Instrument KR2376 encoder (the "standard" 88-key
// part, as the shared device in devices/io/kr2376 models it). The encoder's code and its strobe are read at port EA:
// bits 0-6 the code, bit 7 the strobe, high while a key is held. SHIFT or SHIFT LOCK (a latching key) and CTRL are
// the encoder's shift and control inputs; the BREAK keys pulse the processor's NMI.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input);
  void reset();

  // Port EA: scans the encoder with the keys held now and returns its code and strobe.
  [[nodiscard]] std::uint8_t read(std::int64_t now);
  // Port B of the LX529's PIO 1: the code inverted, bit 7 low while a key is held.
  [[nodiscard]] std::uint8_t read_pio(std::int64_t now);
  // True once for a press of a BREAK key.
  [[nodiscard]] bool break_pressed() const { return break_edge_; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keyboard_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();
  void sync_state(emu::StateArchive& archive);

  static constexpr std::int64_t kStrobeGap = 1920; // 1 ms at 1.92 MHz: the encoder's scan before the strobe

private:
  void scan(std::int64_t now);
  [[nodiscard]] int control_code() const;

  MatrixKeyboard keyboard_;
  devices::Kr2376 encoder_{devices::Kr2376::Variant::Standard};
  std::size_t shift_index_ = 0;
  std::size_t shift_lock_index_ = 0;
  std::size_t ctrl_index_ = 0;
  std::size_t break_index_ = 0;
  bool shift_down_ = false;
  bool shift_lock_ = false;
  bool shift_lock_held_ = false;
  bool ctrl_down_ = false;
  bool break_down_ = false;
  bool break_edge_ = false;
  std::array<std::uint32_t, devices::Kr2376::kLines> lines_{};
};

} // namespace vitrine::cores
