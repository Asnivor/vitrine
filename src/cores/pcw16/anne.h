// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/calendar.h"
#include "devices/io/i8042/at_keyboard.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::pcw16 {

// Anne, Amstrad's chip round the PcW16's Z80, but for the memory's paging: the picture with its interrupts, the
// keyboard's line and the clock. Written from Amstrad's "Anne ASIC Specification", issue 1.2 (1995).
//
// Times are in cycles of the Z80's 16 MHz. A line is 533 1/3 of them, and a frame 525 lines.

// The picture: 480 lines of 640 pixels in 2 colours, 320 in 4 or 160 in 16, each line where a table in RAM says.
class Picture {
public:
  static constexpr int kBorder = 8;
  static constexpr int kActiveWidth = 640;
  static constexpr int kActiveLines = 480;
  static constexpr int kWidth = kActiveWidth + 2 * kBorder;
  static constexpr int kHeight = kActiveLines + 2 * kBorder;
  static constexpr int kFrameLines = 525;
  static constexpr int kPointers = 0xFC00; // the table, in RAM

  explicit Picture(bool colour);

  void reset();
  void set_control(std::uint8_t value) { control_ = value; }
  void set_colour(int index, std::uint8_t value) { palette_[static_cast<std::size_t>(index & 15)] = value & 31; }
  // The outputs are off until the system control register drives them.
  void drive(bool on) { driven_ = on; }
  // Line 0 is the first with pixels; the border's 8 follow the 480 and come before them, at the frame's end.
  void draw_line(int line, std::span<const std::uint8_t> ram);

  [[nodiscard]] std::span<const std::uint32_t> pixels() const { return pixels_; }
  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::uint32_t shade(int colour) const { return shades_[static_cast<std::size_t>(colour & 31)]; }

  std::array<std::uint32_t, 32> shades_{};
  std::array<std::uint8_t, 16> palette_{};
  std::uint8_t control_ = 0;
  bool driven_ = false;
  std::vector<std::uint32_t> pixels_;
};

// The keyboard's shift register and its control, with an IBM keyboard at the other end of the line.
class KeyboardPort {
public:
  void reset();
  [[nodiscard]] std::uint8_t read_data();
  void write_data(std::uint8_t value);
  // The bits of the status register that are the port's; the picture's go into bits 2 and 3.
  [[nodiscard]] std::uint8_t status() const;
  void write_control(std::uint8_t value);
  // A step of about a millisecond, a byte's time on the line.
  void step(devices::AtKeyboard& keyboard);
  [[nodiscard]] bool interrupt() const { return interrupt_; }
  void sync_state(emu::StateArchive& archive);

private:
  void release();

  std::uint8_t data_ = 0;
  bool parity_ = false;
  bool stop_ = true;
  bool busy_ = false;
  bool hold_ = false;     // the CPU keeps the clock line low
  bool transmit_ = false; // the register drives the data line
  bool sending_ = false;  // the clock is let go: the keyboard will take the byte
  bool interrupt_ = false;
};

// The clock: 1/256ths of a second and up, to a year of seven bits.
class Clock {
public:
  void set(const Calendar& time);
  // A 256th of a second later.
  void tick();
  [[nodiscard]] std::uint8_t read(int reg) const;
  void write(int reg, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] int days() const;

  bool running_ = true;
  std::uint8_t fraction_ = 0;
  std::uint8_t second_ = 0;
  std::uint8_t minute_ = 0;
  std::uint8_t hour_ = 0;
  std::uint8_t day_ = 1;
  std::uint8_t month_ = 1;
  std::uint8_t year_ = 0;
};

} // namespace vitrine::cores::pcw16
