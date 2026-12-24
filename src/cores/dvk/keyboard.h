// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::dvk {

// The MS 7004 (МС 7004), which speaks as DEC's LK201 does: each key sends its code as it goes down, one code says that
// the last of the shifts has come up, and another repeats the key held. Its own processor's program isn't run.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  // Once a frame: the keys that have gone down or come up since the last.
  void sample(const emu::InputFrame& input);
  // The next code to send, or -1.
  int next();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kLines = 32; // a key's code is its line, times eight, and its contact
  static constexpr std::size_t kQueue = 16;

  void send(int code);

  MatrixKeyboard matrix_;
  std::array<std::uint32_t, kLines> down_{};
  std::array<std::uint8_t, kQueue> queue_{};
  std::uint8_t queued_ = 0;
  std::uint8_t held_ = 0; // the key that repeats, or 0
  int held_frames_ = 0;
};

} // namespace vitrine::cores::dvk
