// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/core.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::altair {

enum class Model : std::uint8_t { Altair8800, Imsai8080 };

// The computer's front panel: a lamp for each line of the bus, a switch for each address line, and the switches that
// stop the processor, step it and look into the memory. It is drawn below the terminal's picture.
//
// The lamps follow every machine cycle, and glow as long as their line was on in the frame: programs were written that
// play on them.
class FrontPanel {
public:
  static constexpr int kWidth = 720;
  static constexpr int kHeight = 66;

  // The 8080's status byte, which it gives at the start of each machine cycle.
  enum Status : std::uint8_t {
    kInterruptAcknowledge = 0x01,
    kNotWriting = 0x02,
    kStack = 0x04,
    kHaltAcknowledge = 0x08,
    kOutput = 0x10,
    kInstruction = 0x20,
    kInput = 0x40,
    kMemoryRead = 0x80
  };
  // The switches that do something, true in the frame one is pressed.
  struct Actions {
    bool run = false;
    bool stop = false;
    bool step = false;
    bool examine = false;
    bool examine_next = false;
    bool deposit = false;
    bool deposit_next = false;
    bool reset = false;
  };
  // The lamps that aren't on the bus.
  struct Lamps {
    bool interrupts_on = false;
    bool running = false;
    std::uint8_t output = 0; // the IMSAI's eight that a program lights
  };

  // `font` is a character ROM of sixteen lines a character, for the legends.
  FrontPanel(emu::ControllerDefinition& controller, Model model, std::vector<std::uint8_t> font);

  void power_on(std::uint16_t switches);
  Actions sample(const emu::InputFrame& input);
  [[nodiscard]] std::uint16_t switches() const { return switches_; }

  // A machine cycle.
  void cycle(std::uint16_t address, std::uint8_t data, std::uint8_t status) {
    // counted in each line's column of bits, the lowest first
    std::uint32_t carry =
        address | static_cast<std::uint32_t>(data) << kDataShift | static_cast<std::uint32_t>(status) << kStatusShift;
    ++cycles_;
    for (std::uint32_t& bits : counters_) {
      const std::uint32_t next = bits & carry;
      bits ^= carry;
      carry = next;
      if (carry == 0) {
        break;
      }
    }
  }
  void begin_frame() {
    counters_.fill(0);
    cycles_ = 0;
  }
  // Draws kWidth by kHeight dots.
  void draw(const Lamps& lamps, std::span<std::uint32_t> out) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  // The switches that are up.
  [[nodiscard]] std::vector<std::string> lit() const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kDataShift = 16;
  static constexpr int kStatusShift = 24;
  static constexpr int kSwitches = 16;
  static constexpr std::size_t kCounterBits = 16; // more than a frame's cycles

  [[nodiscard]] double glow(int line) const;
  void draw_lamp(int row, int column, const std::string& legend, double level, std::span<std::uint32_t> out) const;
  void draw_text(int left, int top, const std::string& text, std::span<std::uint32_t> out) const;

  Model model_;
  MatrixKeyboard keys_;
  std::vector<std::uint8_t> font_;
  std::uint16_t switches_ = 0;
  std::uint32_t switches_held_ = 0;
  std::uint32_t actions_held_ = 0;
  std::array<std::uint32_t, kCounterBits> counters_{};
  int cycles_ = 0;
};

} // namespace vitrine::cores::altair
