// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/coleco/coleco.cpp, src/devices/bus/coleco/controller/{hand,sac}.cpp (the
// keys' codes, the lines, how long a turn shows), copyright-holders Mike Balfour, Ben Bruscella, Sean Young, Frank
// Palazzolo, Curt Coder

#pragma once

#include "emu/controller.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace vitrine::cores {

// A hand controller of the ColecoVision, the ADAM and the Bit 90: a stick and a button on one side of a switch in the
// console, a keypad and a second button on the other. The Super Action Controller has two buttons more, which are codes
// of the keypad's.
class ColecoPad {
public:
  static constexpr std::uint8_t kIdle = 0x7F; // the lines are low when closed; bit 7 isn't the controller's
  static constexpr std::uint8_t kUp = 0x01;
  static constexpr std::uint8_t kRight = 0x02;
  static constexpr std::uint8_t kDown = 0x04;
  static constexpr std::uint8_t kLeft = 0x08;
  static constexpr std::uint8_t kButton = 0x40; // the first on the stick's side, the second on the keypad's
  static constexpr std::array<const char*, 12> kKeys = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "#"};

  // A key the machine's own keypad on the screen already has is shared with it.
  ColecoPad(emu::ControllerDefinition& controller, int player, bool four_buttons = false) {
    const std::string name = "P" + std::to_string(player) + " ";
    for (std::size_t index = 0; index < kSticks.size(); ++index) {
      sticks_[index] = controller.add_button(name + kSticks[index].name, "Controllers");
    }
    for (std::size_t index = 0; index < (four_buttons ? kButtons.size() : 2); ++index) {
      buttons_[index] = controller.add_button(name + kButtons[index], "Controllers");
    }
    four_buttons_ = four_buttons;
    for (std::size_t index = 0; index < kKeys.size(); ++index) {
      const std::string key = name + "Keypad " + kKeys[index];
      const auto there = controller.find_button(key);
      keys_[index] = there ? *there : controller.add_button(key, "Keypads");
    }
  }

  void sample(const emu::InputFrame& input) {
    stick_ = keypad_ = kIdle;
    for (std::size_t index = 0; index < kSticks.size(); ++index) {
      close(stick_, input.pressed(sticks_[index]) ? kSticks[index].line : 0u);
    }
    close(stick_, input.pressed(buttons_[0]) ? kButton : 0u);
    close(keypad_, input.pressed(buttons_[1]) ? kButton : 0u);
    for (std::size_t index = 0; index < kKeys.size(); ++index) {
      close(keypad_, input.pressed(keys_[index]) ? ~kCodes[index] & 0x0Fu : 0u);
    }
    if (four_buttons_) {
      close(keypad_, input.pressed(buttons_[2]) ? ~kThird & 0x0Fu : 0u);
      close(keypad_, input.pressed(buttons_[3]) ? ~kFourth & 0x0Fu : 0u);
    }
  }

  [[nodiscard]] std::uint8_t lines(bool sticks) const { return sticks ? stick_ : keypad_; }

  // A game pad for each controller, and the PC's numeric keys for the first keypad.
  static void bind(std::map<std::string, std::string>& bindings) {
    for (const char* player : {"1", "2"}) {
      const std::string control = std::string("P") + player + " ";
      const std::string pad = std::string("Pad") + player + " ";
      for (const Stick& stick : kSticks) {
        bindings[control + stick.name] = pad + stick.name + ", " + pad + "LStick" + stick.name;
      }
      bindings[control + "B1"] = pad + "A";
      bindings[control + "B2"] = pad + "B";
    }
    for (std::size_t digit = 0; digit < 10; ++digit) {
      bindings[std::string("P1 Keypad ") + kKeys[digit]] = std::string("Keypad ") + kKeys[digit];
    }
    bindings["P1 Keypad *"] = "Keypad *";
    bindings["P1 Keypad #"] = "Keypad Enter";
  }

private:
  struct Stick {
    const char* name;
    std::uint8_t line;
  };
  static constexpr std::array<Stick, 4> kSticks = {{{"Up", kUp}, {"Down", kDown}, {"Left", kLeft}, {"Right", kRight}}};
  static constexpr std::array<const char*, 4> kButtons = {"B1", "B2", "B3", "B4"};
  // Several keys at once are the bits all of them leave high, which is another key's code or none's.
  static constexpr std::array<unsigned, 12> kCodes = {0x0A, 0x0D, 0x07, 0x0C, 0x02, 0x03,
                                                      0x0E, 0x05, 0x01, 0x0B, 0x09, 0x06};
  static constexpr unsigned kThird = 0x08;
  static constexpr unsigned kFourth = 0x04;

  static void close(std::uint8_t& lines, unsigned bits) { lines = static_cast<std::uint8_t>(lines & ~bits); }

  std::array<std::size_t, 4> sticks_{};
  std::array<std::size_t, 4> buttons_{};
  std::array<std::size_t, 12> keys_{};
  bool four_buttons_ = false;
  std::uint8_t stick_ = kIdle;
  std::uint8_t keypad_ = kIdle;
};

// What turns: the roller on a Super Action Controller, the wheel, or one way of the Roller Controller's ball. Each step
// interrupts the processor, and for a moment one line says so and another which way it went.
class ColecoSpinner {
public:
  static constexpr int kCounts = 4; // of turn(), to a step

  void turn(int counts) { turned_ += counts; }

  // Spreads the steps over the frame, the first after `lead` cycles.
  void begin_frame(std::int64_t clock, int frame_cycles, int lead) {
    const int steps = std::clamp(turned_ / kCounts, -kMostSteps, kMostSteps);
    turned_ = steps == turned_ / kCounts ? turned_ - steps * kCounts : 0;
    left_ = steps < 0 ? -steps : steps;
    if (left_ > 0) {
      right_ = steps > 0;
      interval_ = frame_cycles / left_;
      next_ = clock + lead;
    }
  }

  void run(std::int64_t clock) {
    if (left_ > 0 && clock >= next_) {
      step_ = clock;
      --left_;
      next_ += interval_;
    }
  }
  [[nodiscard]] bool interrupt(std::int64_t clock) const { return clock - step_ < kInterruptCycles; }
  // The stick's side of the lines, as the turning leaves them.
  [[nodiscard]] std::uint8_t on(std::uint8_t lines, std::int64_t clock) const {
    if (clock - step_ >= kShownCycles) {
      return lines;
    }
    return static_cast<std::uint8_t>((lines & ~(right_ ? kStep : kStep | kWay)) | kShown);
  }

  void sync_state(emu::StateArchive& archive, const std::string& name) {
    archive.section(name, 1, [&] {
      archive.sync("turned", turned_);
      archive.sync("left", left_);
      archive.sync("right", right_);
      archive.sync("interval", interval_);
      archive.sync("next", next_);
      archive.sync("step", step_);
    });
    left_ = std::clamp(left_, 0, kMostSteps);
  }

private:
  static constexpr int kMostSteps = 8;        // in a frame; faster than that, it only slips
  static constexpr int kInterruptCycles = 39; // 11 us, which nobody has measured
  static constexpr int kShownCycles = 360;    // 100 us, enough for the ROM's routine
  static constexpr unsigned kStep = 0x10;
  static constexpr unsigned kWay = 0x20;
  static constexpr unsigned kShown = 0x80;

  int turned_ = 0;
  int left_ = 0;
  bool right_ = false;
  int interval_ = 0;
  std::int64_t next_ = 0;
  std::int64_t step_ = -kShownCycles;
};

} // namespace vitrine::cores
