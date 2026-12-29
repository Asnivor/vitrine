// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/boards/panel.h"
#include "emu/core.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores {

// The LX383 interface board, the LX384 hexadecimal keyboard and the eight seven-segment displays: the panel that the
// first Z80NE shows. A 555 clocks a 74LS93 counter at 1 kHz; its low three bits pick one display (74LS156 opens its
// cathode) and its four bits pick one of the sixteen keys to read back at port F0. The display RAM is written at ports
// F0-F7 (F0 the rightmost digit), the segments active low; what each digit shows is what was last written to it, lit
// for the 1/8 of the time that the counter addresses it. Keys are sampled every sixteen counter steps (16 ms), as the
// board's buffers settle.
class Panel {
public:
  Panel();

  // Adds the keyboard and CTRL buttons to the controller ("Hex 0".."Hex F", "CTRL").
  void add_buttons(emu::ControllerDefinition& controller);
  // The buttons pressed in this frame: which keys are down now, and CTRL. The board samples them 16 ms apart.
  void sample(const emu::InputFrame& input, std::size_t reset_button);

  // One step of the 1 kHz counter. `now` is the machine's clock for the light meter.
  void tick(std::int64_t now);
  // A write to port F0 + offset (0..7): the segments to show, active low.
  void write_display(std::size_t offset, std::uint8_t value) { lit_[offset] = static_cast<std::uint8_t>(~value); }
  // Port F0's read: the counter in bits 0-3, CTRL in bit 4, the scanned key in bit 7, active low.
  [[nodiscard]] std::uint8_t read_keys() const;

  void end_frame(std::int64_t now, int cycles) { meter_.end_frame(now, cycles); }
  void power_on();
  void reset();

  // Draws the panel into its picture and returns it.
  [[nodiscard]] emu::VideoView draw();
  [[nodiscard]] std::vector<emu::OnScreenKeyboard::PictureKey> picture_keys() const {
    return panel_.picture_keys();
  }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kDigits = 8;
  static constexpr std::size_t kKeys = 16;
  static constexpr int kDownsample = 16;
  static constexpr int kWidth = 760;
  static constexpr int kHeight = 560;

  boards::LightMeter meter_{kDigits, 8};
  boards::BoardPanel panel_;
  std::array<std::uint8_t, kDigits> lit_{};
  std::array<std::uint8_t, kKeys> key_values_{};
  std::array<std::size_t, kKeys> key_buttons_{};
  std::size_t ctrl_button_ = 0;
  std::size_t reset_button_ = 0;
  std::uint8_t scan_counter_ = 0x0F;
  int downsample_ = kDownsample;
  std::uint16_t down_ = 0; // the keys held this frame
  bool ctrl_down_ = false;
  bool reset_down_ = false;
  std::vector<bool> drawn_down_;
};

} // namespace vitrine::cores
