// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/time.h"
#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>

namespace vitrine::cores::ibmpc {

// The Game Control Adapter at port 201h with up to two joysticks. A write starts four one-shots, which each run for as
// long as their joystick's potentiometer says: 24.2 us and 0.011 us an ohm, to 100 kilohms (Technical Reference). An
// axis with nothing plugged in never finishes.
class GamePort {
public:
  GamePort(emu::ControllerDefinition& controller, int joysticks);

  void update(const emu::InputFrame& input);
  void trigger(std::int64_t time) { triggered_ = time; }
  [[nodiscard]] std::uint8_t read(std::int64_t time) const;
  void sync_state(emu::StateArchive& archive);

  static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kSticks = 2;
  static constexpr std::size_t kButtons = 6; // four directions and two buttons

  int joysticks_;
  std::array<std::array<std::size_t, kButtons>, kSticks> buttons_{};
  std::array<std::array<std::size_t, 2>, kSticks> axes_{};
  std::array<std::int64_t, kSticks * 2> lengths_{};
  std::uint8_t pressed_ = 0xF0; // the four buttons in bits 4-7, low when down
  std::int64_t triggered_ = -kTicksPerSecond;
};

} // namespace vitrine::cores::ibmpc
