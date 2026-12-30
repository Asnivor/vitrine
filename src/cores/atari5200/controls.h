// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "cores/vc4000/sticks.h"
#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::atari5200 {

// The controllers: a stick that doesn't spring back in the real one's rubber boot, two buttons on each side and a
// keypad of fifteen keys. The Trak-Ball has the same buttons and keys, and turns how fast its ball rolls into where a
// stick would be.
class Controls {
public:
  static constexpr std::size_t kMost = 4;
  static constexpr std::uint8_t kNothing = 228; // where POKEY's count ends with nothing plugged in

  Controls(emu::ControllerDefinition& controller, std::size_t plugged, bool trak_ball);

  void sample(const emu::InputFrame& input);

  [[nodiscard]] std::uint8_t pot(std::size_t player, std::size_t way) const {
    return player < plugged_ ? pots_[player * 2 + way] : kNothing;
  }
  [[nodiscard]] bool fire(std::size_t player) const { return player < plugged_ && lower_[player]; }
  [[nodiscard]] bool upper(std::size_t player) const { return player < plugged_ && upper_[player]; }
  // The keys down, by their four bits of POKEY's keyboard code.
  [[nodiscard]] std::uint32_t keys(std::size_t player) const { return player < plugged_ ? keys_.line(player) : 0; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  struct Buttons {
    std::size_t lower = 0;
    std::size_t upper = 0;
  };

  std::size_t plugged_;
  bool trak_ball_;
  MatrixKeyboard keys_;
  std::vector<vc4000::Stick> sticks_;
  std::vector<Buttons> buttons_;
  std::array<std::size_t, 2> ball_{};

  // As sampled each frame (not state)
  std::array<std::uint8_t, kMost * 2> pots_{};
  std::array<bool, kMost> lower_{};
  std::array<bool, kMost> upper_{};
};

} // namespace vitrine::cores::atari5200
