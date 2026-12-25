// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <string>

namespace vitrine::devices {

// National Semiconductor's NSC810, the NSC800's companion: three ports, of eight, eight and six lines, and two timers
// of 16 bits. See README.md.
class Nsc810 {
public:
  static constexpr int kPorts = 3;
  static constexpr int kTimers = 2;

  void reset();

  // One of the 32 registers. `pins` is what is on the port's lines from outside, for a read of a port.
  [[nodiscard]] std::uint8_t read(int index, std::uint8_t pins);
  void write(int index, std::uint8_t value);

  // A port's lines as the chip drives them; those that are inputs are high.
  [[nodiscard]] std::uint8_t port(int index) const;

  // Clocks at the timers' input. A bit for each timer whose output rose meanwhile (bit 0 for timer 0).
  int advance(int cycles);
  [[nodiscard]] bool output(int timer) const { return timers_[static_cast<std::size_t>(timer)].output; }
  // Clocks from one end of a timer's count to the next.
  [[nodiscard]] int period(int timer) const { return timers_[static_cast<std::size_t>(timer)].period(); }

  // Timer 0's gate, which starts its one-shot.
  void set_gate(bool level);

  void sync_state(emu::StateArchive& archive, const std::string& name);

private:
  enum Mode : std::uint8_t {
    kStopped = 0,
    kEventCounter = 1,
    kStopwatch = 2,
    kResettingTimer = 3,
    kOneShot = 4,
    kSquareWave = 5,
    kPulses = 6,
    kStoppedToo = 7
  };

  struct Timer {
    std::uint8_t mode = 0;
    std::uint16_t modulus = 0;
    std::int32_t left = 0; // clocks to the count's end
    bool fresh = true;     // the modulus was written since it last started, or nothing was counted yet
    bool running = false;
    bool output = false;

    [[nodiscard]] Mode kind() const { return static_cast<Mode>(mode & 7); }
    [[nodiscard]] int prescale() const;
    [[nodiscard]] int period() const { return (modulus == 0 ? 0x10000 : modulus) * prescale(); }
    [[nodiscard]] std::uint16_t count() const;
    void start();
    void stop();
    void set_modulus(std::uint16_t value);
    bool finish(); // the count's end; true if the output rose
  };

  std::array<std::uint8_t, kPorts> latches_{};
  std::array<std::uint8_t, kPorts> directions_{}; // 1 for an output
  std::uint8_t port_mode_ = 0;
  std::array<Timer, kTimers> timers_{};
  bool gate_ = true;
};

} // namespace vitrine::devices
