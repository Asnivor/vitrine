// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cassette.h"
#include "cores/shared/slot_bay.h"
#include "devices/io/cuts/cuts_interface.h"
#include "devices/io/i8251/i8251.h"
#include "emu/core.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <string>

namespace vitrine::cores::heathkit {

// Heath's cassette interface, the H-88-5 of the H88 and the H8-5's half in the H8: an 8251 at 300 baud whose line goes
// on the tape in the Kansas City standard, one recorder to load from and one to save to. The chip's RTS runs the first
// one's motor, and the second one's runs while there is something to send.
class CassetteCard final : public emu::DriveLight {
public:
  // `clock` is the machine's running count of its `clock_hz`, a multiple of 19,200.
  CassetteCard(const std::int64_t& clock, int clock_hz);

  void attach(emu::ControllerDefinition& controller, SlotBay& bay);
  void reset();
  void sample(const emu::InputFrame& input);
  // Moves the tape on at once while a program waits for its next character.
  void set_accelerated(bool on) { accelerated_ = on; }

  // Runs to the machine's clock.
  void catch_up() {
    while (next_tick_ <= clock_) {
      tick(next_tick_);
      next_tick_ += tick_clocks_;
    }
  }
  // When it next has something to do.
  [[nodiscard]] std::int64_t next_tick() const { return next_tick_; }

  [[nodiscard]] std::uint8_t read_data();
  [[nodiscard]] std::uint8_t read_status();
  void write_data(std::uint8_t value);
  void write_control(std::uint8_t value);

  // The recording as it is heard.
  [[nodiscard]] bool sound() const { return heard_; }
  [[nodiscard]] Cassette& player() { return recorders_[kPlayer]; }

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override {
    return recorders_[kPlayer].light_on() || recorders_[kRecorder].light_on();
  }
  [[nodiscard]] std::string light_label() const override { return "Tape"; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kPlayer = 0;
  static constexpr std::size_t kRecorder = 1;

  void tick(std::int64_t now);
  void send_half_cycle();
  void run_motors();

  const std::int64_t& clock_;
  const int tick_clocks_;
  std::array<Cassette, 2> recorders_;
  devices::I8251 uart_;
  devices::CutsInterface demodulator_; // whose UART makes characters of the tones; its transmitter isn't used

  bool accelerated_ = true;
  bool heard_ = false;
  std::int64_t next_tick_ = 0;
  std::int64_t ticks_ = 0;
  bool output_ = false;
  bool half_way_ = false; // through half a cycle of 1200 Hz
};

} // namespace vitrine::cores::heathkit
