// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/ppi8255/ppi8255.h"
#include "emu/core.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::pc98 {

// The bus mouse: its counters read a nibble at a time through an 8255 at 7FD9, with a timer that interrupts while it is
// let (UNDOCUMENTED 9801/9821, and Neko Project II's io/mouseif.c for the latch's behaviour). The same 8255 reads some
// of the DIP switches. Time is master ticks.
class Mouse {
public:
  // What ports B and C's low half read.
  Mouse(emu::ControllerDefinition& controller, int port_b, int port_c);

  void reset(std::int64_t time);
  void update(const emu::InputFrame& input, std::int64_t time);
  [[nodiscard]] std::uint8_t read(int reg, std::int64_t time);
  void write(int reg, std::uint8_t value, std::int64_t time);
  // Port BFDB: the interrupt's rate, 120 Hz halved up to three times.
  void set_rate(std::uint8_t value);

  // Moves the timer on; true when it interrupts.
  bool run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  // Whether the program has looked at the mouse since this was last called.
  bool take_polled();

  void sync_state(emu::StateArchive& archive);

  // ---- the 8255 ----
  int ppi_port_a_input();
  int ppi_port_b_input() const { return port_b_; }
  void ppi_port_a_output(int) {}
  void ppi_port_c_output(int latch, bool lower_out, bool upper_out);
  int ppi_port_c_pins() const { return 0xF0 | port_c_; }

private:
  // How far the frame's movement has gone by now: programs look at the mouse more often than once a frame.
  void move(std::int64_t time);

  int port_b_;
  int port_c_;
  std::array<std::size_t, 2> buttons_{};
  std::array<std::size_t, 2> axes_{};
  std::array<int, 2> moving_{};
  std::array<int, 2> moved_{};
  std::array<int, 2> counters_{};
  std::array<int, 2> latched_{};
  std::uint8_t pressed_ = 0;
  int control_ = 0xF0;
  int rate_ = 0;
  bool polled_ = false;
  std::int64_t time_ = 0;
  std::int64_t frame_time_ = 0;
  std::int64_t next_event_ = INT64_MAX;
  devices::Ppi8255<Mouse> ports_{*this};
};

} // namespace vitrine::cores::pc98
