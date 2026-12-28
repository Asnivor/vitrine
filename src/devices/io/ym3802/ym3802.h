// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// Yamaha's YM3802 MIDI controller, the MCS (README.md): the transmitter with its FIFO, the two timers, the counters and
// the interrupts. Nothing is ever received.
class Ym3802 {
public:
  struct Sent {
    std::int64_t clock = 0;
    std::uint8_t value = 0;
  };

  // `clock_hz`: of the times given here, a whole number of MHz. The chip's own clocks are the usual ones, a CLKM of
  // 1 MHz and a CLKF of 614.4 kHz.
  explicit Ym3802(std::int64_t clock_hz);

  void reset(std::int64_t clock);
  void run_to(std::int64_t clock);
  [[nodiscard]] std::int64_t next_event() const;

  // The eight registers of the bus; 4 to 7 are of the group chosen.
  std::uint8_t read(int reg, std::int64_t clock);
  void write(int reg, std::uint8_t value, std::int64_t clock);

  [[nodiscard]] bool interrupt() const { return pending_ != 0; }
  [[nodiscard]] std::uint8_t vector() const;

  // What went out of the transmitter since this was last called.
  std::vector<Sent>& sent() { return sent_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum Interrupt : std::uint8_t {
    kRealTime = 0x01,
    kClick = 0x02, // or the MIDI clock
    kPlayback = 0x04,
    kRecording = 0x08,
    kTransmitted = 0x40,
    kGeneral = 0x80
  };

  template <std::size_t Size>
  struct Fifo {
    std::array<std::uint8_t, Size> bytes{};
    int count = 0;

    [[nodiscard]] bool full() const { return count == static_cast<int>(Size); }
    void push(std::uint8_t value) {
      if (!full()) {
        bytes[static_cast<std::size_t>(count++)] = value;
      }
    }
    std::uint8_t pop();
  };

  void raise(int interrupt) { pending_ |= static_cast<std::uint8_t>(interrupt & enabled_); }
  void write_group(int reg, std::uint8_t value);
  void message(std::uint8_t value);
  void distribute_clock();
  void count(int clocks);
  void clock_timer_step();
  void load_clock_timer();
  void start_byte();
  void finish_byte();
  [[nodiscard]] std::int64_t byte_length() const;
  [[nodiscard]] std::int64_t timer_unit() const;
  [[nodiscard]] std::int64_t next_step() const;

  std::int64_t clock_hz_;
  std::int64_t clock_ = 0;

  int group_ = 0;
  bool held_in_reset_ = false;
  std::uint8_t last_written_ = 0;
  std::uint8_t pending_ = 0;
  std::uint8_t enabled_ = 0;
  std::uint8_t vector_base_ = 0;
  std::uint8_t interrupt_mode_ = 0;
  std::uint8_t real_time_ = 0;

  // The transmitter: the FIFO, the real-time messages that go in front of it and the byte on its way.
  Fifo<16> transmit_;
  Fifo<4> transmit_real_time_;
  Fifo<4> receive_real_time_;
  std::uint8_t rate_ = 0;
  std::uint8_t mode_ = 0;
  bool transmitting_ = false; // enabled
  bool busy_ = false;
  bool idle_ = false;
  std::uint8_t shifting_ = 0;
  std::int64_t byte_end_ = INT64_MAX;
  std::int64_t idle_at_ = INT64_MAX;

  // The timers. The MIDI-clock timer's period is cut into the interpolator's steps.
  bool full_rate_clkm_ = false;
  int general_load_ = 0;
  std::int64_t general_at_ = INT64_MAX;
  int clock_load_ = 0;
  std::int64_t clock_start_ = 0;
  std::int64_t clock_period_ = 0; // 0: stopped
  int clock_steps_ = 1;
  int clock_step_ = 0;

  int interpolation_ = 1;
  int click_load_ = 0;
  int click_ = 0;
  bool click_running_ = false;
  int playback_add_ = 0;
  int playback_ = 0;
  bool playback_running_ = false;
  std::uint8_t recording_ = 0;
  bool recording_running_ = false;

  std::vector<Sent> sent_;
};

} // namespace vitrine::devices
