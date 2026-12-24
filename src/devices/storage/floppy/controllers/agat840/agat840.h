// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/agat/agat_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// The Agat's 840K disk controller (3.089.023, also 7.104.351): two 8255s, a shifter and an MFM coder, with everything
// else left to the 6502. It works a byte at a time: every 32 us one passes the head and is read, or written, and a
// byte with a clock missing sets the flip-flop that a program finds a field by.
//
// Ports 0 to 3 are the first 8255 (port B the drive's status, port C its control), 4 to 7 the second (port A the byte
// read, port B the byte to write, port C the hand-shake), 8 makes the byte being written a sync byte, 9 steps and 10
// arms the sync flip-flop.
class Agat840 {
public:
  static constexpr int kClockHz = 14'300'000;
  static constexpr int kCycleClocks = 14; // a CPU cycle
  static constexpr std::size_t kDrives = 2;

  struct Drive {
    agat_disk::Image* image = nullptr;
    std::size_t cylinder = 0;
    std::size_t position = 0; // the byte under the head
    std::uint64_t steps = 0;
    std::uint64_t bumps = 0;
  };

  void reset();
  void mount(std::size_t drive, agat_disk::Image* image);
  // One cycle of the CPU.
  void tick() {
    if (motor_clocks_ > 0) {
      turn();
    }
  }

  [[nodiscard]] std::uint8_t peek(int port) const;
  [[nodiscard]] std::uint8_t read(int port);
  void write(int port, std::uint8_t value);

  [[nodiscard]] const Drive& drive(std::size_t index) const { return drives_[index]; }
  [[nodiscard]] bool motor(std::size_t drive) const { return motor_clocks_ > 0 && drive == selected(); }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::size_t selected() const;
  [[nodiscard]] std::size_t track() const;
  [[nodiscard]] std::uint8_t status() const;
  [[nodiscard]] std::uint8_t handshake() const;
  void write_control(std::uint8_t value);
  void set_control(std::uint8_t value);
  void write_mode(std::uint8_t value);
  void step();
  void turn();
  void pass_byte();

  std::array<Drive, kDrives> drives_{};
  std::uint8_t control_ = 0;     // the first 8255's port C
  std::uint8_t unused_port_ = 0; // and its port A, which goes nowhere
  int motor_clocks_ = 0;         // how long the motor still turns
  int byte_clocks_ = 0;          // into the byte under the head
  std::uint8_t read_byte_ = 0;
  std::uint8_t write_byte_ = 0;
  bool byte_read_ = false;   // waits to be taken
  bool byte_wanted_ = false; // the shifter has taken the last one
  bool watch_read_ = false;  // the second 8255's interrupt enables, which let each through to the ready bit
  bool watch_write_ = false;
  bool sync_wanted_ = true; // no sync byte since the flip-flop was armed
  bool write_sync_ = false; // the next byte written is one
};

} // namespace vitrine::devices
