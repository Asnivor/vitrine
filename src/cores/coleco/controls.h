// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/coleco_pad.h"
#include "cores/shared/matrix_keyboard.h"
#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::coleco {

// What is plugged into the console's two sockets.
enum class Plugged : std::uint8_t {
  Hand,        // the two controllers it came with
  SuperAction, // two Super Action Controllers: two more buttons and a roller each
  Driving,     // the steering wheel and its pedal in the first, a hand controller in the second
  Roller,      // the ball in both, with the hand controllers plugged into it
};
[[nodiscard]] Plugged plugged_by_name(std::string_view value);

class Controls {
public:
  Controls(emu::ControllerDefinition& controller, Plugged plugged);

  // Whether anything in the sockets turns, and so needs run().
  [[nodiscard]] bool turning() const { return plugged_ != Plugged::Hand; }

  void begin_frame(const emu::InputFrame& input, std::int64_t clock, int frame_cycles);
  void run(std::int64_t clock) {
    for (ColecoSpinner& spinner : spinners_) {
      spinner.run(clock);
    }
  }
  [[nodiscard]] bool interrupt(std::int64_t clock) const {
    return spinners_[0].interrupt(clock) || spinners_[1].interrupt(clock);
  }
  // What a socket's port reads; `sticks` is the side the console asks for.
  [[nodiscard]] std::uint8_t read(std::size_t socket, bool sticks, std::int64_t clock) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  struct Turning {
    std::size_t left, right, up, down;
  };

  Plugged plugged_;
  MatrixKeyboard keys_;
  std::array<ColecoPad, 2> pads_;
  std::array<Turning, 2> turning_;
  std::size_t mouse_x_;
  std::size_t mouse_y_;
  std::size_t wheel_left_; // the first stick, which turns the wheel too
  std::size_t wheel_right_;
  std::array<ColecoSpinner, 2> spinners_;
};

} // namespace vitrine::cores::coleco
