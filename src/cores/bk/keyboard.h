// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "devices/io/k1801vp014/k1801vp014.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::bk {

enum class KeyboardKind : std::uint8_t {
  Membrane,  // the BK-0010's flat keys
  Mechanical // the BK-0010-01's and the BK-0011M's
};

// The keys of a BK as its controller, the 1801VP1-014, sees them: one place of the matrix at a time and the shift
// lines. The capitals switch is a flip-flop that two keys set and clear.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, KeyboardKind kind);

  void power_on() { capitals_ = true; }
  void sample(const emu::InputFrame& input);

  // The key the controller sees: the first to have gone down, for as long as it stays there.
  [[nodiscard]] int key() const { return key_; }
  [[nodiscard]] devices::K1801Vp014::Shifts shifts() const;
  [[nodiscard]] bool stop_pressed() const { return stop_pressed_; } // in this frame

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] bool is_down(int key) const;

  MatrixKeyboard matrix_;
  std::size_t shift_key_;
  std::size_t control_key_;
  std::size_t alternate_key_;
  std::size_t capitals_key_;
  std::size_t small_key_;
  std::size_t stop_key_;
  int key_ = devices::K1801Vp014::kNoKey;
  bool space_ = false; // the key is the space bar, which is a shifted 0
  bool capitals_ = true;
  bool stop_down_ = false;
  bool stop_pressed_ = false;
};

} // namespace vitrine::cores::bk
